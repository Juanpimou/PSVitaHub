#include "system/storage_manager.hpp"
#include "net/catalog_manager.hpp"
#include "system/i18n.hpp"

#include <psp2/io/devctl.h>
#include <psp2/io/dirent.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/clib.h>

#include <algorithm>
#include <cctype>
#include <cstring>

namespace ps5 {

namespace {

std::string toLowerStr(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (unsigned char c : s) out.push_back(static_cast<char>(std::tolower(c)));
    return out;
}

bool endsWithCi(const std::string& s, const char* suf) {
    std::string low = toLowerStr(s);
    std::string slow = toLowerStr(suf);
    if (low.size() < slow.size()) return false;
    return low.compare(low.size() - slow.size(), slow.size(), slow) == 0;
}

uint32_t rdLe32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) |
           (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}

uint16_t rdLe16(const uint8_t* p) {
    return static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8);
}

} // namespace

StorageManager::~StorageManager() {
    shutdown();
}

void StorageManager::shutdown() {
    stopRequested_ = true;
    if (threadId_ >= 0) {
        SceUInt timeout = 1500000;
        sceKernelWaitThreadEnd(threadId_, nullptr, &timeout);
        sceKernelDeleteThread(threadId_);
        threadId_ = -1;
    }
    scanning_ = false;
}

void StorageManager::startScanAsync() {
    if (scanning_.load()) return;
    if (threadId_ >= 0) {
        sceKernelDeleteThread(threadId_);
        threadId_ = -1;
    }
    stopRequested_ = false;
    scanning_ = true;
    {
        VitaLockGuard lock(mutex_);
        report_.scanning = true;
    }
    threadId_ = sceKernelCreateThread("VitaHubStor", scanThreadEntry, 0x10000100, 0x10000, 0, 0, nullptr);
    if (threadId_ >= 0) {
        StorageManager* self = this;
        sceKernelStartThread(threadId_, sizeof(self), &self);
    } else {
        scanning_ = false;
    }
}

StorageReport StorageManager::snapshot() const {
    VitaLockGuard lock(mutex_);
    return report_;
}

PartitionSpaceInfo StorageManager::queryPartition(const char* mount) {
    PartitionSpaceInfo info;
    info.mount = mount;
    SceIoDevInfo devInfo{};
    sceClibMemset(&devInfo, 0, sizeof(devInfo));
    if (sceIoDevctl(mount, 0x3001, nullptr, 0, &devInfo, sizeof(devInfo)) >= 0 && devInfo.max_size > 0) {
        info.available = true;
        info.totalBytes = static_cast<uint64_t>(devInfo.max_size);
        info.freeBytes = static_cast<uint64_t>(devInfo.free_size);
        info.usedBytes = (info.totalBytes >= info.freeBytes) ? (info.totalBytes - info.freeBytes) : 0;
    }
    return info;
}

uint64_t StorageManager::computeDirSize(const std::string& path, int maxDepth) {
    if (maxDepth < 0) return 0;
    SceIoStat st{};
    if (sceIoGetstat(path.c_str(), &st) < 0) return 0;
    if (!SCE_S_ISDIR(st.st_mode)) {
        return st.st_size > 0 ? static_cast<uint64_t>(st.st_size) : 0ULL;
    }
    SceUID dfd = sceIoDopen(path.c_str());
    if (dfd < 0) return 0;
    uint64_t total = 0;
    SceIoDirent ent{};
    while (sceIoDread(dfd, &ent) > 0) {
        if (ent.d_name[0] == '.') continue;
        if (SCE_S_ISDIR(ent.d_stat.st_mode)) {
            if (maxDepth > 0) {
                total += computeDirSize(path + "/" + ent.d_name, maxDepth - 1);
            }
        } else if (ent.d_stat.st_size > 0) {
            total += static_cast<uint64_t>(ent.d_stat.st_size);
        }
    }
    sceIoDclose(dfd);
    return total;
}

