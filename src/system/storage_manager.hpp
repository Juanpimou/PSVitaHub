#pragma once

#include "system/vita_mutex.hpp"
#include <psp2/kernel/threadmgr.h>
#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

namespace ps5 {

struct StorageItemEntry {
    std::string id;          // Title ID or filename
    std::string title;       // Display title (from param.sfo or filename)
    std::string category;    // "PS Vita", "PSP/PS1", "ROM"
    std::string path;        // Full path on ux0:
    uint64_t sizeBytes = 0;
    bool isAppBubble = false;
};

struct PartitionSpaceInfo {
    std::string mount;       // "ux0:", "ur0:", "uma0:"
    bool available = false;
    uint64_t totalBytes = 0;
    uint64_t freeBytes = 0;
    uint64_t usedBytes = 0;
};

struct StorageReport {
    bool scanning = false;
    bool ready = false;
    PartitionSpaceInfo ux0;
    PartitionSpaceInfo ur0;
    PartitionSpaceInfo uma0;

    // 5 PS5-style segmented categories on ux0:
    uint64_t vitaGamesBytes = 0;   // ux0:app/ + port ux0:data/
    uint64_t pspPs1Bytes = 0;      // ux0:pspemu/
    uint64_t romsEmusBytes = 0;    // ux0:data/ROMs/ + ux0:data/retroarch/
    uint64_t hubCacheBytes = 0;    // ux0:data/PSVitaHub/cache/ + catalogs/
    uint64_t junkTempBytes = 0;    // ux0:bgdl/t/ + ux0:ptmp/ + residual .vpk/.zip/.tmp/.bak

    std::vector<StorageItemEntry> largestItems; // Sorted descending by sizeBytes
};

class StorageManager {
public:
    StorageManager() = default;
    ~StorageManager();

    void startScanAsync();
    void shutdown();

    StorageReport snapshot() const;

    // Cleaning actions (return bytes freed)
    uint64_t cleanJunkAndTemps(std::string& outSummary);
    uint64_t clearCoverCache(std::string& outSummary);
    bool deleteItem(const StorageItemEntry& item, std::string& outSummary);

private:
    static int scanThreadEntry(SceSize args, void* argp);
    void runScan();

    static PartitionSpaceInfo queryPartition(const char* mount);
    static uint64_t computeDirSize(const std::string& path, int maxDepth = 4);
    static void removeTree(const std::string& path, int depth = 0);
    static std::string readSfoTitle(const std::string& sfoPath);

    mutable VitaMutex mutex_;
    StorageReport report_;
    SceUID threadId_ = -1;
    std::atomic<bool> scanning_{false};
    std::atomic<bool> stopRequested_{false};
};

} // namespace ps5
