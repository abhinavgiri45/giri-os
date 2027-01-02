#include <gtest/gtest.h>

#include "girishell/OsRollbackManager.hpp"
#include "girishell/ReleaseMigrationEngine.hpp"
#include "girishell/UpdateClient.hpp"

#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <unistd.h>

namespace fs = std::filesystem;

namespace {

fs::path makeTempRoot(const std::string& name) {
    fs::path dir = fs::temp_directory_path() / ("giri_mig_test_" + name);
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir, ec);
    return dir;
}

void writeFile(const fs::path& p, const std::string& content) {
    fs::create_directories(p.parent_path());
    std::ofstream ofs(p, std::ios::binary);
    ofs << content;
}

std::string readFile(const fs::path& p) {
    std::ifstream ifs(p, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(ifs), std::istreambuf_iterator<char>());
}

class DummyFutureAdapter final : public girishell::IReleaseMigrationAdapter {
public:
    std::string adapterId() const override { return "trixie-to-testfuture14"; }
    std::string sourceCodename() const override { return "trixie"; }
    std::string targetCodename() const override { return "testfuture14"; }
    std::uint64_t minimumFreeMiB() const noexcept override { return 16384; }
    std::uint64_t estimatedDownloadMiB() const noexcept override { return 2400; }

    void evaluatePreflight(const girishell::DetectedOsRelease&,
                           const girishell::PreflightSnapshot& snap,
                           girishell::MigrationPlan& plan) const override {
        plan.requiredFreeMiB = minimumFreeMiB();
        plan.actualFreeMiB = snap.freeMiB;
        if (snap.freeMiB < minimumFreeMiB()) {
            plan.blockers.push_back("Insufficient space for future test adapter.");
        }
    }

    girishell::SourceTransitionResult planSourceTransition(const std::vector<std::string>& lines) const override {
        girishell::SourceTransitionResult r;
        r.ok = true;
        r.transformedLines = lines;
        return r;
    }

    std::vector<std::string> deprecatedPackages() const override { return {}; }
    std::vector<std::string> requiredPostChecks() const override { return {"os-release check"}; }
    std::vector<std::string> rollbackRequirements() const override { return {"verified snapshot"}; }
    std::vector<std::string> knownLimitations() const override { return {"synthetic test adapter"}; }
    std::string releaseNotes() const override { return "Synthetic future release adapter test."; }
};

TEST(ReleaseMigrationTest, Group1To4_DetectionRegistryAdapterAndUnsupported) {
    fs::path root = makeTempRoot("detect");
    writeFile(root / "etc" / "os-release",
              "NAME=\"Giri OS\"\nID=girios\nVERSION=\"0.1 Genesis\"\nVERSION_ID=\"0.1\"\nDEBIAN_CODENAME=\"bookworm\"\n");

    auto det = girishell::ReleaseMigrationEngine::detectInstalledRelease(root.string());
    EXPECT_TRUE(det.valid);
    EXPECT_EQ(det.debianCodename, "bookworm");
    EXPECT_EQ(det.id, "girios");

    girishell::ReleaseMigrationEngine engine;
    ASSERT_NE(engine.registry().findByCodename("bookworm"), nullptr);
    ASSERT_NE(engine.registry().findByCodename("trixie"), nullptr);
    // Unreleased Debian 14 must NOT have fabricated metadata
    EXPECT_EQ(engine.registry().findByCodename("forky"), nullptr);

    ASSERT_NE(engine.findAdapter("bookworm", "trixie"), nullptr);
    EXPECT_EQ(engine.findAdapter("bookworm", "forky"), nullptr);
    EXPECT_EQ(engine.findAdapter("trixie", "bookworm"), nullptr);

    // Legacy Giri OS 0.1 /etc/os-release (VERSION_CODENAME=genesis, no DEBIAN_CODENAME) falls back to /etc/debian_version
    fs::path legacyRoot = makeTempRoot("detect_legacy");
    writeFile(legacyRoot / "etc" / "os-release",
              "NAME=\"Giri OS\"\nID=giri\nVERSION_ID=\"0.1\"\nVERSION_CODENAME=genesis\n");
    writeFile(legacyRoot / "etc" / "debian_version", "12.15\n");
    auto detLegacy = girishell::ReleaseMigrationEngine::detectInstalledRelease(legacyRoot.string());
    EXPECT_TRUE(detLegacy.valid);
    EXPECT_EQ(detLegacy.debianCodename, "bookworm");
    girishell::UpdateClient legacyClient(legacyRoot.string());
    EXPECT_EQ(legacyClient.readOsRelease().debianCodename, "bookworm");
    fs::remove_all(legacyRoot);

    // Unsupported downgrade & unreleased target blocked
    girishell::PreflightSnapshot snap;
    snap.freeMiB = 20000;
    snap.snapshotBackendReady = true;
    snap.userBackupConfirmed = true;
    EXPECT_FALSE(engine.buildMigrationPlan(det, "bullseye", snap).ok);
    EXPECT_FALSE(engine.buildMigrationPlan(det, "forky", snap).ok);
    EXPECT_FALSE(engine.buildMigrationPlan(det, "bookworm", snap).ok);

    fs::remove_all(root);
}

