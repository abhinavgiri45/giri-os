#include <gtest/gtest.h>

#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <unistd.h>

extern "C" {
#include "girihw/girihw.h"
}
#include "giri_bounded_copy.h"

namespace fs = std::filesystem;

namespace {

class TempSysroot {
public:
    TempSysroot() {
        const auto unique = std::to_string(::getpid()) + "_" + std::to_string(++s_seq);
        m_root = fs::temp_directory_path() / ("girihw_test_" + unique);
        fs::create_directories(m_root / "proc");
        fs::create_directories(m_root / "sys/class/drm");
        fs::create_directories(m_root / "sys/class/dmi/id");
        fs::create_directories(m_root / "sys/bus/pci/devices");
        fs::create_directories(m_root / "sys/block");
    }

    ~TempSysroot() {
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

    void addPciDevice(const std::string& slot,
                      const std::string& classHex,
                      const std::string& vendorHex,
                      const std::string& deviceHex,
                      bool bootVga = true) {
        const std::string base = "sys/bus/pci/devices/" + slot;
        writeFile(base + "/class", classHex + "\n");
        writeFile(base + "/vendor", vendorHex + "\n");
        writeFile(base + "/device", deviceHex + "\n");
        writeFile(base + "/boot_vga", bootVga ? "1\n" : "0\n");
    }

private:
    fs::path m_root;
    std::string m_str;
    static inline int s_seq = 0;
};

}  // namespace

TEST(GiriHwTest, RejectsNullOutputPointer) {
    EXPECT_EQ(giri_hw_detect(nullptr, nullptr), GIRI_HW_ERR_INVALID_ARG);
}

TEST(GiriHwTest, DetectsIntelSandyBridgeHd2000ProfileAndHdd) {
    TempSysroot sys;
    sys.writeFile("proc/cpuinfo",
                  "processor\t: 0\n"
                  "model name\t: Intel(R) Core(TM) i5-2400 CPU @ 3.10GHz\n"
                  "cpu cores\t: 4\n"
                  "flags\t\t: fpu sse4_2 avx\n"
                  "processor\t: 1\n"
                  "processor\t: 2\n"
                  "processor\t: 3\n");
    sys.writeFile("proc/meminfo",
                  "MemTotal:        8053064 kB\n"
                  "MemAvailable:    4096000 kB\n");
    sys.writeFile("proc/cmdline", "BOOT_IMAGE=/vmlinuz root=UUID=1234 ro quiet\n");
    sys.writeFile("sys/class/drm/card0/enabled", "enabled\n");
    sys.addPciDevice("0000:00:02.0", "0x030000", "0x8086", "0x0102", true);
    sys.writeFile("sys/block/sda/queue/rotational", "1\n");

    giri_hw_probe_options_t opts{sys.c_str(), true};
    giri_hw_system_profile_t prof{};
    ASSERT_EQ(giri_hw_detect(&opts, &prof), GIRI_HW_OK);

    EXPECT_TRUE(prof.cpu.available);
    EXPECT_STREQ(prof.cpu.model, "Intel(R) Core(TM) i5-2400 CPU @ 3.10GHz");
    EXPECT_EQ(prof.cpu.cores_logical, 4U);
    EXPECT_TRUE(prof.cpu.avx_supported);
    EXPECT_TRUE(prof.cpu.sse4_2_supported);

    EXPECT_TRUE(prof.gpu.pci_found);
    EXPECT_EQ(prof.gpu.vendor_id, 0x8086U);
    EXPECT_EQ(prof.gpu.device_id, 0x0102U);
    EXPECT_TRUE(prof.gpu.is_intel_legacy);
    EXPECT_TRUE(prof.gpu.is_intel_hd_2000);
    EXPECT_FALSE(prof.gpu.vulkan_hardware_supported);
    EXPECT_TRUE(prof.gpu.drm_kms_active);

    EXPECT_TRUE(prof.storage.rotational_known);
    EXPECT_TRUE(prof.storage.is_rotational);

    EXPECT_EQ(prof.graphics_profile, GIRI_GFX_INTEL_LEGACY);
    EXPECT_STREQ(prof.profile_code, "intel_legacy");
    EXPECT_EQ(prof.glass_tier, GIRI_GLASS_TIER_RESTRAINED);
    EXPECT_TRUE(prof.prefers_classic_tier);
}

TEST(GiriHwTest, DetectsAvxTokenBoundaryWithoutFalseMatchOnAvx2) {
    TempSysroot sys;
    sys.writeFile("proc/cpuinfo",
                  "processor\t: 0\n"
                  "model name\t: Test CPU Without Base AVX Flag\n"
                  "flags\t\t: fpu sse4_2 avx2\n");
    sys.writeFile("proc/meminfo", "MemTotal: 8388608 kB\nMemAvailable: 6000000 kB\n");

    giri_hw_probe_options_t opts{sys.c_str(), true};
    giri_hw_system_profile_t prof{};
    ASSERT_EQ(giri_hw_detect(&opts, &prof), GIRI_HW_OK);
    EXPECT_FALSE(prof.cpu.avx_supported);
    EXPECT_TRUE(prof.cpu.sse4_2_supported);
}

TEST(GiriHwTest, ModernAmdGpu8GiBSsdSelectsFullGlassTier) {
    TempSysroot sys;
    sys.writeFile("proc/cpuinfo", "processor\t: 0\nmodel name\t: AMD Ryzen\nflags\t\t: avx sse4_2\n");
    sys.writeFile("proc/meminfo", "MemTotal: 16777216 kB\nMemAvailable: 12000000 kB\n");
    sys.writeFile("proc/cmdline", "quiet splash\n");
    sys.writeFile("sys/class/drm/card0/enabled", "enabled\n");
    sys.addPciDevice("0000:03:00.0", "0x030000", "0x1002", "0x73ff", true);
    sys.writeFile("sys/block/nvme0n1/queue/rotational", "0\n");

    giri_hw_probe_options_t opts{sys.c_str(), true};
    giri_hw_system_profile_t prof{};
    ASSERT_EQ(giri_hw_detect(&opts, &prof), GIRI_HW_OK);

    EXPECT_EQ(prof.graphics_profile, GIRI_GFX_MODERN);
    EXPECT_EQ(prof.glass_tier, GIRI_GLASS_TIER_FULL);
    EXPECT_TRUE(prof.storage.rotational_known);
    EXPECT_FALSE(prof.storage.is_rotational);
    EXPECT_FALSE(prof.prefers_classic_tier);
}

TEST(GiriHwTest, VirtualBoxAndNomodesetAndLowRamDegradeToSolidFallback) {
    {
        TempSysroot sys;
        sys.writeFile("proc/meminfo", "MemTotal: 8388608 kB\n");
        sys.writeFile("sys/class/dmi/id/sys_vendor", "innotek GmbH\n");
        sys.addPciDevice("0000:00:02.0", "0x030000", "0x80ee", "0xbeef", true);
        sys.writeFile("sys/class/drm/card0/enabled", "enabled\n");

        giri_hw_probe_options_t opts{sys.c_str(), true};
        giri_hw_system_profile_t prof{};
        ASSERT_EQ(giri_hw_detect(&opts, &prof), GIRI_HW_OK);
        EXPECT_TRUE(prof.gpu.is_virtualbox);
        EXPECT_EQ(prof.graphics_profile, GIRI_GFX_VIRTUALBOX);
        EXPECT_EQ(prof.glass_tier, GIRI_GLASS_TIER_SOLID_FALLBACK);
    }

    {
        TempSysroot sys;
        sys.writeFile("proc/meminfo", "MemTotal: 8388608 kB\n");
        sys.writeFile("proc/cmdline", "ro nomodeset\n");
        sys.addPciDevice("0000:00:02.0", "0x030000", "0x1002", "0x73ff", true);

        giri_hw_probe_options_t opts{sys.c_str(), true};
        giri_hw_system_profile_t prof{};
        ASSERT_EQ(giri_hw_detect(&opts, &prof), GIRI_HW_OK);
        EXPECT_TRUE(prof.gpu.is_nomodeset);
        EXPECT_EQ(prof.graphics_profile, GIRI_GFX_SOFTWARE_RENDERING);
        EXPECT_EQ(prof.glass_tier, GIRI_GLASS_TIER_SOLID_FALLBACK);
    }

    {
        TempSysroot sys;
        sys.writeFile("proc/meminfo", "MemTotal: 2097152 kB\n");  // 2 GiB
        sys.writeFile("sys/class/drm/card0/enabled", "enabled\n");
        sys.addPciDevice("0000:03:00.0", "0x030000", "0x1002", "0x73ff", true);

        giri_hw_probe_options_t opts{sys.c_str(), true};
        giri_hw_system_profile_t prof{};
        ASSERT_EQ(giri_hw_detect(&opts, &prof), GIRI_HW_OK);
        EXPECT_EQ(prof.graphics_profile, GIRI_GFX_MODERN);
        EXPECT_EQ(prof.glass_tier, GIRI_GLASS_TIER_SOLID_FALLBACK);
    }
}

TEST(GiriHwTest, JsonFormattingEscapesQuotesAndValidatesBuffer) {
    giri_hw_system_profile_t prof{};
    std::snprintf(prof.cpu.model, sizeof(prof.cpu.model), "Test \"Quoted\" \\ CPU");
    std::snprintf(prof.profile_code, sizeof(prof.profile_code), "modern");
    prof.glass_tier = GIRI_GLASS_TIER_FULL;

    char tiny[16];
    EXPECT_EQ(giri_hw_format_json(&prof, tiny, sizeof(tiny)), GIRI_HW_ERR_INVALID_ARG);

    char out[4096];
    ASSERT_EQ(giri_hw_format_json(&prof, out, sizeof(out)), GIRI_HW_OK);
    const std::string json(out);
    EXPECT_NE(json.find("\\\"Quoted\\\" \\\\ CPU"), std::string::npos);
    EXPECT_NE(json.find("\"tier\": \"full\""), std::string::npos);
}

TEST(GiriHwTest, StorageSsdWithOpticalDriveAndMixedDevicesAndNoDevice) {
    // 1. SSD with optical drive (sr0) present -> optical must not cause rotational=true
    {
        TempSysroot sys;
        sys.writeFile("sys/block/sr0/queue/rotational", "1\n");
        sys.writeFile("sys/block/fd0/queue/rotational", "1\n");
        sys.writeFile("sys/block/loop0/queue/rotational", "0\n");
        sys.writeFile("sys/block/nvme0n1/queue/rotational", "0\n");

        giri_hw_probe_options_t opts{sys.c_str(), true};
        giri_hw_system_profile_t prof{};
        ASSERT_EQ(giri_hw_detect(&opts, &prof), GIRI_HW_OK);
        EXPECT_TRUE(prof.storage.rotational_known);
        EXPECT_FALSE(prof.storage.is_rotational);
        EXPECT_STREQ(prof.storage.primary_block_device, "nvme0n1");
    }

    // 2. HDD with optical drive (sr0) present -> real HDD (sda) selected
    {
        TempSysroot sys;
        sys.writeFile("sys/block/sr0/queue/rotational", "1\n");
        sys.writeFile("sys/block/sda/queue/rotational", "1\n");

        giri_hw_probe_options_t opts{sys.c_str(), true};
        giri_hw_system_profile_t prof{};
        ASSERT_EQ(giri_hw_detect(&opts, &prof), GIRI_HW_OK);
        EXPECT_TRUE(prof.storage.rotational_known);
        EXPECT_TRUE(prof.storage.is_rotational);
        EXPECT_STREQ(prof.storage.primary_block_device, "sda");
    }

    // 3. Mixed eligible devices (HDD sda + SSD sdb + NVMe nvme0n1) -> deterministic SSD pick
    {
        TempSysroot sys;
        sys.writeFile("sys/block/sda/queue/rotational", "1\n");
        sys.writeFile("sys/block/sdb/queue/rotational", "0\n");
        sys.writeFile("sys/block/nvme0n1/queue/rotational", "0\n");

        giri_hw_probe_options_t opts{sys.c_str(), true};
        giri_hw_system_profile_t prof{};
        ASSERT_EQ(giri_hw_detect(&opts, &prof), GIRI_HW_OK);
        EXPECT_TRUE(prof.storage.rotational_known);
        EXPECT_FALSE(prof.storage.is_rotational);
        EXPECT_STREQ(prof.storage.primary_block_device, "nvme0n1");
    }

    // 4. Only unsuitable devices (optical/floppy/virtual/dm/zram) -> unknown rotational status
    {
        TempSysroot sys;
        sys.writeFile("sys/block/sr0/queue/rotational", "1\n");
        sys.writeFile("sys/block/loop0/queue/rotational", "0\n");
        sys.writeFile("sys/block/ram0/queue/rotational", "0\n");
        sys.writeFile("sys/block/zram0/queue/rotational", "0\n");
        sys.writeFile("sys/block/dm-0/queue/rotational", "1\n");
        sys.writeFile("sys/block/nbd0/queue/rotational", "0\n");

        giri_hw_probe_options_t opts{sys.c_str(), true};
        giri_hw_system_profile_t prof{};
        ASSERT_EQ(giri_hw_detect(&opts, &prof), GIRI_HW_OK);
        EXPECT_FALSE(prof.storage.rotational_known);
        EXPECT_FALSE(prof.storage.is_rotational);
        EXPECT_STREQ(prof.storage.primary_block_device, "");
    }

    // 5. Malformed or unreadable sysfs rotational values -> never invent HDD/SSD
    {
        TempSysroot sys;
        sys.writeFile("sys/block/sda/queue/rotational", "invalid\n");

        giri_hw_probe_options_t opts{sys.c_str(), true};
        giri_hw_system_profile_t prof{};
        ASSERT_EQ(giri_hw_detect(&opts, &prof), GIRI_HW_OK);
        EXPECT_FALSE(prof.storage.rotational_known);
        EXPECT_FALSE(prof.storage.is_rotational);
        EXPECT_STREQ(prof.storage.primary_block_device, "");
    }

    // 6. Missing /sys/block directory -> never invent HDD/SSD
    {
        TempSysroot sys;
        fs::remove_all(fs::path(sys.c_str()) / "sys/block");

        giri_hw_probe_options_t opts{sys.c_str(), true};
        giri_hw_system_profile_t prof{};
        ASSERT_EQ(giri_hw_detect(&opts, &prof), GIRI_HW_OK);
        EXPECT_FALSE(prof.storage.rotational_known);
        EXPECT_FALSE(prof.storage.is_rotational);
        EXPECT_STREQ(prof.storage.primary_block_device, "");
    }
}

TEST(GiriHwTest, BoundedCopyHandlesAllBoundaryConditionsWithoutUndefinedBehavior) {
    // 1. Normal short-string copy with sentinel preservation
    {
        char dst[16];
        std::memset(dst, 0xA5, sizeof(dst));
        giri_bounded_copy(dst, sizeof(dst), "Intel HD 2000");
        EXPECT_STREQ(dst, "Intel HD 2000");
        EXPECT_EQ(dst[13], '\0');
        EXPECT_EQ(static_cast<unsigned char>(dst[14]), 0xA5U);
    }

    // 2. Exact-fit destination (4 chars + NUL in 5-byte slice + canary after slice)
    {
        char dst[6];
        std::memset(dst, 0xA5, sizeof(dst));
        giri_bounded_copy(dst, 5U, "ABCD");
        EXPECT_STREQ(dst, "ABCD");
        EXPECT_EQ(dst[4], '\0');
        EXPECT_EQ(static_cast<unsigned char>(dst[5]), 0xA5U);
    }

    // 3. Source longer than destination -> deterministic truncation & NUL termination
    {
        char dst[7];
        std::memset(dst, 0xA5, sizeof(dst));
        const std::string longSrc(64U, 'X');
        giri_bounded_copy(dst, 6U, longSrc.c_str());
        EXPECT_STREQ(dst, "XXXXX");
        EXPECT_EQ(dst[5], '\0');
        EXPECT_EQ(static_cast<unsigned char>(dst[6]), 0xA5U);
    }

    // 4. One-byte destination -> only NUL written, canary intact
    {
        char dst[2] = {'Q', static_cast<char>(0xA5)};
        giri_bounded_copy(dst, 1U, "anything");
        EXPECT_EQ(dst[0], '\0');
        EXPECT_EQ(static_cast<unsigned char>(dst[1]), 0xA5U);
    }

    // 5. Zero-capacity destination -> completely untouched
    {
        char dst[4] = {'K', 'E', 'P', 'T'};
        giri_bounded_copy(dst, 0U, "OVERWRITE");
        EXPECT_EQ(dst[0], 'K');
        EXPECT_EQ(dst[1], 'E');
        EXPECT_EQ(dst[2], 'P');
        EXPECT_EQ(dst[3], 'T');
    }

    // 6. Empty source
    {
        char dst[8];
        std::memset(dst, 'Z', sizeof(dst));
        giri_bounded_copy(dst, sizeof(dst), "");
        EXPECT_EQ(dst[0], '\0');
    }

    // 7. Null source with nonzero and one-byte destinations
    {
        char dst[8];
        std::memset(dst, 'Z', sizeof(dst));
        giri_bounded_copy(dst, sizeof(dst), nullptr);
        EXPECT_EQ(dst[0], '\0');

        char one = 'Z';
        giri_bounded_copy(&one, 1U, nullptr);
        EXPECT_EQ(one, '\0');
    }

    // 8. Null destination (nonzero and zero capacity) -> safe no-op
    {
        giri_bounded_copy(nullptr, 16U, "hello");
        giri_bounded_copy(nullptr, 0U, nullptr);
    }
}

TEST(GiriHwTest, HardwareDetectionTruncatesOversizedSysfsStringsSafely) {
    // 1. Exact-fit 127-char CPU model
    {
        TempSysroot sys;
        const std::string exactModel(127U, 'M');
        sys.writeFile("proc/cpuinfo",
                      "processor\t: 0\n"
                      "model name\t: " + exactModel + "\n"
                      "flags\t\t: sse4_2 avx\n");
        giri_hw_probe_options_t opts{sys.c_str(), true};
        giri_hw_system_profile_t prof{};
        ASSERT_EQ(giri_hw_detect(&opts, &prof), GIRI_HW_OK);
        EXPECT_EQ(std::strlen(prof.cpu.model), 127U);
        EXPECT_EQ(std::string(prof.cpu.model), exactModel);
    }

    // 2. Empty CPU model value preserves fallback and oversized model truncates safely
    {
        TempSysroot sys;
        const std::string longModel(260U, 'C');
        const std::string longSlot = "0000:00:02.0_" + std::string(36U, 'P');
        const std::string longDriver(96U, 'd');
        const std::string longFb(160U, 'F');

        sys.writeFile("proc/cpuinfo",
                      "processor\t: 0\n"
                      "model name\t: \n"
                      "model name\t: " + longModel + "\n"
                      "flags\t\t: sse4_2\n");
        sys.writeFile("proc/meminfo", "MemTotal: 8388608 kB\nMemAvailable: 4096000 kB\n");
        sys.writeFile("proc/fb", longFb + "\n");
        sys.writeFile("sys/class/drm/card0/enabled", "enabled\n");
        sys.addPciDevice(longSlot, "0x030000", "0x8086", "0x0102", true);
        std::error_code ec;
        fs::create_symlink(fs::path("../../../bus/pci/drivers") / longDriver,
                           fs::path(sys.c_str()) / "sys/bus/pci/devices" / longSlot / "driver",
                           ec);
        ASSERT_FALSE(ec);

        giri_hw_probe_options_t opts{sys.c_str(), true};
        giri_hw_system_profile_t prof{};
        ASSERT_EQ(giri_hw_detect(&opts, &prof), GIRI_HW_OK);

        EXPECT_EQ(std::strlen(prof.cpu.model), 127U);
        EXPECT_TRUE(prof.cpu.sse4_2_supported);
        EXPECT_EQ(std::strlen(prof.gpu.pci_slot), 31U);
        EXPECT_EQ(std::strlen(prof.gpu.driver), 63U);
        EXPECT_EQ(std::strlen(prof.gpu.framebuffer_type), 127U);
        EXPECT_TRUE(prof.gpu.is_intel_hd_2000);
        EXPECT_EQ(prof.glass_tier, GIRI_GLASS_TIER_RESTRAINED);
    }
}
