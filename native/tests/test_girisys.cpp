#if !defined(_POSIX_C_SOURCE) && !defined(_GNU_SOURCE)
#  define _POSIX_C_SOURCE 200809L
#endif

#include <gtest/gtest.h>

#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <stdlib.h>
#include <string>
#include <unistd.h>

extern "C" {
#include "girisys/girisys.h"
}

namespace fs = std::filesystem;

namespace {

class TempSysFs {
public:
    TempSysFs() {
        const auto unique = std::to_string(::getpid()) + "_" + std::to_string(++s_seq);
        m_root = fs::temp_directory_path() / ("girisys_test_" + unique);
        fs::create_directories(m_root / "proc");
        fs::create_directories(m_root / "sys/class/power_supply");
        fs::create_directories(m_root / "sys/class/backlight");
    }

    ~TempSysFs() {
        std::error_code ec;
        fs::remove_all(m_root, ec);
    }

    const char* c_str() {
        m_str = m_root.string();
        return m_str.c_str();
    }

    void writeFile(const std::string& rel, const std::string& content) {
        const fs::path p = m_root / rel;
        fs::create_directories(p.parent_path());
        std::ofstream ofs(p);
        ofs << content;
    }

private:
    fs::path m_root;
    std::string m_str;
    static inline int s_seq = 0;
};

}  // namespace

TEST(GiriSysTest, ComputesExactCpuDeltaAndRamUtilization) {
    TempSysFs sys;
    giri_sys_options_t opts{sys.c_str()};
    giri_sys_cpu_sample_t sample{};
    giri_sys_resources_t res{};

    sys.writeFile("proc/meminfo",
                  "MemTotal:        8388608 kB\n"
                  "MemAvailable:    6291456 kB\n");  // 25% used (2048/8192 MiB)
    sys.writeFile("proc/stat", "cpu  100 0 0 900 0 0 0 0 0 0\n");  // total=1000, idle=900

    ASSERT_EQ(giri_sys_query_resources(&opts, &sample, &res), GIRI_SYS_OK);
    EXPECT_TRUE(res.ram_available);
    EXPECT_EQ(res.ram_total_mib, 8192ULL);
    EXPECT_EQ(res.ram_used_mib, 2048ULL);
    EXPECT_NEAR(res.ram_pct, 25.0, 0.05);
    EXPECT_TRUE(sample.initialized);

    // Next sample: total=1500 (+500), idle=1150 (+250) -> 50% CPU usage
    sys.writeFile("proc/stat", "cpu  300 0 50 1150 0 0 0 0 0 0\n");
    ASSERT_EQ(giri_sys_query_resources(&opts, &sample, &res), GIRI_SYS_OK);
    EXPECT_TRUE(res.cpu_available);
    EXPECT_NEAR(res.cpu_pct, 50.0, 0.05);
}

TEST(GiriSysTest, QueryBatteryAndUnavailableWhenAbsent) {
    TempSysFs sys;
    giri_sys_options_t opts{sys.c_str()};
    giri_sys_battery_t bat{};

    EXPECT_EQ(giri_sys_query_battery(&opts, &bat), GIRI_SYS_ERR_UNAVAILABLE);
    EXPECT_FALSE(bat.present);

    sys.writeFile("sys/class/power_supply/BAT0/capacity", "84\n");
    sys.writeFile("sys/class/power_supply/BAT0/status", "Discharging\n");
    ASSERT_EQ(giri_sys_query_battery(&opts, &bat), GIRI_SYS_OK);
    EXPECT_TRUE(bat.present);
    EXPECT_EQ(bat.percent, 84U);
    EXPECT_FALSE(bat.charging);
    EXPECT_FALSE(bat.ac_power);

    sys.writeFile("sys/class/power_supply/BAT0/capacity", "105\n");
    sys.writeFile("sys/class/power_supply/BAT0/status", "Charging\n");
    ASSERT_EQ(giri_sys_query_battery(&opts, &bat), GIRI_SYS_OK);
    EXPECT_EQ(bat.percent, 100U);
    EXPECT_TRUE(bat.charging);
    EXPECT_TRUE(bat.ac_power);
}

TEST(GiriSysTest, QueryBacklightAndRejectZeroMaxBrightness) {
    TempSysFs sys;
    giri_sys_options_t opts{sys.c_str()};
    giri_sys_backlight_t bl{};

    EXPECT_EQ(giri_sys_query_backlight(&opts, &bl), GIRI_SYS_ERR_UNAVAILABLE);

    sys.writeFile("sys/class/backlight/intel_backlight/brightness", "300\n");
    sys.writeFile("sys/class/backlight/intel_backlight/max_brightness", "0\n");
    EXPECT_EQ(giri_sys_query_backlight(&opts, &bl), GIRI_SYS_ERR_UNAVAILABLE);

    sys.writeFile("sys/class/backlight/intel_backlight/max_brightness", "1200\n");
    ASSERT_EQ(giri_sys_query_backlight(&opts, &bl), GIRI_SYS_OK);
    EXPECT_TRUE(bl.available);
    EXPECT_EQ(bl.percent, 25U);
    EXPECT_STREQ(bl.controller, "intel_backlight");
}

