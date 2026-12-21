#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace girishell {

struct OsReleaseInfo {
    std::string name = "Giri OS";
    std::string version = "0.1 Genesis";
    std::string id = "girios";
    std::string idLike = "debian";
    std::string versionId = "0.1";
    std::string debianCodename = "bookworm";
};

struct AptSourceEntry {
    std::string file;
    int line = 0;
    std::string entry;
};

struct AptSourcesAudit {
    std::vector<std::string> filesChecked;
    std::vector<AptSourceEntry> sources;
    bool officialDebianActive = false;
    bool customGiriActive = false;
    std::string summary;
};

struct KeyringEntry {
    std::string path;
    std::string name;
    std::uint64_t sizeBytes = 0;
};

struct DiskSpaceStatus {
    bool checked = false;
    bool sufficient = false;
    std::uint64_t freeMiB = 0;
    std::uint64_t totalMiB = 0;
    std::string message;
};

struct UpdateHistory {
    std::string osName = "Giri OS";
    std::string version = "0.1 Genesis";
    std::string lastCheckedUtc;
    std::string lastResult;
    int upgradableCount = 0;
};

class UpdateOperationLock {
public:
    explicit UpdateOperationLock(std::string lockPath);
    ~UpdateOperationLock();

    UpdateOperationLock(const UpdateOperationLock&) = delete;
    UpdateOperationLock& operator=(const UpdateOperationLock&) = delete;
    UpdateOperationLock(UpdateOperationLock&&) = delete;
    UpdateOperationLock& operator=(UpdateOperationLock&&) = delete;

    bool acquire();
    void release();
    bool isHeld() const noexcept { return m_held; }

private:
    std::string m_lockPath;
    int m_fd = -1;
    bool m_held = false;
};

class UpdateClient {
public:
    static constexpr std::uint64_t kMinFreeSpaceMiB = 2048;

    explicit UpdateClient(std::string rootPrefix = "", std::string historyPath = "");

    OsReleaseInfo readOsRelease() const;
    AptSourcesAudit inspectAptSources() const;
    std::vector<KeyringEntry> inspectKeyrings() const;
    DiskSpaceStatus checkDiskSpace(const std::string& targetPath = "/") const;
    bool isRebootRequired() const;

    // Security policy: reject any attempt to bypass APT signature/TLS verification.
    static bool areAptArgsSafe(const std::vector<std::string>& args);
    static int countUpgradableLines(const std::string& aptSimulateStdout);

    UpdateHistory loadHistory() const;
    bool saveHistoryAtomic(const UpdateHistory& history) const;

    const std::string& rootPrefix() const noexcept { return m_rootPrefix; }
    const std::string& historyPath() const noexcept { return m_historyPath; }

private:
    std::string m_rootPrefix;
    std::string m_historyPath;
    std::string prefixedPath(const char* absPath) const;
};

} // namespace girishell
