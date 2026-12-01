#include "net/video_trailer_player.hpp"
#include "net/trailer_manager.hpp"
#include "system/boot_log.hpp"
#include "system/i18n.hpp"

#include <curl/curl.h>
#include <json.hpp>
#include <psp2/audioout.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/sysmodule.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <malloc.h>

namespace ps5 {

namespace {

using Json = nlohmann::json;

constexpr const char* kTrailerTmpPath = "ux0:data/PSVitaHub/tmp/trailer_stream.mp4";
constexpr const char* kTrailerLogPath = "ux0:data/PSVitaHub/trailer_debug.log";
constexpr size_t kMaxMp4Bytes = 16 * 1024 * 1024; // 16 MB cap for fast, safe trailer caching

void appendVideoDebugLog(const std::string& line) {
    sceIoMkdir("ux0:data/PSVitaHub", 0777);
    SceUID fd = sceIoOpen(kTrailerLogPath, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_APPEND, 0666);
    if (fd >= 0) {
        std::string msg = "[AVPlayer] " + line + "\n";
        sceIoWrite(fd, msg.data(), static_cast<SceSize>(msg.size()));
        sceIoClose(fd);
    }
}

size_t curlWriteStrCb(void* ptr, size_t size, size_t nmemb, void* userdata) {
    auto* out = static_cast<std::string*>(userdata);
    const size_t total = size * nmemb;
    if (!out || out->size() + total > 512 * 1024) return 0;
    out->append(static_cast<const char*>(ptr), total);
    return total;
}

struct Mp4FileSink {
    SceUID fd = -1;
    size_t written = 0;
    std::atomic<bool>* stopFlag = nullptr;
    bool overflow = false;
};

size_t curlWriteMp4Cb(void* ptr, size_t size, size_t nmemb, void* userdata) {
    auto* sink = static_cast<Mp4FileSink*>(userdata);
    const size_t total = size * nmemb;
    if (!sink || sink->fd < 0) return 0;
    if (sink->stopFlag && sink->stopFlag->load()) return 0;
    if (sink->written + total > kMaxMp4Bytes) {
        sink->overflow = true;
        return 0;
    }
    const int n = sceIoWrite(sink->fd, ptr, static_cast<SceSize>(total));
    if (n != static_cast<int>(total)) return 0;
    sink->written += total;
    return total;
}

int curlProgressAbortCb(void* clientp, curl_off_t, curl_off_t, curl_off_t, curl_off_t) {
    auto* stopFlag = static_cast<std::atomic<bool>*>(clientp);
    return (stopFlag && stopFlag->load()) ? 1 : 0;
}

bool httpGetSmallJson(const std::string& url, std::string& outBody, std::atomic<bool>* stopFlag, long timeoutSec = 7) {
    outBody.clear();
    CURL* curl = curl_easy_init();
    if (!curl) return false;
    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 4L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 0L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 0L);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 5L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, timeoutSec);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "Mozilla/5.0 (PlayStation Vita) PSVitaHub/1.3");
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, curlWriteStrCb);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &outBody);
    if (stopFlag) {
        curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
        curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, curlProgressAbortCb);
        curl_easy_setopt(curl, CURLOPT_XFERINFODATA, stopFlag);
    }
    CURLcode res = curl_easy_perform(curl);
    long code = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &code);
    curl_easy_cleanup(curl);
    return (res == CURLE_OK && code >= 200 && code < 300 && !outBody.empty());
}

std::string urlEncodeMini(const std::string& s) {
    static const char kHex[] = "0123456789ABCDEF";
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

bool isValidYtId11(const std::string& id) {
    if (id.size() != 11) return false;
    for (unsigned char c : id) {
        if (!(std::isalnum(c) || c == '_' || c == '-')) return false;
    }
    return true;
}

// SceAvPlayer memory callbacks (general heap + VitaGL GPU-mapped frame memory)
void* avAllocGeneric(void*, uint32_t alignment, uint32_t size) {
    if (alignment < 16) alignment = 16;
    return memalign(alignment, size);
}

void avFreeGeneric(void*, void* ptr) {
    free(ptr);
}

void* avAllocTexture(void*, uint32_t alignment, uint32_t size) {
    if (alignment < 256) alignment = 256;
    return vglMemalign(alignment, size);
}

void avFreeTexture(void*, void* ptr) {
    if (ptr) vglFree(ptr);
}

} // namespace

