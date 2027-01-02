#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace girishell {

enum class RecoveryState {
    Idle = 0,
    Prepared,
    SnapshotVerified,
    UpgradeStarted,
    PackageConfiguration,
    InitramfsRebuilt,
    BootloaderUpdated,
    FirstBootPending,
    HealthCheck,
    Success,
    Failure,
    RollbackPending,
    RollbackInProgress,
    RollbackVerification,
    RollbackPendingReboot,
    RollbackComplete,
    RecoveryRequired
};

enum class SnapshotBackendKind {
    BtrfsSubvolume = 0,
    Ext4OsArchive,
    Unsupported
};

struct RecoveryMetadata {
    int schemaVersion = 1;
    RecoveryState state = RecoveryState::Idle;
    std::string sourceCodename;
    std::string targetCodename;
    std::string sourceGiriVersion;
    std::string snapshotId;
    SnapshotBackendKind backend = SnapshotBackendKind::Unsupported;
    std::string snapshotPath;
    std::string snapshotManifestSha256;
    std::string createdUtc;
    std::string updatedUtc;
    int bootAttempts = 0;
    int maxBootAttempts = 3;
    std::string lastError;
    std::string rollbackReason;
    bool userDataProtected = true;
    std::string integritySha256;
    bool metadataValid = false;
};

struct SystemHealthReport {
    bool dpkgClean = true;
    bool kernelPresent = true;
    bool initramfsPresent = true;
    bool bootloaderConfigPresent = true;
    bool criticalServicesOk = true;
    bool sessionAvailable = true;
    std::vector<std::string> optionalAppFailures; // MUST NOT trigger rollback
    std::vector<std::string> criticalFailures;

    bool isHealthy() const noexcept {
        return dpkgClean && kernelPresent && initramfsPresent &&
               bootloaderConfigPresent && criticalServicesOk && sessionAvailable &&
               criticalFailures.empty();
    }
};

struct RollbackOpResult {
    bool ok = false;
    RecoveryState resultingState = RecoveryState::RecoveryRequired;
    std::size_t filesProcessed = 0;
    std::size_t userDataPathsSkipped = 0;
    std::string error;
};

struct RecoveryDecision {
    bool triggerRollback = false;
    bool enterRecoveryRequired = false;
    bool markSuccess = false;
    RecoveryState nextState = RecoveryState::Idle;
    std::string reason;
};

class OsRollbackManager {
public:
    static constexpr const char* kDefaultStateRelPath = "/var/lib/giri-update/recovery-state.json";
    static constexpr const char* kDefaultSnapshotRelDir = "/var/lib/giri-update/snapshots";
    static constexpr std::uint64_t kDefaultMinReserveMiB = 4096;

    static const char* stateName(RecoveryState st) noexcept;
    static bool parseState(const std::string& raw, RecoveryState& out) noexcept;
    static const char* backendName(SnapshotBackendKind kind) noexcept;
    static bool parseBackend(const std::string& raw, SnapshotBackendKind& out) noexcept;

    static SnapshotBackendKind probeFilesystemBackend(const std::string& fsType);
    static bool isRollbackSupportedForBackend(SnapshotBackendKind kind) noexcept;
    static bool isProtectedUserDataPath(const std::string& relPath);
    static bool evaluateSnapshotSpace(std::uint64_t freeMiB,
                                      std::uint64_t estimatedSnapshotMiB,
                                      std::uint64_t reserveMiB = kDefaultMinReserveMiB);

    static std::string computeIntegrityHash(const RecoveryMetadata& meta);
    static bool saveMetadataAtomic(const std::string& statePath, RecoveryMetadata meta, std::string& outError);
    static RecoveryMetadata loadMetadata(const std::string& statePath, bool& outCorrupt);

    // Real OS-only snapshot / verification / restore (strictly excludes /home and account DBs).
    static RollbackOpResult createOsSnapshot(const std::string& rootPrefix,
                                             const std::string& snapshotRoot,
                                             const std::string& snapshotId,
                                             SnapshotBackendKind backend,
                                             const std::string& sourceCodename,
                                             const std::string& targetCodename,
                                             RecoveryMetadata& outMeta,
                                             const std::vector<std::string>& osDirs = {"etc", "usr", "boot", "var/lib/dpkg"});

    static RollbackOpResult verifyOsSnapshot(const std::string& snapshotDir,
                                             const std::string& expectedManifestSha256);

    static RollbackOpResult restoreOsSnapshot(const std::string& rootPrefix,
                                              const RecoveryMetadata& meta);

    static RecoveryDecision evaluateRecoveryAction(const RecoveryMetadata& meta,
                                                   const SystemHealthReport& health);

    static std::size_t pruneOldSnapshots(const std::string& snapshotRoot,
                                         const std::string& activeSnapshotId,
                                         std::size_t keepNewest = 2);
};

} // namespace girishell
