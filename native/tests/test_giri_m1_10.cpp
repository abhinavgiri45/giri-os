#include <gtest/gtest.h>

#include "girishell/CalamaresConfigValidator.hpp"
#include "girishell/DriverCatalogModel.hpp"
#include "girishell/FileOpsModel.hpp"
#include "girishell/GiriLocale.hpp"
#include "girishell/R2UpdateBackend.hpp"
#include "girishell/StoreModel.hpp"
#include "girishell/UpdateClient.hpp"

#include <filesystem>
#include <fstream>
#include <set>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

namespace fs = std::filesystem;

namespace {

fs::path makeTempDir(const std::string& name) {
    fs::path dir = fs::temp_directory_path() / ("giri_m1_10_test_" + name);
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir, ec);
    return dir;
}

TEST(GiriLocaleTest, All23OfficialLanguagesPresentAndMetadataValid) {
    const auto& list = girishell::GiriLocale::allLocales();
    ASSERT_EQ(list.size(), 23u);

    std::set<std::string> codes;
    std::set<std::string> rtlCodes;
    for (const auto& e : list) {
        EXPECT_TRUE(codes.insert(e.bcp47).second) << "Duplicate BCP-47: " << e.bcp47;
        EXPECT_NE(std::string(e.posixLocale), "");
        EXPECT_NE(std::string(e.script), "");
        EXPECT_NE(std::string(e.preferredFonts), "");
        EXPECT_NE(std::string(e.greeting), "");
        EXPECT_NE(std::string(e.welcomeTitle), "");
        EXPECT_GT(girishell::GiriLocale::coreCoveragePercent(e), 95.0);
        if (e.rtl) rtlCodes.insert(e.bcp47);
        if (std::string(e.bcp47) == "en-US") {
            EXPECT_EQ(std::string(e.reviewStatus), "source");
        } else {
            EXPECT_EQ(std::string(e.reviewStatus), "community-unreviewed");
        }
    }
    EXPECT_TRUE(rtlCodes.count("ur-IN"));
    EXPECT_TRUE(rtlCodes.count("ks-IN"));
    EXPECT_TRUE(rtlCodes.count("sd-IN"));
    EXPECT_FALSE(girishell::GiriLocale::isRtl("hi-IN"));
    EXPECT_FALSE(girishell::GiriLocale::isRtl("en-US"));

    // Verify key fallback works cleanly
    EXPECT_EQ(girishell::GiriLocale::translate("hi-IN", "welcome_tagline"),
              "कंप्यूटिंग का एक नया अनुभव।");
    EXPECT_EQ(girishell::GiriLocale::translate("unknown-XX", "welcome_tagline"),
              "A new way to experience computing.");
}

TEST(GiriLocaleTest, AtomicPersistenceAndRejection) {
    fs::path dir = makeTempDir("locale");
    std::string cfgPath = (dir / "locale.json").string();
    EXPECT_FALSE(girishell::GiriLocale::saveActiveLocale(cfgPath, "hi;rm -rf /"));
    EXPECT_TRUE(girishell::GiriLocale::saveActiveLocale(cfgPath, "ur-IN"));
    EXPECT_EQ(girishell::GiriLocale::loadActiveLocale(cfgPath), "ur-IN");
    EXPECT_TRUE(girishell::GiriLocale::isRtl(girishell::GiriLocale::loadActiveLocale(cfgPath)));
    fs::remove_all(dir);
}