void StorageManager::removeTree(const std::string& path, int depth) {
    if (depth > 8) return;
    SceIoStat st{};
    if (sceIoGetstat(path.c_str(), &st) < 0) return;
    if (!SCE_S_ISDIR(st.st_mode)) {
        sceIoRemove(path.c_str());
        return;
    }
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
    for (const auto& ch : children) {
        removeTree(ch, depth + 1);
    }
    sceIoRmdir(path.c_str());
}

std::string StorageManager::readSfoTitle(const std::string& sfoPath) {
    SceUID fd = sceIoOpen(sfoPath.c_str(), SCE_O_RDONLY, 0);
    if (fd < 0) return {};
    uint8_t buf[8192];
    int n = sceIoRead(fd, buf, sizeof(buf));
    sceIoClose(fd);
    if (n < 0x14 || std::memcmp(buf, "\0PSF", 4) != 0) return {};
    uint32_t keyOff = rdLe32(&buf[8]);
    uint32_t dataOff = rdLe32(&buf[12]);
    uint32_t count = rdLe32(&buf[16]);
    for (uint32_t i = 0; i < count && (0x14u + i * 16u + 16u) <= static_cast<uint32_t>(n); ++i) {
        size_t e = 0x14u + i * 16u;
        uint16_t k = rdLe16(&buf[e]);
        uint32_t dlen = rdLe32(&buf[e + 4]);
        uint32_t doff = rdLe32(&buf[e + 12]);
        if (keyOff + k >= static_cast<uint32_t>(n) || dataOff + doff >= static_cast<uint32_t>(n) ||
            dlen > static_cast<uint32_t>(n) - (dataOff + doff)) continue;
        const char* kn = reinterpret_cast<const char*>(&buf[keyOff + k]);
        if (std::strcmp(kn, "TITLE") == 0 || std::strcmp(kn, "STITLE") == 0) {
            std::string t(reinterpret_cast<const char*>(&buf[dataOff + doff]), dlen);
            while (!t.empty() && (t.back() == '\0' || t.back() == '\n' || t.back() == '\r')) t.pop_back();
            for (char& ch : t) if (ch == '\n' || ch == '\r') ch = ' ';
            if (!t.empty()) return t;
        }
    }
    return {};
}

int StorageManager::scanThreadEntry(SceSize args, void* argp) {
    (void)args;
    StorageManager* self = argp ? *static_cast<StorageManager**>(argp) : nullptr;
    if (self) self->runScan();
    sceKernelExitThread(0);
    return 0;
}

