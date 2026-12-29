#include <gtest/gtest.h>

#include "girishell/FileOpsModel.hpp"
#include "girishell/FirstBootModel.hpp"
#include "girishell/NightLightModel.hpp"
#include "girishell/QuickSearchModel.hpp"
#include "girishell/UpdateClient.hpp"

#include <filesystem>
#include <fstream>
#include <string>

namespace fs = std::filesystem;

namespace {

fs::path makeTempDir(const std::string& name) {
    fs::path dir = fs::temp_directory_path() / ("giri_m1_3_test_" + name);
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir, ec);
    return dir;
}

TEST(FirstBootModelTest, StepsAndDuplicateAccountSkip) {
    girishell::FirstBootConfig cfg;
    EXPECT_EQ(girishell::FirstBootModel::stepCount(), 12u);
    auto all = girishell::FirstBootModel::activeSteps(cfg);
    EXPECT_EQ(all.size(), 12u);

    cfg.accountAlreadyProvisioned = true;
    auto skipped = girishell::FirstBootModel::activeSteps(cfg);
    EXPECT_EQ(skipped.size(), 11u);
    for (auto s : skipped) {
        EXPECT_NE(s, girishell::FirstBootStep::UserSetup);
    }
}

TEST(FirstBootModelTest, LiveSessionDetectionAndSafety) {
    EXPECT_TRUE(girishell::FirstBootModel::isLiveSessionFromPaths("", true, false));
    EXPECT_TRUE(girishell::FirstBootModel::isLiveSessionFromPaths("", false, true));
    EXPECT_TRUE(girishell::FirstBootModel::isLiveSessionFromPaths("BOOT_IMAGE=/live/vmlinuz boot=live quiet", false, false));
    EXPECT_FALSE(girishell::FirstBootModel::isLiveSessionFromPaths("root=/dev/sda2 quiet splash", false, false));

    fs::path dir = makeTempDir("fb_flags");
    std::string uFlag = (dir / "user-done").string();
    std::string sFlag = (dir / "sys-done").string();
    EXPECT_TRUE(girishell::FirstBootModel::writeCompletionFlag(uFlag, sFlag, true));
    EXPECT_TRUE(fs::exists(uFlag));
    EXPECT_FALSE(fs::exists(sFlag));

    EXPECT_TRUE(girishell::FirstBootModel::writeCompletionFlag(uFlag, sFlag, false));
    EXPECT_TRUE(fs::exists(sFlag));
    fs::remove_all(dir);
}

TEST(FirstBootModelTest, ValidationAndAtomicPersistence) {
    girishell::FirstBootConfig cfg;
    cfg.username = "abhinav_01";
    EXPECT_TRUE(girishell::FirstBootModel::validate(cfg).ok);

    cfg.username = "Root;rm -rf /";
    EXPECT_FALSE(girishell::FirstBootModel::validate(cfg).ok);

    cfg.username = "abhinav";
    cfg.themeMode = "neon";
    EXPECT_FALSE(girishell::FirstBootModel::validate(cfg).ok);

    cfg.themeMode = "light";
    cfg.desktopProfile = "classic";
    cfg.privacyTelemetry = false;
    cfg.lastCompletedStep = 5;

    fs::path dir = makeTempDir("fb_persist");
    std::string path = (dir / "user-setup.json").string();
    EXPECT_TRUE(girishell::FirstBootModel::saveToFileAtomic(path, cfg));

    girishell::FirstBootConfig loaded;
    EXPECT_TRUE(girishell::FirstBootModel::loadFromFile(path, loaded));
    EXPECT_EQ(loaded.themeMode, "light");
    EXPECT_EQ(loaded.desktopProfile, "classic");
    EXPECT_EQ(loaded.lastCompletedStep, 5);
    EXPECT_FALSE(loaded.privacyTelemetry);

    std::string corruptPath = (dir / "corrupt.json").string();
    {
        std::ofstream ofs(corruptPath);
        ofs << "not valid json";
    }
    EXPECT_FALSE(girishell::FirstBootModel::loadFromFile(corruptPath, loaded));
    fs::remove_all(dir);
}