VideoTrailerPlayer::~VideoTrailerPlayer() {
    stop();
    releaseGlTexture();
}

void VideoTrailerPlayer::ensureSysmoduleLoaded() {
    if (sysmoduleLoaded_) return;
    int r = sceSysmoduleLoadModule(SCE_SYSMODULE_AVPLAYER);
    if (r >= 0 || r == static_cast<int>(0x805A1000)) { // loaded or already loaded
        sysmoduleLoaded_ = true;
    } else {
        BootLog::logf("VideoTrailerPlayer: sceSysmoduleLoadModule(AVPLAYER) failed 0x%08X", r);
    }
}

void VideoTrailerPlayer::releaseGlTexture() {
    if (videoTex_ != 0) {
        glDeleteTextures(1, &videoTex_);
        videoTex_ = 0;
    }
    texW_ = 0;
    texH_ = 0;
    hasFrame_ = false;
    pendingTexRelease_ = false;
}

void VideoTrailerPlayer::startForGame(const std::string& cacheKey,
                                      const std::string& title,
                                      const std::string& platformTag,
                                      const std::string& knownVideoId) {
    stop();

    {
        VitaLockGuard lock(mutex_);
        reqCacheKey_ = cacheKey;
        reqTitle_ = title;
        reqPlatform_ = platformTag;
        reqKnownVideoId_ = knownVideoId;
        resolvedVideoId_ = knownVideoId;
    }
    stopRequested_ = false;
    audioEnabled_ = false;
    paused_ = false;
    durationMs_ = 0;
    state_ = VideoTrailerState::Searching;

    workerThread_ = sceKernelCreateThread(
        "PSVH_TrailerVid",
        &VideoTrailerPlayer::workerThreadEntry,
        0x10000100,
        64 * 1024,
        0,
        0,
        nullptr);
    if (workerThread_ >= 0) {
        VideoTrailerPlayer* self = this;
        sceKernelStartThread(workerThread_, sizeof(self), &self);
    } else {
        state_ = VideoTrailerState::Unavailable;
    }
}

void VideoTrailerPlayer::stop() {
    stopRequested_ = true;
    audioEnabled_ = false;

    if (workerThread_ >= 0) {
        SceUInt timeout = 4 * 1000 * 1000;
        sceKernelWaitThreadEnd(workerThread_, nullptr, &timeout);
        sceKernelDeleteThread(workerThread_);
        workerThread_ = -1;
    }

    if (audioThread_ >= 0) {
        SceUInt timeout = 2 * 1000 * 1000;
        sceKernelWaitThreadEnd(audioThread_, nullptr, &timeout);
        sceKernelDeleteThread(audioThread_);
        audioThread_ = -1;
    }

    {
        VitaLockGuard lock(mutex_);
        closeAvPlayerLocked();
        resolvedVideoId_.clear();
    }

    sceIoRemove(kTrailerTmpPath);
    pendingTexRelease_ = true;
    hasFrame_ = false;
    paused_ = false;
    durationMs_ = 0;
    state_ = VideoTrailerState::Idle;
}

void VideoTrailerPlayer::togglePause() {
    setPaused(!paused_.load());
}

void VideoTrailerPlayer::setPaused(bool paused) {
    VitaLockGuard lock(mutex_);
    if (avHandle_ < 0) {
        paused_ = false;
        return;
    }
    if (paused) {
        sceAvPlayerPause(avHandle_);
        paused_ = true;
    } else {
        sceAvPlayerResume(avHandle_);
        paused_ = false;
    }
}

void VideoTrailerPlayer::seekRelativeMs(int64_t deltaMs) {
    VitaLockGuard lock(mutex_);
    if (avHandle_ < 0 || !sceAvPlayerIsActive(avHandle_)) return;
    int64_t cur = static_cast<int64_t>(sceAvPlayerCurrentTime(avHandle_));
    int64_t target = cur + deltaMs;
    if (target < 0) target = 0;
    uint64_t dur = durationMs_.load();
    if (dur > 1000 && static_cast<uint64_t>(target) > dur - 500) {
        target = static_cast<int64_t>(dur - 500);
    }
    sceAvPlayerJumpToTime(avHandle_, static_cast<uint64_t>(target));
}