TEST(ReleaseMigrationTest, Group5To8_BookwormToTrixiePlanSourcesTrustAndPreflight) {
    girishell::ReleaseMigrationEngine engine;
    girishell::DetectedOsRelease os{"girios", "Giri OS", "0.1", "0.1", "bookworm", "amd64", true};

    girishell::PreflightSnapshot good;
    good.cpuArch = "amd64";
    good.freeMiB = 16384;
    good.dpkgClean = true;
    good.aptLockClear = true;
    good.snapshotBackendReady = true;
    good.keyringsPresent = true;
    good.bootPartitionHealthy = true;
    good.userBackupConfirmed = true;
    good.configuredAptLines = {
        "deb http://deb.debian.org/debian bookworm main contrib non-free-firmware",
        "deb http://security.debian.org/debian-security bookworm-security main",
        "deb https://thirdparty.example/apt bookworm main"
    };
    good.heldPackages = {"linux-image-amd64"};
    good.installedPackages = {"libssl1.1", "policykit-1", "vim"};

    auto plan = engine.buildMigrationPlan(os, "trixie", good);
    EXPECT_TRUE(plan.ok);
    EXPECT_TRUE(plan.installable);
    EXPECT_EQ(plan.adapterId, "bookworm-to-trixie");
    EXPECT_EQ(plan.migrationPath.size(), 2u);
    EXPECT_EQ(plan.heldPackages.size(), 1u);
    EXPECT_EQ(plan.deprecatedPackages.size(), 2u);
    EXPECT_EQ(plan.incompatibleRepos.size(), 1u);

    // Source transition upgrades HTTP->HTTPS, bookworm->trixie, disables 3rd-party
    auto adapter = engine.findAdapter("bookworm", "trixie");
    auto tr = adapter->planSourceTransition(good.configuredAptLines);
    EXPECT_TRUE(tr.ok);
    ASSERT_EQ(tr.transformedLines.size(), 3u);
    EXPECT_NE(tr.transformedLines[0].find("https://deb.debian.org/debian trixie "), std::string::npos);
    EXPECT_NE(tr.transformedLines[1].find("https://security.debian.org/debian-security trixie-security "), std::string::npos);
    EXPECT_NE(tr.transformedLines[2].find("# [GIRI-MIGRATE-DISABLED-3RD-PARTY]"), std::string::npos);

    // Unsafe trusted=yes & shell metacharacters rejected
    auto badTr = adapter->planSourceTransition({
        "deb [trusted=yes] https://evil.example/apt bookworm main",
        "deb https://evil.example/$(id) bookworm main"
    });
    EXPECT_FALSE(badTr.ok);
    EXPECT_EQ(badTr.rejectedLines.size(), 2u);

    // Preflight blocks missing space, snapshot backend, keyring, dpkg dirty, lock held, broken pkgs, backup confirm
    girishell::PreflightSnapshot badSpace = good;
    badSpace.freeMiB = 4000;
    EXPECT_FALSE(engine.buildMigrationPlan(os, "trixie", badSpace).ok);

    girishell::PreflightSnapshot noSnap = good;
    noSnap.snapshotBackendReady = false;
    EXPECT_FALSE(engine.buildMigrationPlan(os, "trixie", noSnap).ok);

    girishell::PreflightSnapshot noKeys = good;
    noKeys.keyringsPresent = false;
    EXPECT_FALSE(engine.buildMigrationPlan(os, "trixie", noKeys).ok);

    girishell::PreflightSnapshot dirtyDpkg = good;
    dirtyDpkg.dpkgClean = false;
    EXPECT_FALSE(engine.buildMigrationPlan(os, "trixie", dirtyDpkg).ok);

    girishell::PreflightSnapshot locked = good;
    locked.aptLockClear = false;
    EXPECT_FALSE(engine.buildMigrationPlan(os, "trixie", locked).ok);

    girishell::PreflightSnapshot broken = good;
    broken.brokenPackages = {"broken-pkg"};
    EXPECT_FALSE(engine.buildMigrationPlan(os, "trixie", broken).ok);

    girishell::PreflightSnapshot noBackup = good;
    noBackup.userBackupConfirmed = false;
    EXPECT_FALSE(engine.buildMigrationPlan(os, "trixie", noBackup).ok);
}

