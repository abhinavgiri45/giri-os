#include "girishell/DriverCatalogModel.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <sstream>

namespace fs = std::filesystem;

namespace giri::shell {

namespace {

std::string joinRoot(const std::string& sysroot, const std::string& rel) {
    if (sysroot.empty() || sysroot == "/") {
        return rel;
    }
    std::string base = sysroot;
    while (base.size() > 1U && base.back() == '/') {
        base.pop_back();
    }
    if (!rel.empty() && rel.front() == '/') {
        return base + rel;
    }
    return base + "/" + rel;
}

std::string readTrimmed(const fs::path& p) {
    std::error_code ec;
    if (!fs::is_regular_file(p, ec)) {
        return {};
    }
    std::ifstream ifs(p);
    if (!ifs.is_open()) {
        return {};
    }
    std::string line;
    std::getline(ifs, line);
    while (!line.empty() && std::isspace(static_cast<unsigned char>(line.back()))) {
        line.pop_back();
    }
    std::size_t start = 0;
    while (start < line.size() && std::isspace(static_cast<unsigned char>(line[start]))) {
        ++start;
    }
    return line.substr(start);
}

std::string formatHex16(std::uint16_t v) {
    char buf[16];
    std::snprintf(buf, sizeof(buf), "0x%04x", static_cast<unsigned>(v));
    return std::string(buf);
}

std::string toLower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return s;
}

bool isSandyBridgeDevice(std::uint16_t vendorId, std::uint16_t deviceId) {
    if (vendorId != 0x8086U) {
        return false;
    }
    switch (deviceId) {
        case 0x0102U:  // HD Graphics 2000 Desktop (i5-2400)
        case 0x0106U:  // HD Graphics 2000 Mobile
        case 0x010aU:  // HD Graphics P3000
        case 0x0112U:  // HD Graphics 3000 Desktop
        case 0x0116U:  // HD Graphics 3000 Mobile
        case 0x0122U:  // HD Graphics P3000
        case 0x0126U:  // HD Graphics 3000 Mobile GT2
            return true;
        default:
            return false;
    }
}

bool hasShellMeta(const std::string& s) {
    if (s.empty() || s.size() > 80U) {
        return true;
    }
    for (unsigned char c : s) {
        if (!(std::isalnum(c) || c == '-' || c == '.' || c == '+' || c == '_')) {
            return true;
        }
    }
    return false;
}

std::string readDriverLinkName(const fs::path& devDir) {
    std::error_code ec;
    const fs::path drv = devDir / "driver";
    if (!fs::is_symlink(drv, ec)) {
        return {};
    }
    const fs::path target = fs::read_symlink(drv, ec);
    if (ec) {
        return {};
    }
    return target.filename().string();
}

}  // namespace

const char* DriverCatalogModel::statusName(DriverStatus s) {
    switch (s) {
        case DriverStatus::Installed: return "Installed";
        case DriverStatus::Available: return "Available";
        case DriverStatus::FirmwareMissing: return "Firmware Missing";
        case DriverStatus::Unsupported: return "Unsupported";
        case DriverStatus::DetectedNotOperational: return "Detected, Not Operational";
        case DriverStatus::RebootRequired: return "Reboot Required";
    }
    return "Unsupported";
}

const char* DriverCatalogModel::categoryName(DeviceCategory c) {
    switch (c) {
        case DeviceCategory::Cpu: return "CPU";
        case DeviceCategory::Gpu: return "Graphics / GPU";
        case DeviceCategory::Audio: return "Audio";
        case DeviceCategory::Webcam: return "Webcam / Video";
        case DeviceCategory::Input: return "Input Devices";
        case DeviceCategory::Display: return "Displays";
        case DeviceCategory::Network: return "Network / Wi-Fi";
        case DeviceCategory::Bluetooth: return "Bluetooth";
        case DeviceCategory::Storage: return "Storage";
        case DeviceCategory::Usb: return "USB Controllers";
        case DeviceCategory::PrinterScanner: return "Printers & Scanners";
    }
    return "Other";
}