uint64_t VideoTrailerPlayer::currentTimeMs() const {
    VitaLockGuard lock(mutex_);
    if (avHandle_ < 0 || !sceAvPlayerIsActive(avHandle_)) return 0;
    return sceAvPlayerCurrentTime(avHandle_);
}

void VideoTrailerPlayer::closeAvPlayerLocked() {
    if (avHandle_ >= 0) {
        sceAvPlayerStop(avHandle_);
        sceAvPlayerClose(avHandle_);
        avHandle_ = -1;
    }
}

std::string VideoTrailerPlayer::activeVideoId() const {
    VitaLockGuard lock(mutex_);
    return resolvedVideoId_;
}

std::string VideoTrailerPlayer::statusLabel() const {
    switch (state_.load()) {
        case VideoTrailerState::Searching:
            return I18n::tr("Buscando tráiler HD...", "Finding HD trailer...");
        case VideoTrailerState::Buffering:
            return I18n::tr("Cargando vídeo MP4...", "Buffering MP4 video...");
        case VideoTrailerState::Playing:
            return paused_.load()
                ? I18n::tr("PAUSADO • Pulsa ✕ para reanudar", "PAUSED • Press ✕ to resume")
                : (audioEnabled_.load()
                    ? I18n::tr("EN VIVO • Audio ON", "LIVE • Audio ON")
                    : I18n::tr("EN VIVO • Pulsa ✕ para ver", "LIVE • Press ✕ to watch"));
        case VideoTrailerState::Unavailable:
            return I18n::tr("Reproducir Tráiler", "Play Trailer");
        default:
            return "";
    }
}

int VideoTrailerPlayer::workerThreadEntry(SceSize args, void* argp) {
    if (args >= sizeof(VideoTrailerPlayer*) && argp) {
        VideoTrailerPlayer* self = *reinterpret_cast<VideoTrailerPlayer**>(argp);
        if (self) self->runWorker();
    }
    return sceKernelExitDeleteThread(0);
}

int VideoTrailerPlayer::audioThreadEntry(SceSize args, void* argp) {
    if (args >= sizeof(VideoTrailerPlayer*) && argp) {
        VideoTrailerPlayer* self = *reinterpret_cast<VideoTrailerPlayer**>(argp);
        if (self) self->runAudioLoop();
    }
    return sceKernelExitDeleteThread(0);
}