TEST(OsRollbackTest, Group9To16_SnapshotRollbackUserDataAndCorruptionSafety) {
    fs::path tmp = makeTempRoot("rollback");
    fs::path root = tmp / "sysroot";
    fs::path snaps = tmp / "snaps";
    fs::path stateFile = tmp / "state" / "recovery-state.json";

    writeFile(root / "etc" / "os-release", "VERSION_CODENAME=bookworm\nVERSION_ID=12\n");
    writeFile(root / "etc" / "apt" / "sources.list", "deb https://deb.debian.org/debian bookworm main\n");
    writeFile(root / "etc" / "passwd", "alice:x:1000:1000::/home/alice:/bin/bash\n");
    writeFile(root / "etc" / "shadow", "PROTECTED_SHADOW_HASH_SENTINEL\n");
    writeFile(root / "boot" / "grub" / "grub.cfg", "menuentry 'Giri OS Bookworm'\n");
    writeFile(root / "usr" / "bin" / "giri-demo", "v1-bookworm-binary");
    writeFile(root / "home" / "alice" / "notes.txt", "original-user-note");

    EXPECT_EQ(girishell::OsRollbackManager::probeFilesystemBackend("btrfs"),
              girishell::SnapshotBackendKind::BtrfsSubvolume);
    EXPECT_FALSE(girishell::OsRollbackManager::isRollbackSupportedForBackend(
              girishell::SnapshotBackendKind::BtrfsSubvolume));
    EXPECT_EQ(girishell::OsRollbackManager::probeFilesystemBackend("ext4"),
              girishell::SnapshotBackendKind::Ext4OsArchive);
    EXPECT_TRUE(girishell::OsRollbackManager::isRollbackSupportedForBackend(
              girishell::SnapshotBackendKind::Ext4OsArchive));
    EXPECT_EQ(girishell::OsRollbackManager::probeFilesystemBackend("vfat"),
              girishell::SnapshotBackendKind::Unsupported);
    EXPECT_FALSE(girishell::OsRollbackManager::isRollbackSupportedForBackend(
              girishell::SnapshotBackendKind::Unsupported));

    EXPECT_TRUE(girishell::OsRollbackManager::isProtectedUserDataPath("home/alice/notes.txt"));
    EXPECT_TRUE(girishell::OsRollbackManager::isProtectedUserDataPath("etc/shadow"));
    EXPECT_TRUE(girishell::OsRollbackManager::isProtectedUserDataPath("etc/passwd"));
    EXPECT_FALSE(girishell::OsRollbackManager::isProtectedUserDataPath("etc/apt/sources.list"));

    EXPECT_TRUE(girishell::OsRollbackManager::evaluateSnapshotSpace(16000, 8000, 4096));
    EXPECT_FALSE(girishell::OsRollbackManager::evaluateSnapshotSpace(10000, 8000, 4096));

    // Create & verify OS-only snapshot
    girishell::RecoveryMetadata meta;
    auto snapRes = girishell::OsRollbackManager::createOsSnapshot(
        root.string(), snaps.string(), "pre-b-to-t-1",
        girishell::SnapshotBackendKind::Ext4OsArchive, "bookworm", "trixie", meta);
    ASSERT_TRUE(snapRes.ok) << snapRes.error;
    EXPECT_EQ(snapRes.resultingState, girishell::RecoveryState::SnapshotVerified);
    EXPECT_GT(snapRes.userDataPathsSkipped, 0u);
    EXPECT_FALSE(fs::exists(snaps / "pre-b-to-t-1" / "payload" / "home" / "alice" / "notes.txt"));
    EXPECT_FALSE(fs::exists(snaps / "pre-b-to-t-1" / "payload" / "etc" / "shadow"));

    // Persist metadata atomically and verify round-trip + corruption detection
    std::string err;
    meta.state = girishell::RecoveryState::PackageConfiguration;
    ASSERT_TRUE(girishell::OsRollbackManager::saveMetadataAtomic(stateFile.string(), meta, err)) << err;
    bool corrupt = false;
    auto loaded = girishell::OsRollbackManager::loadMetadata(stateFile.string(), corrupt);
    EXPECT_FALSE(corrupt);
    EXPECT_TRUE(loaded.metadataValid);
    EXPECT_EQ(loaded.state, girishell::RecoveryState::PackageConfiguration);

    // Interrupted upgrade triggers rollback
    girishell::SystemHealthReport healthy;
    auto decInterrupted = girishell::OsRollbackManager::evaluateRecoveryAction(loaded, healthy);
    EXPECT_TRUE(decInterrupted.triggerRollback);
    EXPECT_EQ(decInterrupted.nextState, girishell::RecoveryState::RollbackPending);

    // Optional app failure does NOT trigger rollback on FirstBootPending
    girishell::RecoveryMetadata fb = loaded;
    fb.state = girishell::RecoveryState::FirstBootPending;
    fb.bootAttempts = 1;
    girishell::SystemHealthReport optWarn;
    optWarn.optionalAppFailures = {"obs-studio-plugin"};
    auto decOpt = girishell::OsRollbackManager::evaluateRecoveryAction(fb, optWarn);
    EXPECT_FALSE(decOpt.triggerRollback);
    EXPECT_TRUE(decOpt.markSuccess);

    // Repeated boot failure triggers rollback
    fb.bootAttempts = 3;
    auto decBootFail = girishell::OsRollbackManager::evaluateRecoveryAction(fb, healthy);
    EXPECT_TRUE(decBootFail.triggerRollback);

    // Post-rollback deferred verification: ROLLBACK_PENDING_REBOOT -> ROLLBACK_COMPLETE (or retry / cap)
    girishell::RecoveryMetadata rbPend = fb;
    rbPend.state = girishell::RecoveryState::RollbackPendingReboot;
    rbPend.bootAttempts = 0;
    rbPend.maxBootAttempts = 3;
    auto decRbOk = girishell::OsRollbackManager::evaluateRecoveryAction(rbPend, healthy);
    EXPECT_TRUE(decRbOk.markSuccess);
    EXPECT_FALSE(decRbOk.triggerRollback);
    EXPECT_EQ(decRbOk.nextState, girishell::RecoveryState::RollbackComplete);

    girishell::SystemHealthReport unhealthy;
    unhealthy.criticalServicesOk = false;
    auto decRbRetry = girishell::OsRollbackManager::evaluateRecoveryAction(rbPend, unhealthy);
    EXPECT_FALSE(decRbRetry.markSuccess);
    EXPECT_FALSE(decRbRetry.triggerRollback);
    EXPECT_EQ(decRbRetry.nextState, girishell::RecoveryState::RollbackPendingReboot);

    rbPend.bootAttempts = 3;
    auto decRbMax = girishell::OsRollbackManager::evaluateRecoveryAction(rbPend, unhealthy);
    EXPECT_TRUE(decRbMax.enterRecoveryRequired);
    EXPECT_EQ(decRbMax.nextState, girishell::RecoveryState::RecoveryRequired);

    // Simulate failed migration modifying OS files AND user creating a brand-new file in /home
    writeFile(root / "etc" / "os-release", "VERSION_CODENAME=trixie\nVERSION_ID=13\n");
    writeFile(root / "usr" / "bin" / "giri-demo", "BROKEN-trixie-binary");
    writeFile(root / "etc" / "shadow", "POST_SNAPSHOT_PASSWORD_CHANGE_MUST_SURVIVE\n");
    writeFile(root / "home" / "alice" / "new-after-snapshot.txt", "brand-new-personal-data");

    // Execute real automatic rollback -> OS restored, /home + new file + /etc/shadow untouched!
    auto rbRes = girishell::OsRollbackManager::restoreOsSnapshot(root.string(), loaded);
    ASSERT_TRUE(rbRes.ok) << rbRes.error;
    EXPECT_EQ(rbRes.resultingState, girishell::RecoveryState::RollbackComplete);
    EXPECT_EQ(readFile(root / "etc" / "os-release"), "VERSION_CODENAME=bookworm\nVERSION_ID=12\n");
    EXPECT_EQ(readFile(root / "usr" / "bin" / "giri-demo"), "v1-bookworm-binary");
    EXPECT_EQ(readFile(root / "home" / "alice" / "notes.txt"), "original-user-note");
    EXPECT_EQ(readFile(root / "home" / "alice" / "new-after-snapshot.txt"), "brand-new-personal-data");
    EXPECT_EQ(readFile(root / "etc" / "shadow"), "POST_SNAPSHOT_PASSWORD_CHANGE_MUST_SURVIVE\n");

    // Tampered snapshot refused -> RECOVERY_REQUIRED
    writeFile(snaps / "pre-b-to-t-1" / "payload" / "usr" / "bin" / "giri-demo", "TAMPERED");
    auto badRb = girishell::OsRollbackManager::restoreOsSnapshot(root.string(), loaded);
    EXPECT_FALSE(badRb.ok);
    EXPECT_EQ(badRb.resultingState, girishell::RecoveryState::RecoveryRequired);

    // Corrupt metadata detected -> RECOVERY_REQUIRED
    writeFile(stateFile, "state=SUCCESS\ncorrupt_garbage\n");
    auto badMeta = girishell::OsRollbackManager::loadMetadata(stateFile.string(), corrupt);
    EXPECT_TRUE(corrupt);
    EXPECT_FALSE(badMeta.metadataValid);
    EXPECT_EQ(badMeta.state, girishell::RecoveryState::RecoveryRequired);

    // Prune keeps active snapshot safe
    EXPECT_EQ(girishell::OsRollbackManager::pruneOldSnapshots(snaps.string(), "pre-b-to-t-1", 1), 0u);
    EXPECT_TRUE(fs::exists(snaps / "pre-b-to-t-1"));

    fs::remove_all(tmp);
}

