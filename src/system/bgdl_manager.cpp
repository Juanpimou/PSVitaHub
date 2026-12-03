#include "system/bgdl_manager.hpp"
#include "common/logger.hpp"
#include "common/vita_minizip64.h"
#include "system/boot_log.hpp"
#include "system/head_template.hpp"
#include "system/i18n.hpp"
#include "system/plugin_installer.hpp"
#include "system/queue_protocol.hpp"

#include <curl/curl.h>
#include <openssl/sha.h>
#include <psp2/io/devctl.h>
#include <psp2/io/dirent.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/modulemgr.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/net/net.h>
#include <psp2/power.h>
#include <psp2/promoterutil.h>
#include <psp2/sysmodule.h>
#include <taihen.h>
#include <zlib.h>

#include "stb_image.h"
#include "stb_image_write.h"
#include "unzip.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <memory>

namespace ps5 {

namespace {

// 1024-byte preset dictionary used by NoPayStation / PKGj zRIF compression
static const uint8_t kZrifDict[1024] = {
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
    48,48,48,48,57,0,0,0,0,0,0,0,0,0,0,0,
    48,48,48,48,54,48,48,48,48,55,48,48,48,48,56,0,
    48,48,48,48,51,48,48,48,48,52,48,48,48,48,53,48,
    95,48,48,45,65,68,68,67,79,78,84,48,48,48,48,50,
    45,80,67,83,71,48,48,48,48,48,48,48,48,48,48,49,
    45,80,67,83,69,48,48,48,45,80,67,83,70,48,48,48,
    45,80,67,83,67,48,48,48,45,80,67,83,68,48,48,48,
    45,80,67,83,65,48,48,48,45,80,67,83,66,48,48,48,
    0,1,0,1,0,1,0,2,239,205,171,137,103,69,35,1
};

// Native SceShellSvc IPMI SceDownload structs (aligned with PKGj / PSVitaAlive)
struct IpmiDownloadParam {
    int type[2];
    char unk_0x08[0x68];
    char url[0x800];
    char icon_path[0x100];
    char title[0x33A];
    char license_path[0x100];
    char unk_0xDAA[0x16];
};

struct SceIpmiDownloadParam {
    union {
        struct {
            uint32_t* ptr_to_dc0_ptr;
            uint32_t* ptr_to_2e0_ptr;
            uint32_t unk_1;
            uint32_t unk_2;
            uint32_t unk_3;
            IpmiDownloadParam* addr_DC0;
            uint32_t sizeDC0;
        } init;
        struct {
            int32_t* result;
            uint32_t unk_2;
            uint32_t unk_3;
            uint32_t unk_4;
            uint32_t unk_5;
            uint32_t unk_6;
            uint32_t unk_7;
        } state;
    };
    void* addr_2E0;
    uint32_t size2E0;
    uint32_t unk_4;
    uint32_t* pBgdlId;
    uint32_t unk_5;
    int32_t* result;
    uint32_t unk_4_2;
    uint32_t shell_func_8;
};

struct ShellSvcInitStruct {
    uint32_t unk_0;
    char name[0x10];
    void* unk_ptr;
    uint32_t unk_1;
    uint32_t size1;
    uint32_t size2;
    uint32_t unk_2;
    uint32_t unk_3;
    uint32_t unk_4;
    uint32_t unk_5;
    char padding[0x84];
    uint32_t unk_7;
    uint32_t unk_8;
    void* unk_ptr_2;
    char padding2[0x88];
};

struct SceDownloadClassHeader {
    uint32_t unk0;
    uint32_t unk1;
    uint32_t unk2;
    uint32_t** func_table;
    uint32_t unk3;
    uint32_t* bufC4;
    uint32_t* buf10000;
};

using SceDownloadInitFn = int (*)(uint32_t**, void*, int, ShellSvcInitStruct*, int);
using SceDownloadChangeStateFn = int (*)(uint32_t**, int, void*, int, SceIpmiDownloadParam);

struct SceDownloadClass {
    ShellSvcInitStruct init_header;
    SceDownloadClassHeader* class_header;
    SceDownloadInitFn init;
    SceDownloadChangeStateFn change_state;
};

static int (*SceIpmi_4E255C31)(const char* name, int unk) = nullptr;
static int (*SceIpmi_B282B430)(uint32_t*** func_table, const char* name,
                               SceDownloadClassHeader* class_header, uint32_t* buf10000) = nullptr;

void makeDirsRecursive(const std::string& path) {
    std::string cur;
    for (size_t i = 0; i < path.size(); ++i) {
        cur.push_back(path[i]);
        if (path[i] == '/' && cur.size() > 4) {
            sceIoMkdir(cur.c_str(), 0777);
        }
    }
    if (!cur.empty()) sceIoMkdir(cur.c_str(), 0777);
}

bool pathExists(const std::string& path) {
    SceIoStat st{};
    return sceIoGetstat(path.c_str(), &st) >= 0;
}

void removeTreeRecursive(const std::string& path) {
    SceIoStat st{};
    if (sceIoGetstat(path.c_str(), &st) < 0) return;
    if (!SCE_S_ISDIR(st.st_mode)) {
        sceIoRemove(path.c_str());
        return;
    }
    // Collect children and close directory FD BEFORE recursing so Vita never exhausts open FD limit
    std::vector<std::string> children;
    SceUID dfd = sceIoDopen(path.c_str());
    if (dfd >= 0) {
        SceIoDirent ent{};
        while (sceIoDread(dfd, &ent) > 0) {
            if (std::strcmp(ent.d_name, ".") == 0 || std::strcmp(ent.d_name, "..") == 0) continue;
            children.push_back(path + "/" + ent.d_name);
        }
        sceIoDclose(dfd);
    }
    for (const auto& child : children) {
        removeTreeRecursive(child);
    }
    sceIoRmdir(path.c_str());
}

bool writeWholeFile(const std::string& path, const uint8_t* data, size_t len) {
    auto slash = path.find_last_of('/');
    if (slash != std::string::npos) {
        makeDirsRecursive(path.substr(0, slash));
    }
    SceUID fd = sceIoOpen(path.c_str(), SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
    if (fd < 0) return false;
    size_t done = 0;
    while (done < len) {
        int w = sceIoWrite(fd, data + done, static_cast<SceSize>(len - done));
        if (w <= 0) {
            sceIoClose(fd);
            return false;
        }
        done += static_cast<size_t>(w);
    }
    sceIoClose(fd);
    return true;
}

uint32_t base64Decode(const char* in, uint8_t* out, uint32_t outCap) {
    static const int8_t b64d[256] = {
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,62,-1,-1,-1,63,
        52,53,54,55,56,57,58,59,60,61,-1,-1,-1,-1,-1,-1,
        -1, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9,10,11,12,13,14,
        15,16,17,18,19,20,21,22,23,24,25,-1,-1,-1,-1,-1,
        -1,26,27,28,29,30,31,32,33,34,35,36,37,38,39,40,
        41,42,43,44,45,46,47,48,49,50,51,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1
    };
    if (!in || !out) return 0;
    size_t len = std::strlen(in);
    while (len > 0 && in[len - 1] == '=') --len;
    uint32_t written = 0;
    size_t i = 0;
    while (i + 4 <= len) {
        int a = b64d[static_cast<uint8_t>(in[i])];
        int b = b64d[static_cast<uint8_t>(in[i + 1])];
        int c = b64d[static_cast<uint8_t>(in[i + 2])];
        int d = b64d[static_cast<uint8_t>(in[i + 3])];
        if (a < 0 || b < 0 || c < 0 || d < 0 || written + 3 > outCap) return 0;
        out[written++] = static_cast<uint8_t>((a << 2) | (b >> 4));
        out[written++] = static_cast<uint8_t>((b << 4) | (c >> 2));
        out[written++] = static_cast<uint8_t>((c << 6) | d);
        i += 4;
    }
    const size_t left = len - i;
    if (left == 2) {
        int a = b64d[static_cast<uint8_t>(in[i])];
        int b = b64d[static_cast<uint8_t>(in[i + 1])];
        if (a < 0 || b < 0 || written + 1 > outCap) return 0;
        out[written++] = static_cast<uint8_t>((a << 2) | (b >> 4));
    } else if (left == 3) {
        int a = b64d[static_cast<uint8_t>(in[i])];
        int b = b64d[static_cast<uint8_t>(in[i + 1])];
        int c = b64d[static_cast<uint8_t>(in[i + 2])];
        if (a < 0 || b < 0 || c < 0 || written + 2 > outCap) return 0;
        out[written++] = static_cast<uint8_t>((a << 2) | (b >> 4));
        out[written++] = static_cast<uint8_t>((b << 4) | (c >> 2));
    }
    return written;
}

uint16_t readLE16(const uint8_t* p) {
    return static_cast<uint16_t>(p[0]) | static_cast<uint16_t>(p[1] << 8);
}

uint32_t readLE32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

uint32_t readBE32(const uint8_t* p) {
    return (static_cast<uint32_t>(p[0]) << 24) | (static_cast<uint32_t>(p[1]) << 16) |
           (static_cast<uint32_t>(p[2]) << 8) | static_cast<uint32_t>(p[3]);
}

void fpkgHmac(const uint8_t* data, size_t len, uint8_t out[16]) {
    SHA_CTX ctx;
    uint8_t sha1[20];
    uint8_t buf[64];

    SHA1_Init(&ctx);
    SHA1_Update(&ctx, data, len);
    SHA1_Final(sha1, &ctx);

    std::memset(buf, 0, sizeof(buf));
    std::memcpy(&buf[0], &sha1[4], 8);
    std::memcpy(&buf[8], &sha1[4], 8);
    std::memcpy(&buf[16], &sha1[12], 4);
    buf[20] = sha1[16];
    buf[21] = sha1[1];
    buf[22] = sha1[2];
    buf[23] = sha1[3];
    std::memcpy(&buf[24], &buf[16], 8);

    SHA1_Init(&ctx);
    SHA1_Update(&ctx, buf, sizeof(buf));
    SHA1_Final(sha1, &ctx);
    std::memcpy(out, sha1, 16);
}

bool readSfoString(const std::vector<uint8_t>& sfo, const char* wantedKey, std::string& value) {
    if (sfo.size() < 0x14 || std::memcmp(sfo.data(), "\0PSF", 4) != 0) return false;
    const uint32_t keyOff = readLE32(&sfo[8]);
    const uint32_t dataOff = readLE32(&sfo[12]);
    const uint32_t count = readLE32(&sfo[16]);
    if (keyOff >= sfo.size() || dataOff >= sfo.size() || count > (sfo.size() - 0x14) / 16) return false;
    for (uint32_t i = 0; i < count; ++i) {
        size_t e = 0x14 + static_cast<size_t>(i) * 16;
        uint16_t k = readLE16(&sfo[e]);
        uint32_t dlen = readLE32(&sfo[e + 4]);
        uint32_t doff = readLE32(&sfo[e + 12]);
        size_t kp = static_cast<size_t>(keyOff) + k;
        size_t dp = static_cast<size_t>(dataOff) + doff;
        if (kp >= sfo.size() || dp >= sfo.size() || dlen > sfo.size() - dp) return false;
        if (std::strcmp(reinterpret_cast<const char*>(&sfo[kp]), wantedKey) == 0) {
            size_t len = dlen;
            while (len > 0 && sfo[dp + len - 1] == 0) --len;
            value.assign(reinterpret_cast<const char*>(&sfo[dp]), len);
            return !value.empty();
        }
    }
    return false;
}

bool looksLikePkg(const std::string& url) {
    std::string low = url;
    for (char& c : low) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return low.find(".pkg") != std::string::npos;
}

bool isHttpPlain(const std::string& url) {
    return url.rfind("http://", 0) == 0;
}

bool isValidVitaTitleId(const std::string& tid) {
    if (tid.size() != 9) return false;
    for (unsigned char c : tid) {
        if (!std::isalnum(c)) return false;
    }
    return true;
}

std::string sanitizeCoverCacheKey(const std::string& key) {
    std::string out;
    out.reserve(key.size());
    for (unsigned char c : key) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '_') {
            out.push_back(static_cast<char>(c));
        } else {
            out.push_back('_');
        }
    }
    if (out.size() > 64) out.resize(64);
    return out;
}

bool readWholeFileSmall(const std::string& path, std::vector<uint8_t>& out, size_t maxBytes = 4 * 1024 * 1024) {
    out.clear();
    SceIoStat st{};
    if (sceIoGetstat(path.c_str(), &st) < 0 || st.st_size <= 0 ||
        static_cast<uint64_t>(st.st_size) > static_cast<uint64_t>(maxBytes)) {
        return false;
    }
    SceUID fd = sceIoOpen(path.c_str(), SCE_O_RDONLY, 0);
    if (fd < 0) return false;
    out.resize(static_cast<size_t>(st.st_size));
    int n = sceIoRead(fd, out.data(), static_cast<SceSize>(out.size()));
    sceIoClose(fd);
    if (n != static_cast<int>(out.size())) {
        out.clear();
        return false;
    }
    return true;
}

bool downloadCoverBytes(const std::string& url, std::vector<uint8_t>& outBytes) {
    outBytes.clear();
    if (url.empty()) return false;

    CURL* curl = curl_easy_init();
    if (!curl) return false;

    auto wrCb = +[](void* ptr, size_t sz, size_t nmemb, void* ud) -> size_t {
        auto* vec = static_cast<std::vector<uint8_t>*>(ud);
        const size_t total = sz * nmemb;
        if (!vec || vec->size() + total > 4 * 1024 * 1024) return 0;
        const auto* b = static_cast<const uint8_t*>(ptr);
        vec->insert(vec->end(), b, b + total);
        return total;
    };

    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "PSVitaHub/1.0");
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 5L);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 6L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 12L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 0L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 0L);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, wrCb);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &outBytes);

    CURLcode res = curl_easy_perform(curl);
    long httpCode = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &httpCode);
    curl_easy_cleanup(curl);

    if (res != CURLE_OK || httpCode < 200 || httpCode >= 300 || outBytes.size() < 64) {
        outBytes.clear();
        return false;
    }
    return true;
}

std::vector<uint8_t> resizeRgbaBilinear(const uint8_t* src, int sw, int sh, int dw, int dh) {
    std::vector<uint8_t> dst(static_cast<size_t>(dw) * static_cast<size_t>(dh) * 4u, 255);
    if (!src || sw <= 0 || sh <= 0 || dw <= 0 || dh <= 0) return dst;

    const float scaleX = static_cast<float>(sw) / static_cast<float>(dw);
    const float scaleY = static_cast<float>(sh) / static_cast<float>(dh);

    for (int y = 0; y < dh; ++y) {
        const float fy = (static_cast<float>(y) + 0.5f) * scaleY - 0.5f;
        const int y0 = std::max(0, std::min(sh - 1, static_cast<int>(std::floor(fy))));
        const int y1 = std::max(0, std::min(sh - 1, y0 + 1));
        const float wy = std::max(0.0f, std::min(1.0f, fy - static_cast<float>(y0)));

        for (int x = 0; x < dw; ++x) {
            const float fx = (static_cast<float>(x) + 0.5f) * scaleX - 0.5f;
            const int x0 = std::max(0, std::min(sw - 1, static_cast<int>(std::floor(fx))));
            const int x1 = std::max(0, std::min(sw - 1, x0 + 1));
            const float wx = std::max(0.0f, std::min(1.0f, fx - static_cast<float>(x0)));

            const uint8_t* p00 = src + (static_cast<size_t>(y0) * sw + x0) * 4u;
            const uint8_t* p10 = src + (static_cast<size_t>(y0) * sw + x1) * 4u;
            const uint8_t* p01 = src + (static_cast<size_t>(y1) * sw + x0) * 4u;
            const uint8_t* p11 = src + (static_cast<size_t>(y1) * sw + x1) * 4u;

            uint8_t* out = dst.data() + (static_cast<size_t>(y) * dw + x) * 4u;
            for (int c = 0; c < 4; ++c) {
                const float top = static_cast<float>(p00[c]) * (1.0f - wx) + static_cast<float>(p10[c]) * wx;
                const float bot = static_cast<float>(p01[c]) * (1.0f - wx) + static_cast<float>(p11[c]) * wx;
                const float val = top * (1.0f - wy) + bot * wy;
                out[c] = static_cast<uint8_t>(std::max(0.0f, std::min(255.0f, val + 0.5f)));
            }
        }
    }
    return dst;
}

void stbiWritePngToVec(void* ctx, void* data, int size) {
    auto* vec = static_cast<std::vector<uint8_t>*>(ctx);
    if (vec && data && size > 0) {
        const auto* b = static_cast<const uint8_t*>(data);
        vec->insert(vec->end(), b, b + size);
    }
}

// Build a 128x128 standard RGBA PNG for ux0:bgdl/t/<id>/icon0.png from the game's cover art
// (checks ux0:data/PSVitaHub/cache/ first, then downloads on the fly; falls back to app0:sce_sys/icon0.png).
bool prepareBgdlIconPng(const CatalogEntry& entry,
                        std::vector<uint8_t>& outPngBytes,
                        std::string& outStagedPath) {
    outPngBytes.clear();
    outStagedPath = "ux0:bgdl/icon0.png";

    std::vector<uint8_t> rawImg;
    const std::string cacheDir = "ux0:data/PSVitaHub/cache/";
    const std::string primaryKey = sanitizeCoverCacheKey(entry.coverCacheKey());
    const std::string idKey = sanitizeCoverCacheKey(entry.id);
    const std::string tidKey = sanitizeCoverCacheKey(entry.titleId);

    std::vector<std::string> diskCandidates;
    if (!primaryKey.empty()) {
        diskCandidates.push_back(cacheDir + primaryKey + ".jpg");
        diskCandidates.push_back(cacheDir + primaryKey + ".png");
    }
    if (!idKey.empty() && idKey != primaryKey) {
        diskCandidates.push_back(cacheDir + idKey + ".jpg");
        diskCandidates.push_back(cacheDir + idKey + ".png");
    }
    if (!tidKey.empty() && tidKey != primaryKey && tidKey != idKey) {
        diskCandidates.push_back(cacheDir + tidKey + ".jpg");
        diskCandidates.push_back(cacheDir + tidKey + ".png");
    }
    if (isValidVitaTitleId(entry.titleId)) {
        diskCandidates.push_back("ux0:app/" + entry.titleId + "/sce_sys/icon0.png");
    }

    for (const auto& p : diskCandidates) {
        if (readWholeFileSmall(p, rawImg)) {
            log_debug("APP", "BGDL icon cache hit for '%s': '%s' (%u B)",
                      entry.id.c_str(), p.c_str(), static_cast<unsigned>(rawImg.size()));
            break;
        }
    }

    // Download cover art on the fly if not already present in cache
    if (rawImg.empty()) {
        std::vector<std::string> urls;
        if (!entry.coverUrl.empty()) urls.push_back(entry.coverUrl);
        if (!entry.iconUrl.empty() && entry.iconUrl != entry.coverUrl) urls.push_back(entry.iconUrl);
        if (entry.platform == PlatformKind::PS1 && entry.titleId.size() == 9) {
            std::string clean;
            for (unsigned char c : entry.titleId) {
                if (std::isalnum(c)) clean.push_back(static_cast<char>(std::toupper(c)));
            }
            if (clean.size() == 9) {
                const std::string dash = clean.substr(0, 4) + "-" + clean.substr(4);
                urls.push_back("https://raw.githubusercontent.com/xlenore/psx-covers/main/covers/default/" + dash + ".jpg");
                urls.push_back("https://raw.githubusercontent.com/Andiweli/HexFlow-Covers/main/Covers/PSX/" + clean + ".png");
            }
        }
        for (const auto& u : urls) {
            if (downloadCoverBytes(u, rawImg)) {
                log_debug("APP", "BGDL icon downloaded on the fly for '%s': '%s' (%u B)",
                          entry.id.c_str(), u.c_str(), static_cast<unsigned>(rawImg.size()));
                break;
            }
        }
    }

    if (rawImg.empty()) {
        return false;
    }

    int infoW = 0, infoH = 0, infoComp = 0;
    if (!stbi_info_from_memory(rawImg.data(), static_cast<int>(rawImg.size()), &infoW, &infoH, &infoComp) ||
        infoW <= 0 || infoH <= 0 || infoW > 2048 || infoH > 2048) {
        return false;
    }

    int w = 0, h = 0, comp = 0;
    stbi_uc* pixels = stbi_load_from_memory(rawImg.data(), static_cast<int>(rawImg.size()), &w, &h, &comp, 4);
    std::vector<uint8_t>().swap(rawImg);
    if (!pixels || w <= 0 || h <= 0) {
        if (pixels) stbi_image_free(pixels);
        return false;
    }

    constexpr int kBgdlIconDim = 128;
    std::vector<uint8_t> rgba128;
    if (w == kBgdlIconDim && h == kBgdlIconDim) {
        rgba128.assign(pixels, pixels + static_cast<size_t>(kBgdlIconDim * kBgdlIconDim * 4));
    } else {
        rgba128 = resizeRgbaBilinear(pixels, w, h, kBgdlIconDim, kBgdlIconDim);
    }
    stbi_image_free(pixels);

    outPngBytes.reserve(32 * 1024);
    if (!stbi_write_png_to_func(stbiWritePngToVec, &outPngBytes, kBgdlIconDim, kBgdlIconDim, 4,
                                rgba128.data(), kBgdlIconDim * 4) ||
        outPngBytes.size() < 64) {
        outPngBytes.clear();
        return false;
    }

    const std::string staged = "ux0:bgdl/icon_staged.png";
    if (writeWholeFile(staged, outPngBytes.data(), outPngBytes.size())) {
        outStagedPath = staged;
        return true;
    }
    outPngBytes.clear();
    return false;
}

void writeLE32Vec(std::vector<uint8_t>& buf, uint32_t v) {
    buf.push_back(static_cast<uint8_t>(v & 0xFFu));
    buf.push_back(static_cast<uint8_t>((v >> 8) & 0xFFu));
    buf.push_back(static_cast<uint8_t>((v >> 16) & 0xFFu));
    buf.push_back(static_cast<uint8_t>((v >> 24) & 0xFFu));
}