bool VideoTrailerPlayer::resolveStreamMp4Url(const std::string& videoId, std::string& outMp4Url) {
    outMp4Url.clear();
    if (!isValidYtId11(videoId)) return false;

    // 1) Invidious public instances (/api/v1/videos/<id>)
    static const char* const kInvidious[] = {
        "https://yt.chocolatemoo53.com",
        "https://inv.nadeko.net",
        "https://yewtu.be",
        "https://invidious.nerdvpn.de"
    };

    for (const char* host : kInvidious) {
        if (stopRequested_) return false;
        std::string url = std::string(host) + "/api/v1/videos/" + videoId;
        std::string body;
        if (!httpGetSmallJson(url, body, &stopRequested_, 7)) continue;

        try {
            Json root = Json::parse(body, nullptr, false);
            if (!root.is_object()) continue;

            // Priority A: progressive MP4 (H.264 + AAC) -> itag 18 (360p) or 22 (720p)
            if (root.contains("formatStreams") && root["formatStreams"].is_array()) {
                std::string url360, url720;
                for (const auto& f : root["formatStreams"]) {
                    if (!f.is_object()) continue;
                    std::string itag = f.contains("itag") && f["itag"].is_string() ? f["itag"].get<std::string>() : "";
                    std::string u = f.contains("url") && f["url"].is_string() ? f["url"].get<std::string>() : "";
                    if (u.empty()) continue;
                    if (itag == "18") url360 = u;
                    else if (itag == "22") url720 = u;
                }
                if (!url360.empty()) {
                    outMp4Url = url360;
                    appendVideoDebugLog("Resolved progressive 360p (itag=18) via " + std::string(host));
                    return true;
                }
                if (!url720.empty()) {
                    outMp4Url = url720;
                    appendVideoDebugLog("Resolved progressive 720p (itag=22) via " + std::string(host));
                    return true;
                }
            }

            // Priority B: adaptive H.264 MP4 (video-only, fast & compact: 360p itag=134, 480p itag=135, 720p itag=136)
            if (root.contains("adaptiveFormats") && root["adaptiveFormats"].is_array()) {
                std::string url360, url480, url720, url144;
                for (const auto& f : root["adaptiveFormats"]) {
                    if (!f.is_object()) continue;
                    std::string type = f.contains("type") && f["type"].is_string() ? f["type"].get<std::string>() : "";
                    if (type.find("video/mp4") == std::string::npos || type.find("avc1") == std::string::npos) continue;
                    std::string itag = f.contains("itag") && f["itag"].is_string() ? f["itag"].get<std::string>() : "";
                    std::string u = f.contains("url") && f["url"].is_string() ? f["url"].get<std::string>() : "";
                    if (u.empty()) continue;
                    if (itag == "134") url360 = u;
                    else if (itag == "135") url480 = u;
                    else if (itag == "136") url720 = u;
                    else if (itag == "160") url144 = u;
                }
                if (!url360.empty()) {
                    outMp4Url = url360;
                    appendVideoDebugLog("Resolved adaptive H.264 360p (itag=134) via " + std::string(host));
                    return true;
                }
                if (!url480.empty()) {
                    outMp4Url = url480;
                    appendVideoDebugLog("Resolved adaptive H.264 480p (itag=135) via " + std::string(host));
                    return true;
                }
                if (!url720.empty()) {
                    outMp4Url = url720;
                    appendVideoDebugLog("Resolved adaptive H.264 720p (itag=136) via " + std::string(host));
                    return true;
                }
                if (!url144.empty()) {
                    outMp4Url = url144;
                    appendVideoDebugLog("Resolved adaptive H.264 144p (itag=160) via " + std::string(host));
                    return true;
                }
            }
        } catch (...) {}
    }

    // 2) Piped public API fallback (/streams/<id>)
    static const char* const kPiped[] = {
        "https://pipedapi.kavin.rocks",
        "https://pipedapi.adminforge.de"
    };
    for (const char* host : kPiped) {
        if (stopRequested_) return false;
        std::string url = std::string(host) + "/streams/" + videoId;
        std::string body;
        if (!httpGetSmallJson(url, body, &stopRequested_, 6)) continue;
        try {
            Json root = Json::parse(body, nullptr, false);
            if (!root.is_object() || !root.contains("videoStreams") || !root["videoStreams"].is_array()) continue;
            std::string bestProg, bestAdapt;
            for (const auto& f : root["videoStreams"]) {
                if (!f.is_object()) continue;
                std::string mime = f.contains("mimeType") && f["mimeType"].is_string() ? f["mimeType"].get<std::string>() : "";
                if (mime.find("video/mp4") == std::string::npos) continue;
                int h = f.contains("height") && f["height"].is_number_integer() ? f["height"].get<int>() : 0;
                if (h <= 0 || h > 720) continue;
                bool videoOnly = f.contains("videoOnly") && f["videoOnly"].is_boolean() ? f["videoOnly"].get<bool>() : true;
                std::string u = f.contains("url") && f["url"].is_string() ? f["url"].get<std::string>() : "";
                if (u.empty()) continue;
                if (!videoOnly && h >= 360) bestProg = u;
                else if (h == 360 || (bestAdapt.empty() && h <= 720)) bestAdapt = u;
            }
            if (!bestProg.empty()) { outMp4Url = bestProg; return true; }
            if (!bestAdapt.empty()) { outMp4Url = bestAdapt; return true; }
        } catch (...) {}
    }

    return false;
}