void StorageManager::runScan() {
    StorageReport r;
    r.scanning = true;
    r.ux0 = queryPartition("ux0:");
    r.ur0 = queryPartition("ur0:");
    r.uma0 = queryPartition("uma0:");

    // 1) Scan ux0:app/ (PS Vita Games, Ports & Homebrew)
    {
        SceUID dfd = sceIoDopen("ux0:app");
        if (dfd >= 0) {
            SceIoDirent ent{};
            while (!stopRequested_ && sceIoDread(dfd, &ent) > 0) {
                if (ent.d_name[0] == '.' || !SCE_S_ISDIR(ent.d_stat.st_mode)) continue;
                std::string tid(ent.d_name);
                std::string full = "ux0:app/" + tid;
                uint64_t sz = computeDirSize(full, 3);
                r.vitaGamesBytes += sz;
                if (tid != "PSVITAHUB") {
                    StorageItemEntry it;
                    it.id = tid;
                    it.title = readSfoTitle(full + "/sce_sys/param.sfo");
                    if (it.title.empty()) it.title = tid;
                    it.category = "PS Vita";
                    it.path = full;
                    it.sizeBytes = sz;
                    it.isAppBubble = true;
                    r.largestItems.push_back(std::move(it));
                }
            }
            sceIoDclose(dfd);
        }
    }

    // 2) Scan ux0:pspemu/ (PSP & PS1)
    r.pspPs1Bytes = computeDirSize("ux0:pspemu", 3);
    {
        SceUID dfd = sceIoDopen("ux0:pspemu/ISO");
        if (dfd >= 0) {
            SceIoDirent ent{};
            while (!stopRequested_ && sceIoDread(dfd, &ent) > 0) {
                if (ent.d_name[0] == '.' || SCE_S_ISDIR(ent.d_stat.st_mode)) continue;
                if (ent.d_stat.st_size > 0) {
                    StorageItemEntry it;
                    it.id = ent.d_name;
                    it.title = ent.d_name;
                    it.category = "PSP/PS1";
                    it.path = std::string("ux0:pspemu/ISO/") + ent.d_name;
                    it.sizeBytes = static_cast<uint64_t>(ent.d_stat.st_size);
                    it.isAppBubble = false;
                    r.largestItems.push_back(std::move(it));
                }
            }
            sceIoDclose(dfd);
        }
    }

    // 3) Scan ROMs & Emulators
    r.romsEmusBytes = computeDirSize("ux0:data/ROMs", 3) + computeDirSize("ux0:data/retroarch", 2);
    {
        SceUID dfd = sceIoDopen("ux0:data/ROMs");
        if (dfd >= 0) {
            SceIoDirent ent{};
            while (!stopRequested_ && sceIoDread(dfd, &ent) > 0) {
                if (ent.d_name[0] == '.') continue;
                std::string sub = std::string("ux0:data/ROMs/") + ent.d_name;
                uint64_t sz = computeDirSize(sub, 2);
                if (sz > 0) {
                    StorageItemEntry it;
                    it.id = ent.d_name;
                    it.title = std::string("ROMs ") + ent.d_name;
                    it.category = "ROM";
                    it.path = sub;
                    it.sizeBytes = sz;
                    it.isAppBubble = false;
                    r.largestItems.push_back(std::move(it));
                }
            }
            sceIoDclose(dfd);
        }
    }

    // 4) Scan PS Vita Hub Cache
    r.hubCacheBytes = computeDirSize("ux0:data/PSVitaHub/cache", 2) +
                      computeDirSize("ux0:data/PSVitaHub/catalogs", 1) +
                      computeDirSize("ux0:data/PSVitaHub/reviews_cache", 1);

    // 5) Scan Junk & Temporary Files + Port Data in ux0:data/
    r.junkTempBytes += computeDirSize("ux0:ptmp", 2);
    r.junkTempBytes += computeDirSize("ux0:bgdl/t", 2);
    r.junkTempBytes += computeDirSize("ux0:data/psvitahub_vpk", 3);
    {
        SceUID dfd = sceIoDopen("ux0:data");
        if (dfd >= 0) {
            SceIoDirent ent{};
            while (!stopRequested_ && sceIoDread(dfd, &ent) > 0) {
                if (ent.d_name[0] == '.') continue;
                std::string name(ent.d_name);
                std::string low = toLowerStr(name);
                std::string full = "ux0:data/" + name;
                if (!SCE_S_ISDIR(ent.d_stat.st_mode)) {
                    if (endsWithCi(name, ".vpk") || endsWithCi(name, ".zip") ||
                        endsWithCi(name, ".tmp") || endsWithCi(name, ".bak")) {
                        if (ent.d_stat.st_size > 0) {
                            r.junkTempBytes += static_cast<uint64_t>(ent.d_stat.st_size);
                        }
                    }
                } else if (low != "psvitahub" && low != "roms" && low != "retroarch" && low != "psvitahub_vpk") {
                    uint64_t sz = computeDirSize(full, 2);
                    r.vitaGamesBytes += sz;
                    if (sz >= 5 * 1024 * 1024) {
                        StorageItemEntry it;
                        it.id = name;
                        it.title = std::string("Data: ") + name;
                        it.category = "PS Vita";
                        it.path = full;
                        it.sizeBytes = sz;
                        it.isAppBubble = false;
                        r.largestItems.push_back(std::move(it));
                    }
                }
            }
            sceIoDclose(dfd);
        }
    }

    std::sort(r.largestItems.begin(), r.largestItems.end(),
              [](const StorageItemEntry& a, const StorageItemEntry& b) {
                  return a.sizeBytes > b.sizeBytes;
              });
    if (r.largestItems.size() > 60) r.largestItems.resize(60);

    r.scanning = false;
    r.ready = true;
    {
        VitaLockGuard lock(mutex_);
        report_ = std::move(r);
    }
    scanning_ = false;
}

