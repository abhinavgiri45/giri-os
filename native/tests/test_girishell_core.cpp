#include <gtest/gtest.h>

#include <cstring>
#include <filesystem>
#include <fstream>
#include <unistd.h>
#include <vector>

#include "girishell/AccessibilityConfig.hpp"
#include "girishell/AppDiscovery.hpp"
#include "girishell/UpdateClient.hpp"
#include "girishell/ConfigStore.hpp"
#include "girishell/DockModel.hpp"
#include "girishell/LockLayout.hpp"
#include "girishell/OverlayCoordinator.hpp"
#include "girishell/PersonalizationConfig.hpp"

using namespace giri::shell;

namespace {

giri_sys_window_info_t makeWin(std::uint64_t wid, const char* title, const char* cls, bool active, bool minimized) {
    giri_sys_window_info_t w{};
    w.wid = wid;
    w.active = active;
    w.minimized = minimized;
    std::strncpy(w.title, title, sizeof(w.title) - 1U);
    std::strncpy(w.wm_class, cls, sizeof(w.wm_class) - 1U);
    std::strncpy(w.wm_instance, cls, sizeof(w.wm_instance) - 1U);
    return w;
}

}  // namespace

TEST(GiriShellCoreTest, OverlayCoordinatorTransitionsAndRimRoles) {
    OverlayCoordinator coord;
    int events = 0;
    coord.subscribe([&events](OverlayState, OverlayState, std::uint64_t) { ++events; });

    EXPECT_EQ(coord.state(), OverlayState::Idle);
    EXPECT_STREQ(coord.dockRimRole(), "dock_border");
    EXPECT_TRUE(coord.transition(OverlayState::Launcher));
    EXPECT_FALSE(coord.transition(OverlayState::Launcher));
    EXPECT_STREQ(coord.dockRimRole(), "accent_cyan");
    EXPECT_TRUE(coord.transition(OverlayState::QuickSettings));
    EXPECT_STREQ(coord.dockRimRole(), "accent_blue");
    EXPECT_TRUE(coord.transition(OverlayState::Notifications));
    EXPECT_STREQ(coord.dockRimRole(), "accent_cyan");
    EXPECT_TRUE(coord.transition(OverlayState::Session));
    EXPECT_STREQ(coord.dockRimRole(), "divider");
    EXPECT_TRUE(coord.closeAll());
    EXPECT_EQ(coord.state(), OverlayState::Idle);
    EXPECT_EQ(events, 5);
    EXPECT_EQ(coord.generation(), 5ULL);
}

TEST(GiriShellCoreTest, DockModelHandlesLifecycleMultiWindowAndPersistentPins) {
    DockModel model;
    const std::size_t baseCount = model.pins().size();

    // Closed app -> Launch
    auto decClosed = model.decideClick("giri-terminal", {});
    EXPECT_EQ(decClosed.action, DockClickAction::Launch);

    // Single active window -> Minimize
    std::vector<giri_sys_window_info_t> wins = {
        makeWin(101, "Terminal 1", "xterm", true, false),
        makeWin(201, "Mousepad", "mousepad", false, false),
        makeWin(301, "Viewnior", "viewnior", false, true),
    };
    EXPECT_EQ(model.decideClick("giri-terminal", wins).action, DockClickAction::Minimize);
    EXPECT_EQ(model.decideClick("giri-editor", wins).action, DockClickAction::Activate);
    EXPECT_EQ(model.decideClick("giri-images", wins).action, DockClickAction::Restore);

    // Multi-window active -> CycleNext
    wins.push_back(makeWin(102, "Terminal 2", "xterm", false, false));
    auto decCycle = model.decideClick("giri-terminal", wins);
    EXPECT_EQ(decCycle.action, DockClickAction::CycleNext);
    EXPECT_EQ(decCycle.targetWid, 102ULL);

    // Unpinned running window appears dynamically; disappears when closed
    wins.push_back(makeWin(401, "Calc", "galculator", false, false));
    auto slotsOpen = model.computeSlots(wins);
    bool foundCalc = false;
    for (const auto& s : slotsOpen) {
        if (s.appId == "galculator") {
            foundCalc = true;
            EXPECT_FALSE(s.pinned);
            EXPECT_EQ(s.state, GIRI_WIN_RUNNING);
        }
    }
    EXPECT_TRUE(foundCalc);

    // Pinning dedups cleanly & unpin removes
    DockPinEntry notes{"org.example.Notes.desktop", "Notes", "", {}, true, false};
    EXPECT_TRUE(model.pinApp(notes));
    EXPECT_FALSE(model.pinApp(notes));
    EXPECT_TRUE(model.isPinned("org.example.notes"));
    EXPECT_EQ(model.decideClick("org.example.notes", {}).action, DockClickAction::Unavailable);
    EXPECT_TRUE(model.unpinApp("org.example.notes"));
    model.restoreDefaults();
    EXPECT_EQ(model.pins().size(), baseCount);
}