TEST(StoreModelTest, ValidatorsFlatpakParserAndHistory) {
    EXPECT_TRUE(girishell::StoreModel::isValidDebianPackageName("vlc"));
    EXPECT_TRUE(girishell::StoreModel::isValidDebianPackageName("gnome-disk-utility"));
    EXPECT_FALSE(girishell::StoreModel::isValidDebianPackageName("--allow-unauthenticated"));
    EXPECT_FALSE(girishell::StoreModel::isValidDebianPackageName("vlc-"));
    EXPECT_FALSE(girishell::StoreModel::isValidDebianPackageName("vlc+"));
    EXPECT_FALSE(girishell::StoreModel::isValidDebianPackageName("vlc;id"));
    EXPECT_FALSE(girishell::StoreModel::isValidDebianPackageName("../evil"));

    EXPECT_TRUE(girishell::StoreModel::isValidFlatpakAppId("com.obsproject.Studio"));
    EXPECT_TRUE(girishell::StoreModel::isValidFlatpakAppId("md.obsidian.Obsidian"));
    EXPECT_FALSE(girishell::StoreModel::isValidFlatpakAppId("obs"));
    EXPECT_FALSE(girishell::StoreModel::isValidFlatpakAppId("com.evil;rm"));
    EXPECT_FALSE(girishell::StoreModel::isValidFlatpakAppId("../bad.app.id"));

    const std::string tsv =
        "com.obsproject.Studio\tOBS Studio\tStreaming and recording\t30.0\tflathub\n"
        "bad;id\tEvil\tRejected\t1.0\tflathub\n"
        "md.obsidian.Obsidian\tObsidian\tMarkdown notes\t1.5\tflathub\n";
    auto rows = girishell::StoreModel::parseFlatpakListOutput(tsv, false);
    ASSERT_EQ(rows.size(), 2u);
    EXPECT_EQ(rows[0].id, "com.obsproject.Studio");
    EXPECT_EQ(std::string(girishell::StoreModel::sourceBadge(rows[0].source)), "Flatpak (Flathub)");

    fs::path dir = makeTempDir("store_hist");
    std::string hp = (dir / "store-history.json").string();
    girishell::StoreHistoryEntry he{"2026-12-28T16:00:00Z", "install", "flatpak", "com.obsproject.Studio", true, "succeeded"};
    EXPECT_TRUE(girishell::StoreModel::appendHistoryAtomic(hp, he));
    auto loaded = girishell::StoreModel::loadHistory(hp);
    ASSERT_EQ(loaded.size(), 1u);
    EXPECT_EQ(loaded[0].appId, "com.obsproject.Studio");
    EXPECT_TRUE(loaded[0].ok);
    fs::remove_all(dir);
}

TEST(StoreUpdaterSharedLockTest, MutualExclusion) {
    fs::path dir = makeTempDir("shared_lock");
    std::string lp = (dir / "giri-pkg-tx.lock").string();
    girishell::UpdateOperationLock storeLock(lp);
    girishell::UpdateOperationLock updaterLock(lp);
    EXPECT_TRUE(storeLock.acquire());
    EXPECT_FALSE(updaterLock.acquire());
    storeLock.release();
    EXPECT_TRUE(updaterLock.acquire());
    updaterLock.release();
    fs::remove_all(dir);
}

TEST(CalamaresConfigValidatorTest, RejectsMissingAssetsAndAutologin) {
    fs::path dir = makeTempDir("calamares_bad");
    fs::create_directories(dir / "branding" / "giri");
    fs::create_directories(dir / "modules");
    {
        std::ofstream ofs(dir / "settings.conf");
        ofs << "sequence:\n - show: [welcome]\n";
    }
    {
        std::ofstream ofs(dir / "branding" / "giri" / "branding.desc");
        ofs << "images:\n  productLogo: \"logo.png\"\n  productIcon: \"icon.png\"\n  productWelcome: \"welcome.png\"\n";
    }
    {
        std::ofstream ofs(dir / "modules" / "users.conf");
        ofs << "doAutologin: true\n";
    }
    auto rep = girishell::CalamaresConfigValidator::validateDirectory(dir.string());
    EXPECT_FALSE(rep.ok);
    EXPECT_GE(rep.errors.size(), 4u);
    fs::remove_all(dir);
}