TEST(UpdateClientTest, SourcesKeyringsSecurityAndLock) {
    fs::path dir = makeTempDir("update");
    fs::create_directories(dir / "etc" / "apt" / "sources.list.d");
    fs::create_directories(dir / "usr" / "share" / "keyrings");
    fs::create_directories(dir / "var" / "run");
    {
        std::ofstream ofs(dir / "etc" / "os-release");
        ofs << "NAME=\"Giri OS\"\nVERSION=\"0.2 Beta\"\nID=girios\nDEBIAN_CODENAME=bookworm\n";
    }
    {
        std::ofstream ofs(dir / "etc" / "apt" / "sources.list");
        ofs << "deb http://deb.debian.org/debian bookworm main\n";
    }
    {
        std::ofstream ofs(dir / "usr" / "share" / "keyrings" / "debian-archive-keyring.gpg");
        ofs << "dummy-keyring-bytes";
    }
    {
        std::ofstream ofs(dir / "var" / "run" / "reboot-required");
        ofs << "*** System restart required ***\n";
    }

    girishell::UpdateClient client(dir.string(), (dir / "history.json").string());
    auto os = client.readOsRelease();
    EXPECT_EQ(os.id, "girios");
    EXPECT_EQ(os.debianCodename, "bookworm");

    auto src = client.inspectAptSources();
    EXPECT_TRUE(src.officialDebianActive);
    EXPECT_FALSE(src.customGiriActive);
    EXPECT_EQ(src.sources.size(), 1u);

    auto keys = client.inspectKeyrings();
    EXPECT_EQ(keys.size(), 1u);
    EXPECT_TRUE(client.isRebootRequired());

    EXPECT_TRUE(girishell::UpdateClient::areAptArgsSafe({"-s", "upgrade"}));
    EXPECT_TRUE(girishell::UpdateClient::areAptArgsSafe({"update"}));
    EXPECT_TRUE(girishell::UpdateClient::areAptArgsSafe({"install", "--no-install-recommends", "mesa-va-drivers"}));
    EXPECT_FALSE(girishell::UpdateClient::areAptArgsSafe({"--allow-unauthenticated", "upgrade"}));
    EXPECT_FALSE(girishell::UpdateClient::areAptArgsSafe({"-o", "Acquire::AllowInsecureRepositories=true"}));
    EXPECT_FALSE(girishell::UpdateClient::areAptArgsSafe({"--allow-downgrades", "upgrade"}));
    EXPECT_FALSE(girishell::UpdateClient::areAptArgsSafe({"-o", "Acquire::Check-Valid-Until=false"}));
    EXPECT_FALSE(girishell::UpdateClient::areAptArgsSafe({"upgrade;id"}));
    EXPECT_FALSE(girishell::UpdateClient::areAptArgsSafe({"upgrade && id"}));
    EXPECT_FALSE(girishell::UpdateClient::areAptArgsSafe({"upgrade | cat"}));
    EXPECT_FALSE(girishell::UpdateClient::areAptArgsSafe({"upgrade\nid"}));
    EXPECT_FALSE(girishell::UpdateClient::areAptArgsSafe({"upgrade\rid"}));
    EXPECT_FALSE(girishell::UpdateClient::areAptArgsSafe({"`id`"}));
    EXPECT_FALSE(girishell::UpdateClient::areAptArgsSafe({"$(id)"}));
    EXPECT_EQ(girishell::UpdateClient::countUpgradableLines("Inst foo [1] (2 Debian)\nConf foo\nInst bar\n"), 2);

    // Update categorization & channels
    auto cats = girishell::UpdateClient::parseCategorizedSimulation(
        "Inst openssl [3.0.11] (3.0.15 Debian-Security:12/stable-security [amd64])\n"
        "Inst brave-browser [131.0] (132.0 Brave:stable [amd64])\n"
        "Inst systemd [252.26] (252.30 Debian:12.8/stable [amd64])\n");
    ASSERT_EQ(cats.size(), 3u);
    EXPECT_EQ(cats[0].category, girishell::UpdateCategory::Security);
    EXPECT_EQ(cats[1].category, girishell::UpdateCategory::Application);
    EXPECT_EQ(cats[2].category, girishell::UpdateCategory::System);

    girishell::UpdateChannel parsedCh = girishell::UpdateChannel::Stable;
    EXPECT_TRUE(girishell::UpdateClient::parseChannel("beta", parsedCh));
    EXPECT_EQ(parsedCh, girishell::UpdateChannel::Beta);
    EXPECT_FALSE(girishell::UpdateClient::parseChannel("nightly;rm", parsedCh));
    EXPECT_TRUE(client.saveChannelConfigAtomic(girishell::UpdateChannel::Beta, (dir / "channel.json").string()));
    EXPECT_EQ(client.loadChannelConfig((dir / "channel.json").string()), girishell::UpdateChannel::Beta);

    // Backend abstraction (no paid billing required)
    auto backend = girishell::UpdateClient::createDefaultBackend();
    ASSERT_NE(backend, nullptr);
    EXPECT_FALSE(backend->isCloudBillingRequired());
    EXPECT_FALSE(backend->supportsRemoteFetch());

    // Major upgrade readiness checks
    EXPECT_FALSE(girishell::UpdateClient::evaluateMajorUpgradeReadiness("bullseye", 20000, true, true).ready);
    EXPECT_FALSE(girishell::UpdateClient::evaluateMajorUpgradeReadiness("trixie", 4096, true, true).ready);
    EXPECT_FALSE(girishell::UpdateClient::evaluateMajorUpgradeReadiness("trixie", 20000, false, true).ready);
    EXPECT_FALSE(girishell::UpdateClient::evaluateMajorUpgradeReadiness("trixie", 20000, true, false).ready);
    EXPECT_TRUE(girishell::UpdateClient::evaluateMajorUpgradeReadiness("trixie", 20000, true, true).ready);

    std::string lockFile = (dir / "update.lock").string();
    girishell::UpdateOperationLock lock1(lockFile);
    girishell::UpdateOperationLock lock2(lockFile);
    EXPECT_TRUE(lock1.acquire());
    EXPECT_FALSE(lock2.acquire());
    lock1.release();
    EXPECT_TRUE(lock2.acquire());
    lock2.release();

    girishell::UpdateHistory hist;
    hist.lastCheckedUtc = "2026-12-21T02:30:00Z";
    hist.lastResult = "dry_run_ok";
    hist.upgradableCount = 3;
    EXPECT_TRUE(client.saveHistoryAtomic(hist));
    auto loadedHist = client.loadHistory();
    EXPECT_EQ(loadedHist.lastResult, "dry_run_ok");
    EXPECT_EQ(loadedHist.upgradableCount, 3);

    fs::remove_all(dir);
}

