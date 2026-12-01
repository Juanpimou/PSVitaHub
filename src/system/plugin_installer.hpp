#pragma once

#include <string>
#include <unordered_set>
#include <vector>

namespace ps5 {

enum class PluginCheckStatus : int {
    Missing = 0,
    AlreadyInstalled = 1,
    CoveredByAlternative = 2, // e.g., reF00D.skprx covers 0syscall6.skprx
    NeedsPathUpdate = 3       // e.g., ps5store_daemon.suprx present under an older path
};

struct PluginAuditItem {
    std::string displayName;     // e.g., "NoNpDrm (Licencias PKG)"
    std::string filename;        // e.g., "nonpdrm.skprx"
    std::string section;         // "*KERNEL" or "*main"
    std::string bundledSource;   // "app0:plugins/nonpdrm.skprx"
    std::string targetPath;      // "ur0:tai/nonpdrm.skprx"
    std::string matchedLine;     // Existing matching line in config.txt if found
    PluginCheckStatus status = PluginCheckStatus::Missing;
    bool bundledBinaryAvailable = false;
};

struct PluginAuditReport {
    std::string activeConfigPath; // "ux0:tai/config.txt" if present, else "ur0:tai/config.txt"
    std::string targetPluginDir;  // "ur0:tai" (or "ux0:tai" if active)
    bool usingUx0Tai = false;
    bool configFileExists = false;
    bool needsInstallOrUpdate = false;
    std::vector<PluginAuditItem> items;
};

struct PluginInstallResult {
    bool ok = false;
    bool rebootRequired = false;
    std::string backupPath;
    std::string summary;
    std::string errorMessage;
};

struct ConfiguredPluginEntry {
    std::string section;   // "*KERNEL", "*main", "*ALL", etc.
    std::string path;      // e.g. "ur0:tai/kubridge.skprx"
    std::string filename;  // e.g. "kubridge.skprx"
    bool enabled = true;   // false if commented out with '#'
    int lineIndex = -1;
};

struct ConfigBackupEntry {
    std::string filename;  // e.g. "config_20261201_193500.txt"
    std::string fullPath;  // e.g. "ux0:data/PSVitaHub/backups/config_20261201_193500.txt"
    std::string label;     // Human-readable date/time
    uint64_t sizeBytes = 0;
};

class PluginInstaller {
public:
    static PluginAuditReport auditSystem();
    static PluginInstallResult installMissingPlugins(const PluginAuditReport& report);
    static PluginInstallResult installDownloadedPlugin(const std::string& downloadedFilePath,
                                                       const std::string& filename,
                                                       const std::string& section);
    static bool isPluginInstalledOnDisk(const std::string& filename);
    static std::unordered_set<std::string> getActiveConfigPlugins();
    static bool isPluginActiveInSet(const std::unordered_set<std::string>& activeSet,
                                    const std::string& requiredFilename);

    // Full AutoPlugin-style taiHEN manager & config.txt backups
    static std::string getActiveConfigPath();
    static std::vector<ConfiguredPluginEntry> listConfiguredPlugins();
    static PluginInstallResult togglePluginAtLine(int lineIndex);
    static PluginInstallResult uninstallPluginAtLine(int lineIndex, bool deleteBinary = false);
    static PluginInstallResult createConfigBackup();
    static std::vector<ConfigBackupEntry> listConfigBackups();
    static PluginInstallResult restoreConfigBackup(const std::string& backupFullPath);

    static void requestSafeReboot();
};

} // namespace ps5