TEST(GiriShellCoreTest, PersonalizationConfigValidationPreviewAndLowPowerPreset) {
    PersonalizationConfig cfg;
    cfg.beginPreview();
    cfg.appearance().accentHex = "not-a-color";
    cfg.appearance().transparencyIntensity = 999;
    cfg.appearance().blurIntensity = -10;
    cfg.desktop().dockIconSize = 99;
    cfg.desktop().lockTimeoutSeconds = 5;
    cfg.validate();

    EXPECT_EQ(cfg.appearance().accentHex, "#00d2ff");
    EXPECT_EQ(cfg.appearance().transparencyIntensity, 100);
    EXPECT_EQ(cfg.appearance().blurIntensity, 0);
    EXPECT_EQ(cfg.desktop().dockIconSize, 34);
    EXPECT_EQ(cfg.desktop().lockTimeoutSeconds, 30);

    EXPECT_TRUE(cfg.revertPreview());
    EXPECT_EQ(cfg.appearance().transparencyIntensity, 72);

    cfg.applyLowPowerPreset();
    EXPECT_EQ(cfg.appearance().surfaceStyle, SurfaceStyle::Balanced);
    EXPECT_EQ(cfg.appearance().blurIntensity, 0);
    EXPECT_TRUE(cfg.appearance().reducedMotion);
    EXPECT_EQ(cfg.desktop().dockSize, DockSize::Compact);
}

TEST(GiriShellCoreTest, LockLayoutCircleFreeZeroOverlapAcrossAllSixResolutions) {
    const std::vector<std::pair<int, int>> sizes = {
        {1920, 1080}, {1600, 900}, {1366, 768}, {1280, 720}, {1024, 768}, {800, 600}
    };
    for (const auto& [w, h] : sizes) {
        const auto g = computeLockLayout(w, h);
        EXPECT_GT(g.cardY0, g.dateY + g.dateSize);
        EXPECT_LT(g.badgeY0 + g.badgeSize, g.nameY);
        EXPECT_GT(g.promptY0, g.handleY + 14);
        EXPECT_LT(g.promptY1, g.securityCaptionY);
        EXPECT_LT(g.securityCaptionY + 12, g.cardY1);
    }
    EXPECT_DOUBLE_EQ(computeSlideOffset(0, 10, 0.0, 100.0, false), 0.0);
    EXPECT_DOUBLE_EQ(computeSlideOffset(10, 10, 0.0, 100.0, false), 100.0);
    EXPECT_DOUBLE_EQ(computeSlideOffset(2, 10, 0.0, 100.0, true), 100.0);
}

TEST(GiriShellCoreTest, AppDiscoveryParsesFiltersAndRejectsShellInjection) {
    EXPECT_TRUE(parseExecArgv("kitty ; rm -rf /").empty());
    EXPECT_TRUE(parseExecArgv("foo && bar").empty());
    EXPECT_TRUE(parseExecArgv("foo | bar").empty());
    const auto argv = parseExecArgv("/usr/bin/thunar --new-window %U");
    ASSERT_EQ(argv.size(), 2U);
    EXPECT_EQ(argv[0], "/usr/bin/thunar");
    EXPECT_EQ(argv[1], "--new-window");

    const auto tmp = std::filesystem::temp_directory_path() / ("giri_apps_" + std::to_string(::getpid()));
    std::filesystem::create_directories(tmp);
    {
        std::ofstream ofs(tmp / "demo.desktop");
        ofs << "[Desktop Entry]\nType=Application\nName=DemoIDE\nExec=/bin/sh %f\nCategories=Development;\nComment=Code\n";
    }
    {
        std::ofstream ofs(tmp / "hidden.desktop");
        ofs << "[Desktop Entry]\nType=Application\nName=HiddenApp\nExec=/bin/sh\nNoDisplay=true\n";
    }
    const auto apps = discoverApplications({tmp.string()}, false);
    ASSERT_EQ(apps.size(), 1U);
    EXPECT_EQ(apps[0].name, "DemoIDE");
    EXPECT_EQ(apps[0].category, "Dev");
    EXPECT_EQ(filterApplications(apps, "Dev", "demo").size(), 1U);
    EXPECT_TRUE(filterApplications(apps, "Media", "").empty());

    std::error_code ec;
    std::filesystem::remove_all(tmp, ec);
}

