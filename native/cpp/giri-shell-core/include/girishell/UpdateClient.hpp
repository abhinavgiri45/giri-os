#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace girishell {

enum class UpdateChannel {
    Stable = 0,
    Beta = 1,
    Nightly = 2
};

enum class UpdateCategory {
    System = 0,
    Security = 1,
    Application = 2
};

struct CategorizedUpdateItem {
    std::string packageName;
    std::string rawLine;
    UpdateCategory category{UpdateCategory::System};
};

struct MajorUpgradeReadiness {
    bool ready{false};
    std::string targetCodename;
    std::uint64_t requiredFreeMiB{8192};
    std::uint64_t actualFreeMiB{0};
    std::string summary;
};

// Replaceable repository/storage backend abstraction.
// Cloudflare R2 remains the planned remote metadata backend subject to
// zero-unapproved-billing; this build ships only LocalAptReadOnlyBackend.
class IUpdateBackend {
public:
    virtual ~IUpdateBackend() = default;
    virtual std::string backendId() const = 0;
    virtual bool supportsRemoteFetch() const noexcept = 0;
    virtual bool isCloudBillingRequired() const noexcept = 0;
};

class LocalAptReadOnlyBackend final : public IUpdateBackend {
public:
    std::string backendId() const override { return "local-apt-readonly"; }
    bool supportsRemoteFetch() const noexcept override { return false; }
    bool isCloudBillingRequired() const noexcept override { return false; }
};

struct OsReleaseInfo {
    std::string name = "Giri OS";
    std::string version = "0.1.0-beta.1";
    std::string id = "girios";
    std::string idLike = "debian";
    std::string versionId = "0.1.0-beta.1";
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
    std::string version = "0.1.0-beta.1";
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
    static constexpr std::uint64_t kMinMajorUpgradeFreeSpaceMiB = 8192;

    explicit UpdateClient(std::string rootPrefix = "", std::string historyPath = "");

    OsReleaseInfo readOsRelease() const;
    AptSourcesAudit inspectAptSources() const;
    std::vector<KeyringEntry> inspectKeyrings() const;
    DiskSpaceStatus checkDiskSpace(const std::string& targetPath = "/") const;
    bool isRebootRequired() const;
    bool isPolkitPolicyInstalled() const;

    static const char* channelName(UpdateChannel ch) noexcept;
    static bool parseChannel(const std::string& name, UpdateChannel& out) noexcept;
    static const char* categoryName(UpdateCategory cat) noexcept;
    static UpdateCategory categorizePackageUpdate(const std::string& pkgName, const std::string& originInfo);
    static std::vector<CategorizedUpdateItem> parseCategorizedSimulation(const std::string& aptSimulateStdout);
    static MajorUpgradeReadiness evaluateMajorUpgradeReadiness(
        const std::string& targetCodename,
        std::uint64_t freeMiB,
        bool lockHeld,
        bool homeBackupConfirmed
    );
    static std::unique_ptr<IUpdateBackend> createDefaultBackend();

    UpdateChannel loadChannelConfig(const std::string& path = "") const;
    bool saveChannelConfigAtomic(UpdateChannel ch, const std::string& path = "") const;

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