// Upsert a single TLV key into Sony's d0.pdb / d1.pdb binary record stream (preserving all other keys).
bool upsertPdbKey(std::vector<uint8_t>& pdb, uint32_t targetKey, const void* val, uint32_t valSz) {
    if (pdb.size() < 4 || !val || valSz == 0) return false;
    std::vector<uint8_t> rebuilt;
    rebuilt.reserve(pdb.size() + valSz + 16);
    rebuilt.insert(rebuilt.end(), pdb.begin(), pdb.begin() + 4);

    bool replaced = false;
    size_t pos = 4;
    while (pos + 12 <= pdb.size()) {
        const uint32_t key = readLE32(&pdb[pos]);
        const uint32_t sz = readLE32(&pdb[pos + 4]);
        const uint32_t cap = readLE32(&pdb[pos + 8]);
        pos += 12;
        if (cap > pdb.size() - pos || sz > cap) {
            return false; // Malformed PDB, abort without corrupting
        }
        if (key == targetKey) {
            const uint32_t newCap = std::max(cap, valSz);
            writeLE32Vec(rebuilt, targetKey);
            writeLE32Vec(rebuilt, valSz);
            writeLE32Vec(rebuilt, newCap);
            const auto* b = static_cast<const uint8_t*>(val);
            rebuilt.insert(rebuilt.end(), b, b + valSz);
            if (newCap > valSz) rebuilt.insert(rebuilt.end(), newCap - valSz, 0);
            replaced = true;
        } else {
            writeLE32Vec(rebuilt, key);
            writeLE32Vec(rebuilt, sz);
            writeLE32Vec(rebuilt, cap);
            rebuilt.insert(rebuilt.end(), pdb.begin() + static_cast<std::ptrdiff_t>(pos),
                           pdb.begin() + static_cast<std::ptrdiff_t>(pos + cap));
        }
        pos += cap;
    }

    if (!replaced) {
        writeLE32Vec(rebuilt, targetKey);
        writeLE32Vec(rebuilt, valSz);
        writeLE32Vec(rebuilt, valSz);
        const auto* b = static_cast<const uint8_t*>(val);
        rebuilt.insert(rebuilt.end(), b, b + valSz);
    }

    pdb.swap(rebuilt);
    return true;
}

// Patch ux0:bgdl/t/<folder>/d0.pdb and d1.pdb with the real Title ID, Content ID, and launch URI.
// When markCompletedApp is true, also switches BGDL task type (0x6B/0x6C) from Photo (0x01) -> App (0x16),
// clears status error (0x68 = 0), sets phase completed (0x6D = 3), and copies param.sfo if available.
bool patchBgdlPdbFiles(const std::string& folder,
                       const std::string& titleId,
                       const std::string& contentId,
                       bool markCompletedApp,
                       bool markInformationalNonPhoto) {
    if (folder.empty()) return false;
    const std::string dir = "ux0:bgdl/t/" + folder;
    if (!pathExists(dir)) return false;

    const bool hasTid = isValidVitaTitleId(titleId);
    const std::string effCid = !contentId.empty()
        ? contentId
        : (hasTid ? ("EP9000-" + titleId + "_00-0000000000000000") : std::string());
    const std::string playUri = hasTid ? ("psgm:play?titleid=" + titleId) : std::string();

    bool anyPatched = false;
    const char* pdbNames[2] = { "d0.pdb", "d1.pdb" };
    for (const char* name : pdbNames) {
        const std::string p = dir + "/" + name;
        std::vector<uint8_t> pdb;
        if (!readWholeFileSmall(p, pdb, 64 * 1024) || pdb.size() < 16) continue;

        if (hasTid) {
            upsertPdbKey(pdb, 0x00CCu, titleId.c_str(), static_cast<uint32_t>(titleId.size() + 1));
            upsertPdbKey(pdb, 0x00D9u, effCid.c_str(), static_cast<uint32_t>(effCid.size() + 1));
            upsertPdbKey(pdb, 0x00D5u, playUri.c_str(), static_cast<uint32_t>(playUri.size() + 1));
        }
        if (markCompletedApp && hasTid) {
            uint32_t zero = 0u;
            uint32_t appType = 0x16u;
            uint32_t donePhase = 3u;
            upsertPdbKey(pdb, 0x0068u, &zero, 4);
            upsertPdbKey(pdb, 0x006Bu, &appType, 4);
            upsertPdbKey(pdb, 0x006Cu, &appType, 4);
            upsertPdbKey(pdb, 0x006Du, &donePhase, 4);
        } else if (markInformationalNonPhoto) {
            uint32_t zero = 0u;
            uint32_t donePhase = 3u;
            upsertPdbKey(pdb, 0x0068u, &zero, 4);
            upsertPdbKey(pdb, 0x006Bu, &zero, 4);
            upsertPdbKey(pdb, 0x006Cu, &zero, 4);
            upsertPdbKey(pdb, 0x006Du, &donePhase, 4);
        }

        const std::string tmp = p + ".tmp";
        if (writeWholeFile(tmp, pdb.data(), pdb.size())) {
            sceIoRemove(p.c_str());
            if (sceIoRename(tmp.c_str(), p.c_str()) >= 0) {
                anyPatched = true;
            } else {
                sceIoRemove(tmp.c_str());
            }
        }
    }

    if (markCompletedApp && hasTid) {
        std::vector<uint8_t> sfo;
        if (readWholeFileSmall("ux0:app/" + titleId + "/sce_sys/param.sfo", sfo, 128 * 1024)) {
            writeWholeFile(dir + "/param.sfo", sfo.data(), sfo.size());
        }
    }
    return anyPatched;
}

} // namespace

BgdlManager::~BgdlManager() {
    shutdown();
}

bool BgdlManager::probeDaemonProxyHandshake() {
    int sock = sceNetSocket("VitaHubPing", SCE_NET_AF_INET, SCE_NET_SOCK_STREAM, 0);
    if (sock < 0) return false;

    int timeoutUs = 600 * 1000;
    sceNetSetsockopt(sock, SCE_NET_SOL_SOCKET, SCE_NET_SO_SNDTIMEO, &timeoutUs, sizeof(timeoutUs));
    sceNetSetsockopt(sock, SCE_NET_SOL_SOCKET, SCE_NET_SO_RCVTIMEO, &timeoutUs, sizeof(timeoutUs));

    SceNetSockaddrIn addr{};
    addr.sin_len = sizeof(addr);
    addr.sin_family = SCE_NET_AF_INET;
    addr.sin_port = sceNetHtons(queue::kDaemonProxyPort);
    addr.sin_addr.s_addr = sceNetHtonl(0x7F000001u);

    bool ok = false;
    if (sceNetConnect(sock, reinterpret_cast<SceNetSockaddr*>(&addr), sizeof(addr)) >= 0) {
        const char* ping = "GET /ping HTTP/1.1\r\nHost: 127.0.0.1\r\nConnection: close\r\n\r\n";
        if (sceNetSend(sock, ping, static_cast<unsigned int>(std::strlen(ping)), 0) > 0) {
            char resp[256];
            std::memset(resp, 0, sizeof(resp));
            int n = sceNetRecv(sock, resp, sizeof(resp) - 1, 0);
            if (n > 0 && std::strstr(resp, "X-PSVitaHub-Daemon: 1") != nullptr) {
                ok = true;
            }
        }
    }
    sceNetSocketClose(sock);
    log_debug("APP", "Daemon proxy handshake 127.0.0.1:%u -> alive=%d",
              static_cast<unsigned>(queue::kDaemonProxyPort), ok ? 1 : 0);
    return ok;
}

bool BgdlManager::bindLocalProxySocket() {
    if (externalDaemonProxy_) {
        daemonProxyAlive_ = true;
        return true;
    }
    if (probeDaemonProxyHandshake()) {
        externalDaemonProxy_ = true;
        daemonProxyAlive_ = true;
        return true;
    }
    if (proxyListenSock_ >= 0) {
        daemonProxyAlive_ = true;
        return true;
    }
    proxyListenSock_ = sceNetSocket("VitaHubProxy", SCE_NET_AF_INET, SCE_NET_SOCK_STREAM, 0);
    if (proxyListenSock_ < 0) {
        int ne = *sceNetErrnoLoc();
        log_debug("APP", "Proxy sceNetSocket FAILED: ret=0x%08X sceNetErrno=%d",
                  static_cast<unsigned>(proxyListenSock_), ne);
        daemonProxyAlive_ = false;
        return false;
    }
    int reuse = 1;
    sceNetSetsockopt(proxyListenSock_, SCE_NET_SOL_SOCKET, SCE_NET_SO_REUSEADDR, &reuse, sizeof(reuse));

    SceNetSockaddrIn addr{};
    addr.sin_len = sizeof(addr);
    addr.sin_family = SCE_NET_AF_INET;
    addr.sin_port = sceNetHtons(queue::kDaemonProxyPort);
    addr.sin_addr.s_addr = sceNetHtonl(0x7F000001u);

    int rBind = sceNetBind(proxyListenSock_, reinterpret_cast<SceNetSockaddr*>(&addr), sizeof(addr));
    int rListen = (rBind >= 0) ? sceNetListen(proxyListenSock_, 6) : -1;
    if (rBind < 0 || rListen < 0) {
        int ne = *sceNetErrnoLoc();
        log_debug("APP", "Proxy bind/listen FAILED on 127.0.0.1:%u: bind=0x%08X listen=0x%08X sceNetErrno=%d",
                  static_cast<unsigned>(queue::kDaemonProxyPort),
                  static_cast<unsigned>(rBind), static_cast<unsigned>(rListen), ne);
        sceNetSocketClose(proxyListenSock_);
        proxyListenSock_ = -1;
        daemonProxyAlive_ = false;
        return false;
    }
    daemonProxyAlive_ = true;
    log_debug("APP", "Proxy socket BOUND & LISTENING on 127.0.0.1:%u (sock=%d bind=0x%08X listen=0x%08X)",
              static_cast<unsigned>(queue::kDaemonProxyPort), proxyListenSock_,
              static_cast<unsigned>(rBind), static_cast<unsigned>(rListen));
    return true;
}

bool BgdlManager::isTaskCancelled(const std::string& idOrTaskId) const {
    VitaLockGuard lock(mutex_);
    return cancelledIds_.count(idOrTaskId) > 0;
}

bool BgdlManager::isDaemonWatcherAlive() {
    SceIoStat st{};
    return sceIoGetstat(queue::kDaemonHeartbeatPath, &st) >= 0 && st.st_size > 0;
}

void BgdlManager::init() {
    makeDirsRecursive("ux0:data/PSVitaHub");
    makeDirsRecursive(kTempDir);
    queue::ensureQueueDir();
    sceIoMkdir("ux0:bgdl", 0777);

    // Ensure ux0:bgdl/icon0.png exists for native LiveArea download notifications
    if (!pathExists("ux0:bgdl/icon0.png")) {
        SceUID inFd = sceIoOpen("app0:sce_sys/icon0.png", SCE_O_RDONLY, 0);
        if (inFd >= 0) {
            SceIoStat st{};
            if (sceIoGetstat("app0:sce_sys/icon0.png", &st) >= 0 && st.st_size > 0 && st.st_size < 256 * 1024) {
                std::vector<uint8_t> buf(static_cast<size_t>(st.st_size));
                int n = sceIoRead(inFd, buf.data(), static_cast<SceSize>(buf.size()));
                if (n == static_cast<int>(buf.size())) {
                    writeWholeFile("ux0:bgdl/icon0.png", buf.data(), buf.size());
                }
            }
            sceIoClose(inFd);
        }
    }

    // Attempt native SceDownload IPMI init, handshake with SceShell daemon proxy, and populate installed cache once
    initNativeShellDownload();
    bindLocalProxySocket();
    refreshInstalledCache();
    cleanupFailedBgdlTasks();
    BootLog::logf("BgdlManager::init: nativeBgdl=%d localProxy=%d permDaemonProxy=%d daemonHeartbeat=%d",
                  nativeBgdlReady_ ? 1 : 0,
                  daemonProxyAlive_ ? 1 : 0,
                  externalDaemonProxy_ ? 1 : 0,
                  isDaemonWatcherAlive() ? 1 : 0);
    log_debug("APP", "BgdlManager::init complete: nativeBgdl=%d localProxy=%d permDaemonProxy=%d daemonHeartbeat=%d",
              nativeBgdlReady_ ? 1 : 0,
              daemonProxyAlive_ ? 1 : 0,
              externalDaemonProxy_ ? 1 : 0,
              isDaemonWatcherAlive() ? 1 : 0);
    pollNativeBgdlTasks();
    cachedUx0FreeBytes_.store(getUx0FreeBytes(), std::memory_order_relaxed);

    if (!running_) {
        running_ = true;
        BgdlManager* self = this;
        workerThreadId_ = sceKernelCreateThread(
            "VitaHubBgdl",
            workerThreadEntry,
            0xB2,
            0x28000,
            0,
            SCE_KERNEL_CPU_MASK_USER_1 | SCE_KERNEL_CPU_MASK_USER_2,
            nullptr
        );
        if (workerThreadId_ >= 0) {
            sceKernelStartThread(workerThreadId_, sizeof(self), &self);
        }

        // Only launch temporary in-app fallback proxy if permanent SceShell daemon proxy isn't active yet
        if (!externalDaemonProxy_) {
            proxyThreadId_ = sceKernelCreateThread(
                "VitaHubProxy",
                proxyThreadEntry,
                0xAC,
                0x20000, // 128 KB stack for TLS/libcurl
                0,
                SCE_KERNEL_CPU_MASK_USER_1 | SCE_KERNEL_CPU_MASK_USER_2,
                nullptr
            );
            if (proxyThreadId_ >= 0) {
                sceKernelStartThread(proxyThreadId_, sizeof(self), &self);
            }
        }
    }
}

void BgdlManager::shutdown() {
    running_ = false;
    daemonProxyAlive_ = false;
    if (proxyListenSock_ >= 0) {
        sceNetSocketClose(proxyListenSock_);
        proxyListenSock_ = -1;
    }
    if (proxyThreadId_ >= 0) {
        SceUInt timeout = 1500000;
        sceKernelWaitThreadEnd(proxyThreadId_, nullptr, &timeout);
        sceKernelDeleteThread(proxyThreadId_);
        proxyThreadId_ = -1;
    }
    if (workerThreadId_ >= 0) {
        SceUInt timeout = 2000000;
        sceKernelWaitThreadEnd(workerThreadId_, nullptr, &timeout);
        sceKernelDeleteThread(workerThreadId_);
        workerThreadId_ = -1;
    }
}

BgdlManager::StorageCheckResult BgdlManager::checkUx0SpaceForEntry(const CatalogEntry& entry, DownloadMode mode) {
    StorageCheckResult res;
    res.freeBytes = getUx0FreeBytes();
    res.sufficient = true;

    // Plugins are tiny (~10-60 KB) and live on ur0:tai/
    if (entry.platform == PlatformKind::Plugin) {
        res.requiredBytes = 0;
        return res;
    }

    const bool withDataFiles = (mode == DownloadMode::FullPackage && !entry.dataFilesUrl.empty());
    if (withDataFiles) {
        if (entry.dataFilesSizeBytes > 0) {
            res.requiredBytes = entry.sizeBytes +
                static_cast<uint64_t>(static_cast<double>(entry.dataFilesSizeBytes) * 2.2);
        } else if (entry.sizeBytes > 0) {
            res.requiredBytes = static_cast<uint64_t>(static_cast<double>(entry.sizeBytes) * 2.2);
        }
    } else if (entry.sizeBytes > 0) {
        res.requiredBytes = static_cast<uint64_t>(static_cast<double>(entry.sizeBytes) * 1.15);
    }

    if (res.requiredBytes > 0) {
        const uint64_t totalUx0 = getUx0TotalBytes();
        if (totalUx0 > 0 && res.freeBytes < res.requiredBytes) {
            res.sufficient = false;
        }
    }
    return res;
}

uint64_t BgdlManager::getUx0FreeBytes() {
    SceIoDevInfo info{};
    if (sceIoDevctl("ux0:", 0x3001, nullptr, 0, &info, sizeof(info)) >= 0) {
        return static_cast<uint64_t>(info.free_size);
    }
    return 0;
}

uint64_t BgdlManager::getUx0TotalBytes() {
    SceIoDevInfo info{};
    if (sceIoDevctl("ux0:", 0x3001, nullptr, 0, &info, sizeof(info)) >= 0) {
        return static_cast<uint64_t>(info.max_size);
    }
    return 0;
}

void BgdlManager::refreshInstalledCache() {
    std::unordered_set<std::string> apps;
    std::unordered_map<std::string, std::string> appVersions;
    std::unordered_set<std::string> psp;
    std::unordered_set<std::string> dataDirs;
    std::unordered_set<std::string> plugins;

    auto toLow = [](std::string s) {
        for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return s;
    };

    auto scanDir = [&](const char* path, std::unordered_set<std::string>& out, bool stripIsoExt) {
        SceUID dfd = sceIoDopen(path);
        if (dfd < 0) return;
        SceIoDirent ent{};
        while (sceIoDread(dfd, &ent) > 0) {
            if (ent.d_name[0] == '.') continue;
            std::string name(ent.d_name);
            if (stripIsoExt) {
                if (name.size() > 4) {
                    std::string tail = toLow(name.substr(name.size() - 4));
                    if (tail == ".iso" || tail == ".cso") name.resize(name.size() - 4);
                }
            }
            out.insert(name);
        }
        sceIoDclose(dfd);
    };

    scanDir("ux0:app", apps, false);
    scanDir("ux0:pspemu/PSP/GAME", psp, false);
    scanDir("ux0:pspemu/ISO", psp, true);
    scanDir("ux0:data", dataDirs, false);

    // Read APP_VER once from each installed ux0:app/<TITLE_ID>/sce_sys/param.sfo into RAM cache
    std::vector<uint8_t> sfoBuf;
    for (const auto& tid : apps) {
        const std::string sfoPath = "ux0:app/" + tid + "/sce_sys/param.sfo";
        SceUID fd = sceIoOpen(sfoPath.c_str(), SCE_O_RDONLY, 0);
        if (fd < 0) continue;
        SceIoStat st{};
        if (sceIoGetstat(sfoPath.c_str(), &st) >= 0 && st.st_size >= 0x14 && st.st_size <= 64 * 1024) {
            sfoBuf.resize(static_cast<size_t>(st.st_size));
            int rd = sceIoRead(fd, sfoBuf.data(), static_cast<SceSize>(sfoBuf.size()));
            if (rd == static_cast<int>(sfoBuf.size())) {
                std::string ver;
                if (readSfoString(sfoBuf, "APP_VER", ver) || readSfoString(sfoBuf, "VERSION", ver)) {
                    appVersions[tid] = ver;
                }
            }
        }
        sceIoClose(fd);
    }

    // Scan installed taiHEN plugins on ur0:tai and ux0:tai once into RAM cache
    auto scanPlugins = [&](const char* dir) {
        SceUID dfd = sceIoDopen(dir);
        if (dfd < 0) return;
        SceIoDirent ent{};
        while (sceIoDread(dfd, &ent) > 0) {
            if (ent.d_name[0] == '.' || SCE_S_ISDIR(ent.d_stat.st_mode)) continue;
            std::string low = toLow(ent.d_name);
            if ((low.size() > 6 && low.compare(low.size() - 6, 6, ".skprx") == 0) ||
                (low.size() > 6 && low.compare(low.size() - 6, 6, ".suprx") == 0)) {
                plugins.insert(low);
            }
        }
        sceIoDclose(dfd);
    };
    scanPlugins("ur0:tai");
    scanPlugins("ux0:tai");

    VitaLockGuard lock(installedMutex_);
    installedAppIds_.swap(apps);
    installedAppVersions_.swap(appVersions);
    installedPspIds_.swap(psp);
    installedDataDirs_.swap(dataDirs);
    installedPlugins_.swap(plugins);
}

bool BgdlManager::isTitleInstalledCached(const CatalogEntry& entry) const {
    VitaLockGuard lock(installedMutex_);
    if (entry.platform == PlatformKind::Plugin) {
        if (!entry.pluginFilename.empty()) {
            std::string low = entry.pluginFilename;
            for (char& c : low) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            return installedPlugins_.count(low) > 0;
        }
        return false;
    }
    if (!entry.titleId.empty()) {
        if (entry.platform == PlatformKind::PSP || entry.platform == PlatformKind::PS1) {
            if (installedPspIds_.count(entry.titleId) > 0) return true;
        }
        if (installedAppIds_.count(entry.titleId) > 0) return true;
    }
    return false;
}

bool BgdlManager::getInstalledVersionCached(const CatalogEntry& entry, std::string& outVer) const {
    outVer.clear();
    if (entry.titleId.empty()) return false;
    VitaLockGuard lock(installedMutex_);
    auto it = installedAppVersions_.find(entry.titleId);
    if (it != installedAppVersions_.end() && !it->second.empty()) {
        outVer = it->second;
        return true;
    }
    return false;
}

bool BgdlManager::isVersionNewer(const std::string& catalogVer, const std::string& installedVer) {
    if (catalogVer.empty() || installedVer.empty()) return false;
    auto parseNums = [](const std::string& s) {
        std::vector<int> nums;
        size_t i = 0;
        while (i < s.size() && !std::isdigit(static_cast<unsigned char>(s[i]))) ++i;
        while (i < s.size()) {
            int val = 0;
            bool any = false;
            while (i < s.size() && std::isdigit(static_cast<unsigned char>(s[i]))) {
                val = val * 10 + (s[i] - '0');
                any = true;
                ++i;
            }
            if (any) nums.push_back(val);
            while (i < s.size() && !std::isdigit(static_cast<unsigned char>(s[i]))) ++i;
        }
        return nums;
    };
    const auto a = parseNums(catalogVer);
    const auto b = parseNums(installedVer);
    if (a.empty() || b.empty()) return false;
    const size_t n = std::max(a.size(), b.size());
    for (size_t i = 0; i < n; ++i) {
        int va = (i < a.size()) ? a[i] : 0;
        int vb = (i < b.size()) ? b[i] : 0;
        if (va != vb) return va > vb;
    }
    return false;
}