HardwareDeviceRow DriverCatalogModel::classifyGpuDriver(
    std::uint16_t vendorId,
    std::uint16_t deviceId,
    const std::string& model,
    const std::string& activeDriver,
    bool kmsActive,
    bool hasFirmwareHint,
    bool vulkanHw
) {
    HardwareDeviceRow row;
    row.category = DeviceCategory::Gpu;
    row.name = model.empty() ? "Graphics Adapter" : model;
    row.vendorId = formatHex16(vendorId);
    row.deviceId = formatHex16(deviceId);
    row.activeDriver = activeDriver.empty() ? "none" : activeDriver;
    row.vulkanSupported = false;
    row.legacyFallback = false;

    const std::string drv = toLower(activeDriver);

    // VirtualBox / VMware virtual display adapters
    if (vendorId == 0x80eeU || vendorId == 0x15adU) {
        row.legacyFallback = true;
        row.vulkanSupported = false;
        row.recommendedPackage = "xserver-xorg-video-vmware";
        if (drv == "vmwgfx" || drv == "vboxvideo" || kmsActive) {
            row.status = DriverStatus::Installed;
            row.notes = "Virtualized GPU detected (" + row.activeDriver + "). Software/VMSVGA acceleration only; bare-metal Vulkan unavailable.";
        } else {
            row.status = DriverStatus::DetectedNotOperational;
            row.notes = "Virtual GPU detected without active KMS driver. Verify VMSVGA graphics mode and Debian guest packages.";
        }
        return row;
    }

    // Intel Graphics
    if (vendorId == 0x8086U) {
        if (isSandyBridgeDevice(vendorId, deviceId)) {
            row.legacyFallback = true;
            row.vulkanSupported = false;
            row.recommendedPackage = "xserver-xorg-video-intel";
            if (drv == "i915" && kmsActive) {
                row.status = DriverStatus::Installed;
                row.notes = "Intel Sandy Bridge / HD 2000/3000 legacy GPU (i915 KMS active). OpenGL 3.3 via Mesa Crocus/i965; hardware Vulkan is NOT supported. Picom XRender / restrained glass recommended.";
            } else {
                row.status = DriverStatus::DetectedNotOperational;
                row.notes = "Intel Sandy Bridge legacy GPU detected, but i915 KMS is inactive (check nomodeset or kernel logs). Vulkan is NOT supported.";
            }
            return row;
        }
        row.vulkanSupported = vulkanHw;
        row.recommendedPackage = "mesa-vulkan-drivers";
        if (!hasFirmwareHint) {
            row.status = DriverStatus::FirmwareMissing;
            row.recommendedPackage = "firmware-misc-nonfree";
            row.notes = "Intel GPU requires GuC/HuC or DMC firmware files from Debian non-free-firmware.";
        } else if (drv == "i915" || drv == "xe") {
            row.status = DriverStatus::Installed;
            row.notes = vulkanHw ? "Modern Intel GPU with KMS and hardware Vulkan active."
                                 : "Intel KMS active. Install mesa-vulkan-drivers if Vulkan apps are needed.";
        } else {
            row.status = DriverStatus::DetectedNotOperational;
            row.notes = "Intel GPU detected without active i915/xe kernel driver.";
        }
        return row;
    }

    // AMD Graphics
    if (vendorId == 0x1002U) {
        row.vulkanSupported = vulkanHw;
        if (!hasFirmwareHint) {
            row.status = DriverStatus::FirmwareMissing;
            row.recommendedPackage = "firmware-amd-graphics";
            row.notes = "AMD GPU detected with missing firmware hint. Install Debian 12 firmware-amd-graphics (non-free-firmware) and reboot.";
        } else if (drv == "amdgpu" || drv == "radeon") {
            row.status = DriverStatus::Installed;
            row.recommendedPackage = "mesa-vulkan-drivers";
            row.notes = (drv == "amdgpu")
                ? "AMD open-source amdgpu KMS driver active."
                : "Legacy AMD radeon KMS driver active; Vulkan availability depends on GPU generation.";
        } else {
            row.status = DriverStatus::DetectedNotOperational;
            row.recommendedPackage = "firmware-amd-graphics";
            row.notes = "AMD GPU detected without active amdgpu/radeon driver.";
        }
        return row;
    }

    // NVIDIA Graphics
    if (vendorId == 0x10deU) {
        row.vulkanSupported = vulkanHw;
        if (drv == "nvidia") {
            row.status = DriverStatus::Installed;
            row.recommendedPackage = "nvidia-driver";
            row.notes = "Proprietary NVIDIA kernel driver active.";
        } else if (drv == "nouveau") {
            row.status = DriverStatus::Available;
            row.recommendedPackage = "nvidia-driver";
            row.notes = "Open-source nouveau driver is active (working). Proprietary nvidia-driver is optional for Debian 12 (requires non-free, Secure Boot/MOK consideration, and reboot). Never auto-installed.";
        } else {
            row.status = DriverStatus::DetectedNotOperational;
            row.recommendedPackage = "nvidia-driver";
            row.notes = "NVIDIA GPU detected without active nouveau or nvidia driver. Inspect kernel logs before switching drivers.";
        }
        return row;
    }

    row.status = DriverStatus::Unsupported;
    row.notes = "Unrecognized or unsupported GPU vendor/device ID. Using generic framebuffer/modesetting fallback.";
    return row;
}

