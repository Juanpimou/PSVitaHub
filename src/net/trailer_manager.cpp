#include "net/trailer_manager.hpp"

#include <curl/curl.h>
#include <json.hpp>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>

#include <cctype>
#include <cstdio>

namespace ps5 {

namespace {

using Json = nlohmann::json;

size_t writeStringCb(void* ptr, size_t size, size_t nmemb, void* userdata) {
    auto* out = static_cast<std::string*>(userdata);
    const size_t bytes = size * nmemb;
    // Cap response at 512 KB — first videoId is always near the top of YouTube HTML
    if (out->size() < 512 * 1024) {
        size_t take = std::min(bytes, (512 * 1024) - out->size());
        out->append(static_cast<const char*>(ptr), take);
    }
    return bytes;
}

std::string urlEncode(const std::string& s) {
    static const char* kHex = "0123456789ABCDEF";
    std::string out;
    out.reserve(s.size() * 2);
    for (unsigned char c : s) {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
            out.push_back(static_cast<char>(c));
        } else if (c == ' ') {
            out.push_back('+');
        } else {
            out.push_back('%');
            out.push_back(kHex[(c >> 4) & 0xF]);
            out.push_back(kHex[c & 0xF]);
        }
    }
    return out;
}

bool isValidVideoId(const std::string& id) {
    if (id.size() != 11) return false;
    for (unsigned char c : id) {
        if (!(std::isalnum(c) || c == '-' || c == '_')) return false;
    }
    return true;
}

} // namespace

TrailerManager::~TrailerManager() {
    shutdown();
}

void TrailerManager::init() {
    if (running_.load()) return;
    loadCache();
    running_ = true;
    threadId_ = sceKernelCreateThread("VitaHubTrailer", workerThreadEntry, 0x10000100, 0x10000, 0, 0, nullptr);
    if (threadId_ >= 0) {
        TrailerManager* self = this;
        sceKernelStartThread(threadId_, sizeof(self), &self);
    }
}

void TrailerManager::shutdown() {
    running_ = false;
    if (threadId_ >= 0) {
        SceUInt timeout = 1500000;
        sceKernelWaitThreadEnd(threadId_, nullptr, &timeout);
        sceKernelDeleteThread(threadId_);
        threadId_ = -1;
    }
}

std::string TrailerManager::getCachedVideoId(const std::string& itemId) const {
    VitaLockGuard lock(mutex_);
    auto it = cache_.find(itemId);
    if (it != cache_.end()) return it->second;
    return {};
}

void TrailerManager::requestTrailerAsync(const std::string& itemId,
                                         const std::string& title,
                                         const std::string& platformTag) {
    if (itemId.empty() || title.empty()) return;
    VitaLockGuard lock(mutex_);
    if (cache_.find(itemId) != cache_.end()) return;
    pendingItemId_ = itemId;
    pendingQuery_ = title + " " + platformTag + " official trailer";
    hasPending_ = true;
}

std::string TrailerManager::thumbnailUrl(const std::string& videoId) {
    if (videoId.empty()) return {};
    return "https://i.ytimg.com/vi/" + videoId + "/hqdefault.jpg";
}

std::string TrailerManager::watchUrl(const std::string& videoId) {
    if (videoId.empty()) return {};
    return "https://m.youtube.com/watch?v=" + videoId;
}

int TrailerManager::workerThreadEntry(SceSize args, void* argp) {
    (void)args;
    TrailerManager* self = argp ? *static_cast<TrailerManager**>(argp) : nullptr;
    if (self) self->workerLoop();
    sceKernelExitThread(0);
    return 0;
}

void TrailerManager::workerLoop() {
    while (running_.load()) {
        std::string itemId, query;
        {
            VitaLockGuard lock(mutex_);
            if (hasPending_) {
                itemId = pendingItemId_;
                query = pendingQuery_;
                hasPending_ = false;
            }
        }
        if (itemId.empty()) {
            sceKernelDelayThread(120 * 1000);
            continue;
        }

        std::string vid = searchYouTubeVideoId(query);
        {
            VitaLockGuard lock(mutex_);
            cache_[itemId] = vid;
            if (!vid.empty()) {
                saveCacheLocked();
            }
        }
    }
}

std::string TrailerManager::searchYouTubeVideoId(const std::string& query) {
    CURL* curl = curl_easy_init();
    if (!curl) return {};

    std::string url = "https://www.youtube.com/results?search_query=" + urlEncode(query);
    std::string body;
    body.reserve(64 * 1024);

    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 Chrome/120.0.0.0 Safari/537.36");
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 4L);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 8L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 12L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 0L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 0L);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, writeStringCb);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &body);

    CURLcode res = curl_easy_perform(curl);
    curl_easy_cleanup(curl);
    if (res != CURLE_OK || body.empty()) return {};

    // Look for "videoRenderer":{"videoId":"XXXXXXXXXXX" first (actual search result video)
    const char* patterns[] = {
        "\"videoRenderer\":{\"videoId\":\"",
        "\"videoId\":\""
    };
    for (const char* pat : patterns) {
        size_t pos = body.find(pat);
        if (pos != std::string::npos) {
            pos += std::strlen(pat);
            if (pos + 11 <= body.size()) {
                std::string cand = body.substr(pos, 11);
                if (isValidVideoId(cand)) return cand;
            }
        }
    }
    return {};
}

void TrailerManager::loadCache() {
    SceUID fd = sceIoOpen(kCachePath, SCE_O_RDONLY, 0);
    if (fd < 0) return;
    std::string raw;
    char buf[4096];
    while (true) {
        int n = sceIoRead(fd, buf, sizeof(buf));
        if (n <= 0) break;
        raw.append(buf, static_cast<size_t>(n));
    }
    sceIoClose(fd);
    if (raw.empty()) return;

    try {
        Json j = Json::parse(raw, nullptr, false);
        if (j.is_object()) {
            VitaLockGuard lock(mutex_);
            for (auto it = j.begin(); it != j.end(); ++it) {
                if (it.value().is_string()) {
                    std::string v = it.value().get<std::string>();
                    if (isValidVideoId(v)) cache_[it.key()] = v;
                }
            }
        }
    } catch (...) {}
}

void TrailerManager::saveCacheLocked() const {
    sceIoMkdir("ux0:data/PSVitaHub", 0777);
    Json j = Json::object();
    for (const auto& kv : cache_) {
        if (!kv.second.empty()) j[kv.first] = kv.second;
    }
    std::string dumped = j.dump(2);
    SceUID fd = sceIoOpen(kCachePath, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
    if (fd >= 0) {
        sceIoWrite(fd, dumped.data(), static_cast<SceSize>(dumped.size()));
        sceIoClose(fd);
    }
}

} // namespace ps5