bool BgdlManager::hasUpdateAvailableCached(const CatalogEntry& entry, std::string& outInstalledVer) const {
    outInstalledVer.clear();
    if (entry.platform == PlatformKind::Plugin || entry.version.empty()) return false;
    if (!getInstalledVersionCached(entry, outInstalledVer)) return false;
    return isVersionNewer(entry.version, outInstalledVer);
}

bool BgdlManager::isTitleInstalled(const CatalogEntry& entry) {
    if (entry.titleId.empty()) return false;
    if (entry.platform == PlatformKind::PSP || entry.platform == PlatformKind::PS1) {
        if (pathExists("ux0:pspemu/PSP/GAME/" + entry.titleId + "/EBOOT.PBP")) return true;
        if (pathExists("ux0:pspemu/ISO/" + entry.titleId + ".iso")) return true;
    }
    return pathExists("ux0:app/" + entry.titleId + "/eboot.bin") ||
           pathExists("ux0:app/" + entry.titleId + "/sce_sys/param.sfo");
}

bool BgdlManager::initNativeShellDownload() {
    if (nativeBgdlReady_ && nativeDownloadClass_) return true;

    static const char* kPaths[] = {
        "vs0:sys/external/libshellsvc.suprx",
        "vs0:/sys/external/libshellsvc.suprx"
    };
    for (const char* p : kPaths) {
        if (sceKernelLoadStartModule(p, 0, nullptr, 0, nullptr, nullptr) >= 0) break;
    }

    int r1 = taiGetModuleExportFunc("SceShellSvc", 0xF4E34EDB, 0x4E255C31,
                                    reinterpret_cast<uintptr_t*>(&SceIpmi_4E255C31));
    int r2 = taiGetModuleExportFunc("SceShellSvc", 0xF4E34EDB, 0xB282B430,
                                    reinterpret_cast<uintptr_t*>(&SceIpmi_B282B430));
    if (r1 < 0 || r2 < 0 || !SceIpmi_4E255C31 || !SceIpmi_B282B430) {
        return false;
    }

    auto* cls = new SceDownloadClass();
    std::memset(cls, 0, sizeof(*cls));
    std::strncpy(cls->init_header.name, "SceDownload", sizeof(cls->init_header.name) - 1);
    cls->init_header.unk_1 = 1;
    cls->init_header.size1 = 0x1E00;
    cls->init_header.size2 = 0x1E00;
    cls->init_header.unk_2 = 1;
    cls->init_header.unk_3 = 0x0F00;
    cls->init_header.unk_4 = 0x0F00;
    cls->init_header.unk_5 = 1;
    cls->init_header.unk_7 = 2;
    cls->init_header.unk_8 = static_cast<uint32_t>(-1);

    int res = SceIpmi_4E255C31(cls->init_header.name, 0x1E00);
    if (res != 0xC4) {
        delete cls;
        return false;
    }

    cls->class_header = new SceDownloadClassHeader();
    cls->class_header->bufC4 = reinterpret_cast<uint32_t*>(new char[static_cast<size_t>(res)]());
    cls->class_header->buf10000 = reinterpret_cast<uint32_t*>(new char[0x1000]());

    res = SceIpmi_B282B430(&cls->class_header->func_table, cls->init_header.name,
                           cls->class_header, cls->class_header->buf10000);
    if (res != 0 || !cls->class_header->func_table || !*cls->class_header->func_table) {
        delete[] reinterpret_cast<char*>(cls->class_header->bufC4);
        delete[] reinterpret_cast<char*>(cls->class_header->buf10000);
        delete cls->class_header;
        delete cls;
        return false;
    }

    cls->init = reinterpret_cast<SceDownloadInitFn>((*cls->class_header->func_table)[1]);
    cls->change_state = reinterpret_cast<SceDownloadChangeStateFn>((*cls->class_header->func_table)[5]);
    res = cls->init(cls->class_header->func_table, *cls->class_header->func_table, 0x14, &cls->init_header, 2);
    if (res != 0) {
        delete[] reinterpret_cast<char*>(cls->class_header->bufC4);
        delete[] reinterpret_cast<char*>(cls->class_header->buf10000);
        delete cls->class_header;
        delete cls;
        return false;
    }

    nativeDownloadClass_ = cls;
    nativeBgdlReady_ = true;
    return true;
}

bool BgdlManager::enqueueNativeBgdl(const std::string& title,
                                    const std::string& url,
                                    const std::string& rifPath,
                                    const std::string& iconPath,
                                    int bgdlType,
                                    uint32_t& outBgdlId,
                                    std::string& outErr) {
    outBgdlId = 0;
    if (!initNativeShellDownload() || !nativeDownloadClass_) {
        outErr = "BGDL nativo no disponible";
        return false;
    }

    auto* cls = static_cast<SceDownloadClass*>(nativeDownloadClass_);
    int32_t result = 0;
    int32_t bgdlid = 1;

    SceIpmiDownloadParam params{};
    params.init.ptr_to_dc0_ptr = reinterpret_cast<uint32_t*>(&params.init.addr_DC0);
    params.init.ptr_to_2e0_ptr = reinterpret_cast<uint32_t*>(&params.addr_2E0);
    params.init.unk_1 = 2;
    params.init.unk_2 = static_cast<uint32_t>(-1);
    params.init.sizeDC0 = 0xDC0;

    std::vector<uint8_t> bufDc0(params.init.sizeDC0, 0);
    params.init.addr_DC0 = reinterpret_cast<IpmiDownloadParam*>(bufDc0.data());

    params.size2E0 = 0x2E0;
    std::vector<uint8_t> buf2e0(params.size2E0, 0);
    params.addr_2E0 = buf2e0.data();

    params.pBgdlId = reinterpret_cast<uint32_t*>(&bgdlid);
    params.unk_5 = 4;
    params.result = &result;
    params.shell_func_8 = (*cls->class_header->func_table)[8];

    std::strncpy(params.init.addr_DC0->url, url.c_str(), sizeof(params.init.addr_DC0->url) - 1);
    if (!rifPath.empty()) {
        std::strncpy(params.init.addr_DC0->license_path, rifPath.c_str(),
                     sizeof(params.init.addr_DC0->license_path) - 1);
    }
    std::strncpy(params.init.addr_DC0->title, title.c_str(), sizeof(params.init.addr_DC0->title) - 1);
    const std::string effectiveIcon = (!iconPath.empty() && pathExists(iconPath))
        ? iconPath
        : std::string("ux0:bgdl/icon0.png");
    std::strncpy(params.init.addr_DC0->icon_path, effectiveIcon.c_str(),
                 sizeof(params.init.addr_DC0->icon_path) - 1);
    params.init.addr_DC0->type[0] = params.init.addr_DC0->type[1] = bgdlType;

    int res = cls->change_state(cls->class_header->func_table, 0x12340012,
                                params.init.ptr_to_dc0_ptr, 1, params);
    log_debug("APP", "SceDownload IPMI start(0x12340012): type=0x%02X title='%s' icon='%s' url='%s' rif='%s' -> res=0x%08X result=0x%08X bgdlid=%d",
              bgdlType, title.c_str(), effectiveIcon.c_str(), url.c_str(), rifPath.c_str(),
              static_cast<unsigned>(res), static_cast<unsigned>(result), static_cast<int>(bgdlid));
    if (res < 0 || result < 0 || bgdlid < 0) {
        outErr = "SceDownload start rechazado";
        return false;
    }

    result = 0;
    std::memset(&params, 0, sizeof(params));
    params.state.result = &result;
    params.state.unk_4 = 1;
    params.state.unk_7 = 0x00000A0A;

    res = cls->change_state(cls->class_header->func_table, 0x12340007, nullptr, 0, params);
    log_debug("APP", "SceDownload IPMI commit(0x12340007): bgdlid=%d -> res=0x%08X result=0x%08X",
              static_cast<int>(bgdlid), static_cast<unsigned>(res), static_cast<unsigned>(result));
    if (res < 0 || result < 0) {
        outErr = "SceDownload commit falló";
        return false;
    }

    outBgdlId = static_cast<uint32_t>(bgdlid);
    return true;
}

bool BgdlManager::lookupZrif(const std::string& contentId, const std::string& titleId, std::string& outZrif) {
    outZrif.clear();
    const std::string idxPath = std::string(CatalogManager::kCacheDir) + "/catalog_psvita_games.zrifidx";
    SceUID fd = sceIoOpen(idxPath.c_str(), SCE_O_RDONLY, 0);
    if (fd < 0) return false;

    const std::string tidNeedle = titleId.size() >= 9 ? ("-" + titleId.substr(0, 9) + "_") : "";
    char buf[64 * 1024];
    std::string line;
    line.reserve(512);
    std::string fallbackByTid;

    auto processLine = [&](const std::string& ln) -> bool {
        size_t tab = ln.find('\t');
        if (tab == std::string::npos) return false;
        if (!contentId.empty() && ln.compare(0, tab, contentId) == 0) {
            outZrif = ln.substr(tab + 1);
            return !outZrif.empty();
        }
        if (fallbackByTid.empty() && !tidNeedle.empty()) {
            if (ln.compare(0, tab, ln.substr(0, tab)) == 0 && ln.substr(0, tab).find(tidNeedle) != std::string::npos) {
                fallbackByTid = ln.substr(tab + 1);
            }
        }
        return false;
    };

    bool found = false;
    while (!found) {
        int n = sceIoRead(fd, buf, sizeof(buf));
        if (n <= 0) break;
        for (int i = 0; i < n; ++i) {
            char ch = buf[i];
            if (ch == '\n' || ch == '\r') {
                if (!line.empty()) {
                    if (processLine(line)) { found = true; break; }
                    line.clear();
                }
            } else {
                line.push_back(ch);
                if (line.size() > 4096) line.clear();
            }
        }
    }
    if (!found && !line.empty()) found = processLine(line);
    sceIoClose(fd);

    if (!found && !fallbackByTid.empty()) {
        outZrif = fallbackByTid;
        found = true;
    }
    return found;
}

bool BgdlManager::decodeZrifToBytes(const std::string& zrif, std::vector<uint8_t>& outBytes, std::string& outErr) {
    outBytes.clear();
    if (zrif.empty()) {
        outErr = "zRIF vacío";
        return false;
    }
    uint8_t raw[2048];
    const uint32_t rawLen = base64Decode(zrif.c_str(), raw, sizeof(raw));
    if (rawLen < 6) {
        outErr = "Base64 zRIF inválido";
        return false;
    }

    z_stream strm{};
    if (inflateInit(&strm) != Z_OK) {
        outErr = "inflateInit falló";
        return false;
    }

    std::vector<uint8_t> inflated(2048);
    strm.next_in = raw;
    strm.avail_in = rawLen;
    strm.next_out = inflated.data();
    strm.avail_out = static_cast<uInt>(inflated.size());

    int ret = inflate(&strm, Z_NO_FLUSH);
    if (ret == Z_NEED_DICT) {
        if (inflateSetDictionary(&strm, kZrifDict, sizeof(kZrifDict)) != Z_OK) {
            inflateEnd(&strm);
            outErr = "Diccionario zRIF inválido";
            return false;
        }
        ret = inflate(&strm, Z_FINISH);
    } else if (ret == Z_OK) {
        ret = inflate(&strm, Z_FINISH);
    }

    const size_t produced = static_cast<size_t>(strm.total_out);
    inflateEnd(&strm);
    if ((ret != Z_STREAM_END && ret != Z_OK) || (produced != 512 && produced != 1024)) {
        outErr = "Tamaño de licencia zRIF inválido";
        return false;
    }
    outBytes.assign(inflated.begin(), inflated.begin() + static_cast<std::ptrdiff_t>(produced));
    return true;
}

bool BgdlManager::createSyntheticPspRif(const std::string& contentId, std::vector<uint8_t>& outBytes) {
    if (contentId.empty()) return false;
    outBytes.assign(0x200, 0);
    const uint64_t accountId = 0x0123456789ABCDEFULL;
    std::memcpy(outBytes.data() + 0x08, &accountId, sizeof(accountId));
    const size_t n = std::min<size_t>(contentId.size(), 0x2F);
    std::memcpy(outBytes.data() + 0x10, contentId.data(), n);
    std::memset(outBytes.data() + 0x70, 0xFF, 0x28);
    return true;
}

bool BgdlManager::regenerateZrifLicense(const CatalogEntry& entry, std::string& outMessage) {
    std::string zrif = entry.zrif;
    if (zrif.empty()) {
        for (const auto& lk : entry.links) {
            if (!lk.zrif.empty()) { zrif = lk.zrif; break; }
        }
    }
    if (zrif.empty()) {
        lookupZrif(entry.contentId, entry.titleId, zrif);
    }

    std::vector<uint8_t> rifBytes;
    std::string err;
    if (!zrif.empty()) {
        if (!decodeZrifToBytes(zrif, rifBytes, err)) {
            outMessage = "Error zRIF: " + err;
            return false;
        }
    } else if ((entry.platform == PlatformKind::PSP || entry.platform == PlatformKind::PS1) &&
               !entry.contentId.empty()) {
        createSyntheticPspRif(entry.contentId, rifBytes);
    } else {
        outMessage = "Sin cadena zRIF disponible para " + entry.titleId;
        return false;
    }

    if (entry.titleId.empty()) {
        outMessage = "Title ID desconocido";
        return false;
    }
    const std::string nonpdrmDest =
        "ux0:nonpdrm/license/app/" + entry.titleId + "/6488b73b912a753a492e2714e9b38bc7.rif";
    const bool okNonpdrm = writeWholeFile(nonpdrmDest, rifBytes.data(), rifBytes.size());
    const std::string dest = "ux0:app/" + entry.titleId + "/sce_sys/package/work.bin";
    const bool okApp = writeWholeFile(dest, rifBytes.data(), rifBytes.size());
    if (!okNonpdrm && !okApp) {
        outMessage = "No se pudo escribir licencia work.bin";
        return false;
    }
    outMessage = "Licencia work.bin regenerada para " + entry.titleId;
    return true;
}

static bool sendAllSock(int sock, const void* data, size_t len, const std::atomic<bool>& running) {
    const uint8_t* p = static_cast<const uint8_t*>(data);
    size_t sent = 0;
    while (sent < len && running) {
        int n = sceNetSend(sock, p + sent, static_cast<unsigned int>(len - sent), 0);
        if (n <= 0) return false;
        sent += static_cast<size_t>(n);
    }
    return sent == len;
}

struct ProxyClientArg {
    BgdlManager* mgr = nullptr;
    int clientSock = -1;
};

int BgdlManager::proxyThreadEntry(SceSize args, void* argp) {
    (void)args;
    if (!argp) return 0;
    auto* self = *static_cast<BgdlManager**>(argp);
    if (self) self->proxyServerLoop();
    return 0;
}

int BgdlManager::proxyClientThreadEntry(SceSize args, void* argp) {
    (void)args;
    if (argp) {
        auto* arg = *static_cast<ProxyClientArg**>(argp);
        if (arg) {
            BgdlManager* mgr = arg->mgr;
            int sock = arg->clientSock;
            delete arg;
            if (mgr && sock >= 0) {
                mgr->handleProxyClient(sock);
            }
        }
    }
    sceKernelExitDeleteThread(0);
    return 0;
}

void BgdlManager::proxyServerLoop() {
    while (running_) {
        if (!bindLocalProxySocket()) {
            sceKernelDelayThread(1500 * 1000);
            continue;
        }

        while (running_) {
            SceNetSockaddrIn caddr{};
            unsigned int clen = sizeof(caddr);
            int client = sceNetAccept(proxyListenSock_, reinterpret_cast<SceNetSockaddr*>(&caddr), &clen);
            if (client < 0) {
                if (!running_) break;
                sceKernelDelayThread(100 * 1000);
                continue;
            }
            // Handle each BGDL connection concurrently so HEAD probes never block behind active GET streams
            auto* arg = new ProxyClientArg{this, client};
            SceUID cth = sceKernelCreateThread(
                "VitaHubPrxCl",
                proxyClientThreadEntry,
                0x10000100,
                0x20000, // 128 KB stack for TLS/libcurl handshakes
                0,
                0,
                nullptr
            );
            if (cth >= 0) {
                sceKernelStartThread(cth, sizeof(arg), &arg);
            } else {
                delete arg;
                handleProxyClient(client);
            }
        }

        daemonProxyAlive_ = false;
        if (proxyListenSock_ >= 0) {
            sceNetSocketClose(proxyListenSock_);
            proxyListenSock_ = -1;
        }
    }
}

bool BgdlManager::resolveUpstreamMetadata(const std::string& url,
                                          std::string& outEffectiveUrl,
                                          uint64_t& outContentLength,
                                          long* outHttpCode) {
    outEffectiveUrl = url;
    outContentLength = 0;
    if (outHttpCode) *outHttpCode = 0;
    if (url.empty()) return false;

    struct ProbeCtx {
        uint64_t contentLength = 0;
        uint64_t contentRangeTotal = 0;
        std::string contentType;
    };

    auto probeHdrCb = +[](char* b, size_t sz, size_t nitems, void* ud) -> size_t {
        const size_t tot = sz * nitems;
        auto* p = static_cast<ProbeCtx*>(ud);
        std::string ln(b, tot);
        for (char& ch : ln) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        if (ln.rfind("http/", 0) == 0) {
            // Reset per redirect hop so final hop wins
            p->contentLength = 0;
            p->contentRangeTotal = 0;
            p->contentType.clear();
        } else if (ln.rfind("content-length:", 0) == 0) {
            uint64_t v = std::strtoull(ln.c_str() + 15, nullptr, 10);
            if (v > 0) p->contentLength = v;
        } else if (ln.rfind("content-range:", 0) == 0) {
            size_t sl = ln.find('/');
            if (sl != std::string::npos) {
                uint64_t fl = std::strtoull(ln.c_str() + sl + 1, nullptr, 10);
                if (fl > 0) p->contentRangeTotal = fl;
            }
        } else if (ln.rfind("content-type:", 0) == 0) {
            p->contentType = ln.substr(13);
        }
        return tot;
    };

    // 1) Try standard HTTP HEAD following all 302 redirects
    CURL* curl = curl_easy_init();
    if (!curl) return false;

    ProbeCtx pctx{};
    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36");
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 10L);
    curl_easy_setopt(curl, CURLOPT_NOBODY, 1L);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 10L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 15L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 0L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 0L);
    curl_easy_setopt(curl, CURLOPT_HEADERFUNCTION, probeHdrCb);
    curl_easy_setopt(curl, CURLOPT_HEADERDATA, &pctx);

    CURLcode res = curl_easy_perform(curl);
    long httpCode = 0;
    curl_off_t cl = -1;
    char* effUrl = nullptr;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &httpCode);
    curl_easy_getinfo(curl, CURLINFO_CONTENT_LENGTH_DOWNLOAD_T, &cl);
    curl_easy_getinfo(curl, CURLINFO_EFFECTIVE_URL, &effUrl);
    if (effUrl && *effUrl) outEffectiveUrl = effUrl;

    log_debug("PROXY", "resolveUpstream HEAD url='%s' -> curl=%d http=%ld cl=%lld hdrCl=%llu eff='%s'",
              url.c_str(), static_cast<int>(res), httpCode,
              static_cast<long long>(cl), static_cast<unsigned long long>(pctx.contentLength),
              outEffectiveUrl.c_str());

    if (outHttpCode) *outHttpCode = httpCode;
    if (res == CURLE_OK && httpCode >= 200 && httpCode < 400) {
        if (cl > 0) outContentLength = static_cast<uint64_t>(cl);
        else if (pctx.contentLength > 0) outContentLength = pctx.contentLength;
    }
    curl_easy_cleanup(curl);

    const bool headIsHtml = (pctx.contentType.find("text/html") != std::string::npos);
    if (outContentLength > 0 && !headIsHtml) {
        return true;
    }
    // If upstream returned an HTML wrapper page (e.g. Google Drive confirm=t or MediaFire), extract direct binary URL
    if (res == CURLE_OK && httpCode >= 200 && httpCode < 300 && headIsHtml) {
        CURL* hc = curl_easy_init();
        std::string html;
        if (hc) {
            auto wrHtml = +[](void* ptr, size_t sz, size_t nmemb, void* ud) -> size_t {
                auto* s = static_cast<std::string*>(ud);
                const size_t tot = sz * nmemb;
                if (!s || s->size() + tot > 128 * 1024) return 0;
                s->append(static_cast<const char*>(ptr), tot);
                return tot;
            };
            curl_easy_setopt(hc, CURLOPT_URL, outEffectiveUrl.c_str());
            curl_easy_setopt(hc, CURLOPT_USERAGENT, "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36");
            curl_easy_setopt(hc, CURLOPT_FOLLOWLOCATION, 1L);
            curl_easy_setopt(hc, CURLOPT_SSL_VERIFYPEER, 0L);
            curl_easy_setopt(hc, CURLOPT_SSL_VERIFYHOST, 0L);
            curl_easy_setopt(hc, CURLOPT_NOSIGNAL, 1L);
            curl_easy_setopt(hc, CURLOPT_CONNECTTIMEOUT, 8L);
            curl_easy_setopt(hc, CURLOPT_TIMEOUT, 12L);
            curl_easy_setopt(hc, CURLOPT_WRITEFUNCTION, wrHtml);
            curl_easy_setopt(hc, CURLOPT_WRITEDATA, &html);
            curl_easy_perform(hc);
            curl_easy_cleanup(hc);
        }
        std::string extracted;
        if (outEffectiveUrl.find("drive.google.com") != std::string::npos ||
            outEffectiveUrl.find("drive.usercontent.google.com") != std::string::npos) {
            size_t p = html.find("confirm=");
            if (p != std::string::npos) {
                size_t e = html.find_first_of("\"&'<> ", p + 8);
                std::string tok = html.substr(p + 8, (e == std::string::npos) ? 8 : (e - (p + 8)));
                if (!tok.empty()) {
                    extracted = outEffectiveUrl + (outEffectiveUrl.find('?') == std::string::npos ? "?confirm=" : "&confirm=") + tok;
                }
            }
        } else if (outEffectiveUrl.find("mediafire.com") != std::string::npos) {
            size_t p = html.find("https://download");
            if (p != std::string::npos) {
                size_t e = html.find_first_of("\"'<> ", p);
                if (e != std::string::npos && e > p + 20) extracted = html.substr(p, e - p);
            }
        }
        if (!extracted.empty() && extracted != url) {
            return resolveUpstreamMetadata(extracted, outEffectiveUrl, outContentLength, outHttpCode);
        }
        if (outHttpCode) *outHttpCode = 415; // Unsupported Media Type (HTML page instead of binary!)
        return false;
    }
    // Definite HTTP 404 / 410 from upstream -> do not retry with Range or inject into BGDL (prevents C2 errors)
    if (res == CURLE_OK && (httpCode == 404 || httpCode == 410)) {
        return false;
    }

    // 2) Fallback: GET with Range: bytes=0-0 (handles AWS S3 / GitHub / CDNs that reject HEAD)
    curl = curl_easy_init();
    if (!curl) return false;

    pctx = ProbeCtx{};
    auto abortAfterHeadersWrCb = +[](void* ptr, size_t sz, size_t nmemb, void* ud) -> size_t {
        (void)ptr; (void)sz; (void)nmemb; (void)ud;
        return 0; // Abort transfer immediately once headers are parsed
    };

    curl_easy_setopt(curl, CURLOPT_URL, outEffectiveUrl.c_str());
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36");
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 10L);
    curl_easy_setopt(curl, CURLOPT_RANGE, "0-0");
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 10L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 15L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 0L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 0L);
    curl_easy_setopt(curl, CURLOPT_HEADERFUNCTION, probeHdrCb);
    curl_easy_setopt(curl, CURLOPT_HEADERDATA, &pctx);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, abortAfterHeadersWrCb);

    res = curl_easy_perform(curl);
    httpCode = 0;
    effUrl = nullptr;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &httpCode);
    curl_easy_getinfo(curl, CURLINFO_EFFECTIVE_URL, &effUrl);
    if (effUrl && *effUrl) outEffectiveUrl = effUrl;
    curl_easy_cleanup(curl);

    if (outHttpCode) *outHttpCode = httpCode;
    log_debug("PROXY", "resolveUpstream RANGE(0-0) url='%s' -> curl=%d http=%ld contentRangeTot=%llu hdrCl=%llu",
              outEffectiveUrl.c_str(), static_cast<int>(res), httpCode,
              static_cast<unsigned long long>(pctx.contentRangeTotal),
              static_cast<unsigned long long>(pctx.contentLength));

    if (pctx.contentRangeTotal > 0) {
        outContentLength = pctx.contentRangeTotal;
        return true;
    }
    if ((httpCode == 200 || httpCode == 206) && pctx.contentLength > 0) {
        outContentLength = pctx.contentLength;
        return true;
    }
    return false;
}

