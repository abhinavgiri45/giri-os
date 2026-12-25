#include <gtest/gtest.h>

#include "girishell/DockModel.hpp"
#include "girishell/TopbarModel.hpp"

#include <filesystem>
#include <string>

namespace fs = std::filesystem;

namespace {

using giri::shell::ClockSnapshot;
using giri::shell::DockModel;
using giri::shell::TopbarConfig;
using giri::shell::TopbarModel;

TEST(ClockDateTest, ContinuousMinuteHourAndMidnightRollover) {
    ClockSnapshot s{2026, 5, 14, 9, 59, 58};
    s = TopbarModel::advanceClockSeconds(s, 1);
    EXPECT_EQ(s.minute, 59);
    EXPECT_EQ(s.second, 59);
    s = TopbarModel::advanceClockSeconds(s, 1);
    EXPECT_EQ(s.hour, 10);
    EXPECT_EQ(s.minute, 0);
    EXPECT_EQ(s.second, 0);

    // Midnight rollover
    ClockSnapshot m{2026, 5, 14, 23, 59, 59};
    m = TopbarModel::advanceClockSeconds(m, 1);
    EXPECT_EQ(m.year, 2026);
    EXPECT_EQ(m.month, 5);
    EXPECT_EQ(m.day, 15);
    EXPECT_EQ(m.hour, 0);
    EXPECT_EQ(m.minute, 0);
    EXPECT_EQ(m.second, 0);
}

TEST(ClockDateTest, MonthYearAndLeapYearTransitions) {
    // 30-day month rollover
    ClockSnapshot apr{2026, 4, 30, 23, 59, 59};
    apr = TopbarModel::advanceClockSeconds(apr, 1);
    EXPECT_EQ(apr.month, 5);
    EXPECT_EQ(apr.day, 1);

    // Year rollover
    ClockSnapshot nye{2026, 12, 31, 23, 59, 59};
    nye = TopbarModel::advanceClockSeconds(nye, 1);
    EXPECT_EQ(nye.year, 2027);
    EXPECT_EQ(nye.month, 1);
    EXPECT_EQ(nye.day, 1);

    // Leap year rules (4, 100, 400)
    EXPECT_TRUE(TopbarModel::isLeapYear(2024));
    EXPECT_FALSE(TopbarModel::isLeapYear(2026));
    EXPECT_FALSE(TopbarModel::isLeapYear(2100));
    EXPECT_TRUE(TopbarModel::isLeapYear(2000));

    ClockSnapshot leap{2024, 2, 28, 23, 59, 59};
    leap = TopbarModel::advanceClockSeconds(leap, 1);
    EXPECT_EQ(leap.month, 2);
    EXPECT_EQ(leap.day, 29);
    leap = TopbarModel::advanceClockSeconds(leap, 86400);
    EXPECT_EQ(leap.month, 3);
    EXPECT_EQ(leap.day, 1);

    ClockSnapshot nonLeap{2026, 2, 28, 23, 59, 59};
    nonLeap = TopbarModel::advanceClockSeconds(nonLeap, 1);
    EXPECT_EQ(nonLeap.month, 3);
    EXPECT_EQ(nonLeap.day, 1);
}

TEST(ClockDateTest, Formats12h24hSecondsAndAllDatePatterns) {
    ClockSnapshot morning{2026, 12, 25, 0, 5, 9};
    EXPECT_EQ(TopbarModel::formatTime(morning, true, false), "00:05");
    EXPECT_EQ(TopbarModel::formatTime(morning, true, true), "00:05:09");
    EXPECT_EQ(TopbarModel::formatTime(morning, false, false), "12:05 AM");
    EXPECT_EQ(TopbarModel::formatTime(morning, false, true), "12:05:09 AM");

    ClockSnapshot noon{2026, 12, 25, 12, 5, 9};
    EXPECT_EQ(TopbarModel::formatTime(noon, false, false), "12:05 PM");
    ClockSnapshot afternoon{2026, 12, 25, 15, 42, 7};
    EXPECT_EQ(TopbarModel::formatTime(afternoon, false, true), "03:42:07 PM");
    EXPECT_EQ(TopbarModel::formatTime(afternoon, true, true), "15:42:07");

    // Locale-independent English weekday/month formatting
    EXPECT_EQ(TopbarModel::formatDate(afternoon, "ddd MMM d"), "Fri Dec 25");
    EXPECT_EQ(TopbarModel::formatDate(afternoon, "ddd, d MMM"), "Fri, 25 Dec");
    EXPECT_EQ(TopbarModel::formatDate(afternoon, "yyyy-MM-dd"), "2026-12-25");
    EXPECT_EQ(TopbarModel::formatDate(afternoon, "MM/dd/yyyy"), "12/25/2026");
    EXPECT_EQ(TopbarModel::formatDate(afternoon, "dd/MM/yyyy"), "25/12/2026");
    EXPECT_EQ(TopbarModel::formatDate(afternoon, "MMMM d"), "December 25");
    // Unknown / injected date format safely sanitizes to default
    EXPECT_EQ(TopbarModel::formatDate(afternoon, "%n;rm -rf /"), "Fri Dec 25");

    TopbarConfig cfg;
    cfg.clock24h = false;
    cfg.showSeconds = true;
    cfg.dateFormat = "yyyy-MM-dd";
    EXPECT_EQ(TopbarModel::formatClockDisplay(afternoon, cfg), "2026-12-25  \xE2\x80\xA2  03:42:07 PM");
}

TEST(ClockDateTest, TimezonePersistenceAndForbiddenLabels) {
    EXPECT_TRUE(TopbarModel::isValidTimezoneId(""));
    EXPECT_TRUE(TopbarModel::isValidTimezoneId("UTC"));
    EXPECT_TRUE(TopbarModel::isValidTimezoneId("Asia/Kolkata"));
    EXPECT_TRUE(TopbarModel::isValidTimezoneId("America/New_York"));
    EXPECT_FALSE(TopbarModel::isValidTimezoneId("../etc/passwd"));
    EXPECT_FALSE(TopbarModel::isValidTimezoneId("/UTC"));
    EXPECT_FALSE(TopbarModel::isValidTimezoneId("UTC;id"));

    for (const char* forbidden : {"Core", "Dev", "Game", "Media", "Modern", "STANDARD", "standard", "1 Core"}) {
        EXPECT_TRUE(TopbarModel::isForbiddenModeLabel(forbidden)) << forbidden;
    }

    fs::path tmp = fs::temp_directory_path() / "giri_clock_persist_test.json";
    TopbarModel m1;
    m1.config().clock24h = false;
    m1.config().showSeconds = true;
    m1.config().dateFormat = "dd/MM/yyyy";
    m1.config().timezone = "Asia/Kolkata";
    ASSERT_TRUE(m1.saveToFile(tmp.string()));

    TopbarModel m2;
    ASSERT_TRUE(m2.loadFromFile(tmp.string()));
    EXPECT_FALSE(m2.config().clock24h);
    EXPECT_TRUE(m2.config().showSeconds);
    EXPECT_EQ(m2.config().dateFormat, "dd/MM/yyyy");
    EXPECT_EQ(m2.config().timezone, "Asia/Kolkata");
    std::error_code ec;
    fs::remove(tmp, ec);

    // Centering invariant across all 6 standard screen widths and wider clock strings
    for (int w : {800, 1024, 1280, 1366, 1440, 1920}) {
        const auto lay = TopbarModel::computeThreeZoneGeometry(w, 120, 220, 200, 12, 8);
        EXPECT_EQ(lay.center.x, (w - 220) / 2);
        EXPECT_FALSE(lay.leftClipped);
        EXPECT_FALSE(lay.rightClipped);
    }
}

TEST(DockStrutTest, ComputesProperEwmhStrutsAndRespectsAutoHideAndMultiMonitor) {
    // Topbar at 1920x1080
    const auto top = DockModel::computeStrutPartial(1920, 1080, 0, 0, 1920, 1080, 40, 0, true, false);
    EXPECT_TRUE(top.active);
    EXPECT_EQ(top.strut[2], 40U);
    EXPECT_EQ(top.partial[2], 40U);
    EXPECT_EQ(top.partial[8], 0U);
    EXPECT_EQ(top.partial[9], 1919U);

    // Dock Standard (62 + 14 margin = 76) at 1920x1080
    const auto stdDock = DockModel::computeStrutPartial(1920, 1080, 0, 0, 1920, 1080, 62, 14, false, false);
    EXPECT_TRUE(stdDock.active);
    EXPECT_EQ(stdDock.strut[3], 76U);
    EXPECT_EQ(stdDock.partial[3], 76U);
    EXPECT_EQ(stdDock.partial[10], 0U);
    EXPECT_EQ(stdDock.partial[11], 1919U);

    // Compact (56+14=70) and Large (68+14=82)
    EXPECT_EQ(DockModel::computeStrutPartial(1280, 800, 0, 0, 1280, 800, 56, 14, false, false).partial[3], 70U);
    EXPECT_EQ(DockModel::computeStrutPartial(1280, 800, 0, 0, 1280, 800, 68, 14, false, false).partial[3], 82U);

    // Auto-hidden Dock clears strut so maximized windows reclaim full height
    const auto hidden = DockModel::computeStrutPartial(1920, 1080, 0, 0, 1920, 1080, 62, 14, false, true);
    EXPECT_FALSE(hidden.active);
    EXPECT_EQ(hidden.strut[3], 0U);
    EXPECT_EQ(hidden.partial[3], 0U);

    // Multi-monitor: secondary 1280x720 monitor positioned to the right (x=1920, y=360) of 1920x1080
    // Virtual root: 3200x1080
    const auto sec = DockModel::computeStrutPartial(3200, 1080, 1920, 360, 1280, 720, 62, 14, false, false);
    EXPECT_EQ(sec.partial[3], 76U);
    EXPECT_EQ(sec.partial[10], 1920U);
    EXPECT_EQ(sec.partial[11], 3199U);

    // Official Brave Browser is included in default Dock pins
    EXPECT_TRUE(DockModel{}.isPinned("brave-browser"));
}

}  // namespace