bool VideoTrailerPlayer::downloadMp4ToTemp(const std::string& url, const std::string& destPath) {
    sceIoMkdir("ux0:data/PSVitaHub", 0777);
    sceIoMkdir("ux0:data/PSVitaHub/tmp", 0777);
    sceIoRemove(destPath.c_str());

    SceUID fd = sceIoOpen(destPath.c_str(), SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
    if (fd < 0) return false;

    Mp4FileSink sink;
    sink.fd = fd;
    sink.stopFlag = &stopRequested_;

    CURL* curl = curl_easy_init();
    if (!curl) {
        sceIoClose(fd);
        return false;
    }

    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 6L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 0L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 0L);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 6L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 25L);
    curl_easy_setopt(curl, CURLOPT_BUFFERSIZE, 64 * 1024L);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "Mozilla/5.0 (PlayStation Vita) PSVitaHub/1.3");
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, curlWriteMp4Cb);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &sink);
    curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, curlProgressAbortCb);
    curl_easy_setopt(curl, CURLOPT_XFERINFODATA, &stopRequested_);

    CURLcode res = curl_easy_perform(curl);
    long code = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &code);
    curl_easy_cleanup(curl);
    sceIoClose(fd);

    if (stopRequested_ || res != CURLE_OK || code < 200 || code >= 300 || sink.written < 32 * 1024) {
        sceIoRemove(destPath.c_str());
        appendVideoDebugLog("MP4 download failed/aborted curl=" + std::to_string(static_cast<int>(res)) +
                            " http=" + std::to_string(code) + " bytes=" + std::to_string(sink.written));
        return false;
    }

    appendVideoDebugLog("MP4 downloaded OK: " + std::to_string(sink.written) + " bytes");
    return true;
}

bool VideoTrailerPlayer::initAvPlayer(const std::string& localPath) {
    ensureSysmoduleLoaded();
    if (!sysmoduleLoaded_) return false;

    SceAvPlayerInitData init{};
    init.memoryReplacement.allocate = avAllocGeneric;
    init.memoryReplacement.deallocate = avFreeGeneric;
    init.memoryReplacement.allocateTexture = avAllocTexture;
    init.memoryReplacement.deallocateTexture = avFreeTexture;
    init.basePriority = 0xA0;
    init.numOutputVideoFrameBuffers = 2;
    init.autoStart = SCE_TRUE;

    SceAvPlayerHandle h = sceAvPlayerInit(&init);
    if (h < 0) {
        appendVideoDebugLog("sceAvPlayerInit failed: " + std::to_string(h));
        return false;
    }

    sceAvPlayerSetLooping(h, SCE_TRUE);
    int r = sceAvPlayerAddSource(h, localPath.c_str());
    if (r < 0) {
        appendVideoDebugLog("sceAvPlayerAddSource failed: " + std::to_string(r));
        sceAvPlayerClose(h);
        return false;
    }

    {
        VitaLockGuard lock(mutex_);
        closeAvPlayerLocked();
        avHandle_ = h;
    }

    // Start lightweight audio pump thread (outputs PCM only when audioEnabled_ is true)
    audioThread_ = sceKernelCreateThread(
        "PSVH_TrailerAud",
        &VideoTrailerPlayer::audioThreadEntry,
        0x10000100,
        32 * 1024,
        0,
        0,
        nullptr);
    if (audioThread_ >= 0) {
        VideoTrailerPlayer* self = this;
        sceKernelStartThread(audioThread_, sizeof(self), &self);
    }

    appendVideoDebugLog("SceAvPlayer started successfully!");
    return true;
}