void BgdlManager::handleProxyClient(int clientSock) {
    std::string req;
    req.reserve(1024);
    char chunk[512];
    for (int tries = 0; tries < 8; ++tries) {
        int n = sceNetRecv(clientSock, chunk, sizeof(chunk), 0);
        if (n <= 0) break;
        req.append(chunk, static_cast<size_t>(n));
        if (req.find("\r\n\r\n") != std::string::npos || req.size() >= 4096) break;
    }
    if (req.empty()) {
        log_debug("PROXY", "Client sock=%d closed before sending HTTP request", clientSock);
        sceNetSocketClose(clientSock);
        return;
    }

    std::string firstLine = req.substr(0, req.find("\r\n"));
    log_debug("PROXY", "Accepted client sock=%d req='%s'", clientSock, firstLine.c_str());

    const bool isHead = (req.rfind("HEAD ", 0) == 0);
    const bool isGet = (req.rfind("GET ", 0) == 0);
    if (!isHead && !isGet) {
        log_debug("PROXY", "Method not allowed -> 405");
        const char* r405 = "HTTP/1.1 405 Method Not Allowed\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
        sendAllSock(clientSock, r405, std::strlen(r405), running_);
        sceNetSocketClose(clientSock);
        return;
    }

    std::string taskId;
    std::string reqExt = "pkg";
    size_t dlPos = req.find("/dl/");
    if (dlPos != std::string::npos) {
        dlPos += 4;
        size_t endPos = req.find_first_of(" ?&\r\n", dlPos);
        std::string seg = req.substr(dlPos, (endPos == std::string::npos) ? std::string::npos : (endPos - dlPos));
        size_t dot = seg.rfind('.');
        if (dot != std::string::npos && dot > 0) {
            taskId = seg.substr(0, dot);
            reqExt = seg.substr(dot + 1);
            for (char& ch : reqExt) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        } else {
            taskId = seg;
        }
    } else {
        size_t idPos = req.find("/fetch?id=");
        if (idPos != std::string::npos) {
            idPos += 10;
            size_t endPos = req.find_first_of(" &\r\n", idPos);
            taskId = req.substr(idPos, (endPos == std::string::npos) ? std::string::npos : (endPos - idPos));
        }
    }

    const char* mimeType = "application/octet-stream";
    if (reqExt == "jpg" || reqExt == "jpeg") mimeType = "image/jpeg";
    else if (reqExt == "mp4") mimeType = "video/mp4";
    else if (reqExt == "mp3") mimeType = "audio/mpeg";
    std::string dispName = taskId + "." + reqExt;

    queue::QueueRecord rec;
    if (taskId.empty() || !queue::readRecordFile(queue::recordPath(taskId), rec) || rec.url.empty()) {
        BootLog::logf("Proxy 404 for taskId='%s'", taskId.c_str());
        log_debug("PROXY", "404 Not Found: taskId='%s' recordPath='%s'",
                  taskId.c_str(), queue::recordPath(taskId).c_str());
        const char* r404 = "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
        sendAllSock(clientSock, r404, std::strlen(r404), running_);
        sceNetSocketClose(clientSock);
        return;
    }

    // Parse full Range: bytes=start-end header (supports bytes=0-0, bytes=start-, bytes=start-end)
    bool hasRange = false;
    uint64_t rangeStart = 0;
    bool hasRangeEnd = false;
    uint64_t rangeEnd = 0;
    std::string reqLow = req;
    for (char& c : reqLow) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    size_t rpos = reqLow.find("range: bytes=");
    if (rpos != std::string::npos) {
        rpos += 13;
        size_t rend = reqLow.find_first_of("\r\n", rpos);
        std::string rspec = req.substr(rpos, (rend == std::string::npos) ? std::string::npos : (rend - rpos));
        size_t dash = rspec.find('-');
        if (dash != std::string::npos) {
            hasRange = true;
            rangeStart = std::strtoull(rspec.c_str(), nullptr, 10);
            if (dash + 1 < rspec.size() && rspec[dash + 1] >= '0' && rspec[dash + 1] <= '9') {
                hasRangeEnd = true;
                rangeEnd = std::strtoull(rspec.c_str() + dash + 1, nullptr, 10);
            }
        }
    }

    // Use pre-resolved final URL & exact Content-Length immediately (<1ms HEAD response for SceDownload);
    // only probe upstream on demand if totalBytes wasn't already resolved.
    std::string effectiveUrl = rec.url;
    uint64_t resolvedLen = rec.totalBytes;
    if (resolvedLen == 0) {
        uint64_t probedLen = 0;
        if (resolveUpstreamMetadata(rec.url, effectiveUrl, probedLen) && probedLen > 0) {
            resolvedLen = probedLen;
            rec.url = effectiveUrl;
            rec.totalBytes = resolvedLen;
            queue::writeRecordAtomic(rec);
        }
    }

    BootLog::logf("Proxy %s id=%s ext=%s mime=%s range=%d(%llu-%llu) resolvedLen=%llu",
                  isHead ? "HEAD" : "GET",
                  rec.taskId.c_str(), reqExt.c_str(), mimeType,
                  hasRange ? 1 : 0,
                  static_cast<unsigned long long>(rangeStart),
                  static_cast<unsigned long long>(hasRangeEnd ? rangeEnd : 0),
                  static_cast<unsigned long long>(resolvedLen));
    log_debug("PROXY", "%s id='%s' ext='%s' mime='%s' upstream='%s' range=%d(%llu..%llu) resolvedLen=%llu",
              isHead ? "HEAD" : "GET",
              rec.taskId.c_str(), reqExt.c_str(), mimeType,
              effectiveUrl.c_str(),
              hasRange ? 1 : 0,
              static_cast<unsigned long long>(rangeStart),
              static_cast<unsigned long long>(hasRangeEnd ? rangeEnd : 0),
              static_cast<unsigned long long>(resolvedLen));

    if (isHead) {
        if (resolvedLen == 0) {
            const char* r502 = "HTTP/1.1 502 Bad Gateway\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
            sendAllSock(clientSock, r502, std::strlen(r502), running_);
            sceNetSocketClose(clientSock);
            return;
        }
        char hdr[640];
        if (hasRange) {
            uint64_t endB = hasRangeEnd ? std::min(rangeEnd, resolvedLen - 1) : (resolvedLen - 1);
            uint64_t partL = (endB >= rangeStart) ? (endB - rangeStart + 1) : 0;
            sceClibSnprintf(hdr, sizeof(hdr),
                            "HTTP/1.1 206 Partial Content\r\n"
                            "Content-Range: bytes %llu-%llu/%llu\r\n"
                            "Content-Length: %llu\r\n"
                            "Accept-Ranges: bytes\r\n"
                            "Content-Type: %s\r\n"
                            "Content-Disposition: attachment; filename=\"%s\"\r\n"
                            "Connection: close\r\n\r\n",
                            static_cast<unsigned long long>(rangeStart),
                            static_cast<unsigned long long>(endB),
                            static_cast<unsigned long long>(resolvedLen),
                            static_cast<unsigned long long>(partL),
                            mimeType, dispName.c_str());
        } else {
            sceClibSnprintf(hdr, sizeof(hdr),
                            "HTTP/1.1 200 OK\r\n"
                            "Content-Length: %llu\r\n"
                            "Accept-Ranges: bytes\r\n"
                            "Content-Type: %s\r\n"
                            "Content-Disposition: attachment; filename=\"%s\"\r\n"
                            "Connection: close\r\n\r\n",
                            static_cast<unsigned long long>(resolvedLen),
                            mimeType, dispName.c_str());
        }
        sendAllSock(clientSock, hdr, std::strlen(hdr), running_);
        sceNetSocketClose(clientSock);
        return;
    }

    CURL* curl = curl_easy_init();
    if (!curl) {
        const char* r500 = "HTTP/1.1 500 Internal Server Error\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
        sendAllSock(clientSock, r500, std::strlen(r500), running_);
        sceNetSocketClose(clientSock);
        return;
    }

    curl_easy_setopt(curl, CURLOPT_URL, effectiveUrl.c_str());
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "PSVitaHub/1.0");
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 10L);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 15L);
    curl_easy_setopt(curl, CURLOPT_LOW_SPEED_LIMIT, 1024L);
    curl_easy_setopt(curl, CURLOPT_LOW_SPEED_TIME, 30L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 0L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 0L);
    curl_easy_setopt(curl, CURLOPT_BUFFERSIZE, 131072L);
    curl_easy_setopt(curl, CURLOPT_TCP_NODELAY, 1L);
    curl_easy_setopt(curl, CURLOPT_TCP_KEEPALIVE, 1L);

    std::string forwardRange;
    if (hasRange) {
        char rbuf[64];
        if (hasRangeEnd) {
            uint64_t cappedEnd = (resolvedLen > 0) ? std::min(rangeEnd, resolvedLen - 1) : rangeEnd;
            sceClibSnprintf(rbuf, sizeof(rbuf), "%llu-%llu",
                            static_cast<unsigned long long>(rangeStart),
                            static_cast<unsigned long long>(cappedEnd));
        } else {
            sceClibSnprintf(rbuf, sizeof(rbuf), "%llu-", static_cast<unsigned long long>(rangeStart));
        }
        forwardRange = rbuf;
        curl_easy_setopt(curl, CURLOPT_RANGE, forwardRange.c_str());
    }

    struct StreamCtx {
        BgdlManager* mgr;
        int sock;
        const std::atomic<bool>* running;
        queue::QueueRecord rec;
        const char* mimeType;
        std::string dispName;
        bool hdrSent;
        bool isRange;
        bool hasRangeEnd;
        uint64_t rangeStart;
        uint64_t rangeEnd;
        uint64_t streamed;
        uint64_t upLen;
        uint64_t lastUs;
        uint64_t lastBytes;
        bool alive;
    } ctx{this, clientSock, &running_, rec, mimeType, dispName, false, hasRange, hasRangeEnd, rangeStart, rangeEnd,
          0, 0, sceKernelGetProcessTimeWide(), 0, true};

    auto hdrCb = +[](char* b, size_t sz, size_t nitems, void* ud) -> size_t {
        size_t tot = sz * nitems;
        auto* c = static_cast<StreamCtx*>(ud);
        std::string ln(b, tot);
        for (char& ch : ln) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        if (ln.rfind("http/", 0) == 0) {
            c->upLen = 0;
        } else if (ln.rfind("content-length:", 0) == 0) {
            c->upLen = std::strtoull(ln.c_str() + 15, nullptr, 10);
        } else if (ln.rfind("content-range:", 0) == 0) {
            size_t sl = ln.find('/');
            if (sl != std::string::npos) {
                uint64_t fl = std::strtoull(ln.c_str() + sl + 1, nullptr, 10);
                if (fl > 0) c->rec.totalBytes = fl;
            }
        }
        return tot;
    };

    auto wrCb = +[](void* ptr, size_t sz, size_t nmemb, void* ud) -> size_t {
        size_t tot = sz * nmemb;
        auto* c = static_cast<StreamCtx*>(ud);
        if (!c->alive || !(*c->running) ||
            c->mgr->isTaskCancelled(c->rec.taskId) || c->mgr->isTaskCancelled(c->rec.gameId)) {
            c->alive = false;
            return 0;
        }
        if (!c->hdrSent) {
            char hdr[640];
            if (c->isRange && c->rec.totalBytes > 0) {
                uint64_t endB = c->hasRangeEnd
                    ? std::min(c->rangeEnd, c->rec.totalBytes - 1)
                    : ((c->upLen > 0) ? std::min(c->rangeStart + c->upLen - 1, c->rec.totalBytes - 1)
                                      : (c->rec.totalBytes - 1));
                uint64_t partL = (endB >= c->rangeStart) ? (endB - c->rangeStart + 1) : 0;
                sceClibSnprintf(hdr, sizeof(hdr),
                                "HTTP/1.1 206 Partial Content\r\n"
                                "Content-Range: bytes %llu-%llu/%llu\r\n"
                                "Content-Length: %llu\r\n"
                                "Accept-Ranges: bytes\r\n"
                                "Content-Type: %s\r\n"
                                "Content-Disposition: attachment; filename=\"%s\"\r\n"
                                "Connection: close\r\n\r\n",
                                static_cast<unsigned long long>(c->rangeStart),
                                static_cast<unsigned long long>(endB),
                                static_cast<unsigned long long>(c->rec.totalBytes),
                                static_cast<unsigned long long>(partL),
                                c->mimeType, c->dispName.c_str());
            } else {
                uint64_t exactLen = (c->upLen > 0) ? c->upLen : c->rec.totalBytes;
                if (c->rec.totalBytes == 0 && exactLen > 0) c->rec.totalBytes = exactLen;
                if (exactLen > 0) {
                    sceClibSnprintf(hdr, sizeof(hdr),
                                    "HTTP/1.1 200 OK\r\n"
                                    "Content-Length: %llu\r\n"
                                    "Accept-Ranges: bytes\r\n"
                                    "Content-Type: %s\r\n"
                                    "Content-Disposition: attachment; filename=\"%s\"\r\n"
                                    "Connection: close\r\n\r\n",
                                    static_cast<unsigned long long>(exactLen),
                                    c->mimeType, c->dispName.c_str());
                } else {
                    sceClibSnprintf(hdr, sizeof(hdr),
                                    "HTTP/1.1 200 OK\r\n"
                                    "Accept-Ranges: bytes\r\n"
                                    "Content-Type: %s\r\n"
                                    "Content-Disposition: attachment; filename=\"%s\"\r\n"
                                    "Connection: close\r\n\r\n",
                                    c->mimeType, c->dispName.c_str());
                }
            }
            if (!sendAllSock(c->sock, hdr, std::strlen(hdr), *c->running)) { c->alive = false; return 0; }
            c->hdrSent = true;
        }
        if (!sendAllSock(c->sock, ptr, tot, *c->running)) { c->alive = false; return 0; }
        c->streamed += tot;
        uint64_t nowUs = sceKernelGetProcessTimeWide();
        if (nowUs - c->lastUs >= 1000000ULL) {
            sceKernelPowerTick(SCE_KERNEL_POWER_TICK_DISABLE_AUTO_SUSPEND);
            double dt = static_cast<double>(nowUs - c->lastUs) / 1000000.0;
            c->rec.speedBps = (dt > 0.05) ? static_cast<uint32_t>((c->streamed - c->lastBytes) / dt) : 0;
            c->rec.downloadedBytes = c->rangeStart + c->streamed;
            if (c->rec.totalBytes > 0) {
                c->rec.progressPct = static_cast<int>(
                    std::min<uint64_t>(99, (c->rec.downloadedBytes * 100ULL) / c->rec.totalBytes));
            }
            c->rec.status = "downloading";
            c->rec.statusText = "Descargando vía proxy BGDL (TLS)...";
            queue::writeRecordAtomic(c->rec);
            c->lastUs = nowUs;
            c->lastBytes = c->streamed;
        }
        return tot;
    };

    curl_easy_setopt(curl, CURLOPT_HEADERFUNCTION, hdrCb);
    curl_easy_setopt(curl, CURLOPT_HEADERDATA, &ctx);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, wrCb);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &ctx);

    CURLcode res = curl_easy_perform(curl);
    long upHttpCode = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &upHttpCode);
    curl_easy_cleanup(curl);

    log_debug("PROXY", "GET finished id='%s' curl=%d (%s) upHttp=%ld hdrSent=%d streamed=%llu total=%llu alive=%d",
              rec.taskId.c_str(), static_cast<int>(res), curl_easy_strerror(res), upHttpCode,
              ctx.hdrSent ? 1 : 0,
              static_cast<unsigned long long>(ctx.streamed),
              static_cast<unsigned long long>(ctx.rec.totalBytes),
              ctx.alive ? 1 : 0);

    if (!ctx.hdrSent) {
        const char* r502 = "HTTP/1.1 502 Bad Gateway\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
        sendAllSock(clientSock, r502, std::strlen(r502), running_);
    } else if (res == CURLE_OK && ctx.alive) {
        ctx.rec.downloadedBytes = ctx.rangeStart + ctx.streamed;
        if (ctx.rec.totalBytes == 0) ctx.rec.totalBytes = ctx.rec.downloadedBytes;
        if (ctx.rec.totalBytes > 0 && ctx.rec.downloadedBytes >= ctx.rec.totalBytes && !ctx.hasRangeEnd) {
            ctx.rec.progressPct = 100;
            ctx.rec.statusText = "Descarga completada, esperando instalación...";
            queue::writeRecordAtomic(ctx.rec);
        }
    }
    sceNetSocketClose(clientSock);
}