TEST(ReleaseMigrationTest, Group17To20_FutureAdapterLocksLifecycleAndSecurity) {
    // Group 17: Future adapter registration + multi-hop BFS without modifying central engine
    girishell::ReleaseMigrationEngine engine;
    girishell::DebianReleaseInfo trixie = *engine.registry().findByCodename("trixie");
    trixie.supportedTargets.push_back("testfuture14");
    engine.registry().registerRelease(trixie);

    girishell::DebianReleaseInfo f14;
    f14.id = "debian-14";
    f14.codename = "testfuture14";
    f14.version = "14";
    f14.supportStatus = girishell::ReleaseSupportStatus::TestingPendingValidation;
    engine.registry().registerRelease(f14);
    engine.registerAdapter(std::make_shared<DummyFutureAdapter>());

    auto path = engine.registry().findUpgradePath("bookworm", "testfuture14");
    ASSERT_EQ(path.size(), 3u);
    EXPECT_EQ(path[0], "bookworm");
    EXPECT_EQ(path[1], "trixie");
    EXPECT_EQ(path[2], "testfuture14");

    // Onboarding gate refuses incomplete future release
    girishell::FutureReleaseCandidate cand;
    cand.codename = "forky";
    cand.officialMetadataVerified = true;
    auto eval = girishell::ReleaseRegistry::evaluateFutureRelease(cand);
    EXPECT_FALSE(eval.eligibleToExpose);
    EXPECT_GE(eval.missingGates.size(), 4u);

    // Group 18: Shared APT/dpkg operation lock mutual exclusion
    fs::path tmp = makeTempRoot("sec");
    girishell::UpdateOperationLock l1((tmp / "giri-update.lock").string());
    girishell::UpdateOperationLock l2((tmp / "giri-update.lock").string());
    EXPECT_TRUE(l1.acquire());
    EXPECT_FALSE(l2.acquire());
    l1.release();
    EXPECT_TRUE(l2.acquire());
    l2.release();

    // Group 19: Lifecycle transition validation
    EXPECT_TRUE(girishell::ReleaseMigrationEngine::isValidLifecycleTransition(
        girishell::MigrationLifecycle::Detected, girishell::MigrationLifecycle::CompatibilityCheck));
    EXPECT_TRUE(girishell::ReleaseMigrationEngine::isValidLifecycleTransition(
        girishell::MigrationLifecycle::Upgrading, girishell::MigrationLifecycle::Recovering));
    EXPECT_FALSE(girishell::ReleaseMigrationEngine::isValidLifecycleTransition(
        girishell::MigrationLifecycle::Detected, girishell::MigrationLifecycle::Complete));

    // Group 20: Security — symlink snapshot root & traversal snapshot ID refused
    girishell::RecoveryMetadata meta;
    EXPECT_FALSE(girishell::OsRollbackManager::createOsSnapshot(
        tmp.string(), (tmp / "snaps").string(), "../escape",
        girishell::SnapshotBackendKind::Ext4OsArchive, "bookworm", "trixie", meta).ok);

    fs::path realDir = tmp / "real";
    fs::path symRoot = tmp / "symroot";
    fs::create_directories(realDir);
    ASSERT_EQ(::symlink(realDir.c_str(), symRoot.c_str()), 0);
    EXPECT_FALSE(girishell::OsRollbackManager::createOsSnapshot(
        tmp.string(), symRoot.string(), "ok-id",
        girishell::SnapshotBackendKind::Ext4OsArchive, "bookworm", "trixie", meta).ok);

    fs::remove_all(tmp);
}

} // namespace