TEST(QuickSearchModelTest, SafeCalculatorAndRanking) {
    EXPECT_EQ(girishell::SafeCalculator::formatResult("2 + 3 * 4"), "= 14");
    EXPECT_EQ(girishell::SafeCalculator::formatResult("sqrt(144) + 2^3"), "= 20");
    EXPECT_EQ(girishell::SafeCalculator::formatResult("abs(-7.5)"), "= 7.5");
    EXPECT_TRUE(girishell::SafeCalculator::formatResult("1 / 0").empty());
    EXPECT_TRUE(girishell::SafeCalculator::formatResult("2^9999").empty());
    EXPECT_TRUE(girishell::SafeCalculator::formatResult("__import__('os')").empty());

    std::vector<girishell::SearchResult> apps = {
        {girishell::SearchResultKind::Application, "Thunar Files", "File Manager", "thunar.desktop", {"thunar"}}
    };
    auto res = girishell::QuickSearchModel::query("2+2", apps);
    ASSERT_FALSE(res.empty());
    EXPECT_EQ(res[0].kind, girishell::SearchResultKind::Calculator);
    EXPECT_EQ(res[0].title, "= 4");

    auto filtered = girishell::QuickSearchModel::query("thunar", apps);
    ASSERT_FALSE(filtered.empty());
    EXPECT_EQ(filtered[0].title, "Thunar Files");
}