bool DriverCatalogModel::validateDriverInstallSafety(
    std::uint16_t vendorId,
    const std::string& arch,
    const std::string& osId,
    const std::string& pkgName,
    std::string& outReason
) {
    if (hasShellMeta(pkgName)) {
        outReason = "Rejected: package name contains disallowed characters or exceeds length limit.";
        return false;
    }
    const std::string lowArch = toLower(arch);
    if (lowArch != "amd64" && lowArch != "x86_64") {
        outReason = "Rejected: unsupported architecture (only Debian 12 amd64/x86_64 is validated).";
        return false;
    }
    const std::string lowOs = toLower(osId);
    if (lowOs != "debian" && lowOs != "giri" && lowOs != "girios") {
        outReason = "Rejected: unverified OS identity (expected Debian 12 / Giri OS).";
        return false;
    }

    auto allowListMatches = [&](std::initializer_list<const char*> pkgs) -> bool {
        for (const char* p : pkgs) {
            if (pkgName == p) {
                return true;
            }
        }
        return false;
    };

    if (vendorId == 0x8086U) {
        if (allowListMatches({"xserver-xorg-video-intel", "mesa-va-drivers", "mesa-vulkan-drivers", "libgl1-mesa-dri", "firmware-misc-nonfree"})) {
            outReason = "Validated Debian 12 Intel package (manual admin approval + reboot if firmware/kernel driver changes).";
            return true;
        }
        outReason = "Rejected: package does not belong to the allowlisted Intel driver set.";
        return false;
    }
    if (vendorId == 0x1002U) {
        if (allowListMatches({"firmware-amd-graphics", "mesa-vulkan-drivers", "mesa-va-drivers", "libgl1-mesa-dri"})) {
            outReason = "Validated Debian 12 AMD package (manual admin approval + reboot if firmware added).";
            return true;
        }
        outReason = "Rejected: package does not belong to the allowlisted AMD driver set.";
        return false;
    }
    if (vendorId == 0x10deU) {
        if (allowListMatches({"nvidia-driver", "nvidia-kernel-dkms", "firmware-misc-nonfree"})) {
            outReason = "Validated Debian 12 NVIDIA package (requires non-free repo, Secure Boot check, backup fallback, and reboot).";
            return true;
        }
        outReason = "Rejected: package does not belong to the allowlisted NVIDIA driver set.";
        return false;
    }
    if (vendorId == 0x80eeU || vendorId == 0x15adU) {
        if (allowListMatches({"xserver-xorg-video-vmware", "virtualbox-guest-utils", "virtualbox-guest-x11"})) {
            outReason = "Validated Debian 12 VirtualBox/VM guest display package.";
            return true;
        }
        outReason = "Rejected: package does not belong to the allowlisted virtual GPU driver set.";
        return false;
    }
    if (vendorId == 0x0000U) {
        if (allowListMatches({
                "pipewire", "wireplumber", "pipewire-pulse", "pipewire-alsa",
                "libspa-0.2-bluetooth", "alsa-utils", "alsa-ucm-conf",
                "firmware-sof-signed", "firmware-intel-sound",
                "bluez", "bluez-firmware", "v4l-utils",
                "cups", "sane-utils",
                "firmware-iwlwifi", "firmware-realtek", "firmware-atheros", "firmware-brcm80211"
            })) {
            outReason = "Validated Debian 12 peripheral/firmware package.";
            return true;
        }
        outReason = "Rejected: package is not in the Giri OS peripheral/firmware allowlist.";
        return false;
    }

    outReason = "Rejected: unknown or unsupported hardware vendor ID.";
    return false;
}

