#include <gtest/gtest.h>

#include "girishell/DriverCatalogModel.hpp"
#include "girishell/TopbarModel.hpp"

extern "C" {
#include "girisys/girisys.h"
}

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

namespace fs = std::filesystem;

namespace {

fs::path makeTempDir(const std::string& tag) {
    fs::path dir = fs::temp_directory_path() / ("giri_topbar_drv_test_" + tag);
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir, ec);
    return dir;
}

TEST(TopbarModelTest, MathematicalCenteringAcrossResolutions) {
    const int widths[] = {800, 1024, 1280, 1366, 1440, 1920};
    for (int w : widths) {
        // Severely asymmetric left vs right widths must NOT shift clock center.
        const auto lay1 = giri::shell::TopbarModel::computeThreeZoneGeometry(w, 80, 190, 420);
        const auto lay2 = giri::shell::TopbarModel::computeThreeZoneGeometry(w, 340, 190, 120);
        EXPECT_EQ(lay1.center.x, (w - lay1.center.width) / 2);
        EXPECT_EQ(lay2.center.x, (w - lay2.center.width) / 2);
        EXPECT_EQ(lay1.center.x, lay2.center.x);
        EXPECT_LE(lay1.left.x + lay1.left.width, lay1.center.x);
        EXPECT_GE(lay1.right.x, lay1.center.x + lay1.center.width);
        EXPECT_LE(lay2.left.x + lay2.left.width, lay2.center.x);
        EXPECT_GE(lay2.right.x, lay2.center.x + lay2.center.width);
        EXPECT_LE(lay1.right.x + lay1.right.width, w);
    }
    // Verify clipping flags trigger cleanly when side zones exceed available half-width.
    const auto tight = giri::shell::TopbarModel::computeThreeZoneGeometry(800, 500, 190, 500);
    EXPECT_TRUE(tight.leftClipped);
    EXPECT_TRUE(tight.rightClipped);
    EXPECT_EQ(tight.center.x, (800 - tight.center.width) / 2);
}

TEST(TopbarModelTest, CorruptJsonAndInvalidTimezoneAndSymlinkSafety) {
    giri::shell::TopbarModel tm;
    EXPECT_FALSE(tm.fromJson(""));
    EXPECT_FALSE(tm.fromJson("not-json-at-all"));

    EXPECT_TRUE(tm.fromJson(R"json({"clock_24h": false, "timezone": "../etc/passwd", "date_format": "$(id)"})json"));
    EXPECT_FALSE(tm.config().clock24h);
    EXPECT_TRUE(tm.config().timezone.empty());
    EXPECT_EQ(tm.config().dateFormat, "ddd MMM d");

    EXPECT_TRUE(tm.isValidTimezoneId(""));
    EXPECT_TRUE(tm.isValidTimezoneId("Asia/Kolkata"));
    EXPECT_TRUE(tm.isValidTimezoneId("Etc/UTC"));
    EXPECT_FALSE(tm.isValidTimezoneId("../etc/shadow"));
    EXPECT_FALSE(tm.isValidTimezoneId("/etc/localtime"));
    EXPECT_FALSE(tm.isValidTimezoneId("UTC;id"));

#if defined(__linux__) || defined(__unix__)
    const fs::path dir = makeTempDir("symlink");
    const fs::path target = dir / "real.json";
    const fs::path link = dir / "link.json";
    {
        std::ofstream ofs(target);
        ofs << R"({"clock_24h": false})";
    }
    std::error_code ec;
    fs::create_symlink(target, link, ec);
    if (!ec) {
        giri::shell::TopbarModel loaded;
        EXPECT_FALSE(loaded.loadFromFile(link.string()));
        giri_sys_recording_t rec{};
        EXPECT_EQ(giri_sys_query_recording_state(link.c_str(), &rec), GIRI_SYS_OK);
        EXPECT_FALSE(rec.active);
    }
    fs::remove_all(dir);
#endif
}

TEST(DriverCatalogModelTest, AllSixDriverStatusNamesDefined) {
    EXPECT_STREQ(giri::shell::DriverCatalogModel::statusName(giri::shell::DriverStatus::Installed), "Installed");
    EXPECT_STREQ(giri::shell::DriverCatalogModel::statusName(giri::shell::DriverStatus::Available), "Available");
    EXPECT_STREQ(giri::shell::DriverCatalogModel::statusName(giri::shell::DriverStatus::FirmwareMissing), "Firmware Missing");
    EXPECT_STREQ(giri::shell::DriverCatalogModel::statusName(giri::shell::DriverStatus::Unsupported), "Unsupported");
    EXPECT_STREQ(giri::shell::DriverCatalogModel::statusName(giri::shell::DriverStatus::DetectedNotOperational), "Detected, Not Operational");
    EXPECT_STREQ(giri::shell::DriverCatalogModel::statusName(giri::shell::DriverStatus::RebootRequired), "Reboot Required");
}