TEST(NightLightModelTest, PresetsToggleAndPersistence) {
    girishell::NightLightConfig cfg;
    EXPECT_TRUE(girishell::NightLightModel::isValidGamma("1.0:0.78:0.60"));
    EXPECT_FALSE(girishell::NightLightModel::isValidGamma("1.0:9.9:0.60"));
    EXPECT_FALSE(girishell::NightLightModel::isValidGamma("bad"));

    EXPECT_EQ(girishell::NightLightModel::toggle(cfg), "Warm Night");
    EXPECT_TRUE(cfg.enabled);
    EXPECT_EQ(cfg.currentPreset, "warm");
    EXPECT_EQ(girishell::NightLightModel::toggle(cfg), "Daylight");
    EXPECT_FALSE(cfg.enabled);
    EXPECT_FALSE(girishell::NightLightModel::applyPreset(cfg, "nonexistent"));

    fs::path dir = makeTempDir("nightlight");
    std::string path = (dir / "nightlight.json").string();
    EXPECT_TRUE(girishell::NightLightModel::applyPreset(cfg, "bedtime"));
    EXPECT_TRUE(girishell::NightLightModel::saveConfigAtomic(path, cfg));
    girishell::NightLightConfig loaded;
    EXPECT_TRUE(girishell::NightLightModel::loadConfig(path, loaded));
    EXPECT_TRUE(loaded.enabled);
    EXPECT_EQ(loaded.currentPreset, "bedtime");
    fs::remove_all(dir);
}

TEST(FileOpsModelTest, RealFilesystemLifecycleAndSafety) {
    EXPECT_TRUE(girishell::FileOpsModel::isSafeEntryName("report.pdf"));
    EXPECT_FALSE(girishell::FileOpsModel::isSafeEntryName(""));
    EXPECT_FALSE(girishell::FileOpsModel::isSafeEntryName("."));
    EXPECT_FALSE(girishell::FileOpsModel::isSafeEntryName(".."));
    EXPECT_FALSE(girishell::FileOpsModel::isSafeEntryName("a/b"));
    EXPECT_EQ(girishell::FileOpsModel::humanReadableSize(512), "512 B");
    EXPECT_EQ(girishell::FileOpsModel::humanReadableSize(2048), "2.00 KiB");
    EXPECT_FALSE(girishell::FileOpsModel::removeEntryRecursive("/").ok);

    fs::path dir = makeTempDir("fileops");
    ASSERT_TRUE(girishell::FileOpsModel::createDirectory(dir.string(), "docs").ok);
    ASSERT_TRUE(girishell::FileOpsModel::createDirectory(dir.string(), "archive").ok);
    ASSERT_TRUE(girishell::FileOpsModel::createEmptyFile((dir / "docs").string(), "alpha.txt").ok);
    EXPECT_FALSE(girishell::FileOpsModel::createEmptyFile((dir / "docs").string(), "alpha.txt").ok);

    // Rename
    ASSERT_TRUE(girishell::FileOpsModel::renameEntry((dir / "docs" / "alpha.txt").string(), "beta.txt").ok);
    EXPECT_TRUE(fs::exists(dir / "docs" / "beta.txt"));

    // Copy & duplicate collision numbering
    ASSERT_TRUE(girishell::FileOpsModel::copyEntry((dir / "docs" / "beta.txt").string(), (dir / "archive").string()).ok);
    ASSERT_TRUE(girishell::FileOpsModel::copyEntry((dir / "docs" / "beta.txt").string(), (dir / "archive").string()).ok);
    EXPECT_TRUE(fs::exists(dir / "archive" / "beta.txt"));
    EXPECT_TRUE(fs::exists(dir / "archive" / "beta (1).txt"));

    // Move
    ASSERT_TRUE(girishell::FileOpsModel::createEmptyFile(dir.string(), "move_me.md").ok);
    ASSERT_TRUE(girishell::FileOpsModel::moveEntry((dir / "move_me.md").string(), (dir / "archive").string()).ok);
    EXPECT_FALSE(fs::exists(dir / "move_me.md"));
    EXPECT_TRUE(fs::exists(dir / "archive" / "move_me.md"));

    // Recursive search (hidden excluded by default)
    ASSERT_TRUE(girishell::FileOpsModel::createEmptyFile(dir.string(), ".secret_beta.txt").ok);
    auto hits = girishell::FileOpsModel::search(dir.string(), "beta", false);
    EXPECT_EQ(hits.size(), 3u);
    auto hitsHidden = girishell::FileOpsModel::search(dir.string(), "beta", true);
    EXPECT_EQ(hitsHidden.size(), 4u);

    // Delete
    ASSERT_TRUE(girishell::FileOpsModel::removeEntryRecursive((dir / "archive").string()).ok);
    EXPECT_FALSE(fs::exists(dir / "archive"));

    // Move folder into itself refused
    ASSERT_TRUE(girishell::FileOpsModel::createDirectory((dir / "docs").string(), "sub").ok);
    EXPECT_FALSE(girishell::FileOpsModel::moveEntry((dir / "docs").string(), (dir / "docs" / "sub").string()).ok);
    EXPECT_TRUE(fs::exists(dir / "docs" / "sub"));

    fs::remove_all(dir);
}