bool BgdlManager::enqueueDownload(const CatalogEntry& entry, DownloadMode mode, std::string& outToastMessage) {
    if (entry.primaryUrl.empty() && entry.dataFilesUrl.empty()) {
        outToastMessage = "Sincroniza catálogos de GitHub para descargar";
        return false;
    }

    // Avoid duplicate active download of same game
    {
        VitaLockGuard lock(mutex_);
        for (const auto& t : managedTasks_) {
            if (t.id == entry.id && t.state != TaskState::Completed && t.state != TaskState::Failed) {
                outToastMessage = entry.title + " ya está en cola";
                return false;
            }
        }
    }

    // Resolve zRIF once if needed (shared by direct BGDL and daemon queue JSON)
    std::string zrif = entry.zrif;
    if (zrif.empty()) {
        for (const auto& lk : entry.links) {
            if (lk.url == entry.primaryUrl && !lk.zrif.empty()) { zrif = lk.zrif; break; }
        }
    }
    if (zrif.empty() && looksLikePkg(entry.primaryUrl)) {
        lookupZrif(entry.contentId, entry.titleId, zrif);
    }

    // Clear any prior cancel tombstone for this game/task before re-queuing
    {
        VitaLockGuard lock(mutex_);
        cancelledIds_.erase(entry.id);
        cancelledIds_.erase(queue::sanitizeId(entry.id));
        cancelledIds_.erase(queue::sanitizeId(entry.id + "_data"));
    }

    // Ensure local HTTP/1.1 Range TLS proxy is bound right now
    bindLocalProxySocket();
    initNativeShellDownload();

    // Prepare real 128x128 RGBA PNG cover icon ONCE for both primary package and Data Files tasks
    std::vector<uint8_t> preparedIconPng;
    std::string stagedIconPath = "ux0:bgdl/icon0.png";
    const bool hasCustomCoverIcon = prepareBgdlIconPng(entry, preparedIconPng, stagedIconPath);
    log_debug("APP", "BGDL icon prepared for '%s': custom=%d bytes=%u staged='%s'",
              entry.id.c_str(), hasCustomCoverIcon ? 1 : 0,
              static_cast<unsigned>(preparedIconPng.size()), stagedIconPath.c_str());

    // Unified 100% native ux0:bgdl/t/ pipeline for ALL categories (PS Vita, Ports, Homebrew, PSP, PS1).
    // ZERO in-app libcurl download fallback — every download is injected into Sony's SceDownload notification bar.
    auto enqueueViaBgdl = [&](const std::string& taskId,
                              const std::string& displayTitle,
                              const std::string& kind,
                              const std::string& realUrl,
                              const std::string& extractPath,
                              const std::string& taskZrif,
                              int pkgBgdlType,
                              uint64_t expectedBytes,
                              uint32_t& outBgdlId,
                              std::string& outFolder,
                              std::string& outErrMsg) -> bool {
        outErrMsg.clear();
        if (realUrl.empty()) {
            outErrMsg = "URL de descarga vacía";
            log_debug("APP", "BGDL enqueue aborted [%s]: empty upstream URL", taskId.c_str());
            return false;
        }

        // Always resolve 301/302 redirects, verify HTTP 200/206 & exact Content-Length up front
        // to prevent Sony SceDownload C2-* errors on VitaDB / VitaForge / GitHub redirects or dead 404 links!
        std::string resolvedUrl = realUrl;
        uint64_t finalExpectedBytes = expectedBytes;
        const bool isPkgTask = (kind == queue::kKindPkg);
        if (!isPkgTask || !isHttpPlain(realUrl) || finalExpectedBytes == 0) {
            uint64_t probed = 0;
            long httpCode = 0;
            bool probeOk = resolveUpstreamMetadata(realUrl, resolvedUrl, probed, &httpCode);
            log_debug("APP", "[BGDL-PRECHECK] task='%s' http=%ld probed=%llu eff='%s'",
                      taskId.c_str(), httpCode, static_cast<unsigned long long>(probed), resolvedUrl.c_str());
            if (httpCode >= 400) {
                outErrMsg = (httpCode == 415)
                    ? std::string(I18n::tr("El servidor devolvió una página HTML en vez del archivo (HTTP 415)",
                                           "Server returned an HTML page instead of binary file (HTTP 415)"))
                    : (std::string(I18n::tr("Enlace no disponible en el servidor (HTTP ",
                                            "Link unavailable on server (HTTP ")) +
                       std::to_string(httpCode) + ")");
                appendDownloadErrorLog(entry.title, entry.titleId, resolvedUrl, httpCode, outErrMsg);
                {
                    VitaLockGuard fl(mutex_);
                    asyncFailures_.push_back({
                        entry.title, entry.titleId, entry.sourceName,
                        entry.primaryUrl, entry.dataFilesUrl,
                        (kind == queue::kKindDataZip) ? "Error al descargar Data Files" : "Error al descargar VPK",
                        outErrMsg + " | URL: " + resolvedUrl
                    });
                }
                return false;
            }
            if (probeOk && probed > 0) {
                finalExpectedBytes = probed;
            }
            // Do NOT persist short-lived signed CDN URLs (e.g. GitHub release-assets Azure SAS tokens that expire in 1h
            // and exceed 512 bytes); keep the stable original URL so the daemon resolves a fresh token on every retry!
            if (resolvedUrl.find("release-assets.githubusercontent.com") != std::string::npos ||
                resolvedUrl.find("objects.githubusercontent.com") != std::string::npos ||
                resolvedUrl.find("X-Amz-Signature=") != std::string::npos ||
                resolvedUrl.size() > 480) {
                resolvedUrl = realUrl;
            }
        }

        // Pre-update cleanup for installed TITLE_IDs (e.g. Super Mario Galaxy):
        // remove stale ux0:bgdl/t/<id> & ux0:data/PSVitaHub/tmp/<id> folders to prevent ScePromoterUtil conflicts
        if (entry.isInstalled && !entry.titleId.empty()) {
            std::string tmpDir = std::string("ux0:data/PSVitaHub/tmp/") + queue::sanitizeId(entry.id);
            removeTreeRecursive(tmpDir);
            SceUID dfd = sceIoDopen("ux0:bgdl/t");
            if (dfd >= 0) {
                SceIoDirent dent{};
                while (sceIoDread(dfd, &dent) > 0) {
                    if (dent.d_name[0] == '.') continue;
                    std::string fpath = std::string("ux0:bgdl/t/") + dent.d_name;
                    std::string pdb = fpath + "/d0.pdb";
                    SceUID pfd = sceIoOpen(pdb.c_str(), SCE_O_RDONLY, 0);
                    if (pfd >= 0) {
                        char pbuf[1024];
                        int pn = sceIoRead(pfd, pbuf, sizeof(pbuf) - 1);
                        sceIoClose(pfd);
                        if (pn > 0) {
                            std::string content(pbuf, static_cast<size_t>(pn));
                            if (content.find(entry.titleId) != std::string::npos) {
                                removeTreeRecursive(fpath);
                            }
                        }
                    }
                }
                sceIoDclose(dfd);
            }
        }

        queue::QueueRecord rec;
        rec.taskId = queue::sanitizeId(taskId);
        rec.gameId = entry.id;
        rec.title = displayTitle;
        rec.titleId = entry.titleId;
        rec.contentId = entry.contentId;
        rec.platformTag = entry.platformTag();
        rec.kind = kind;
        rec.url = resolvedUrl;
        rec.extractPath = extractPath;
        rec.zrif = taskZrif;
        rec.totalBytes = finalExpectedBytes;
        rec.status = "queued";
        rec.statusText = "En cola nativa BGDL...";
        rec.progressPct = 0;

        if (!queue::writeRecordAtomic(rec)) {
            outErrMsg = "No se pudo escribir cola JSON";
            return false;
        }

        auto snapshotBgdlFolders = []() -> std::unordered_set<std::string> {
            std::unordered_set<std::string> folders;
            SceUID dfd = sceIoDopen("ux0:bgdl/t");
            if (dfd >= 0) {
                SceIoDirent ent{};
                while (sceIoDread(dfd, &ent) > 0) {
                    if (ent.d_name[0] != '.' && SCE_S_ISDIR(ent.d_stat.st_mode)) {
                        folders.insert(ent.d_name);
                    }
                }
                sceIoDclose(dfd);
            }
            return folders;
        };

        auto findNewBgdlFolder = [&](const std::unordered_set<std::string>& before, uint32_t hintId) -> std::string {
            for (int attempt = 0; attempt < 8; ++attempt) {
                if (attempt > 0) sceKernelDelayThread(100 * 1000);
                SceUID dfd = sceIoDopen("ux0:bgdl/t");
                if (dfd >= 0) {
                    SceIoDirent ent{};
                    while (sceIoDread(dfd, &ent) > 0) {
                        if (ent.d_name[0] != '.' && SCE_S_ISDIR(ent.d_stat.st_mode)) {
                            if (!before.count(ent.d_name)) {
                                std::string found(ent.d_name);
                                sceIoDclose(dfd);
                                return found;
                            }
                        }
                    }
                    sceIoDclose(dfd);
                }
            }
            if (hintId > 0) {
                char hexBuf[16];
                sceClibSnprintf(hexBuf, sizeof(hexBuf), "%08x", static_cast<unsigned>(hintId));
                if (pathExists(std::string("ux0:bgdl/t/") + hexBuf + "/d0.pdb")) {
                    return hexBuf;
                }
            }
            return {};
        };

        // Build candidate SceDownload attempts:
        // - Official Sony .pkg -> exact pkgBgdlType (0x16 Vita / 0x00 PSP-PS1) + RIF
        // - Ports/Homebrew (.vpk / Data Files .zip) -> native SceDownload media types:
        //   0x01 (Photo .jpg, same as DownloadEnabler), then 0x03 (Video .mp4), 0x02 (Music .mp3), 0x00 (fallback)
        struct BgdlAttempt {
            int type;
            std::string url;
            std::string rif;
        };
        std::vector<BgdlAttempt> attempts;

        if (isPkgTask) {
            std::string rifPath;
            std::string err;
            std::vector<uint8_t> rifBytes;
            bool hasLic = false;
            if (!taskZrif.empty()) {
                hasLic = decodeZrifToBytes(taskZrif, rifBytes, err);
            }
            if (!hasLic && (entry.platform == PlatformKind::PSP || entry.platform == PlatformKind::PS1)) {
                const std::string synthCid = !entry.contentId.empty()
                    ? entry.contentId
                    : ("EP9000-" + (entry.titleId.size() == 9 ? entry.titleId : std::string("PSVITAHUB")) + "_00-0000000000000000");
                hasLic = createSyntheticPspRif(synthCid, rifBytes);
            }
            if (hasLic && writeWholeFile(kBgdlRifPath, rifBytes.data(), rifBytes.size())) {
                rifPath = kBgdlRifPath;
            }
            const bool needsProxy = !isHttpPlain(resolvedUrl);
            const std::string pkgUrl = needsProxy ? queue::localProxyUrl(rec.taskId, "pkg") : resolvedUrl;
            attempts.push_back({pkgBgdlType, pkgUrl, rifPath});
        } else {
            attempts.push_back({0x01, queue::localProxyUrl(rec.taskId, "jpg"), ""});
            attempts.push_back({0x03, queue::localProxyUrl(rec.taskId, "mp4"), ""});
            attempts.push_back({0x02, queue::localProxyUrl(rec.taskId, "mp3"), ""});
        }

        std::string chosenUrl;
        int chosenType = 0;
        outFolder.clear();
        outBgdlId = 0;

        for (const auto& att : attempts) {
            auto beforeFolders = snapshotBgdlFolders();
            std::string err;
            uint32_t candidateId = 0;
            bool queued = enqueueNativeBgdl(displayTitle, att.url, att.rif, stagedIconPath, att.type, candidateId, err);
            log_debug("APP", "BGDL attempt [%s] kind=%s type=0x%02X url='%s' -> ok=%d id=%u err='%s'",
                      rec.taskId.c_str(), kind.c_str(), att.type, att.url.c_str(),
                      queued ? 1 : 0, static_cast<unsigned>(candidateId), err.c_str());
            if (!queued) {
                outErrMsg = err;
                continue;
            }
            std::string newFolder = findNewBgdlFolder(beforeFolders, candidateId);
            if (!newFolder.empty()) {
                outFolder = newFolder;
                outBgdlId = static_cast<uint32_t>(std::strtoul(newFolder.c_str(), nullptr, 16));
                chosenUrl = att.url;
                chosenType = att.type;
                break;
            }
            log_debug("APP", "BGDL attempt [%s] type=0x%02X created NO folder in ux0:bgdl/t/ (before=%u) -> trying next",
                      rec.taskId.c_str(), att.type, static_cast<unsigned>(beforeFolders.size()));
        }

        if (outFolder.empty()) {
            outErrMsg = "SceDownload no creó tarea en ux0:bgdl/t/";
            log_debug("APP", "BGDL FAILED [%s]: SceDownload created no ux0:bgdl/t/ folder for all attempts",
                      rec.taskId.c_str());
            sceIoRemove(queue::recordPath(rec.taskId).c_str());
            return false;
        }

        // Write the real 128x128 game cover RGBA PNG directly into ux0:bgdl/t/<hexFolder>/icon0.png
        // and inject the catalog Title ID / Content ID / launch URI into d0.pdb & d1.pdb
        const std::string dirBgdl = "ux0:bgdl/t/" + outFolder;
        if (!preparedIconPng.empty()) {
            writeWholeFile(dirBgdl + "/icon0.png", preparedIconPng.data(), preparedIconPng.size());
        }
        if (isValidVitaTitleId(entry.titleId)) {
            patchBgdlPdbFiles(outFolder, entry.titleId, entry.contentId, false, false);
        }

        // Verify d0.pdb / d1.pdb / param.sfo / icon0.png presence in ux0:bgdl/t/<hexFolder>/
        SceIoStat st0{}, st1{}, stSfo{}, stIco{};
        const std::string p0 = dirBgdl + "/d0.pdb";
        const std::string p1 = dirBgdl + "/d1.pdb";
        const std::string pSfo = dirBgdl + "/param.sfo";
        const std::string pIco = dirBgdl + "/icon0.png";
        const bool hasD0 = (sceIoGetstat(p0.c_str(), &st0) >= 0);
        const bool hasD1 = (sceIoGetstat(p1.c_str(), &st1) >= 0);
        const bool hasSfo = (sceIoGetstat(pSfo.c_str(), &stSfo) >= 0);
        const bool hasIco = (sceIoGetstat(pIco.c_str(), &stIco) >= 0);
        BootLog::logf("BGDL task folder %s (type=0x%02X) -> d0.pdb=%d(%lldB) d1.pdb=%d(%lldB)",
                      dirBgdl.c_str(), chosenType,
                      hasD0 ? 1 : 0, static_cast<long long>(hasD0 ? st0.st_size : 0),
                      hasD1 ? 1 : 0, static_cast<long long>(hasD1 ? st1.st_size : 0));
        log_debug("APP", "BGDL folder '%s' OK (type=0x%02X): totalCalc=%llu d0.pdb=%d(%lldB) d1.pdb=%d(%lldB) param.sfo=%d(%lldB) ICON0.PNG=%d(%lldB) bgdlUrl='%s'",
                  dirBgdl.c_str(), chosenType,
                  static_cast<unsigned long long>(finalExpectedBytes),
                  hasD0 ? 1 : 0, static_cast<long long>(hasD0 ? st0.st_size : 0),
                  hasD1 ? 1 : 0, static_cast<long long>(hasD1 ? st1.st_size : 0),
                  hasSfo ? 1 : 0, static_cast<long long>(hasSfo ? stSfo.st_size : 0),
                  hasIco ? 1 : 0, static_cast<long long>(hasIco ? stIco.st_size : 0),
                  chosenUrl.c_str());

        rec.bgdlId = outBgdlId;
        rec.bgdlFolder = outFolder;
        rec.status = "downloading";
        rec.statusText = (kind == queue::kKindDataZip)
            ? ("BGDL Data Files (#" + std::to_string(outBgdlId) + ")")
            : ("BGDL nativo LiveArea (#" + std::to_string(outBgdlId) + ")");
        rec.progressPct = 1;
        queue::writeRecordAtomic(rec);
        return true;
    };

    const bool isPkg = looksLikePkg(entry.primaryUrl);
    const bool wantData = (mode == DownloadMode::FullPackage && !entry.dataFilesUrl.empty());
    log_debug("APP", "enqueueDownload (100%% native ux0:bgdl/t/): id='%s' isPkg=%d wantData=%d nativeBgdl=%d proxyAlive=%d",
              entry.id.c_str(), isPkg ? 1 : 0, wantData ? 1 : 0,
              nativeBgdlReady_ ? 1 : 0, daemonProxyAlive_ ? 1 : 0);

    if (!nativeBgdlReady_ || ((!isPkg || !isHttpPlain(entry.primaryUrl)) && !daemonProxyAlive_)) {
        if (!isPkg && !entry.primaryUrl.empty()) {
            std::string effUrl = entry.primaryUrl;
            uint64_t probed = entry.sizeBytes;
            long httpCode = 0;
            resolveUpstreamMetadata(entry.primaryUrl, effUrl, probed, &httpCode);
            if (httpCode < 400) {
                return startDirectVpkFallback(entry, effUrl, probed > 0 ? probed : entry.sizeBytes, outToastMessage);
            }
        }
        outToastMessage = !nativeBgdlReady_
            ? "Gestor nativo SceDownload (ux0:bgdl) no disponible"
            : "Proxy local BGDL (127.0.0.1:19850) no disponible";
        return false;
    }

    const int pkgType = (entry.platform == PlatformKind::PSP || entry.platform == PlatformKind::PS1)
                            ? 0x00
                            : 0x16;
    const std::string primaryKind = (entry.platform == PlatformKind::Rom)
        ? std::string(queue::kKindDataZip)
        : (isPkg ? std::string(queue::kKindPkg) : std::string(queue::kKindVpk));

    uint32_t mainBgdlId = 0;
    std::string mainFolder;
    std::string mainErr;
    bool mainOk = false;

    if (!entry.primaryUrl.empty()) {
        mainOk = enqueueViaBgdl(entry.id, entry.title, primaryKind, entry.primaryUrl,
                                "", zrif, pkgType, entry.sizeBytes, mainBgdlId, mainFolder, mainErr);
        // Automatic fallback across merged variants (PSVitaAlive / VitaDB / VitaForge) if primary link is 404/broken
        if (!mainOk && entry.variants.size() > 1) {
            for (const auto& var : entry.variants) {
                if (var.primaryUrl.empty() || var.primaryUrl == entry.primaryUrl) continue;
                std::string altErr;
                if (enqueueViaBgdl(entry.id, entry.title, primaryKind, var.primaryUrl,
                                   "", zrif, pkgType, var.sizeBytes, mainBgdlId, mainFolder, altErr)) {
                    mainOk = true;
                    mainErr.clear();
                    break;
                }
            }
        }
        if (mainOk) {
            VitaLockGuard lock(mutex_);
            DownloadTaskInfo info;
            info.id = entry.id;
            info.taskId = queue::sanitizeId(entry.id);
            info.bgdlFolder = mainFolder;
            info.title = entry.title;
            info.titleId = entry.titleId;
            info.platformTag = entry.platformTag();
            info.sizeLabel = entry.sizeLabel;
            info.nativeBgdlId = mainBgdlId;
            info.isNativeBgdl = true;
            info.state = TaskState::DownloadingNativeBgdl;
            info.statusText = "En notificaciones LiveArea (#" + std::to_string(mainBgdlId) + ")";
            info.progressPct = 1;
            managedTasks_.insert(managedTasks_.begin(), info);
        }
    }

    bool dataOk = false;
    uint32_t dataBgdlId = 0;
    std::string dataFolder;
    std::string dataErr;
    if (wantData) {
        const std::string dataTaskId = entry.id + "_data";
        const std::string dataTitle = std::string(I18n::tr("Datos: ", "Data: ")) + entry.title;
        const std::string destDir = entry.dataExtractPath.empty()
                                        ? ("ux0:data/" + entry.id + "/")
                                        : entry.dataExtractPath;
        dataOk = enqueueViaBgdl(dataTaskId, dataTitle, queue::kKindDataZip, entry.dataFilesUrl,
                                destDir, "", 0x01, entry.dataFilesSizeBytes, dataBgdlId, dataFolder, dataErr);
        if (dataOk) {
            VitaLockGuard lock(mutex_);
            DownloadTaskInfo dinfo;
            dinfo.id = dataTaskId;
            dinfo.taskId = queue::sanitizeId(dataTaskId);
            dinfo.bgdlFolder = dataFolder;
            dinfo.title = dataTitle;
            dinfo.titleId = entry.titleId;
            dinfo.platformTag = "DATA";
            dinfo.sizeLabel = CatalogManager::formatBytes(entry.dataFilesSizeBytes);
            dinfo.nativeBgdlId = dataBgdlId;
            dinfo.isNativeBgdl = true;
            dinfo.state = TaskState::DownloadingNativeBgdl;
            dinfo.statusText = "Data Files en LiveArea (#" + std::to_string(dataBgdlId) + ")";
            dinfo.progressPct = 1;
            managedTasks_.insert(managedTasks_.begin(), dinfo);
        }
    }

    if (mainOk && dataOk) {
        outToastMessage = "VPK (#" + std::to_string(mainBgdlId) + ") + Data (#" +
                          std::to_string(dataBgdlId) + ") enviados a LiveArea";
        return true;
    }
    if (mainOk) {
        outToastMessage = "Enviado a notificaciones LiveArea (#" + std::to_string(mainBgdlId) + ")";
        return true;
    }
    if (dataOk) {
        outToastMessage = "Data Files enviados a LiveArea (#" + std::to_string(dataBgdlId) + ")";
        return true;
    }

    if (!mainOk && !isPkg && !entry.primaryUrl.empty() && mainErr.find("HTTP 404") == std::string::npos) {
        std::string effUrl = entry.primaryUrl;
        uint64_t probed = entry.sizeBytes;
        long httpCode = 0;
        resolveUpstreamMetadata(entry.primaryUrl, effUrl, probed, &httpCode);
        if (httpCode < 400) {
            return startDirectVpkFallback(entry, effUrl, probed > 0 ? probed : entry.sizeBytes, outToastMessage);
        }
    }

    outToastMessage = !mainErr.empty() ? mainErr : (!dataErr.empty() ? dataErr : "Error al inyectar en ux0:bgdl/t/");
    return false;
}