TEST(GiriShellCoreTest, ConfigStoreRoundTripAtomicAndCorruptRecovery) {
    const auto tmp = std::filesystem::temp_directory_path() / ("giri_cfg_" + std::to_string(::getpid()));
    std::error_code ec;
    std::filesystem::remove_all(tmp, ec);

    ConfigStore store(tmp.string());
    PersonalizationConfig cfg;
    DockModel dock;
    cfg.appearance().themeMode = ThemeMode::Light;
    cfg.appearance().accentHex = "#2563eb";
    cfg.appearance().blurIntensity = 25;
    cfg.desktop().clock24h = false;
    cfg.desktop().dockSize = DockSize::Compact;
    dock.pinApp({"org.example.app", "ExampleApp", "", {"example"}, true, true});
    ASSERT_TRUE(store.save(cfg, dock));

    PersonalizationConfig loadedCfg;
    DockModel loadedDock;
    ASSERT_TRUE(store.load(loadedCfg, loadedDock));
    EXPECT_EQ(loadedCfg.appearance().themeMode, ThemeMode::Light);
    EXPECT_EQ(loadedCfg.appearance().accentHex, "#2563eb");
    EXPECT_EQ(loadedCfg.appearance().blurIntensity, 25);
    EXPECT_FALSE(loadedCfg.desktop().clock24h);
    EXPECT_EQ(loadedCfg.desktop().dockSize, DockSize::Compact);
    EXPECT_TRUE(loadedDock.isPinned("org.example.app"));

    // Matchers persist across restart AND default pins retain canonical matchers (no duplicate xterm slot)
    EXPECT_TRUE(loadedDock.isPinned("giri-terminal"));
    std::vector<giri_sys_window_info_t> termWins = {
        makeWin(501, "Terminal", "xterm", true, false),
    };
    const auto slotsAfterReload = loadedDock.computeSlots(termWins);
    int termSlots = 0;
    for (const auto& s : slotsAfterReload) {
        if (s.appId == "giri-terminal") {
            EXPECT_TRUE(s.pinned);
            EXPECT_EQ(s.state, GIRI_WIN_ACTIVE);
            ++termSlots;
        }
        EXPECT_NE(s.appId, "xterm");
    }
    EXPECT_EQ(termSlots, 1);

    // Custom pin matchers persist cleanly across reload
    std::vector<giri_sys_window_info_t> customWins = {
        makeWin(502, "Example", "example", false, false),
    };
    bool customMatchedPinned = false;
    for (const auto& s : loadedDock.computeSlots(customWins)) {
        if (s.appId == "org.example.app") {
            customMatchedPinned = s.pinned && s.state == GIRI_WIN_RUNNING;
        }
    }
    EXPECT_TRUE(customMatchedPinned);

    // Empty explicit pin list persists instead of resurrecting defaults
    loadedDock.clearPins();
    ASSERT_TRUE(store.save(loadedCfg, loadedDock));
    DockModel emptyLoaded;
    ASSERT_TRUE(store.load(loadedCfg, emptyLoaded));
    EXPECT_TRUE(emptyLoaded.pins().empty());

    // Unavailable pin honesty
    loadedDock.restoreDefaults();
    EXPECT_TRUE(loadedDock.setPinAvailable("giri-editor", false));
    EXPECT_EQ(loadedDock.decideClick("giri-editor", {}).action, DockClickAction::Unavailable);

    // Corrupt file recovers safely to defaults without crashing
    {
        std::ofstream ofs(store.appearancePath());
        ofs << "{{{corrupt";
    }
    PersonalizationConfig recCfg;
    DockModel recDock;
    EXPECT_TRUE(store.load(recCfg, recDock));
    EXPECT_TRUE(PersonalizationConfig::isValidHexColor(recCfg.appearance().accentHex));

    std::filesystem::remove_all(tmp, ec);
}