void VideoTrailerPlayer::runWorker() {
    std::string title, plat, vid;
    {
        VitaLockGuard lock(mutex_);
        title = reqTitle_;
        plat = reqPlatform_;
        vid = reqKnownVideoId_;
    }

    // If videoId wasn't passed in yet, search via Invidious / YouTube CONSENT
    if (!isValidYtId11(vid) && !stopRequested_) {
        std::string query = title + " " + plat + " official trailer";
        std::string enc = urlEncodeMini(query);
        // Try Invidious search first
        static const char* const kSearchHosts[] = {
            "https://yt.chocolatemoo53.com",
            "https://inv.nadeko.net"
        };
        for (const char* host : kSearchHosts) {
            if (stopRequested_) break;
            std::string body;
            if (httpGetSmallJson(std::string(host) + "/api/v1/search?q=" + enc + "&type=video", body, &stopRequested_, 6)) {
                try {
                    Json arr = Json::parse(body, nullptr, false);
                    if (arr.is_array() && !arr.empty() && arr[0].is_object() &&
                        arr[0].contains("videoId") && arr[0]["videoId"].is_string()) {
                        std::string cand = arr[0]["videoId"].get<std::string>();
                        if (isValidYtId11(cand)) {
                            vid = cand;
                            break;
                        }
                    }
                } catch (...) {}
            }
        }
        // Fallback: YouTube HTML search with CONSENT cookie
        if (!isValidYtId11(vid) && !stopRequested_) {
            CURL* curl = curl_easy_init();
            if (curl) {
                std::string html;
                std::string ytUrl = "https://www.youtube.com/results?search_query=" + enc;
                struct curl_slist* hdrs = nullptr;
                hdrs = curl_slist_append(hdrs, "Cookie: CONSENT=YES+cb.20210328-17-p0.en+FX+667");
                curl_easy_setopt(curl, CURLOPT_URL, ytUrl.c_str());
                curl_easy_setopt(curl, CURLOPT_HTTPHEADER, hdrs);
                curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
                curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 0L);
                curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 0L);
                curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
                curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 5L);
                curl_easy_setopt(curl, CURLOPT_TIMEOUT, 7L);
                curl_easy_setopt(curl, CURLOPT_USERAGENT, "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36");
                curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, curlWriteStrCb);
                curl_easy_setopt(curl, CURLOPT_WRITEDATA, &html);
                curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
                curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, curlProgressAbortCb);
                curl_easy_setopt(curl, CURLOPT_XFERINFODATA, &stopRequested_);
                curl_easy_perform(curl);
                curl_slist_free_all(hdrs);
                curl_easy_cleanup(curl);

                const char* needle = "\"videoId\":\"";
                size_t p = html.find(needle);
                if (p != std::string::npos && p + 11 + 11 <= html.size()) {
                    std::string cand = html.substr(p + 11, 11);
                    if (isValidYtId11(cand)) vid = cand;
                }
            }
        }
    }

    if (!isValidYtId11(vid) || stopRequested_) {
        state_ = VideoTrailerState::Unavailable;
        return;
    }

    {
        VitaLockGuard lock(mutex_);
        resolvedVideoId_ = vid;
    }

    state_ = VideoTrailerState::Buffering;
    std::string mp4Url;
    if (!resolveStreamMp4Url(vid, mp4Url) || stopRequested_) {
        state_ = VideoTrailerState::Unavailable;
        return;
    }

    if (!downloadMp4ToTemp(mp4Url, kTrailerTmpPath) || stopRequested_) {
        state_ = VideoTrailerState::Unavailable;
        return;
    }

    if (!initAvPlayer(kTrailerTmpPath) || stopRequested_) {
        state_ = VideoTrailerState::Unavailable;
        return;
    }

    state_ = VideoTrailerState::Playing;
}

void VideoTrailerPlayer::runAudioLoop() {
    int audioPort = -1;
    uint32_t curRate = 0;
    uint16_t curCh = 0;

    while (!stopRequested_) {
        SceAvPlayerHandle h = -1;
        {
            VitaLockGuard lock(mutex_);
            h = avHandle_;
        }
        if (h < 0 || !sceAvPlayerIsActive(h)) {
            sceKernelDelayThread(20 * 1000);
            continue;
        }

        SceAvPlayerFrameInfo aframe{};
        if (sceAvPlayerGetAudioData(h, &aframe) && aframe.pData) {
            if (audioEnabled_.load() && aframe.details.audio.sampleRate > 0) {
                uint32_t rate = aframe.details.audio.sampleRate;
                uint16_t ch = aframe.details.audio.channelCount;
                if (audioPort < 0 || rate != curRate || ch != curCh) {
                    if (audioPort >= 0) sceAudioOutReleasePort(audioPort);
                    SceAudioOutMode mode = (ch == 1) ? SCE_AUDIO_OUT_MODE_MONO : SCE_AUDIO_OUT_MODE_STEREO;
                    audioPort = sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_BGM, 1024, static_cast<int>(rate), mode);
                    if (audioPort >= 0) {
                        int vols[2] = {SCE_AUDIO_VOLUME_0DB, SCE_AUDIO_VOLUME_0DB};
                        sceAudioOutSetVolume(audioPort,
                                             static_cast<SceAudioOutChannelFlag>(SCE_AUDIO_VOLUME_FLAG_L_CH | SCE_AUDIO_VOLUME_FLAG_R_CH),
                                             vols);
                        curRate = rate;
                        curCh = ch;
                    }
                }
                if (audioPort >= 0) {
                    sceAudioOutOutput(audioPort, aframe.pData);
                }
            } else {
                sceKernelDelayThread(10 * 1000);
            }
        } else {
            sceKernelDelayThread(10 * 1000);
        }
    }

    if (audioPort >= 0) {
        sceAudioOutReleasePort(audioPort);
    }
}