TEST(GiriSysTest, RejectsInvalidPointersAndReportsUnavailableX11Honestly) {
    EXPECT_EQ(giri_sys_query_resources(nullptr, nullptr, nullptr), GIRI_SYS_ERR_INVALID_ARG);
    EXPECT_EQ(giri_sys_query_battery(nullptr, nullptr), GIRI_SYS_ERR_INVALID_ARG);
    EXPECT_EQ(giri_sys_query_backlight(nullptr, nullptr), GIRI_SYS_ERR_INVALID_ARG);
    EXPECT_EQ(giri_sys_set_xrandr_brightness(0.01), GIRI_SYS_ERR_INVALID_ARG);

    const char* oldDisp = std::getenv("DISPLAY");
    std::string savedDisp = oldDisp ? oldDisp : "";
    setenv("DISPLAY", ":9999", 1);

    giri_sys_display_state_t disp{};
    EXPECT_EQ(giri_sys_query_display_state(&disp), GIRI_SYS_ERR_UNAVAILABLE);
    EXPECT_FALSE(disp.x11_available);
    EXPECT_FALSE(disp.compositor_active);

    if (!savedDisp.empty()) {
        setenv("DISPLAY", savedDisp.c_str(), 1);
    } else {
        unsetenv("DISPLAY");
    }
}

TEST(GiriSysTest, SysfsBatteryAndBacklightTruncateOversizedNamesSafely) {
    TempSysFs sys;
    giri_sys_options_t opts{sys.c_str()};

    const std::string longBat = "BAT_" + std::string(90U, 'B');
    const std::string longStatus(48U, 'S');
    sys.writeFile("sys/class/power_supply/" + longBat + "/capacity", "75\n");
    sys.writeFile("sys/class/power_supply/" + longBat + "/status", longStatus + "\n");

    giri_sys_battery_t bat{};
    ASSERT_EQ(giri_sys_query_battery(&opts, &bat), GIRI_SYS_OK);
    EXPECT_TRUE(bat.available);
    EXPECT_TRUE(bat.present);
    EXPECT_EQ(bat.percent, 75U);
    EXPECT_EQ(std::strlen(bat.supply_name), 63U);
    EXPECT_EQ(std::strlen(bat.status), 31U);

    const std::string longBl = "intel_backlight_" + std::string(80U, 'L');
    sys.writeFile("sys/class/backlight/" + longBl + "/brightness", "600\n");
    sys.writeFile("sys/class/backlight/" + longBl + "/max_brightness", "1000\n");

    giri_sys_backlight_t bl{};
    ASSERT_EQ(giri_sys_query_backlight(&opts, &bl), GIRI_SYS_OK);
    EXPECT_TRUE(bl.available);
    EXPECT_EQ(bl.percent, 60U);
    EXPECT_EQ(std::strlen(bl.controller), 63U);
}

TEST(GiriSysTest, ClassifiesWindowLifecycleStrictlyAndHandlesHiddenOverActive) {
    EXPECT_EQ(giri_sys_classify_app_state(nullptr, 0U), GIRI_WIN_CLOSED);

    giri_sys_window_info_t running[1]{};
    running[0].wid = 1ULL;
    EXPECT_EQ(giri_sys_classify_app_state(running, 1U), GIRI_WIN_RUNNING);

    giri_sys_window_info_t active[1]{};
    active[0].wid = 2ULL;
    active[0].active = true;
    EXPECT_EQ(giri_sys_classify_app_state(active, 1U), GIRI_WIN_ACTIVE);

    giri_sys_window_info_t staleHidden[1]{};
    staleHidden[0].wid = 3ULL;
    staleHidden[0].active = true;
    staleHidden[0].minimized = true;
    EXPECT_EQ(giri_sys_classify_app_state(staleHidden, 1U), GIRI_WIN_MINIMIZED);

    giri_sys_window_info_t mixed[2]{};
    mixed[0].wid = 4ULL;
    mixed[0].minimized = true;
    mixed[1].wid = 5ULL;
    mixed[1].active = true;
    EXPECT_EQ(giri_sys_classify_app_state(mixed, 2U), GIRI_WIN_ACTIVE);
}