TEST(GiriShellCoreTest, DockReorderAndMovePersist) {
    DockModel dock;
    const auto orig = dock.pins();
    ASSERT_GE(orig.size(), 3u);
    const std::string first = orig[0].appId;
    const std::string second = orig[1].appId;
    EXPECT_FALSE(dock.movePinBy(first, -1));
    EXPECT_TRUE(dock.movePinBy(first, 1));
    EXPECT_EQ(dock.pins()[0].appId, second);
    EXPECT_EQ(dock.pins()[1].appId, first);
    EXPECT_TRUE(dock.reorderPin(first, orig[2].appId));
    EXPECT_EQ(dock.pins()[2].appId, first);
}

TEST(GiriShellCoreTest, AccessibilityConfigPersistenceAndSttConsentGate) {
    const auto tmp = std::filesystem::temp_directory_path() / "giri_test_a11y_cfg";
    std::error_code ec;
    std::filesystem::remove_all(tmp, ec);
    std::filesystem::create_directories(tmp, ec);
    const std::string path = AccessibilityConfig::defaultPath(tmp.string());

    AccessibilitySettings s;
    s.screenReaderEnabled = true;
    s.oskEnabled = true;
    s.oskLayout = "fr";
    s.ttsEnabled = true;
    s.ttsRate = 25;
    s.ttsVoice = "en;rm -rf /";
    s.sttConsentGranted = false;
    s.sttEnabled = true; // Must be forced false without explicit consent
    s.highContrast = true;
    s.textScalePct = 140;
    s.cursorSize = 48;
    s.magnifierEnabled = true;
    s.magnifierZoomPct = 250;
    s.stickyKeys = true;
    s.visualBell = true;
    s.captionsEnabled = true;
    s.captionFontSize = 22;

    ASSERT_TRUE(AccessibilityConfig::save(path, s));
    AccessibilitySettings loaded;
    ASSERT_TRUE(AccessibilityConfig::load(path, loaded));
    EXPECT_TRUE(loaded.screenReaderEnabled);
    EXPECT_TRUE(loaded.oskEnabled);
    EXPECT_EQ(loaded.oskLayout, "fr");
    EXPECT_EQ(loaded.ttsRate, 25);
    EXPECT_EQ(loaded.ttsVoice.find(';'), std::string::npos);
    EXPECT_FALSE(loaded.sttEnabled);
    EXPECT_TRUE(loaded.highContrast);
    EXPECT_EQ(loaded.textScalePct, 140);
    EXPECT_EQ(loaded.cursorSize, 48);
    EXPECT_EQ(loaded.magnifierZoomPct, 250);
    EXPECT_TRUE(loaded.stickyKeys);
    EXPECT_TRUE(loaded.visualBell);
    EXPECT_TRUE(loaded.captionsEnabled);
    EXPECT_EQ(loaded.captionFontSize, 22);

    std::filesystem::remove_all(tmp, ec);
}

TEST(GiriShellCoreTest, UpdateClientFlagsInsecureAptOptions) {
    const auto tmp = std::filesystem::temp_directory_path() / "giri_test_apt_audit";
    std::error_code ec;
    std::filesystem::remove_all(tmp, ec);
    std::filesystem::create_directories(tmp / "etc/apt", ec);
    {
        std::ofstream ofs(tmp / "etc/apt/sources.list");
        ofs << "deb [trusted=yes] http://deb.debian.org/debian bookworm main\n";
    }
    girishell::UpdateClient uc(tmp.string());
    const auto audit = uc.inspectAptSources();
    EXPECT_NE(audit.summary.find("WARNING: Insecure APT option"), std::string::npos);
    EXPECT_NE(audit.summary.find("NOTE: Plain HTTP mirror"), std::string::npos);
    std::filesystem::remove_all(tmp, ec);
}
