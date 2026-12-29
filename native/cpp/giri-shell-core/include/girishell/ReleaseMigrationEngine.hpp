#pragma once

#include "girishell/UpdateClient.hpp"

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace girishell {

enum class MigrationLifecycle {
    Detected = 0,
    CompatibilityCheck,
    Available,
    Approved,
    Preparing,
    Upgrading,
    Verifying,
    Complete,
    Failed,
    Recovering,
    RolledBack,
    Blocked
};

enum class ReleaseSupportStatus {
    CurrentStable = 0,
    Supported,
    TestingPendingValidation,
    Deprecated,
    Unsupported,
    UnreleasedUnknown
};

struct DebianReleaseInfo {
    std::string id;                              // e.g. "debian-12"
    std::string codename;                        // e.g. "bookworm"
    std::string version;                         // e.g. "12"
    std::string giriCompatVersion;               // e.g. "0.1"
    std::vector<std::string> supportedSources;   // codenames allowed as upgrade source
    std::vector<std::string> supportedTargets;   // codenames allowed as direct target
    std::vector<std::string> requiredIntermediates;
    std::uint64_t minFreeMiB = 8192;
    std::string minKernelVersion;                // e.g. "6.1"
    std::string bootRequirements;                // e.g. "UEFI or BIOS GRUB2 + initramfs"
    std::vector<std::string> supportedArches;    // e.g. {"amd64"}
    std::string requiredAdapterId;               // e.g. "bookworm-to-trixie"
    std::vector<std::string> knownBlockers;
    std::string validationStatus;                // honest: never claim unvalidated as validated
    ReleaseSupportStatus supportStatus = ReleaseSupportStatus::UnreleasedUnknown;
};

struct DetectedOsRelease {
    std::string id;
    std::string name;
    std::string version;
    std::string versionId;
    std::string debianCodename;
    std::string arch;
    bool valid = false;
};

struct PreflightSnapshot {
    std::string cpuArch = "amd64";
    std::uint64_t freeMiB = 0;
    std::uint64_t snapshotReserveMiB = 4096;
    bool dpkgClean = true;
    bool aptLockClear = true;
    bool snapshotBackendReady = false;
    bool keyringsPresent = true;
    bool bootPartitionHealthy = true;
    bool userBackupConfirmed = false;
    std::vector<std::string> heldPackages;
    std::vector<std::string> brokenPackages;
    std::vector<std::string> configuredAptLines;
    std::vector<std::string> installedPackages;
};

struct SourceTransitionResult {
    bool ok = false;
    std::vector<std::string> transformedLines;
    std::vector<std::string> rejectedLines;
    std::vector<std::string> thirdPartyWarnings;
    std::string error;
};

struct MigrationPlan {
    bool ok = false;
    bool installable = false;
    std::string sourceCodename;
    std::string targetCodename;
    std::string adapterId;
    std::vector<std::string> migrationPath;
    std::vector<std::string> steps;
    std::vector<std::string> warnings;
    std::vector<std::string> blockers;
    std::vector<std::string> incompatibleRepos;
    std::vector<std::string> heldPackages;
    std::vector<std::string> deprecatedPackages;
    std::vector<std::string> postChecks;
    std::vector<std::string> rollbackRequirements;
    std::uint64_t requiredFreeMiB = 12288;
    std::uint64_t actualFreeMiB = 0;
    std::uint64_t estimatedDownloadMiB = 0;
    bool requiresSnapshot = true;
    bool preservesUserData = true;
    MigrationLifecycle lifecycle = MigrationLifecycle::Blocked;
    std::string summary;
    std::string releaseNotes;
};

struct FutureReleaseCandidate {
    std::string codename;
    std::string version;
    bool officialMetadataVerified = false;
    bool giriPackagesValidated = false;
    bool desktopValidated = false;
    bool bootValidated = false;
    bool rollbackValidated = false;
    bool adapterImplemented = false;
};

struct FutureOnboardingEvaluation {
    bool eligibleToExpose = false;
    std::vector<std::string> missingGates;
    std::string explanation;
};

class IReleaseMigrationAdapter {
public:
    virtual ~IReleaseMigrationAdapter() = default;

    virtual std::string adapterId() const = 0;
    virtual std::string sourceCodename() const = 0;
    virtual std::string targetCodename() const = 0;
    virtual std::uint64_t minimumFreeMiB() const noexcept = 0;
    virtual std::uint64_t estimatedDownloadMiB() const noexcept = 0;

    virtual void evaluatePreflight(const DetectedOsRelease& os,
                                   const PreflightSnapshot& snap,
                                   MigrationPlan& plan) const = 0;

    virtual SourceTransitionResult planSourceTransition(
        const std::vector<std::string>& sourceLines) const = 0;

    virtual std::vector<std::string> deprecatedPackages() const = 0;
    virtual std::vector<std::string> requiredPostChecks() const = 0;
    virtual std::vector<std::string> rollbackRequirements() const = 0;
    virtual std::vector<std::string> knownLimitations() const = 0;
    virtual std::string releaseNotes() const = 0;
};

class BookwormToTrixieAdapter final : public IReleaseMigrationAdapter {
public:
    std::string adapterId() const override { return "bookworm-to-trixie"; }
    std::string sourceCodename() const override { return "bookworm"; }
    std::string targetCodename() const override { return "trixie"; }
    std::uint64_t minimumFreeMiB() const noexcept override { return 12288; }
    std::uint64_t estimatedDownloadMiB() const noexcept override { return 1800; }

    void evaluatePreflight(const DetectedOsRelease& os,
                           const PreflightSnapshot& snap,
                           MigrationPlan& plan) const override;

    SourceTransitionResult planSourceTransition(
        const std::vector<std::string>& sourceLines) const override;

    std::vector<std::string> deprecatedPackages() const override;
    std::vector<std::string> requiredPostChecks() const override;
    std::vector<std::string> rollbackRequirements() const override;
    std::vector<std::string> knownLimitations() const override;
    std::string releaseNotes() const override;
};

class ReleaseRegistry {
public:
    ReleaseRegistry();

    void registerRelease(DebianReleaseInfo info);
    const DebianReleaseInfo* findByCodename(const std::string& codename) const;
    std::vector<DebianReleaseInfo> allReleases() const;
    std::vector<std::string> findUpgradePath(const std::string& fromCodename,
                                             const std::string& toCodename) const;

    static FutureOnboardingEvaluation evaluateFutureRelease(const FutureReleaseCandidate& cand);

private:
    std::vector<DebianReleaseInfo> m_releases;
};

class ReleaseMigrationEngine {
public:
    ReleaseMigrationEngine();

    static const char* lifecycleName(MigrationLifecycle st) noexcept;
    static const char* supportStatusName(ReleaseSupportStatus st) noexcept;
    static bool isValidLifecycleTransition(MigrationLifecycle from, MigrationLifecycle to) noexcept;

    ReleaseRegistry& registry() noexcept { return m_registry; }
    const ReleaseRegistry& registry() const noexcept { return m_registry; }

    void registerAdapter(std::shared_ptr<IReleaseMigrationAdapter> adapter);
    std::shared_ptr<IReleaseMigrationAdapter> findAdapter(const std::string& sourceCodename,
                                                          const std::string& targetCodename) const;
    std::vector<std::string> registeredAdapterIds() const;

    static DetectedOsRelease detectInstalledRelease(const std::string& rootPrefix = "",
                                                    const std::string& fallbackArch = "amd64");

    MigrationPlan buildMigrationPlan(const DetectedOsRelease& os,
                                     const std::string& targetCodename,
                                     const PreflightSnapshot& snap) const;

    static bool isReleaseLineSafe(const std::string& line, std::string& outReason);

private:
    ReleaseRegistry m_registry;
    std::vector<std::shared_ptr<IReleaseMigrationAdapter>> m_adapters;
};

} // namespace girishell