TEST(TopbarModelTest, PinReorderPersistRestoreAndValidation) {
    const fs::path dir = makeTempDir("pins");
    const std::string cfgPath = (dir / "topbar-pins.json").string();

    giri::shell::TopbarModel tm;
    EXPECT_FALSE(tm.pinApp({"bad;id", "Bad", "app", false, true}));
    EXPECT_FALSE(tm.pinApp({"ok-id", "Modern", "app", false, true}));
    EXPECT_FALSE(tm.pinApp({"ok-id", "Core", "app", false, true}));
    EXPECT_FALSE(tm.pinApp({"ok-id", "Dev", "app", false, true}));
    EXPECT_FALSE(tm.pinApp({"ok-id", "Game", "app", false, true}));
    EXPECT_FALSE(tm.pinApp({"ok-id", "Media", "app", false, true}));

    EXPECT_TRUE(tm.pins().empty());
    EXPECT_TRUE(tm.pinApp({"giri-files", "Files", "app", false, true}));
    EXPECT_TRUE(tm.pinApp({"giri-terminal", "Terminal", "app", false, true}));
    EXPECT_TRUE(tm.pinApp({"giri-control", "Settings", "system", true, true}));
    EXPECT_FALSE(tm.pinApp({"giri-control", "Settings", "system", true, true}));
    ASSERT_EQ(tm.pins().size(), 3u);
    EXPECT_TRUE(tm.movePin(2, 0));
    EXPECT_EQ(tm.pins()[0].id, "giri-control");

    tm.config().clock24h = false;
    tm.config().showSeconds = true;
    tm.config().dateFormat = "yyyy-MM-dd";
    tm.config().timezone = "UTC";
    tm.config().showNotificationsShortcut = true;
    tm.config().showMicIndicator = false;
    EXPECT_TRUE(tm.saveToFile(cfgPath));

    giri::shell::TopbarModel loaded;
    EXPECT_TRUE(loaded.loadFromFile(cfgPath));
    EXPECT_FALSE(loaded.config().clock24h);
    EXPECT_TRUE(loaded.config().showSeconds);
    EXPECT_EQ(loaded.config().dateFormat, "yyyy-MM-dd");
    EXPECT_EQ(loaded.config().timezone, "UTC");
    EXPECT_TRUE(loaded.config().showNotificationsShortcut);
    EXPECT_FALSE(loaded.config().showMicIndicator);
    ASSERT_EQ(loaded.pins().size(), 3u);
    EXPECT_EQ(loaded.pins()[0].id, "giri-control");

    EXPECT_TRUE(loaded.unpinApp("giri-terminal"));
    EXPECT_FALSE(loaded.isPinned("giri-terminal"));

    EXPECT_TRUE(loaded.setPinAvailable("giri-files", false));
    EXPECT_FALSE(loaded.pins()[1].available);

    loaded.restoreDefaults();
    EXPECT_TRUE(loaded.config().clock24h);
    EXPECT_FALSE(loaded.config().showSeconds);
    EXPECT_TRUE(loaded.pins().empty());

    fs::remove_all(dir);
}

TEST(TopbarModelTest, DateFormatSanitizationRejectsArbitraryStrings) {
    EXPECT_EQ(giri::shell::TopbarModel::sanitizeDateFormat("yyyy-MM-dd"), "yyyy-MM-dd");
    EXPECT_EQ(giri::shell::TopbarModel::sanitizeDateFormat("$(whoami)"), "ddd MMM d");
    EXPECT_EQ(giri::shell::TopbarModel::sanitizeDateFormat("bad format"), "ddd MMM d");
}

TEST(DriverCatalogModelTest, GpuClassificationAcrossVendors) {
    // Intel HD 2000 Desktop (i5-2400) — legacy, NO Vulkan
    const auto hd2000 = giri::shell::DriverCatalogModel::classifyGpuDriver(
        0x8086U, 0x0102U, "Intel HD Graphics 2000", "i915", true, true, false);
    EXPECT_EQ(hd2000.status, giri::shell::DriverStatus::Installed);
    EXPECT_FALSE(hd2000.vulkanSupported);
    EXPECT_TRUE(hd2000.legacyFallback);

    // Intel HD 2000 without KMS -> DetectedNotOperational
    const auto hd2000NoKms = giri::shell::DriverCatalogModel::classifyGpuDriver(
        0x8086U, 0x0102U, "Intel HD Graphics 2000", "none", false, true, false);
    EXPECT_EQ(hd2000NoKms.status, giri::shell::DriverStatus::DetectedNotOperational);
    EXPECT_FALSE(hd2000NoKms.vulkanSupported);

    // AMD missing firmware
    const auto amdNoFw = giri::shell::DriverCatalogModel::classifyGpuDriver(
        0x1002U, 0x73dfU, "AMD Radeon RX", "amdgpu", false, false, false);
    EXPECT_EQ(amdNoFw.status, giri::shell::DriverStatus::FirmwareMissing);
    EXPECT_EQ(amdNoFw.recommendedPackage, "firmware-amd-graphics");

    // NVIDIA nouveau active -> proprietary optional (Available), never auto-forced
    const auto nvNouveau = giri::shell::DriverCatalogModel::classifyGpuDriver(
        0x10deU, 0x2484U, "NVIDIA GeForce", "nouveau", true, true, false);
    EXPECT_EQ(nvNouveau.status, giri::shell::DriverStatus::Available);
    EXPECT_EQ(nvNouveau.recommendedPackage, "nvidia-driver");

    // VirtualBox VMSVGA -> virtualized fallback
    const auto vbox = giri::shell::DriverCatalogModel::classifyGpuDriver(
        0x15adU, 0x0405U, "VMware SVGA II Adapter", "vmwgfx", true, true, false);
    EXPECT_EQ(vbox.status, giri::shell::DriverStatus::Installed);
    EXPECT_TRUE(vbox.legacyFallback);
    EXPECT_FALSE(vbox.vulkanSupported);

    // Unknown vendor -> Unsupported
    const auto unk = giri::shell::DriverCatalogModel::classifyGpuDriver(
        0x9999U, 0x1234U, "Unknown VGA", "", false, false, false);
    EXPECT_EQ(unk.status, giri::shell::DriverStatus::Unsupported);
}