TEST(HardwareCompatAdvisorTest, NvidiaAndLegacySafetyRules) {
    auto nv = giri::shell::DriverCatalogModel::classifyGpuDriver(0x10deU, 0x2484U, "NVIDIA RTX", "nouveau", true, true, false);
    EXPECT_EQ(nv.status, giri::shell::DriverStatus::Available);
    EXPECT_NE(nv.notes.find("Never auto-installed"), std::string::npos);

    auto hd2000 = giri::shell::DriverCatalogModel::classifyGpuDriver(0x8086U, 0x0102U, "Intel HD 2000", "i915", true, true, false);
    EXPECT_TRUE(hd2000.legacyFallback);
    EXPECT_FALSE(hd2000.vulkanSupported);

    std::string reason;
    EXPECT_TRUE(giri::shell::DriverCatalogModel::validateDriverInstallSafety(0x10deU, "amd64", "debian", "nvidia-driver", reason));
    EXPECT_FALSE(giri::shell::DriverCatalogModel::validateDriverInstallSafety(0x10deU, "amd64", "debian", "curl|sh", reason));
}

TEST(R2UpdateBackendTest, CryptoObjectKeysAndEndpointRules) {
    // FIPS 180-4 test vector for "abc"
    EXPECT_EQ(girishell::R2UpdateSupport::sha256Hex("abc"),
              "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    EXPECT_EQ(girishell::R2UpdateSupport::sha256Hex(""),
              "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    // RFC 4231 Test Case 2 (HMAC-SHA256("Jefe", "what do ya want for nothing?"))
    EXPECT_EQ(girishell::R2UpdateSupport::hmacSha256Hex("Jefe", "what do ya want for nothing?"),
              "5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843");

    std::string key;
    EXPECT_TRUE(girishell::R2UpdateSupport::buildVersionedObjectKey("stable", "amd64", "manifest.json", key));
    EXPECT_EQ(key, "giri-os/v1/stable/amd64/manifest.json");
    EXPECT_FALSE(girishell::R2UpdateSupport::buildVersionedObjectKey("stable", "amd64", "../secret", key));
    EXPECT_FALSE(girishell::R2UpdateSupport::buildVersionedObjectKey("evil", "amd64", "manifest.json", key));
    EXPECT_FALSE(girishell::R2UpdateSupport::isSafeObjectKey("/abs/path"));
    EXPECT_FALSE(girishell::R2UpdateSupport::isSafeObjectKey("a//b"));

    EXPECT_TRUE(girishell::R2UpdateSupport::isAllowedEndpointUrl("https://updates.example.org", false));
    EXPECT_FALSE(girishell::R2UpdateSupport::isAllowedEndpointUrl("http://updates.example.org", false));
    EXPECT_FALSE(girishell::R2UpdateSupport::isAllowedEndpointUrl("http://127.0.0.1:8080", false));
    EXPECT_TRUE(girishell::R2UpdateSupport::isAllowedEndpointUrl("http://127.0.0.1:8080", true));
}

TEST(R2UpdateBackendTest, StrictEnvLoaderAndUsageCeilings) {
    fs::path dir = makeTempDir("r2_env");
    std::string envPath = (dir / ".env").string();
    std::string err;
    girishell::R2EnvConfig cfg;

    EXPECT_FALSE(girishell::R2UpdateSupport::loadPublisherEnvFile(envPath, cfg, err));

    // Write valid dummy test values (never real secrets) with insecure perms -> rejected
    {
        std::ofstream ofs(envPath);
        ofs << "R2_ACCOUNT_ID=dummyacct\n"
            << "R2_BUCKET=giri-test-bucket\n"
            << "R2_ACCESS_KEY_ID=dummy_key_id\n"
            << "R2_SECRET_ACCESS_KEY=super_secret_sentinel_xyz\n"
            << "R2_PUBLIC_BASE_URL=https://updates.example.org\n";
    }
    ::chmod(envPath.c_str(), 0644);
    EXPECT_FALSE(girishell::R2UpdateSupport::loadPublisherEnvFile(envPath, cfg, err));
    EXPECT_EQ(err.find("super_secret_sentinel_xyz"), std::string::npos);

    // Fix perms -> accepted without echoing secret
    ::chmod(envPath.c_str(), 0600);
    EXPECT_TRUE(girishell::R2UpdateSupport::loadPublisherEnvFile(envPath, cfg, err));
    EXPECT_TRUE(cfg.valid);
    EXPECT_EQ(cfg.bucket, "giri-test-bucket");

    // Usage ceilings enforce conservative 8 GiB / 800k / 8M limits
    std::string reason;
    girishell::R2UsageSnapshot u{"2026-12", 7ULL * 1024ULL * 1024ULL * 1024ULL, 1000, 5000};
    EXPECT_TRUE(girishell::R2UpdateSupport::checkPublishAllowed(u, 512ULL * 1024ULL * 1024ULL, 10, 0, reason));
    EXPECT_FALSE(girishell::R2UpdateSupport::checkPublishAllowed(u, 2ULL * 1024ULL * 1024ULL * 1024ULL, 10, 0, reason));

    std::string usagePath = (dir / "usage.json").string();
    EXPECT_TRUE(girishell::R2UpdateSupport::saveUsageAtomic(usagePath, u));
    auto loaded = girishell::R2UpdateSupport::loadUsage(usagePath);
    EXPECT_EQ(loaded.storageBytes, u.storageBytes);
    EXPECT_EQ(loaded.classAOps, 1000ULL);
    fs::remove_all(dir);
}

TEST(R2UpdateBackendTest, ReplaceableLocalMirrorAndManifestValidation) {
    fs::path dir = makeTempDir("r2_mirror");
    std::string objDir = (dir / "giri-os" / "v1" / "stable" / "amd64" / "pool").string();
    fs::create_directories(objDir);
    std::string payload = "fake-deb-payload-for-checksum-test";
    std::string debPath = objDir + "/giri-demo_0.1_amd64.deb";
    {
        std::ofstream ofs(debPath, std::ios::binary);
        ofs << payload;
    }
    std::string goodHash = girishell::R2UpdateSupport::sha256Hex(payload);
    std::string manifestJson =
        "{\n"
        "  \"schema_version\": 1,\n"
        "  \"product\": \"Giri OS\",\n"
        "  \"channel\": \"stable\",\n"
        "  \"arch\": \"amd64\",\n"
        "  \"version\": \"0.1.1\",\n"
        "  \"packages\": [{\n"
        "    \"name\": \"giri-demo\",\n"
        "    \"version\": \"0.1.1\",\n"
        "    \"arch\": \"amd64\",\n"
        "    \"object_path\": \"pool/giri-demo_0.1_amd64.deb\",\n"
        "    \"sha256\": \"" + goodHash + "\",\n"
        "    \"size_bytes\": " + std::to_string(payload.size()) + "\n"
        "  }]\n"
        "}\n";
    girishell::SignedReleaseManifest m;
    std::string err;
    EXPECT_TRUE(girishell::R2UpdateSupport::parseManifestJson(manifestJson, m, err));
    ASSERT_EQ(m.packages.size(), 1u);

    // Drop-in replacement backend (LocalDirectoryRepoBackend) requires zero write secrets
    girishell::LocalDirectoryRepoBackend localBackend(dir.string());
    EXPECT_FALSE(localBackend.requiresWriteCredentials());
    std::string dlPath;
    EXPECT_TRUE(girishell::R2UpdateSupport::fetchAndVerifyPackage(localBackend, m, m.packages[0], (dir / "out").string(), dlPath, err));

    // Tampered package rejected and deleted
    {
        std::ofstream ofs(debPath, std::ios::binary);
        ofs << "TAMPERED-deb-payload-same-length-!";
    }
    EXPECT_FALSE(girishell::R2UpdateSupport::fetchAndVerifyPackage(localBackend, m, m.packages[0], (dir / "out2").string(), dlPath, err));
    EXPECT_FALSE(fs::exists(dir / "out2" / "giri-demo_0.1_amd64.deb"));

    // Missing object returns 404
    auto miss = localBackend.fetchText("giri-os/v1/stable/amd64/does-not-exist");
    EXPECT_FALSE(miss.ok);
    EXPECT_EQ(miss.httpStatus, 404);
    fs::remove_all(dir);
}

TEST(FileOpsModelSecurityTest, ExclusiveCreateNoReplaceTrashAndRootGuards) {
    fs::path dir = makeTempDir("fileops_sec");
    fs::path work = dir / "work";
    fs::path trash = dir / "trash";
    fs::create_directories(work);
    fs::create_directories(trash);

    // Dangling symlink must NOT be followed or overwritten by createEmptyFile
    fs::path outsideTarget = dir / "outside-secret.txt";
    fs::path danglingLink = work / "newfile.txt";
    ASSERT_EQ(::symlink(outsideTarget.c_str(), danglingLink.c_str()), 0);
    auto createRes = girishell::FileOpsModel::createEmptyFile(work.string(), "newfile.txt");
    EXPECT_FALSE(createRes.ok);
    EXPECT_FALSE(fs::exists(outsideTarget));

    // Normal exclusive create works, second create refuses overwrite
    auto okCreate = girishell::FileOpsModel::createEmptyFile(work.string(), "alpha.txt");
    EXPECT_TRUE(okCreate.ok);
    EXPECT_FALSE(girishell::FileOpsModel::createEmptyFile(work.string(), "alpha.txt").ok);

    // renameEntry refuses replacing an existing destination (RENAME_NOREPLACE)
    auto okBeta = girishell::FileOpsModel::createEmptyFile(work.string(), "beta.txt");
    EXPECT_TRUE(okBeta.ok);
    {
        std::ofstream ofs(work / "alpha.txt");
        ofs << "alpha-data";
    }
    {
        std::ofstream ofs(work / "beta.txt");
        ofs << "beta-data";
    }
    EXPECT_FALSE(girishell::FileOpsModel::renameEntry((work / "alpha.txt").string(), "beta.txt").ok);
    EXPECT_TRUE(fs::exists(work / "alpha.txt"));
    {
        std::ifstream ifs(work / "beta.txt");
        std::string content;
        std::getline(ifs, content);
        EXPECT_EQ(content, "beta-data");
    }

    // moveToTrash + restoreFromTrash rejects traversal and symlinked .trashinfo
    auto mvRes = girishell::FileOpsModel::moveToTrash((work / "alpha.txt").string(), trash.string());
    EXPECT_TRUE(mvRes.ok);
    EXPECT_FALSE(fs::exists(work / "alpha.txt"));
    auto items = girishell::FileOpsModel::listTrash(trash.string());
    ASSERT_EQ(items.size(), 1u);

    EXPECT_FALSE(girishell::FileOpsModel::restoreFromTrash("../escape", trash.string()).ok);
    EXPECT_FALSE(girishell::FileOpsModel::restoreFromTrash("a/b", trash.string()).ok);

    fs::path fakeInfoTarget = dir / "fake.trashinfo";
    {
        std::ofstream ofs(fakeInfoTarget);
        ofs << "[Trash Info]\nPath=" << (work / "evil.txt").string() << "\nDeletionDate=2026-12-28T00:00:00\n";
    }
    fs::create_directories(trash / "files");
    fs::create_directories(trash / "info");
    {
        std::ofstream ofs(trash / "files" / "symitem");
        ofs << "payload";
    }
    ASSERT_EQ(::symlink(fakeInfoTarget.c_str(), (trash / "info" / "symitem.trashinfo").c_str()), 0);
    EXPECT_FALSE(girishell::FileOpsModel::restoreFromTrash("symitem", trash.string()).ok);

    // Valid restore succeeds
    EXPECT_TRUE(girishell::FileOpsModel::restoreFromTrash(items[0].id, trash.string()).ok);
    EXPECT_TRUE(fs::exists(work / "alpha.txt"));

    // emptyTrash refuses symlinked Trash/files directory
    fs::path symTrash = dir / "symtrash";
    fs::path victimDir = dir / "victim";
    fs::create_directories(symTrash);
    fs::create_directories(victimDir);
    {
        std::ofstream ofs(victimDir / "keep.txt");
        ofs << "must-survive";
    }
    ASSERT_EQ(::symlink(victimDir.c_str(), (symTrash / "files").c_str()), 0);
    EXPECT_FALSE(girishell::FileOpsModel::emptyTrash(symTrash.string()).ok);
    EXPECT_TRUE(fs::exists(victimDir / "keep.txt"));

    // Root normalization guards reject "/", "/.", and "/.."
    EXPECT_FALSE(girishell::FileOpsModel::removeEntryRecursive("/").ok);
    EXPECT_FALSE(girishell::FileOpsModel::removeEntryRecursive("/.").ok);
    EXPECT_FALSE(girishell::FileOpsModel::removeEntryRecursive("/..").ok);

    fs::remove_all(dir);
}

TEST(UpdateClientSecurityTest, AptArgsAndMirrorSpoofRejected) {
    EXPECT_TRUE(girishell::UpdateClient::areAptArgsSafe({"upgrade"}));
    EXPECT_FALSE(girishell::UpdateClient::areAptArgsSafe({"-o", "APT::Get::AllowUnauthenticated=true", "upgrade"}));
    EXPECT_FALSE(girishell::UpdateClient::areAptArgsSafe({"-oAcquire::https::Verify-Peer=false", "update"}));
    EXPECT_FALSE(girishell::UpdateClient::areAptArgsSafe({"-c", "/tmp/evil.conf", "update"}));
    EXPECT_FALSE(girishell::UpdateClient::areAptArgsSafe({"--config-file=/tmp/evil.conf", "update"}));
    EXPECT_FALSE(girishell::UpdateClient::areAptArgsSafe({"--force-yes", "upgrade"}));
    EXPECT_FALSE(girishell::UpdateClient::areAptArgsSafe({"--allow-releaseinfo-change", "update"}));
    EXPECT_FALSE(girishell::UpdateClient::areAptArgsSafe({"--allow-downgrades", "upgrade"}));
    EXPECT_FALSE(girishell::UpdateClient::areAptArgsSafe({"Dir::Etc::Trusted=/tmp/evil.gpg"}));
    EXPECT_FALSE(girishell::UpdateClient::areAptArgsSafe({"APT::Update::Pre-Invoke=id"}));
    EXPECT_FALSE(girishell::UpdateClient::areAptArgsSafe({"Acquire::Check-Date=false"}));
    EXPECT_FALSE(girishell::UpdateClient::areAptArgsSafe({"Acquire::AllowDowngradeToInsecureRepositories=true"}));

    // Substring spoof must NOT count as official Debian mirror
    fs::path dir = makeTempDir("apt_spoof");
    fs::create_directories(dir / "etc" / "apt");
    {
        std::ofstream ofs(dir / "etc" / "apt" / "sources.list");
        ofs << "deb http://evil.example/deb.debian.org/debian bookworm main\n";
    }
    girishell::UpdateClient spoofClient(dir.string());
    auto spoofAudit = spoofClient.inspectAptSources();
    EXPECT_FALSE(spoofAudit.officialDebianActive);

    // Genuine HTTPS Debian mirror passes
    {
        std::ofstream ofs(dir / "etc" / "apt" / "sources.list");
        ofs << "deb https://deb.debian.org/debian bookworm main\n";
    }
    auto goodAudit = spoofClient.inspectAptSources();
    EXPECT_TRUE(goodAudit.officialDebianActive);

    // Reboot-required flag honors rootPrefix
    EXPECT_FALSE(spoofClient.isRebootRequired());
    fs::create_directories(dir / "var" / "run");
    {
        std::ofstream ofs(dir / "var" / "run" / "reboot-required");
        ofs << "*** System restart required ***\n";
    }
    EXPECT_TRUE(spoofClient.isRebootRequired());

    fs::remove_all(dir);
}

}  // namespace