bool BgdlManager::startDirectVpkFallback(const CatalogEntry& entry,
                                         const std::string& resolvedUrl,
                                         uint64_t expectedBytes,
                                         std::string& outToastMessage) {
    struct DirectVpkJob {
        BgdlManager* self = nullptr;
        CatalogEntry entry;
        std::string url;
        uint64_t expectedBytes = 0;
    };

    const std::string taskId = queue::sanitizeId(entry.id);
    {
        VitaLockGuard lock(mutex_);
        DownloadTaskInfo info;
        info.id = entry.id;
        info.taskId = taskId;
        info.title = entry.title;
        info.titleId = entry.titleId;
        info.platformTag = entry.platformTag();
        info.sizeLabel = expectedBytes > 0 ? CatalogManager::formatBytes(expectedBytes) : entry.sizeLabel;
        info.isNativeBgdl = false;
        info.state = TaskState::DownloadingNativeBgdl;
        info.statusText = I18n::tr("Descargando VPK (directo)...", "Downloading VPK (direct)...");
        info.progressPct = 1;
        managedTasks_.insert(managedTasks_.begin(), info);
    }

    auto* job = new DirectVpkJob{this, entry, resolvedUrl, expectedBytes};
    auto threadFn = +[](SceSize args, void* argp) -> int {
        if (args < sizeof(DirectVpkJob*) || !argp) return sceKernelExitDeleteThread(0);
        std::unique_ptr<DirectVpkJob> j(*reinterpret_cast<DirectVpkJob**>(argp));
        if (!j || !j->self) return sceKernelExitDeleteThread(0);

        BgdlManager* self = j->self;
        const std::string tid = queue::sanitizeId(j->entry.id);
        auto updateUi = [&](TaskState st, int pct, const std::string& txt) {
            VitaLockGuard lock(self->mutex_);
            for (auto& t : self->managedTasks_) {
                if (t.taskId == tid || t.id == j->entry.id) {
                    t.state = st;
                    t.progressPct = pct;
                    t.statusText = txt;
                    break;
                }
            }
        };

        sceIoMkdir("ux0:data", 0777);
        sceIoMkdir("ux0:data/PSVitaHub", 0777);
        sceIoMkdir("ux0:data/PSVitaHub/downloads", 0777);
        const std::string vpkPath = "ux0:data/PSVitaHub/downloads/" + tid + ".vpk";
        sceIoRemove(vpkPath.c_str());

        SceUID fd = sceIoOpen(vpkPath.c_str(), SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
        if (fd < 0) {
            updateUi(TaskState::Failed, 0, I18n::tr("Error creando archivo VPK", "Failed to create VPK file"));
            return sceKernelExitDeleteThread(0);
        }

        struct DirectSink {
            SceUID fd = -1;
            uint64_t written = 0;
            uint64_t total = 0;
            int lastPct = 1;
            BgdlManager* self = nullptr;
            std::string tid;
        };
        DirectSink sink{fd, 0, j->expectedBytes, 1, self, tid};

        auto wrCb = +[](void* ptr, size_t sz, size_t nmemb, void* ud) -> size_t {
            auto* s = static_cast<DirectSink*>(ud);
            const size_t tot = sz * nmemb;
            if (!s || s->fd < 0 || tot == 0) return 0;
            int w = sceIoWrite(s->fd, ptr, static_cast<SceSize>(tot));
            if (w != static_cast<int>(tot)) return 0;
            s->written += tot;
            if (s->total > 0) {
                int pct = std::min(85, std::max(1, static_cast<int>((s->written * 85ULL) / s->total)));
                if (pct >= s->lastPct + 2) {
                    s->lastPct = pct;
                    VitaLockGuard lock(s->self->mutex_);
                    for (auto& t : s->self->managedTasks_) {
                        if (t.taskId == s->tid) {
                            t.progressPct = pct;
                            t.statusText = std::string(I18n::tr("Descargando VPK ", "Downloading VPK ")) +
                                           std::to_string(pct) + "%";
                            break;
                        }
                    }
                }
            }
            return tot;
        };

        CURL* curl = curl_easy_init();
        CURLcode res = CURLE_FAILED_INIT;
        long httpCode = 0;
        if (curl) {
            curl_easy_setopt(curl, CURLOPT_URL, j->url.c_str());
            curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
            curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 10L);
            curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 0L);
            curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 0L);
            curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
            curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 15L);
            curl_easy_setopt(curl, CURLOPT_USERAGENT, "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36");
            curl_easy_setopt(curl, CURLOPT_BUFFERSIZE, 64 * 1024L);
            curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, wrCb);
            curl_easy_setopt(curl, CURLOPT_WRITEDATA, &sink);
            res = curl_easy_perform(curl);
            curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &httpCode);
            curl_easy_cleanup(curl);
        }
        sceIoClose(fd);

        if (res != CURLE_OK || httpCode < 200 || httpCode >= 400 || sink.written < 1024) {
            sceIoRemove(vpkPath.c_str());
            updateUi(TaskState::Failed, 0,
                     std::string(I18n::tr("Error descarga VPK (HTTP ", "VPK download error (HTTP ")) +
                     std::to_string(httpCode) + ")");
            return sceKernelExitDeleteThread(0);
        }

        updateUi(TaskState::DownloadingNativeBgdl, 88, I18n::tr("Extrayendo VPK...", "Extracting VPK..."));
        removeTreeRecursive(kVpkStageDir);
        std::string err;
        if (!self->extractZipMinizip(vpkPath, kVpkStageDir, tid, "Extrayendo VPK...", 88, 7, err)) {
            sceIoRemove(vpkPath.c_str());
            removeTreeRecursive(kVpkStageDir);
            appendDownloadErrorLog(j->entry.title, j->entry.titleId, j->url, httpCode, "extractZip: " + err);
            updateUi(TaskState::Failed, 0, "Error VPK: " + err);
            return sceKernelExitDeleteThread(0);
        }

        // If archive contained a nested .vpk inside a .zip (no eboot.bin at root), auto-extract the inner .vpk!
        {
            SceIoStat ebSt{};
            if (sceIoGetstat((std::string(kVpkStageDir) + "/eboot.bin").c_str(), &ebSt) < 0) {
                std::string nestedVpk;
                SceUID dfd = sceIoDopen(kVpkStageDir);
                if (dfd >= 0) {
                    SceIoDirent dent{};
                    while (sceIoDread(dfd, &dent) > 0) {
                        std::string nm(dent.d_name);
                        if (nm.size() > 4) {
                            std::string ext = nm.substr(nm.size() - 4);
                            for (char& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                            if (ext == ".vpk") {
                                nestedVpk = std::string(kVpkStageDir) + "/" + nm;
                                break;
                            }
                        }
                    }
                    sceIoDclose(dfd);
                }
                if (!nestedVpk.empty()) {
                    const std::string innerStage = std::string(kVpkStageDir) + "_inner";
                    removeTreeRecursive(innerStage);
                    if (self->extractZipMinizip(nestedVpk, innerStage, tid, "Extrayendo VPK interno...", 91, 4, err)) {
                        removeTreeRecursive(kVpkStageDir);
                        sceIoRename(innerStage.c_str(), kVpkStageDir);
                    } else {
                        removeTreeRecursive(innerStage);
                    }
                }
            }
        }

        if (!self->buildFakeHeadBin(kVpkStageDir, err)) {
            sceIoRemove(vpkPath.c_str());
            removeTreeRecursive(kVpkStageDir);
            appendDownloadErrorLog(j->entry.title, j->entry.titleId, j->url, httpCode, "head.bin: " + err);
            updateUi(TaskState::Failed, 0, "Error VPK: " + err);
            return sceKernelExitDeleteThread(0);
        }

        updateUi(TaskState::DownloadingNativeBgdl, 96, I18n::tr("Instalando burbuja...", "Installing bubble..."));
        if (self->promoteVpkDirectory(kVpkStageDir, err)) {
            sceIoRemove(vpkPath.c_str());
            removeTreeRecursive(kVpkStageDir);
            self->refreshInstalledCache();
            updateUi(TaskState::Completed, 100, I18n::tr("Instalado en LiveArea", "Installed to LiveArea"));
            self->pushAsyncNotification(j->entry.title + I18n::tr(" instalado correctamente", " installed successfully"));
        } else {
            sceIoRemove(vpkPath.c_str());
            removeTreeRecursive(kVpkStageDir);
            updateUi(TaskState::Failed, 0, "Error Promoter: " + err);
        }
        return sceKernelExitDeleteThread(0);
    };

    SceUID th = sceKernelCreateThread("PSVH_DirectVPK", threadFn, 0x10000100, 64 * 1024, 0, 0, nullptr);
    if (th >= 0) {
        sceKernelStartThread(th, sizeof(job), &job);
        outToastMessage = I18n::tr("Descarga directa VPK iniciada", "Direct VPK download started");
        return true;
    }
    delete job;
    outToastMessage = I18n::tr("No se pudo iniciar descarga VPK", "Could not start VPK download");
    return false;
}

bool BgdlManager::cancelTask(const std::string& idOrTaskId, std::string& outToastMessage) {
    if (idOrTaskId.empty()) return false;

    std::vector<std::string> foldersToDelete;
    std::vector<std::string> queueFilesToDelete;
    std::string cancelledTitle = idOrTaskId;
    const std::string safeId = queue::sanitizeId(idOrTaskId);
    const std::string linkedDataId = queue::sanitizeId(idOrTaskId + "_data");

    {
        VitaLockGuard lock(mutex_);
        cancelledIds_.insert(idOrTaskId);
        cancelledIds_.insert(safeId);
        cancelledIds_.insert(linkedDataId);

        auto matchAndCollect = [&](std::vector<DownloadTaskInfo>& list) {
            for (auto it = list.begin(); it != list.end(); ) {
                const bool match = (it->id == idOrTaskId || it->taskId == idOrTaskId ||
                                    it->taskId == safeId || it->id == (idOrTaskId + "_data") ||
                                    it->taskId == linkedDataId);
                if (match) {
                    cancelledTitle = it->title;
                    if (!it->bgdlFolder.empty()) foldersToDelete.push_back(it->bgdlFolder);
                    else if (it->nativeBgdlId > 0) {
                        char hb[16];
                        sceClibSnprintf(hb, sizeof(hb), "%08x", static_cast<unsigned>(it->nativeBgdlId));
                        foldersToDelete.push_back(hb);
                    }
                    if (!it->taskId.empty()) queueFilesToDelete.push_back(queue::recordPath(it->taskId));
                    it = list.erase(it);
                } else {
                    ++it;
                }
            }
        };

        matchAndCollect(managedTasks_);
        matchAndCollect(nativeBgdlTasks_);
    }

    // Also inspect queue JSON files directly in case task was created in a prior session
    queueFilesToDelete.push_back(queue::recordPath(safeId));
    queueFilesToDelete.push_back(queue::recordPath(linkedDataId));
    for (const auto& qf : queueFilesToDelete) {
        queue::QueueRecord rec;
        if (queue::readRecordFile(qf, rec)) {
            if (!rec.bgdlFolder.empty()) foldersToDelete.push_back(rec.bgdlFolder);
            else if (rec.bgdlId > 0) {
                char hb[16];
                sceClibSnprintf(hb, sizeof(hb), "%08x", static_cast<unsigned>(rec.bgdlId));
                foldersToDelete.push_back(hb);
            }
            if (!rec.title.empty()) cancelledTitle = rec.title;
        }
        sceIoRemove(qf.c_str());
        sceIoRemove((qf + ".tmp").c_str());
    }

    // Delete native ux0:bgdl/t/<folder>/ directories and temp files
    for (const auto& folder : foldersToDelete) {
        if (!folder.empty()) {
            removeTreeRecursive("ux0:bgdl/t/" + folder);
        }
    }
    sceIoRemove((std::string(kTempDir) + "/" + safeId + ".vpk").c_str());
    sceIoRemove((std::string(kTempDir) + "/" + safeId + ".pkg").c_str());
    sceIoRemove((std::string(kTempDir) + "/" + safeId + "_data.zip").c_str());

    outToastMessage = "Cancelada: " + cancelledTitle;
    return true;
}

int BgdlManager::clearHistory(std::string& outToastMessage) {
    int removed = 0;
    std::vector<std::string> foldersToDelete;
    std::vector<std::string> queueFilesToDelete;

    {
        VitaLockGuard lock(mutex_);
        auto pruneFinished = [&](std::vector<DownloadTaskInfo>& list) {
            for (auto it = list.begin(); it != list.end(); ) {
                if (it->state == TaskState::Completed || it->state == TaskState::Failed) {
                    if (it->state == TaskState::Failed && !it->bgdlFolder.empty()) {
                        foldersToDelete.push_back(it->bgdlFolder);
                    }
                    if (!it->taskId.empty()) {
                        queueFilesToDelete.push_back(queue::recordPath(it->taskId));
                    }
                    it = list.erase(it);
                    ++removed;
                } else {
                    ++it;
                }
            }
        };
        pruneFinished(managedTasks_);
        pruneFinished(nativeBgdlTasks_);
    }

    // Also sweep ux0:data/PSVitaHub/queue/*.json directly for any completed/failed records
    SceUID dfd = sceIoDopen(queue::kQueueDir);
    if (dfd >= 0) {
        SceIoDirent ent{};
        while (sceIoDread(dfd, &ent) > 0) {
            if (ent.d_name[0] == '.' || SCE_S_ISDIR(ent.d_stat.st_mode)) continue;
            std::string fn(ent.d_name);
            if (fn.size() < 6 || fn.compare(fn.size() - 5, 5, ".json") != 0) continue;
            std::string full = std::string(queue::kQueueDir) + "/" + fn;
            queue::QueueRecord rec;
            if (queue::readRecordFile(full, rec) && (rec.status == "completed" || rec.status == "failed")) {
                if (rec.status == "failed" && !rec.bgdlFolder.empty()) {
                    foldersToDelete.push_back(rec.bgdlFolder);
                }
                queueFilesToDelete.push_back(full);
            }
        }
        sceIoDclose(dfd);
    }

    for (const auto& qf : queueFilesToDelete) {
        if (sceIoRemove(qf.c_str()) >= 0) ++removed;
        sceIoRemove((qf + ".tmp").c_str());
    }
    for (const auto& folder : foldersToDelete) {
        if (!folder.empty()) removeTreeRecursive("ux0:bgdl/t/" + folder);
    }
    cleanupFailedBgdlTasks();

    outToastMessage = (removed > 0) ? "Historial de descargas limpiado" : "No hay historial que limpiar";
    return removed;
}

bool BgdlManager::removeHistoryEntry(const std::string& idOrTaskId, std::string& outToastMessage) {
    if (idOrTaskId.empty()) return false;
    std::string removedTitle = idOrTaskId;
    std::string folderToDelete;
    const std::string safeId = queue::sanitizeId(idOrTaskId);

    {
        VitaLockGuard lock(mutex_);
        auto eraseMatch = [&](std::vector<DownloadTaskInfo>& list) {
            for (auto it = list.begin(); it != list.end(); ) {
                if (it->id == idOrTaskId || it->taskId == idOrTaskId || it->taskId == safeId) {
                    removedTitle = it->title;
                    if (it->state == TaskState::Failed && !it->bgdlFolder.empty()) {
                        folderToDelete = it->bgdlFolder;
                    }
                    it = list.erase(it);
                } else {
                    ++it;
                }
            }
        };
        eraseMatch(managedTasks_);
        eraseMatch(nativeBgdlTasks_);
    }

    const std::string qf = queue::recordPath(safeId);
    queue::QueueRecord rec;
    if (queue::readRecordFile(qf, rec)) {
        if (!rec.title.empty()) removedTitle = rec.title;
        if (rec.status == "failed" && !rec.bgdlFolder.empty()) folderToDelete = rec.bgdlFolder;
    }
    sceIoRemove(qf.c_str());
    sceIoRemove((qf + ".tmp").c_str());
    if (!folderToDelete.empty()) {
        removeTreeRecursive("ux0:bgdl/t/" + folderToDelete);
    }

    outToastMessage = "Eliminado del historial: " + removedTitle;
    return true;
}

void BgdlManager::cleanupFailedBgdlTasks() {
    SceUID dfd = sceIoDopen("ux0:bgdl/t");
    if (dfd < 0) return;

    std::vector<std::string> dirsToPurge;
    SceIoDirent ent{};
    while (sceIoDread(dfd, &ent) > 0) {
        if (ent.d_name[0] == '.' || !SCE_S_ISDIR(ent.d_stat.st_mode)) continue;
        const std::string dirPath = std::string("ux0:bgdl/t/") + ent.d_name;
        const std::string pdbPath = dirPath + "/d0.pdb";

        SceIoStat st{};
        if (sceIoGetstat(pdbPath.c_str(), &st) < 0 || st.st_size < 16) {
            if (!pathExists(dirPath + "/d1.pdb")) {
                dirsToPurge.push_back(dirPath);
            }
            continue;
        }
        if (st.st_size > 64 * 1024) continue;

        SceUID fd = sceIoOpen(pdbPath.c_str(), SCE_O_RDONLY, 0);
        if (fd < 0) continue;
        std::vector<uint8_t> data(static_cast<size_t>(st.st_size));
        int rd = sceIoRead(fd, data.data(), static_cast<SceSize>(data.size()));
        sceIoClose(fd);
        if (rd < 16) continue;

        uint32_t errCode = 0;
        uint32_t bgdlStatus = 0;
        size_t pos = 4;
        while (pos + 12 <= static_cast<size_t>(rd)) {
            uint32_t key = readLE32(&data[pos]);
            uint32_t sz = readLE32(&data[pos + 4]);
            uint32_t cap = readLE32(&data[pos + 8]);
            pos += 12;
            if (cap > static_cast<size_t>(rd) - pos || sz > cap) break;
            if (key == 0x68 && sz >= 4) bgdlStatus = readLE32(&data[pos]);
            else if (key == 0xD2 && sz >= 4) errCode = readLE32(&data[pos]);
            pos += cap;
        }
        // Only purge explicit terminal Sony BGDL error codes (NEVER 0x80103A1A which is normal active/queued state!)
        auto isTerminalBgdlErr = [](uint32_t code) -> bool {
            return code == 0x80AF5022u || /* C0-11274-5 */
                   code == 0x80431075u || /* C2-13242-2 SSL */
                   code == 0x80431072u || /* C2-13242-2 HTTP */
                   code == 0x80431068u || /* HTTP timeout */
                   code == 0x80101105u;
        };
        if (isTerminalBgdlErr(errCode) || isTerminalBgdlErr(bgdlStatus)) {
            log_debug("APP", "Cleaning failed BGDL folder '%s' (status=0x%08X err=0x%08X)",
                      dirPath.c_str(), static_cast<unsigned>(bgdlStatus), static_cast<unsigned>(errCode));
            dirsToPurge.push_back(dirPath);
        }
    }
    sceIoDclose(dfd);

    for (const auto& d : dirsToPurge) {
        removeTreeRecursive(d);
    }
}

bool BgdlManager::enqueueUninstallAsync(const CatalogEntry& entry, std::string& outImmediateMsg) {
    {
        VitaLockGuard lock(mutex_);
        pendingUninstallQueue_.push_back(entry);
    }
    outImmediateMsg = std::string(I18n::tr("Desinstalando ", "Uninstalling ")) + entry.title + "...";
    return true;
}

bool BgdlManager::uninstallTitle(const CatalogEntry& entry, std::string& outMessage) {
    bool removedAnything = false;
    bool delegatedToDaemon = false;

    log_debug("APP", "uninstallTitle begin: id='%s' titleId='%s' platform=%d dataPath='%s'",
              entry.id.c_str(), entry.titleId.c_str(), static_cast<int>(entry.platform),
              entry.dataExtractPath.c_str());

    if (entry.platform == PlatformKind::PSP || entry.platform == PlatformKind::PS1) {
        if (!entry.titleId.empty()) {
            const std::string pspDir = "ux0:pspemu/PSP/GAME/" + entry.titleId;
            const std::string isoPath = "ux0:pspemu/ISO/" + entry.titleId + ".iso";
            const std::string csoPath = "ux0:pspemu/ISO/" + entry.titleId + ".cso";
            if (pathExists(pspDir)) { removeTreeRecursive(pspDir); removedAnything = true; }
            if (pathExists(isoPath)) { sceIoRemove(isoPath.c_str()); removedAnything = true; }
            if (pathExists(csoPath)) { sceIoRemove(csoPath.c_str()); removedAnything = true; }
        }
    }

    if (!entry.titleId.empty()) {
        const std::string appDir = "ux0:app/" + entry.titleId;
        bool promoterDeleted = false;

        if (pathExists(appDir)) {
            bool pafLoaded = false;
            bool promoterLoaded = false;

            if (sceSysmoduleIsLoadedInternal(SCE_SYSMODULE_INTERNAL_PAF) < 0) {
                int pafStatus = 0;
                SceSysmoduleOpt opt{};
                opt.result = &pafStatus;
                uint32_t argp[6] = {0x00100000u, 0xEA60u, 0x00040000u, 0u, 1u, 1u};
                int rPaf = sceSysmoduleLoadModuleInternalWithArg(
                    SCE_SYSMODULE_INTERNAL_PAF, sizeof(argp), argp, &opt);
                log_debug("APP", "uninstall PAF load -> 0x%08X (status=0x%08X)",
                          static_cast<unsigned>(rPaf), static_cast<unsigned>(pafStatus));
                if (rPaf >= 0) pafLoaded = true;
            }
            if (sceSysmoduleIsLoadedInternal(SCE_SYSMODULE_INTERNAL_PROMOTER_UTIL) < 0) {
                int rProm = sceSysmoduleLoadModuleInternal(SCE_SYSMODULE_INTERNAL_PROMOTER_UTIL);
                log_debug("APP", "uninstall PROMOTER_UTIL load -> 0x%08X", static_cast<unsigned>(rProm));
                if (rProm >= 0) promoterLoaded = true;
            }

            int rInit = scePromoterUtilityInit();
            log_debug("APP", "uninstall scePromoterUtilityInit -> 0x%08X", static_cast<unsigned>(rInit));
            if (rInit >= 0) {
                int res = scePromoterUtilityDeletePkg(entry.titleId.c_str());
                log_debug("APP", "scePromoterUtilityDeletePkg('%s') -> 0x%08X",
                          entry.titleId.c_str(), static_cast<unsigned>(res));
                if (res >= 0) {
                    int state = 1, polls = 0;
                    while (polls < 3000) {
                        state = 0;
                        if (scePromoterUtilityGetState(&state) < 0 || state == 0) break;
                        sceKernelDelayThread(15 * 1000);
                        ++polls;
                    }
                    int opRes = 0;
                    int rGet = scePromoterUtilityGetResult(&opRes);
                    log_debug("APP", "uninstall getResult('%s') -> 0x%08X opRes=0x%08X",
                              entry.titleId.c_str(), static_cast<unsigned>(rGet), static_cast<unsigned>(opRes));
                    if (opRes == 0 || !pathExists(appDir)) {
                        promoterDeleted = true;
                        removedAnything = true;
                    }
                }
                scePromoterUtilityExit();
            }

            if (promoterLoaded) sceSysmoduleUnloadModuleInternal(SCE_SYSMODULE_INTERNAL_PROMOTER_UTIL);
            if (pafLoaded) {
                SceSysmoduleOpt opt{};
                sceSysmoduleUnloadModuleInternalWithArg(SCE_SYSMODULE_INTERNAL_PAF, 0, nullptr, &opt);
            }

            // Fallback: delegate LiveArea bubble deletion to SceShell resident daemon (where PAF + PromoterUtil always work!)
            if (!promoterDeleted && isDaemonWatcherAlive()) {
                queue::QueueRecord urec;
                urec.taskId = "_uninstall_" + entry.titleId;
                urec.gameId = entry.id;
                urec.title = entry.title;
                urec.titleId = entry.titleId;
                urec.kind = "uninstall";
                urec.status = "queued";
                urec.statusText = "Desinstalando burbuja...";
                queue::writeRecordAtomic(urec);
                delegatedToDaemon = true;
                removedAnything = true;
                log_debug("APP", "Delegated LiveArea uninstall of '%s' to SceShell daemon", entry.titleId.c_str());
                // Wait up to 4.5s for SceShell daemon to delete bubble + ux0:app/<TITLE_ID>
                for (int w = 0; w < 30 && pathExists(appDir); ++w) {
                    sceKernelDelayThread(150 * 1000);
                }
                if (!pathExists(appDir)) {
                    promoterDeleted = true;
                }
            }
        }

        // Remove any residual traces in ux0:app (only if not waiting on daemon), patch, addcont, and license
        const std::string residualDirs[4] = {
            "ux0:app/" + entry.titleId,
            "ux0:patch/" + entry.titleId,
            "ux0:addcont/" + entry.titleId,
            "ux0:nonpdrm/license/app/" + entry.titleId
        };
        for (int idx = 0; idx < 4; ++idx) {
            if (idx == 0 && delegatedToDaemon && !promoterDeleted) continue;
            if (pathExists(residualDirs[idx])) {
                log_debug("APP", "Removing residual title dir '%s'", residualDirs[idx].c_str());
                removeTreeRecursive(residualDirs[idx]);
                removedAnything = true;
            }
        }
    }

    // Remove associated Port / Homebrew / Utility Data Files folder(s) under ux0:data/<folder>/
    // Strictly refuses root ux0:data/ and PSVitaHub's own folders!
    auto tryRemoveSafeDataDir = [&](std::string p) {
        while (!p.empty() && p.back() == '/') p.pop_back();
        if (p.rfind("ux0:data/", 0) != 0 || p.size() <= 10) return;
        std::string tail = p.substr(9);
        if (tail.empty() || tail.find("..") != std::string::npos) return;
        if (tail == "PSVitaHub" || tail == "psvitahub_vpk" || tail == "VitaShell" || tail == "vitadb") return;
        if (pathExists(p)) {
            log_debug("APP", "Removing Data Files directory '%s'", p.c_str());
            removeTreeRecursive(p);
            removedAnything = true;
        }
    };

    if (entry.platform == PlatformKind::Port ||
        entry.platform == PlatformKind::Homebrew ||
        entry.platform == PlatformKind::Utility) {
        if (!entry.dataExtractPath.empty()) {
            tryRemoveSafeDataDir(entry.dataExtractPath);
        }
        if (!entry.id.empty()) {
            tryRemoveSafeDataDir("ux0:data/" + entry.id);
            std::string compactId;
            for (char c : entry.id) {
                if (std::isalnum(static_cast<unsigned char>(c))) compactId.push_back(c);
            }
            if (!compactId.empty() && compactId != entry.id) {
                tryRemoveSafeDataDir("ux0:data/" + compactId);
            }
        }
        // Also match alphabetic Title ID stem (e.g. RECVX0001 -> ux0:data/recvx, GTASA0001 -> ux0:data/gtasa)
        if (!entry.titleId.empty()) {
            std::string stem;
            for (unsigned char ch : entry.titleId) {
                if (std::isalpha(ch)) stem.push_back(static_cast<char>(std::tolower(ch)));
                else break;
            }
            if (stem.size() >= 4 && stem != "pcsa" && stem != "pcsb" && stem != "pcsc" &&
                stem != "pcsd" && stem != "pcse" && stem != "pcsf" && stem != "pcsg" &&
                stem != "pcsh" && stem != "vita" && stem != "data") {
                tryRemoveSafeDataDir("ux0:data/" + stem);
                // Case-insensitive match against existing ux0:data/ subfolders
                SceUID dfd = sceIoDopen("ux0:data");
                if (dfd >= 0) {
                    std::vector<std::string> matches;
                    SceIoDirent de{};
                    while (sceIoDread(dfd, &de) > 0) {
                        if (de.d_name[0] == '.' || !SCE_S_ISDIR(de.d_stat.st_mode)) continue;
                        std::string low(de.d_name);
                        for (char& c : low) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                        if (low == stem) {
                            matches.push_back(std::string("ux0:data/") + de.d_name);
                        }
                    }
                    sceIoDclose(dfd);
                    for (const auto& m : matches) tryRemoveSafeDataDir(m);
                }
            }
        }
        // Clean up any stale queue JSON records for this uninstalled title
        const std::string qBase = queue::sanitizeId(entry.id);
        if (!qBase.empty()) {
            sceIoRemove((std::string(queue::kQueueDir) + "/" + qBase + ".json").c_str());
            sceIoRemove((std::string(queue::kQueueDir) + "/" + qBase + "_data.json").c_str());
        }
    }

    refreshInstalledCache();
    installedCacheVersion_.fetch_add(1);
    outMessage = removedAnything
        ? (std::string(I18n::tr("Desinstalado correctamente: ", "Uninstalled successfully: ")) + entry.title)
        : (std::string(I18n::tr("No se encontraron archivos instalados de ", "No installed files found for ")) + entry.title);
    return removedAnything;
}