std::vector<HardwareDeviceRow> DriverCatalogModel::discoverVideoDevices(const std::string& sysroot) {
    std::vector<HardwareDeviceRow> rows;
    const fs::path base(joinRoot(sysroot, "/sys/class/video4linux"));
    std::error_code ec;
    if (!fs::is_directory(base, ec)) {
        return rows;
    }
    for (const auto& entry : fs::directory_iterator(base, ec)) {
        if (ec) break;
        const std::string leaf = entry.path().filename().string();
        if (leaf.rfind("video", 0) != 0) {
            continue;
        }
        const std::string vname = readTrimmed(entry.path() / "name");
        const std::string drv = readDriverLinkName(entry.path() / "device");
        HardwareDeviceRow r;
        r.category = DeviceCategory::Webcam;
        r.name = vname.empty() ? leaf : (vname + " (" + leaf + ")");
        r.activeDriver = drv.empty() ? "uvcvideo/v4l2" : drv;
        r.status = DriverStatus::Installed;
        r.notes = "Read-only V4L2 sysfs enumeration (camera stream was NOT opened).";
        rows.push_back(std::move(r));
    }
    std::sort(rows.begin(), rows.end(), [](const HardwareDeviceRow& a, const HardwareDeviceRow& b) {
        return a.name < b.name;
    });
    return rows;
}

std::vector<HardwareDeviceRow> DriverCatalogModel::discoverInputDevices(const std::string& sysroot) {
    std::vector<HardwareDeviceRow> rows;
    const fs::path base(joinRoot(sysroot, "/sys/class/input"));
    std::error_code ec;
    if (!fs::is_directory(base, ec)) {
        return rows;
    }
    for (const auto& entry : fs::directory_iterator(base, ec)) {
        if (ec) break;
        const std::string leaf = entry.path().filename().string();
        if (leaf.rfind("event", 0) != 0) {
            continue;
        }
        const std::string name = readTrimmed(entry.path() / "device" / "name");
        if (name.empty()) {
            continue;
        }
        const std::string low = toLower(name);
        if (low.find("pc speaker") != std::string::npos || low.find("video bus") != std::string::npos) {
            continue;
        }
        HardwareDeviceRow r;
        r.category = DeviceCategory::Input;
        r.name = name;
        r.activeDriver = readDriverLinkName(entry.path() / "device");
        if (r.activeDriver.empty()) {
            r.activeDriver = "libinput/evdev";
        }
        r.status = DriverStatus::Installed;
        if (low.find("touchpad") != std::string::npos) {
            r.notes = "Touchpad detected (" + leaf + ").";
        } else if (low.find("touchscreen") != std::string::npos) {
            r.notes = "Touchscreen detected (" + leaf + ").";
        } else if (low.find("keyboard") != std::string::npos) {
            r.notes = "Keyboard detected (" + leaf + ").";
        } else if (low.find("mouse") != std::string::npos || low.find("pointer") != std::string::npos) {
            r.notes = "Pointer device detected (" + leaf + ").";
        } else {
            r.notes = "Input event device (" + leaf + ").";
        }
        rows.push_back(std::move(r));
    }
    std::sort(rows.begin(), rows.end(), [](const HardwareDeviceRow& a, const HardwareDeviceRow& b) {
        return a.name < b.name;
    });
    return rows;
}