TEST(FileOpsModelTest, FreeDesktopTrashMoveListRestoreCollisionAndEmpty) {
    fs::path dir = makeTempDir("trash_test");
    fs::path trashBase = dir / "Trash";
    fs::path docs = dir / "docs";
    ASSERT_TRUE(fs::create_directories(docs));

    ASSERT_TRUE(girishell::FileOpsModel::createEmptyFile(docs.string(), "note.txt").ok);
    const fs::path origFile = docs / "note.txt";
    ASSERT_TRUE(girishell::FileOpsModel::moveToTrash(origFile.string(), trashBase.string()).ok);
    EXPECT_FALSE(fs::exists(origFile));
    EXPECT_EQ(girishell::FileOpsModel::trashItemCount(trashBase.string()), 1u);

    auto items = girishell::FileOpsModel::listTrash(trashBase.string());
    ASSERT_EQ(items.size(), 1u);
    EXPECT_EQ(items[0].id, "note.txt");
    EXPECT_EQ(items[0].originalPath, fs::absolute(origFile).string());
    EXPECT_FALSE(items[0].deletionDate.empty());

    // Create a file with the same name before restoring -> collision-safe restore
    ASSERT_TRUE(girishell::FileOpsModel::createEmptyFile(docs.string(), "note.txt").ok);
    ASSERT_TRUE(girishell::FileOpsModel::restoreFromTrash("note.txt", trashBase.string()).ok);
    EXPECT_TRUE(fs::exists(docs / "note.txt"));
    EXPECT_TRUE(fs::exists(docs / "note (1).txt"));
    EXPECT_EQ(girishell::FileOpsModel::trashItemCount(trashBase.string()), 0u);

    // Unsafe traversal / symlink Trash dir refused (never silently deletes source)
    EXPECT_FALSE(girishell::FileOpsModel::restoreFromTrash("../escape", trashBase.string()).ok);
    EXPECT_FALSE(girishell::FileOpsModel::moveToTrash("/", trashBase.string()).ok);

    // Move two items and empty Trash explicitly
    ASSERT_TRUE(girishell::FileOpsModel::createEmptyFile(docs.string(), "bye1.txt").ok);
    ASSERT_TRUE(girishell::FileOpsModel::createEmptyFile(docs.string(), "bye2.txt").ok);
    ASSERT_TRUE(girishell::FileOpsModel::moveToTrash((docs / "bye1.txt").string(), trashBase.string()).ok);
    ASSERT_TRUE(girishell::FileOpsModel::moveToTrash((docs / "bye2.txt").string(), trashBase.string()).ok);
    EXPECT_EQ(girishell::FileOpsModel::trashItemCount(trashBase.string()), 2u);
    ASSERT_TRUE(girishell::FileOpsModel::emptyTrash(trashBase.string()).ok);
    EXPECT_EQ(girishell::FileOpsModel::trashItemCount(trashBase.string()), 0u);

    fs::remove_all(dir);
}

} // namespace