int BgdlManager::workerThreadEntry(SceSize args, void* argp) {
    (void)args;
    if (!argp) return 0;
    auto* self = *static_cast<BgdlManager**>(argp);
    if (self) self->workerLoop();
    return 0;
}

void BgdlManager::pushAsyncNotification(const std::string& msg) {
    if (msg.empty()) return;
    VitaLockGuard lock(mutex_);
    if (asyncNotifications_.size() >= 8) asyncNotifications_.pop_front();
    asyncNotifications_.push_back(msg);
}

bool BgdlManager::popAsyncNotification(std::string& outMsg) {
    VitaLockGuard lock(mutex_);
    if (asyncNotifications_.empty()) return false;
    outMsg = std::move(asyncNotifications_.front());
    asyncNotifications_.pop_front();
    return true;
}

bool BgdlManager::popDownloadFailure(DownloadFailureInfo& outFailure) {
    VitaLockGuard lock(mutex_);
    if (asyncFailures_.empty()) return false;
    outFailure = std::move(asyncFailures_.front());
    asyncFailures_.pop_front();
    return true;
}

void BgdlManager::appendDownloadErrorLog(const std::string& title,
                                         const std::string& titleId,
                                         const std::string& url,
                                         long httpCode,
                                         const std::string& detail) {
    sceIoMkdir("ux0:data/PSVitaHub", 0777);
    SceUID fd = sceIoOpen("ux0:data/PSVitaHub/download_error.log",
                          SCE_O_WRONLY | SCE_O_CREAT | SCE_O_APPEND, 0666);
    if (fd >= 0) {
        char buf[1024];
        int n = sceClibSnprintf(buf, sizeof(buf),
                                "[%llu ms] title='%s' tid='%s' http=%ld detail='%s' url='%s'\n",
                                static_cast<unsigned long long>(sceKernelGetProcessTimeWide() / 1000ULL),
                                title.c_str(), titleId.c_str(), httpCode, detail.c_str(), url.c_str());
        if (n > 0) sceIoWrite(fd, buf, static_cast<SceSize>(n));
        sceIoClose(fd);
    }
}

bool BgdlManager::enqueueDownloadAsync(const CatalogEntry& entry, DownloadMode mode, std::string& outImmediateMsg) {
    if (entry.primaryUrl.empty() && entry.dataFilesUrl.empty()) {
        outImmediateMsg = I18n::tr("Pulsa START para sincronizar el catálogo", "Press START to sync the catalog");
        return false;
    }

    const StorageCheckResult sp = checkUx0SpaceForEntry(entry, mode);
    if (!sp.sufficient) {
        outImmediateMsg = std::string(I18n::tr("Espacio insuficiente en ux0: necesitas ",
                                               "Insufficient space on ux0: need ")) +
                          CatalogManager::formatBytes(sp.requiredBytes) +
                          I18n::tr(" y tienes ", " and have ") +
                          CatalogManager::formatBytes(sp.freeBytes);
        return false;
    }

    {
        VitaLockGuard lock(mutex_);
        for (const auto& t : managedTasks_) {
            if (t.id == entry.id && t.state != TaskState::Completed && t.state != TaskState::Failed) {
                outImmediateMsg = entry.title + I18n::tr(" ya está en cola", " is already queued");
                return false;
            }
        }
        DownloadTaskInfo placeholder;
        placeholder.id = entry.id;
        placeholder.taskId = queue::sanitizeId(entry.id);
        placeholder.title = entry.title;
        placeholder.titleId = entry.titleId;
        placeholder.platformTag = entry.platformTag();
        placeholder.sizeLabel = entry.sizeLabel;
        placeholder.state = TaskState::Queued;
        placeholder.isNativeBgdl = false;
        placeholder.progressPct = 0;
        placeholder.statusText = (entry.platform == PlatformKind::Plugin)
            ? I18n::tr("Descargando plugin en ur0:tai/...", "Downloading plugin to ur0:tai/...")
            : I18n::tr("En cola ✓", "Queued ✓");
        managedTasks_.insert(managedTasks_.begin(), placeholder);
        pendingEnqueueQueue_.push_back(InternalJob{entry, mode});
    }

    outImmediateMsg = (entry.platform == PlatformKind::Plugin)
        ? I18n::tr("Instalando plugin en ur0:tai/...", "Installing plugin to ur0:tai/...")
        : I18n::tr("En cola ✓", "Queued ✓");
    return true;
}

void BgdlManager::installPluginJob(const CatalogEntry& entry) {
    const std::string filename = entry.pluginFilename.empty() ? (entry.id + ".skprx") : entry.pluginFilename;
    const std::string section = entry.pluginSection.empty() ? "*KERNEL" : entry.pluginSection;
    const std::string tmpPath = std::string(kTempDir) + "/" + filename;

    updateTaskState(entry.id, TaskState::DownloadingCurl, 20,
                    I18n::tr("Descargando ", "Downloading ") + filename + "...");

    sceIoRemove(tmpPath.c_str());
    SceUID fd = sceIoOpen(tmpPath.c_str(), SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
    if (fd < 0) {
        updateTaskState(entry.id, TaskState::Failed, 0, I18n::tr("Error creando archivo temporal", "Failed to create temp file"));
        pushAsyncNotification(I18n::tr("Error instalando plugin: ", "Plugin install error: ") + filename);
        return;
    }

    struct PlugSink { SceUID fd; bool ok; } sink{fd, true};
    auto wr = +[](void* ptr, size_t sz, size_t nm, void* ud) -> size_t {
        auto* s = static_cast<PlugSink*>(ud);
        size_t tot = sz * nm;
        if (!s || s->fd < 0 || tot == 0) return 0;
        if (sceIoWrite(s->fd, ptr, static_cast<SceSize>(tot)) != static_cast<int>(tot)) {
            s->ok = false;
            return 0;
        }
        return tot;
    };

    CURL* curl = curl_easy_init();
    long httpCode = 0;
    CURLcode res = CURLE_FAILED_INIT;
    if (curl) {
        curl_easy_setopt(curl, CURLOPT_URL, entry.primaryUrl.c_str());
        curl_easy_setopt(curl, CURLOPT_USERAGENT, "PSVitaHub/2.0");
        curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
        curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 6L);
        curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
        curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 12L);
        curl_easy_setopt(curl, CURLOPT_TIMEOUT, 30L);
        curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 0L);
        curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 0L);
        curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, wr);
        curl_easy_setopt(curl, CURLOPT_WRITEDATA, &sink);
        res = curl_easy_perform(curl);
        curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &httpCode);
        curl_easy_cleanup(curl);
    }
    sceIoClose(fd);

    if (res != CURLE_OK || !sink.ok || httpCode < 200 || httpCode >= 300) {
        sceIoRemove(tmpPath.c_str());
        updateTaskState(entry.id, TaskState::Failed, 0, I18n::tr("Error descargando plugin", "Plugin download failed"));
        pushAsyncNotification(I18n::tr("No se pudo descargar ", "Failed to download ") + filename);
        return;
    }

    updateTaskState(entry.id, TaskState::InstallingLiveArea, 75,
                    I18n::tr("Registrando en config.txt...", "Registering in config.txt..."));

    PluginInstallResult pr = PluginInstaller::installDownloadedPlugin(tmpPath, filename, section);
    sceIoRemove(tmpPath.c_str());

    if (pr.ok) {
        refreshInstalledCache();
        installedCacheVersion_.fetch_add(1);
        updateTaskState(entry.id, TaskState::Completed, 100,
                        I18n::tr("Instalado en ur0:tai/ (reinicia Vita)", "Installed in ur0:tai/ (reboot Vita)"));
        pushAsyncNotification(pr.summary);
    } else {
        updateTaskState(entry.id, TaskState::Failed, 0, pr.errorMessage);
        pushAsyncNotification(pr.errorMessage);
    }
}

void BgdlManager::processAsyncEnqueueJob(const InternalJob& job) {
    if (job.entry.platform == PlatformKind::Plugin) {
        installPluginJob(job.entry);
        return;
    }

    // Remove the non-blocking Queued placeholder right before enqueueDownload() injects the live BGDL entry
    {
        VitaLockGuard lock(mutex_);
        for (auto it = managedTasks_.begin(); it != managedTasks_.end(); ) {
            if (it->id == job.entry.id && !it->isNativeBgdl && it->state == TaskState::Queued) {
                it = managedTasks_.erase(it);
            } else {
                ++it;
            }
        }
    }

    std::string toastMsg;
    if (!enqueueDownload(job.entry, job.mode, toastMsg)) {
        VitaLockGuard lock(mutex_);
        DownloadTaskInfo failInfo;
        failInfo.id = job.entry.id;
        failInfo.taskId = queue::sanitizeId(job.entry.id);
        failInfo.title = job.entry.title;
        failInfo.titleId = job.entry.titleId;
        failInfo.platformTag = job.entry.platformTag();
        failInfo.sizeLabel = job.entry.sizeLabel;
        failInfo.state = TaskState::Failed;
        failInfo.statusText = toastMsg;
        managedTasks_.insert(managedTasks_.begin(), failInfo);
        pushAsyncNotification(toastMsg);
    } else if (!toastMsg.empty()) {
        pushAsyncNotification(toastMsg);
    }
}

void BgdlManager::workerLoop() {
    int finalizeTick = 0;
    while (running_) {
        // 1) Drain non-blocking UI download & uninstall requests immediately (< 50 ms latency)
        while (running_) {
            CatalogEntry unEntry;
            bool hasUn = false;
            {
                VitaLockGuard lock(mutex_);
                if (!pendingUninstallQueue_.empty()) {
                    unEntry = std::move(pendingUninstallQueue_.front());
                    pendingUninstallQueue_.pop_front();
                    hasUn = true;
                }
            }
            if (hasUn) {
                std::string msg;
                uninstallTitle(unEntry, msg);
                pushAsyncNotification(msg);
                continue;
            }

            InternalJob job;
            bool hasJob = false;
            {
                VitaLockGuard lock(mutex_);
                if (!pendingEnqueueQueue_.empty()) {
                    job = std::move(pendingEnqueueQueue_.front());
                    pendingEnqueueQueue_.pop_front();
                    hasJob = true;
                }
            }
            if (!hasJob) break;
            processAsyncEnqueueJob(job);
        }

        // 2) Background BGDL & ux0: free-space polling (100% off the 60 FPS UI thread!)
        const bool forcedPoll = pollNow_.exchange(false, std::memory_order_relaxed);
        if (forcedPoll || ++finalizeTick >= 40) {
            finalizeTick = 0;
            pollNativeBgdlTasks();
            cachedUx0FreeBytes_.store(getUx0FreeBytes(), std::memory_order_relaxed);
            // Always run finalizeReadyBgdlTasks() so in-app 64-bit ZIP64 recovery handles
            // >2 GiB archives even before rebooting SceShell for a daemon plugin update!
            finalizeReadyBgdlTasks();
        }
        sceKernelDelayThread(50 * 1000);
    }
}

void BgdlManager::updateTaskState(const std::string& taskId, TaskState st, int pct,
                                  const std::string& statusText, const std::string& speedLabel) {
    VitaLockGuard lock(mutex_);
    for (auto& t : managedTasks_) {
        if (t.id == taskId || t.taskId == taskId) {
            t.state = st;
            t.progressPct = std::max(0, std::min(100, pct));
            t.statusText = statusText;
            if (!speedLabel.empty()) t.speedLabel = speedLabel;
            break;
        }
    }
}

bool BgdlManager::extractZipMinizip(const std::string& zipPath,
                                    const std::string& destDir,
                                    const std::string& taskId,
                                    const std::string& stageLabel,
                                    int basePct,
                                    int spanPct,
                                    std::string& outErr) {
    unzFile uf = vita_unzOpen64(zipPath.c_str());
    if (!uf) {
        outErr = "No se pudo abrir archivo ZIP/VPK (>2GB 64-bit)";
        return false;
    }

    unz_global_info64 gi{};
    if (unzGetGlobalInfo64(uf, &gi) != UNZ_OK) {
        unzClose(uf);
        outErr = "Cabecera ZIP corrupta";
        return false;
    }

    makeDirsRecursive(destDir);
    std::string base = destDir;
    if (!base.empty() && base.back() != '/' && base.back() != ':') base.push_back('/');

    std::vector<uint8_t> buf(64 * 1024);
    uint64_t entriesDone = 0;
    bool hadError = false;

    if (unzGoToFirstFile(uf) == UNZ_OK) {
        do {
            if (isTaskCancelled(taskId)) {
                outErr = "Cancelado por el usuario";
                unzClose(uf);
                return false;
            }
            sceKernelPowerTick(SCE_KERNEL_POWER_TICK_DISABLE_AUTO_SUSPEND);
            char nameBuf[512];
            unz_file_info64 fi{};
            if (unzGetCurrentFileInfo64(uf, &fi, nameBuf, sizeof(nameBuf) - 1, nullptr, 0, nullptr, 0) != UNZ_OK) {
                outErr = "Error leyendo entrada ZIP";
                hadError = true;
                break;
            }
            nameBuf[sizeof(nameBuf) - 1] = '\0';
            std::string entryName(nameBuf);
            for (char& ch : entryName) {
                if (ch == '\\') ch = '/';
            }
            while (entryName.size() >= 2 && entryName[0] == '.' && entryName[1] == '/') {
                entryName.erase(0, 2);
            }
            while (!entryName.empty() && entryName[0] == '/') {
                entryName.erase(0, 1);
            }

            // Prevent zip-slip directory traversal
            if (entryName.empty() || entryName.find("..") != std::string::npos) {
                continue;
            }

            const std::string fullPath = base + entryName;
            if (entryName.back() == '/') {
                makeDirsRecursive(fullPath);
            } else {
                auto slash = fullPath.find_last_of('/');
                if (slash != std::string::npos) {
                    makeDirsRecursive(fullPath.substr(0, slash));
                }
                if (unzOpenCurrentFile(uf) == UNZ_OK) {
                    SceUID outFd = sceIoOpen(fullPath.c_str(), SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
                    if (outFd >= 0) {
                        int bytesRead = 0;
                        while ((bytesRead = unzReadCurrentFile(uf, buf.data(), static_cast<unsigned>(buf.size()))) > 0) {
                            if (sceIoWrite(outFd, buf.data(), static_cast<SceSize>(bytesRead)) != bytesRead) {
                                outErr = "Error escribiendo en ux0: (¿sin espacio?)";
                                hadError = true;
                                break;
                            }
                        }
                        if (bytesRead < 0) {
                            outErr = "Error de descompresión ZIP";
                            hadError = true;
                        }
                        sceIoClose(outFd);
                    } else {
                        outErr = "No se pudo crear archivo en ux0:";
                        hadError = true;
                    }
                    unzCloseCurrentFile(uf);
                    if (hadError) break;
                }
            }

            ++entriesDone;
            if (gi.number_entry > 0 && (entriesDone % 8 == 0 || entriesDone == gi.number_entry)) {
                int pct = basePct + static_cast<int>((static_cast<double>(entriesDone) / static_cast<double>(gi.number_entry)) * spanPct);
                updateTaskState(taskId, TaskState::ExtractingData, pct, stageLabel);
            }
        } while (unzGoToNextFile(uf) == UNZ_OK);
    }

    unzClose(uf);
    return (entriesDone > 0 && !hadError);
}

bool BgdlManager::buildFakeHeadBin(const std::string& packageDir, std::string& outErr) {
    const std::string headPath = packageDir + "/sce_sys/package/head.bin";
    if (pathExists(headPath)) return true;

    const std::string sfoPath = packageDir + "/sce_sys/param.sfo";
    SceUID fd = sceIoOpen(sfoPath.c_str(), SCE_O_RDONLY, 0);
    if (fd < 0) {
        outErr = "param.sfo no encontrado en VPK";
        return false;
    }
    SceIoStat st{};
    sceIoGetstat(sfoPath.c_str(), &st);
    if (st.st_size < 0x14 || st.st_size > 512 * 1024) {
        sceIoClose(fd);
        outErr = "param.sfo inválido";
        return false;
    }
    std::vector<uint8_t> sfo(static_cast<size_t>(st.st_size));
    sceIoRead(fd, sfo.data(), static_cast<SceSize>(sfo.size()));
    sceIoClose(fd);

    std::string titleId, contentId;
    if (!readSfoString(sfo, "TITLE_ID", titleId) || titleId.size() != 9) {
        outErr = "TITLE_ID inválido en param.sfo";
        return false;
    }
    readSfoString(sfo, "CONTENT_ID", contentId);
    if (contentId.empty()) {
        contentId = "EP9000-" + titleId + "_00-0000000000000000";
    }

    std::vector<uint8_t> head(head_template::data, head_template::data + head_template::size);
    std::memset(&head[0x30], 0, 48);
    std::memcpy(&head[0x30], contentId.c_str(), std::min<size_t>(contentId.size(), 47));

    uint8_t hmac[16];
    const uint32_t headerLen = readBE32(&head[0xD0]);
    fpkgHmac(head.data(), headerLen, hmac);
    std::memcpy(&head[headerLen], hmac, 16);

    const uint32_t infoOffset = readBE32(&head[0x08]);
    const uint32_t infoLen = readBE32(&head[0x10]);
    const uint32_t infoHmacOffset = readBE32(&head[0xD4]);
    fpkgHmac(&head[infoOffset], infoLen - 64, hmac);
    std::memcpy(&head[infoHmacOffset], hmac, 16);

    const uint32_t wholeLen = readBE32(&head[0xE8]);
    fpkgHmac(head.data(), wholeLen, hmac);
    std::memcpy(&head[wholeLen], hmac, 16);

    if (!writeWholeFile(headPath, head.data(), head.size())) {
        outErr = "No se pudo escribir head.bin";
        return false;
    }
    return true;
}

bool BgdlManager::promoteVpkDirectory(const std::string& stagedDir, std::string& outErr) {
    bool pafLoaded = false;
    bool promoterLoaded = false;

    if (sceSysmoduleIsLoadedInternal(SCE_SYSMODULE_INTERNAL_PAF) < 0) {
        uint32_t ptr[0x100] = {0};
        ptr[0] = 0;
        ptr[1] = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(&ptr[0]));
        uint32_t argp[] = {0x400000u, 0xEA60u, 0x40000u, 0u, 0u};
        if (sceSysmoduleLoadModuleInternalWithArg(
                SCE_SYSMODULE_INTERNAL_PAF, sizeof(argp), argp,
                reinterpret_cast<SceSysmoduleOpt*>(ptr)) < 0) {
            outErr = "No se pudo cargar módulo interno PAF";
            return false;
        }
        pafLoaded = true;
    }

    if (sceSysmoduleIsLoadedInternal(SCE_SYSMODULE_INTERNAL_PROMOTER_UTIL) < 0) {
        if (sceSysmoduleLoadModuleInternal(SCE_SYSMODULE_INTERNAL_PROMOTER_UTIL) < 0) {
            outErr = "No se pudo cargar ScePromoterUtil";
            if (pafLoaded) {
                SceSysmoduleOpt opt{};
                sceSysmoduleUnloadModuleInternalWithArg(SCE_SYSMODULE_INTERNAL_PAF, 0, nullptr, &opt);
            }
            return false;
        }
        promoterLoaded = true;
    }

    bool ok = false;
    int rPromInit = scePromoterUtilityInit();
    log_debug("APP", "promoteVpkDirectory('%s'): scePromoterUtilityInit=0x%08X",
              stagedDir.c_str(), static_cast<unsigned>(rPromInit));
    if (rPromInit >= 0) {
        // Use PromotePkgWithRif (required for Vita livearea promotion with optional RIF)
        int res = scePromoterUtilityPromotePkgWithRif(stagedDir.c_str(), 1);
        log_debug("APP", "scePromoterUtilityPromotePkgWithRif=0x%08X", static_cast<unsigned>(res));
        if (res < 0) {
            res = scePromoterUtilityPromotePkg(stagedDir.c_str(), 0);
            log_debug("APP", "fallback scePromoterUtilityPromotePkg=0x%08X", static_cast<unsigned>(res));
        }
        if (res >= 0) {
            int state = 1;
            int polls = 0;
            while (polls < 6000) {
                state = 0;
                if (scePromoterUtilityGetState(&state) < 0 || state == 0) break;
                sceKernelDelayThread(15 * 1000);
                ++polls;
            }
            int opResult = 0;
            int rGetRes = scePromoterUtilityGetResult(&opResult);
            ok = !pathExists(stagedDir) || (opResult == 0);
            log_debug("APP", "promoteVpkDirectory done: polls=%d getRes=0x%08X opRes=0x%08X ok=%d",
                      polls, static_cast<unsigned>(rGetRes), static_cast<unsigned>(opResult), ok ? 1 : 0);
        } else {
            outErr = "scePromoterUtilityPromotePkgWithRif falló";
        }
        scePromoterUtilityExit();
    } else {
        outErr = "scePromoterUtilityInit falló";
    }

    if (promoterLoaded) {
        sceSysmoduleUnloadModuleInternal(SCE_SYSMODULE_INTERNAL_PROMOTER_UTIL);
    }
    if (pafLoaded) {
        SceSysmoduleOpt opt{};
        sceSysmoduleUnloadModuleInternalWithArg(SCE_SYSMODULE_INTERNAL_PAF, 0, nullptr, &opt);
    }
    return ok;
}