std::vector<HardwareDeviceRow> DriverCatalogModel::discoverPciControllers(const std::string& sysroot) {
    std::vector<HardwareDeviceRow> rows;
    const fs::path base(joinRoot(sysroot, "/sys/bus/pci/devices"));
    std::error_code ec;
    if (!fs::is_directory(base, ec)) {
        return rows;
    }
    for (const auto& entry : fs::directory_iterator(base, ec)) {
        if (ec) break;
        const std::string clsStr = readTrimmed(entry.path() / "class");
        const std::string venStr = readTrimmed(entry.path() / "vendor");
        const std::string devStr = readTrimmed(entry.path() / "device");
        if (clsStr.empty()) {
            continue;
        }
        const unsigned long clsVal = std::strtoul(clsStr.c_str(), nullptr, 16);
        const unsigned long baseClass = (clsVal >> 16) & 0xffUL;
        const unsigned long subClass = (clsVal >> 8) & 0xffUL;

        DeviceCategory cat;
        std::string label;
        if (baseClass == 0x04UL && subClass == 0x03UL) {
            cat = DeviceCategory::Audio;
            label = "HD Audio Controller";
        } else if (baseClass == 0x02UL && subClass == 0x00UL) {
            cat = DeviceCategory::Network;
            label = "Ethernet Network Controller";
        } else if (baseClass == 0x02UL && subClass == 0x80UL) {
            cat = DeviceCategory::Network;
            label = "Wi-Fi Wireless Controller";
        } else if (baseClass == 0x01UL) {
            cat = DeviceCategory::Storage;
            label = (subClass == 0x08UL) ? "NVMe Storage Controller" : "Storage / SATA Controller";
        } else if (baseClass == 0x0cUL && subClass == 0x03UL) {
            cat = DeviceCategory::Usb;
            label = "USB Host Controller";
        } else {
            continue;
        }

        const std::string drv = readDriverLinkName(entry.path());
        HardwareDeviceRow r;
        r.category = cat;
        r.name = label + " (" + entry.path().filename().string() + ")";
        r.vendorId = venStr;
        r.deviceId = devStr;
        r.activeDriver = drv.empty() ? "unbound" : drv;
        r.status = drv.empty() ? DriverStatus::DetectedNotOperational : DriverStatus::Installed;
        if (cat == DeviceCategory::Network && subClass == 0x80UL && drv.empty()) {
            r.status = DriverStatus::FirmwareMissing;
            r.recommendedPackage = "firmware-iwlwifi";
            r.notes = "Wireless controller unbound; check Debian 12 non-free-firmware for your Wi-Fi chipset.";
        } else {
            r.notes = drv.empty() ? "No kernel driver currently bound." : ("Bound to kernel module: " + drv);
        }
        rows.push_back(std::move(r));
    }
    return rows;
}

std::vector<HardwareDeviceRow> DriverCatalogModel::discoverPrinterHints(const std::string& sysroot) {
    std::vector<HardwareDeviceRow> rows;
    const fs::path usbmisc(joinRoot(sysroot, "/sys/class/usbmisc"));
    std::error_code ec;
    if (fs::is_directory(usbmisc, ec)) {
        for (const auto& entry : fs::directory_iterator(usbmisc, ec)) {
            if (ec) break;
            const std::string leaf = entry.path().filename().string();
            if (leaf.rfind("lp", 0) == 0) {
                HardwareDeviceRow r;
                r.category = DeviceCategory::PrinterScanner;
                r.name = "USB Printer Interface (" + leaf + ")";
                r.activeDriver = "usblp/cups";
                r.recommendedPackage = "cups";
                r.status = DriverStatus::Available;
                r.notes = "Detected USB printer node. Manage queues via CUPS when installed.";
                rows.push_back(std::move(r));
            }
        }
    }
    return rows;
}

}  // namespace giri::shell