uint64_t StorageManager::cleanJunkAndTemps(std::string& outSummary) {
    uint64_t freed = 0;

    auto cleanDirContents = [&](const std::string& dir) {
        SceUID dfd = sceIoDopen(dir.c_str());
        if (dfd < 0) return;
        std::vector<std::string> targets;
        SceIoDirent ent{};
        while (sceIoDread(dfd, &ent) > 0) {
            if (std::strcmp(ent.d_name, ".") == 0 || std::strcmp(ent.d_name, "..") == 0) continue;
            targets.push_back(dir + "/" + ent.d_name);
        }
        sceIoDclose(dfd);
        for (const auto& t : targets) {
            freed += computeDirSize(t, 3);
            removeTree(t, 0);
        }
    };

    cleanDirContents("ux0:ptmp");
    cleanDirContents("ux0:bgdl/t");
    if (computeDirSize("ux0:data/psvitahub_vpk", 3) > 0) {
        freed += computeDirSize("ux0:data/psvitahub_vpk", 3);
        removeTree("ux0:data/psvitahub_vpk", 0);
    }

    // Residual installers (.vpk, .zip, .tmp, .bak) in ux0:data/
    {
        SceUID dfd = sceIoDopen("ux0:data");
        if (dfd >= 0) {
            std::vector<std::pair<std::string, uint64_t>> files;
            SceIoDirent ent{};
            while (sceIoDread(dfd, &ent) > 0) {
                if (ent.d_name[0] == '.' || SCE_S_ISDIR(ent.d_stat.st_mode)) continue;
                std::string name(ent.d_name);
                if (endsWithCi(name, ".vpk") || endsWithCi(name, ".zip") ||
                    endsWithCi(name, ".tmp") || endsWithCi(name, ".bak")) {
                    files.push_back({"ux0:data/" + name,
                                     ent.d_stat.st_size > 0 ? static_cast<uint64_t>(ent.d_stat.st_size) : 0ULL});
                }
            }
            sceIoDclose(dfd);
            for (const auto& f : files) {
                if (sceIoRemove(f.first.c_str()) >= 0) freed += f.second;
            }
        }
    }

    sceIoSync("ux0:", 0);
    outSummary = std::string(I18n::tr("Espacio recuperado: ", "Space freed: ")) +
                 CatalogManager::formatBytes(freed);
    return freed;
}

uint64_t StorageManager::clearCoverCache(std::string& outSummary) {
    uint64_t freed = computeDirSize("ux0:data/PSVitaHub/cache", 2);
    SceUID dfd = sceIoDopen("ux0:data/PSVitaHub/cache");
    if (dfd >= 0) {
        std::vector<std::string> files;
        SceIoDirent ent{};
        while (sceIoDread(dfd, &ent) > 0) {
            if (ent.d_name[0] == '.') continue;
            files.push_back(std::string("ux0:data/PSVitaHub/cache/") + ent.d_name);
        }
        sceIoDclose(dfd);
        for (const auto& f : files) removeTree(f, 0);
    }
    sceIoSync("ux0:", 0);
    outSummary = std::string(I18n::tr("Caché vaciada: ", "Cache cleared: ")) +
                 CatalogManager::formatBytes(freed);
    return freed;
}

bool StorageManager::deleteItem(const StorageItemEntry& item, std::string& outSummary) {
    if (item.path.empty() || item.id == "PSVITAHUB") return false;
    removeTree(item.path, 0);
    sceIoSync("ux0:", 0);
    outSummary = item.title + " (" + CatalogManager::formatBytes(item.sizeBytes) + ") " +
                 I18n::tr("eliminado", "deleted");
    return true;
}

} // namespace ps5