void BgdlManager::finalizeReadyBgdlTasks() {
    SceUID dfd = sceIoDopen(queue::kQueueDir);
    if (dfd < 0) return;

    std::vector<std::string> files;
    SceIoDirent ent{};
    while (sceIoDread(dfd, &ent) > 0) {
        if (ent.d_name[0] == '.' || SCE_S_ISDIR(ent.d_stat.st_mode)) continue;
        std::string fn(ent.d_name);
        if (fn.size() >= 6 && fn.compare(fn.size() - 5, 5, ".json") == 0) {
            files.push_back(std::string(queue::kQueueDir) + "/" + fn);
        }
    }
    sceIoDclose(dfd);

    for (const auto& qf : files) {
        if (!running_) break;
        queue::QueueRecord rec;
        if (!queue::readRecordFile(qf, rec)) continue;
        if (rec.status == "completed") continue;
        const bool isOld32BitZipFail = (rec.status == "failed" &&
                                        rec.kind == queue::kKindDataZip &&
                                        rec.statusText == "Error extrayendo Data Files" &&
                                        rec.totalBytes >= 2147483648ULL &&
                                        finalizeRetries_[rec.taskId] == 0);
        if (rec.status == "failed" && !isOld32BitZipFail) continue;
        // When the SceShell daemon is alive, only let the app step in for >2GB ZIP64 recovery
        if (isDaemonWatcherAlive() && !isOld32BitZipFail) continue;
        if (rec.kind != queue::kKindVpk && rec.kind != queue::kKindDataZip) continue;

        // 1) Check ux0:data/PSVitaHub/ready/<taskId>.bin (handed off by daemon ExportFile hook)
        std::string payloadPath = std::string(queue::kReadyDir) + "/" + rec.taskId + ".bin";
        bool ready = pathExists(payloadPath);

        // 2) Or check ux0:bgdl/t/<bgdlFolder>/ ONLY after download truly hit 100% AND ZIP EOCD is intact!
        if (!ready && !rec.bgdlFolder.empty() && rec.progressPct >= 100 && rec.totalBytes > 0) {
            const std::string dir = "ux0:bgdl/t/" + rec.bgdlFolder;
            SceUID bd = sceIoDopen(dir.c_str());
            if (bd >= 0) {
                SceIoDirent be{};
                SceOff bestSz = 0;
                std::string bestFile;
                while (sceIoDread(bd, &be) > 0) {
                    if (be.d_name[0] == '.' || SCE_S_ISDIR(be.d_stat.st_mode)) continue;
                    if (std::strcmp(be.d_name, "d0.pdb") == 0 || std::strcmp(be.d_name, "d1.pdb") == 0 ||
                        std::strcmp(be.d_name, "ICON0.PNG") == 0 || std::strcmp(be.d_name, "param.sfo") == 0) continue;
                    if (be.d_stat.st_size > bestSz) {
                        bestSz = be.d_stat.st_size;
                        bestFile = dir + "/" + be.d_name;
                    }
                }
                sceIoDclose(bd);
                if (!bestFile.empty() && static_cast<uint64_t>(bestSz) >= rec.totalBytes) {
                    // Verify ZIP End-Of-Central-Directory (PK\x05\x06) before attempting extraction
                    SceUID zfd = sceIoOpen(bestFile.c_str(), SCE_O_RDONLY, 0);
                    if (zfd >= 0) {
                        SceOff tailLen = (bestSz > 4096) ? 4096 : bestSz;
                        sceIoLseek(zfd, bestSz - tailLen, SCE_SEEK_SET);
                        std::vector<uint8_t> tail(static_cast<size_t>(tailLen));
                        int rd = sceIoRead(zfd, tail.data(), static_cast<SceSize>(tail.size()));
                        sceIoClose(zfd);
                        for (int i = rd - 22; i >= 0; --i) {
                            if (tail[i] == 0x50 && tail[i + 1] == 0x4B && tail[i + 2] == 0x05 && tail[i + 3] == 0x06) {
                                payloadPath = bestFile;
                                ready = true;
                                break;
                            }
                        }
                    }
                }
            }
        }

        if (!ready) continue;

        SceIoStat paySt{};
        if (sceIoGetstat(payloadPath.c_str(), &paySt) < 0 || paySt.st_size < 64) {
            continue;
        }
        int& tries = finalizeRetries_[rec.taskId];
        if (tries >= 3) {
            rec.status = "failed";
            rec.statusText = "Error: paquete BGDL ilegible o bloqueado";
            queue::writeRecordAtomic(rec);
            continue;
        }
        ++tries;

        log_debug("APP", "Finalizing completed BGDL payload id='%s' kind='%s' file='%s' (try=%d)",
                  rec.taskId.c_str(), rec.kind.c_str(), payloadPath.c_str(), tries);

        if (rec.kind == queue::kKindDataZip) {
            const std::string destDir = rec.extractPath.empty() ? ("ux0:data/" + rec.gameId + "/") : rec.extractPath;
            rec.status = "extracting";
            rec.statusText = "Extrayendo Data Files en " + destDir;
            queue::writeRecordAtomic(rec);
            std::string err;
            if (extractZipMinizip(payloadPath, destDir, rec.taskId, "Extrayendo Data Files...", 90, 10, err)) {
                sceIoRemove(payloadPath.c_str());
                rec.status = "completed";
                rec.progressPct = 100;
                rec.statusText = I18n::tr("Datos instalados y listos", "Data Files installed & ready");
                // Remove temporary ux0:bgdl/t/<id>/ folder immediately so Sony's residual "Abrir Fotos" (NPXS10004) vanishes!
                if (!rec.bgdlFolder.empty()) {
                    removeTreeRecursive("ux0:bgdl/t/" + rec.bgdlFolder);
                    rec.bgdlFolder.clear();
                }
                pushAsyncNotification(std::string(I18n::tr("Datos instalados: ", "Data installed: ")) +
                                      rec.title + I18n::tr(" listo para jugar", " ready to play"));
                log_debug("APP", "Post-BGDL Data Files extracted OK -> '%s' (bgdl Photos card cleaned, parentTid='%s')",
                          destDir.c_str(), rec.titleId.c_str());
            } else {
                rec.status = "failed";
                rec.statusText = "Error extrayendo Data Files: " + err;
                log_debug("APP", "Post-BGDL Data Files FAILED: %s", err.c_str());
            }
            queue::writeRecordAtomic(rec);
        } else if (rec.kind == queue::kKindVpk) {
            rec.status = "extracting";
            rec.statusText = "Extrayendo VPK...";
            queue::writeRecordAtomic(rec);
            removeTreeRecursive(kVpkStageDir);
            std::string err;
            if (!extractZipMinizip(payloadPath, kVpkStageDir, rec.taskId, "Extrayendo VPK...", 90, 5, err) ||
                !buildFakeHeadBin(kVpkStageDir, err)) {
                removeTreeRecursive(kVpkStageDir);
                rec.status = "failed";
                rec.statusText = "Error preparando VPK: " + err;
                queue::writeRecordAtomic(rec);
                continue;
            }
            // Extract authoritative TITLE_ID & CONTENT_ID from the VPK's param.sfo before promotion
            std::vector<uint8_t> sfoBytes;
            if (readWholeFileSmall(std::string(kVpkStageDir) + "/sce_sys/param.sfo", sfoBytes, 128 * 1024)) {
                std::string sfoTid, sfoCid;
                if (readSfoString(sfoBytes, "TITLE_ID", sfoTid) && isValidVitaTitleId(sfoTid)) {
                    rec.titleId = sfoTid;
                }
                if (readSfoString(sfoBytes, "CONTENT_ID", sfoCid) && !sfoCid.empty()) {
                    rec.contentId = sfoCid;
                }
            }
            rec.status = "installing";
            rec.statusText = "Instalando burbuja en LiveArea...";
            queue::writeRecordAtomic(rec);
            if (promoteVpkDirectory(kVpkStageDir, err)) {
                sceIoRemove(payloadPath.c_str());
                removeTreeRecursive(kVpkStageDir);
                rec.status = "completed";
                rec.progressPct = 100;
                rec.statusText = "Instalado en LiveArea";
                if (!rec.bgdlFolder.empty() && isValidVitaTitleId(rec.titleId)) {
                    patchBgdlPdbFiles(rec.bgdlFolder, rec.titleId, rec.contentId, true, false);
                }
                refreshInstalledCache();
                log_debug("APP", "Post-BGDL VPK promoted OK for '%s' (titleId='%s')",
                          rec.taskId.c_str(), rec.titleId.c_str());
            } else {
                removeTreeRecursive(kVpkStageDir);
                rec.status = "failed";
                rec.statusText = "Error Promoter: " + err;
                log_debug("APP", "Post-BGDL VPK promote FAILED: %s", err.c_str());
            }
            queue::writeRecordAtomic(rec);
        }
    }
}

bool BgdlManager::parseBgdlPdb(const std::string& pdbPath, DownloadTaskInfo& outTask) {
    SceUID fd = sceIoOpen(pdbPath.c_str(), SCE_O_RDONLY, 0);
    if (fd < 0) return false;

    SceIoStat st{};
    if (sceIoGetstat(pdbPath.c_str(), &st) < 0 || st.st_size < 16 || st.st_size > 64 * 1024) {
        sceIoClose(fd);
        return false;
    }

    std::vector<uint8_t> data(static_cast<size_t>(st.st_size));
    int rd = sceIoRead(fd, data.data(), static_cast<SceSize>(data.size()));
    sceIoClose(fd);
    if (rd < 16) return false;

    // Sony d0.pdb binary TLV record stream starts after 4-byte version header
    uint64_t totalSz = 0;
    uint64_t actualDl = 0;
    uint32_t bgdlStatus = 0;
    uint32_t bgdlPhase = 0;
    std::string fallbackFileName;
    size_t pos = 4;
    while (pos + 12 <= data.size()) {
        uint32_t key = readLE32(&data[pos]);
        uint32_t sz = readLE32(&data[pos + 4]);
        uint32_t cap = readLE32(&data[pos + 8]);
        pos += 12;
        if (cap > data.size() - pos || sz > cap) break;

        if (key == 0x68 && sz >= 4) {
            bgdlStatus = readLE32(&data[pos]);
        } else if (key == 0x6D && sz >= 4) {
            bgdlPhase = readLE32(&data[pos]);
        } else if (key == 0x69 && sz > 0) {
            size_t len = sz;
            while (len > 0 && data[pos + len - 1] == 0) --len;
            outTask.title.assign(reinterpret_cast<const char*>(&data[pos]), len);
        } else if (key == 0xCB && sz > 0) {
            size_t len = sz;
            while (len > 0 && data[pos + len - 1] == 0) --len;
            fallbackFileName.assign(reinterpret_cast<const char*>(&data[pos]), len);
        } else if (key == 0xCC && sz >= 9) {
            size_t len = sz;
            while (len > 0 && data[pos + len - 1] == 0) --len;
            outTask.titleId.assign(reinterpret_cast<const char*>(&data[pos]), len);
        } else if (key == 0xCE && sz >= 8) {
            std::memcpy(&totalSz, &data[pos], 8);
        } else if (key == 0xD0 && sz >= 8) {
            std::memcpy(&actualDl, &data[pos], 8);
        }
        pos += cap;
    }

    if (outTask.title.empty()) outTask.title = fallbackFileName;
    if (outTask.title.empty()) return false;
    outTask.totalBytes = totalSz;
    const bool isDone = (bgdlPhase == 3 || bgdlStatus == 3);
    outTask.downloadedBytes = (isDone && outTask.totalBytes > 0) ? outTask.totalBytes : actualDl;
    if (outTask.totalBytes > 0) {
        outTask.progressPct = static_cast<int>(
            std::min<uint64_t>(100, (outTask.downloadedBytes * 100ULL) / outTask.totalBytes));
        outTask.sizeLabel = CatalogManager::formatBytes(outTask.totalBytes);
    } else {
        outTask.progressPct = 0;
        outTask.sizeLabel = "BGDL";
    }
    outTask.isNativeBgdl = true;
    outTask.platformTag = "BGDL";
    if (isDone && outTask.totalBytes > 0) {
        outTask.state = TaskState::Completed;
        outTask.statusText = "Listo para instalar en LiveArea";
    } else {
        outTask.state = TaskState::DownloadingNativeBgdl;
        outTask.statusText = "Descargando en segundo plano (ux0:bgdl)";
    }
    return true;
}

void BgdlManager::loadQueueJsonTasks(std::vector<DownloadTaskInfo>& outTasks) {
    SceUID dfd = sceIoDopen(queue::kQueueDir);
    if (dfd < 0) return;

    SceIoDirent ent{};
    while (sceIoDread(dfd, &ent) > 0) {
        if (ent.d_name[0] == '.' || SCE_S_ISDIR(ent.d_stat.st_mode)) continue;
        std::string fn(ent.d_name);
        if (fn.size() < 6 || fn.compare(fn.size() - 5, 5, ".json") != 0) continue;

        queue::QueueRecord rec;
        if (!queue::readRecordFile(std::string(queue::kQueueDir) + "/" + fn, rec)) continue;

        DownloadTaskInfo info;
        info.id = rec.gameId.empty() ? rec.taskId : rec.gameId;
        info.taskId = rec.taskId;
        info.bgdlFolder = rec.bgdlFolder;
        info.title = rec.title;
        info.titleId = rec.titleId;
        info.platformTag = rec.platformTag;
        info.nativeBgdlId = rec.bgdlId;
        info.downloadedBytes = rec.downloadedBytes;
        info.totalBytes = rec.totalBytes;
        info.sizeLabel = (rec.totalBytes > 0) ? CatalogManager::formatBytes(rec.totalBytes) : "BGDL";
        info.progressPct = rec.progressPct;
        info.statusText = rec.statusText;
        info.isNativeBgdl = true;

        if (rec.speedBps > 0) {
            char spd[32];
            sceClibSnprintf(spd, sizeof(spd), "%.1f MB/s",
                            static_cast<double>(rec.speedBps) / (1024.0 * 1024.0));
            info.speedLabel = spd;
        }

        if (rec.status == "completed") info.state = TaskState::Completed;
        else if (rec.status == "failed") info.state = TaskState::Failed;
        else if (rec.status == "extracting") info.state = TaskState::ExtractingData;
        else if (rec.status == "installing") info.state = TaskState::InstallingLiveArea;
        else info.state = TaskState::DownloadingNativeBgdl;

        outTasks.push_back(std::move(info));
    }
    sceIoDclose(dfd);
}

void BgdlManager::pollNativeBgdlTasks() {
    std::vector<DownloadTaskInfo> scanned;
    // 1) Load atomic queue JSON records updated by ps5store_daemon.suprx (persists across restarts!)
    loadQueueJsonTasks(scanned);

    // 2) Scan raw ux0:bgdl/t/*/d0.pdb for live native BGDL byte progress
    SceUID dfd = sceIoDopen("ux0:bgdl/t");
    if (dfd >= 0) {
        SceIoDirent ent{};
        while (sceIoDread(dfd, &ent) > 0) {
            if (ent.d_name[0] == '.') continue;
            if (!SCE_S_ISDIR(ent.d_stat.st_mode)) continue;

            DownloadTaskInfo info;
            info.id = std::string("bgdl_") + ent.d_name;
            info.taskId = info.id;
            info.bgdlFolder = ent.d_name;
            info.nativeBgdlId = static_cast<uint32_t>(std::strtoul(ent.d_name, nullptr, 16));
            const std::string pdb = std::string("ux0:bgdl/t/") + ent.d_name + "/d0.pdb";
            if (parseBgdlPdb(pdb, info)) {
                bool merged = false;
                for (auto& q : scanned) {
                    if ((q.nativeBgdlId != 0 && q.nativeBgdlId == info.nativeBgdlId) || q.title == info.title) {
                        if (q.state == TaskState::DownloadingNativeBgdl && info.totalBytes > 0) {
                            q.downloadedBytes = info.downloadedBytes;
                            q.totalBytes = info.totalBytes;
                            q.progressPct = info.progressPct;
                            q.sizeLabel = info.sizeLabel;
                        }
                        merged = true;
                        break;
                    }
                }
                if (!merged) scanned.push_back(std::move(info));
            }
        }
        sceIoDclose(dfd);
    }

    bool completedNow = false;
    {
        VitaLockGuard lock(mutex_);
        for (auto& m : managedTasks_) {
            if (!m.isNativeBgdl) continue;
            bool stillPresent = false;
            for (const auto& s : scanned) {
                if ((m.nativeBgdlId != 0 && s.nativeBgdlId == m.nativeBgdlId) || s.id == m.id || s.title == m.title) {
                    if (m.state != TaskState::Completed && s.state == TaskState::Completed) {
                        completedNow = true;
                    }
                    m.downloadedBytes = s.downloadedBytes;
                    m.totalBytes = s.totalBytes;
                    m.progressPct = s.progressPct;
                    m.statusText = s.statusText;
                    m.speedLabel = s.speedLabel;
                    m.state = s.state;
                    stillPresent = true;
                    break;
                }
            }
            if (!stillPresent && m.state == TaskState::DownloadingNativeBgdl) {
                m.progressPct = 100;
                m.state = TaskState::Completed;
                m.statusText = "Completado en LiveArea";
                completedNow = true;
            }
        }
        nativeBgdlTasks_.swap(scanned);
    }
    if (completedNow) {
        refreshInstalledCache();
    }
}

std::vector<DownloadTaskInfo> BgdlManager::getTasksSnapshot() const {
    VitaLockGuard lock(mutex_);
    std::vector<DownloadTaskInfo> out = managedTasks_;
    for (const auto& nt : nativeBgdlTasks_) {
        bool dup = false;
        for (const auto& m : out) {
            if (m.isNativeBgdl && ((m.nativeBgdlId != 0 && m.nativeBgdlId == nt.nativeBgdlId) ||
                                   m.title == nt.title)) {
                dup = true;
                break;
            }
        }
        if (!dup) out.push_back(nt);
    }
    return out;
}

bool BgdlManager::findTaskForGame(const std::string& gameId, DownloadTaskInfo& out) const {
    VitaLockGuard lock(mutex_);
    for (const auto& t : managedTasks_) {
        if (t.id == gameId) {
            out = t;
            return true;
        }
    }
    return false;
}

bool BgdlManager::hasActiveDownloads() const {
    VitaLockGuard lock(mutex_);
    for (const auto& t : managedTasks_) {
        if (t.state != TaskState::Completed && t.state != TaskState::Failed) return true;
    }
    for (const auto& t : nativeBgdlTasks_) {
        if (t.state != TaskState::Completed && t.state != TaskState::Failed) return true;
    }
    return false;
}

float BgdlManager::overallActiveProgress() const {
    VitaLockGuard lock(mutex_);
    int count = 0;
    int sum = 0;
    for (const auto& t : managedTasks_) {
        if (t.state != TaskState::Completed && t.state != TaskState::Failed) {
            sum += t.progressPct;
            ++count;
        }
    }
    for (const auto& t : nativeBgdlTasks_) {
        if (t.state != TaskState::Completed && t.state != TaskState::Failed) {
            sum += t.progressPct;
            ++count;
        }
    }
    if (count == 0) return 0.0f;
    return static_cast<float>(sum) / static_cast<float>(count * 100);
}

} // namespace ps5