void VideoTrailerPlayer::convertNv12ToRgba(const uint8_t* nv12, int srcW, int srcH,
                                           int dstW, int dstH, uint8_t* outRgba) {
    const uint8_t* yPlane = nv12;
    const uint8_t* uvPlane = nv12 + static_cast<size_t>(srcW) * static_cast<size_t>(srcH);

    auto clampU8 = [](int v) -> uint8_t {
        if (v < 0) return 0;
        if (v > 255) return 255;
        return static_cast<uint8_t>(v);
    };

    for (int dy = 0; dy < dstH; ++dy) {
        const int sy = (dy * srcH) / dstH;
        const uint8_t* yRow = yPlane + static_cast<size_t>(sy) * static_cast<size_t>(srcW);
        const uint8_t* uvRow = uvPlane + static_cast<size_t>(sy >> 1) * static_cast<size_t>(srcW);
        uint8_t* dstRow = outRgba + static_cast<size_t>(dy) * static_cast<size_t>(dstW) * 4;

        for (int dx = 0; dx < dstW; ++dx) {
            const int sx = (dx * srcW) / dstW;
            const int Y = static_cast<int>(yRow[sx]) - 16;
            const int uvIdx = (sx & ~1);
            const int U = static_cast<int>(uvRow[uvIdx]) - 128;
            const int V = static_cast<int>(uvRow[uvIdx + 1]) - 128;

            const int C = (Y > 0 ? Y : 0) * 298;
            const int r = (C + 409 * V + 128) >> 8;
            const int g = (C - 100 * U - 208 * V + 128) >> 8;
            const int b = (C + 516 * U + 128) >> 8;

            dstRow[dx * 4 + 0] = clampU8(r);
            dstRow[dx * 4 + 1] = clampU8(g);
            dstRow[dx * 4 + 2] = clampU8(b);
            dstRow[dx * 4 + 3] = 255;
        }
    }
}

void VideoTrailerPlayer::updateOnRenderThread() {
    if (pendingTexRelease_) {
        releaseGlTexture();
    }

    SceAvPlayerHandle h = -1;
    {
        VitaLockGuard lock(mutex_);
        h = avHandle_;
    }
    if (h < 0 || state_.load() != VideoTrailerState::Playing) return;
    if (!sceAvPlayerIsActive(h)) return;

    if (durationMs_.load() == 0) {
        SceAvPlayerStreamInfo sinfo{};
        if (sceAvPlayerGetStreamInfo(h, 0, &sinfo) >= 0 && sinfo.duration > 0) {
            durationMs_.store(sinfo.duration);
        }
    }

    SceAvPlayerFrameInfo vframe{};
    if (!sceAvPlayerGetVideoData(h, &vframe) || !vframe.pData) return;

    const int srcW = static_cast<int>(vframe.details.video.width);
    const int srcH = static_cast<int>(vframe.details.video.height);
    if (srcW <= 0 || srcH <= 0 || srcW > 1920 || srcH > 1080) return;

    // Keep upload texture compact (<= 480x270) for smooth 60 FPS VitaGL UI + fullscreen
    int dstW = srcW;
    int dstH = srcH;
    while (dstW > 480 || dstH > 270) {
        dstW /= 2;
        dstH /= 2;
    }
    if (dstW < 16) dstW = 16;
    if (dstH < 16) dstH = 16;

    const size_t needed = static_cast<size_t>(dstW) * static_cast<size_t>(dstH) * 4;
    if (rgbaBuf_.size() != needed) {
        rgbaBuf_.resize(needed);
    }

    convertNv12ToRgba(vframe.pData, srcW, srcH, dstW, dstH, rgbaBuf_.data());

    const bool needCreate = (videoTex_ == 0 || texW_ != dstW || texH_ != dstH);
    if (needCreate) {
        if (videoTex_ == 0) {
            glGenTextures(1, &videoTex_);
        }
        glBindTexture(GL_TEXTURE_2D, videoTex_);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, dstW, dstH, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgbaBuf_.data());
        texW_ = dstW;
        texH_ = dstH;
    } else {
        glBindTexture(GL_TEXTURE_2D, videoTex_);
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, dstW, dstH, GL_RGBA, GL_UNSIGNED_BYTE, rgbaBuf_.data());
    }
    hasFrame_ = true;
}

} // namespace ps5