TEST(DriverCatalogModelTest, SafetyValidatorBlocksInjectionAndMismatch) {
    std::string reason;
    EXPECT_TRUE(giri::shell::DriverCatalogModel::validateDriverInstallSafety(
        0x8086U, "amd64", "girios", "xserver-xorg-video-intel", reason));
    EXPECT_TRUE(giri::shell::DriverCatalogModel::validateDriverInstallSafety(
        0x1002U, "x86_64", "debian", "firmware-amd-graphics", reason));

    // Reject shell injection
    EXPECT_FALSE(giri::shell::DriverCatalogModel::validateDriverInstallSafety(
        0x8086U, "amd64", "debian", "mesa-va-drivers;rm -rf /", reason));
    EXPECT_FALSE(giri::shell::DriverCatalogModel::validateDriverInstallSafety(
        0x8086U, "amd64", "debian", "$(id)", reason));

    // Reject cross-vendor mismatch (NVIDIA driver on Intel HD 2000)
    EXPECT_FALSE(giri::shell::DriverCatalogModel::validateDriverInstallSafety(
        0x8086U, "amd64", "debian", "nvidia-driver", reason));

    // Reject unsupported OS/arch
    EXPECT_FALSE(giri::shell::DriverCatalogModel::validateDriverInstallSafety(
        0x8086U, "arm64", "debian", "xserver-xorg-video-intel", reason));
    EXPECT_FALSE(giri::shell::DriverCatalogModel::validateDriverInstallSafety(
        0x8086U, "amd64", "windows", "xserver-xorg-video-intel", reason));
}

TEST(DriverCatalogModelTest, SysfsDiscoveryWebcamInputAndRecording) {
    const fs::path root = makeTempDir("sysfs");
    fs::create_directories(root / "sys/class/video4linux/video0");
    {
        std::ofstream ofs(root / "sys/class/video4linux/video0/name");
        ofs << "Integrated HD Webcam\n";
    }
    fs::create_directories(root / "sys/class/input/event3/device");
    {
        std::ofstream ofs(root / "sys/class/input/event3/device/name");
        ofs << "AT Translated Set 2 keyboard\n";
    }
    fs::create_directories(root / "sys/class/usbmisc/lp0");

    const auto cams = giri::shell::DriverCatalogModel::discoverVideoDevices(root.string());
    ASSERT_EQ(cams.size(), 1u);
    EXPECT_NE(cams[0].name.find("Integrated HD Webcam"), std::string::npos);

    const auto inputs = giri::shell::DriverCatalogModel::discoverInputDevices(root.string());
    ASSERT_EQ(inputs.size(), 1u);
    EXPECT_NE(inputs[0].name.find("keyboard"), std::string::npos);

    const auto printers = giri::shell::DriverCatalogModel::discoverPrinterHints(root.string());
    ASSERT_EQ(printers.size(), 1u);

    // Also test libgirisys read-only webcam API against same injectable sysroot
    giri_sys_options_t opts{};
    const std::string rootStr = root.string();
    opts.sysroot = rootStr.c_str();
    giri_sys_webcam_t wc{};
    EXPECT_EQ(giri_sys_query_webcam(&opts, &wc), GIRI_SYS_OK);
    EXPECT_TRUE(wc.available);
    EXPECT_EQ(wc.device_count, 1u);
    EXPECT_STREQ(wc.primary_node, "video0");

    // Recording state file missing -> active == false
    const std::string missingState = (root / "no-rec.state").string();
    giri_sys_recording_t rec{};
    EXPECT_EQ(giri_sys_query_recording_state(missingState.c_str(), &rec), GIRI_SYS_OK);
    EXPECT_FALSE(rec.active);

    // Stale/bogus PID -> active == false (never fakes recording)
    const std::string staleState = (root / "stale-rec.state").string();
    {
        std::ofstream ofs(staleState);
        ofs << "pid=999999\napp=TestRecorder\n";
    }
    EXPECT_EQ(giri_sys_query_recording_state(staleState.c_str(), &rec), GIRI_SYS_OK);
    EXPECT_FALSE(rec.active);

    fs::remove_all(root);
}

}  // namespace
