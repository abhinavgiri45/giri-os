#ifndef GIRISHELL_DRIVER_CATALOG_MODEL_HPP
#define GIRISHELL_DRIVER_CATALOG_MODEL_HPP

#include <cstdint>
#include <string>
#include <vector>

namespace giri::shell {

enum class DriverStatus {
    Installed,
    Available,
    FirmwareMissing,
    Unsupported,
    DetectedNotOperational,
    RebootRequired
};

enum class DeviceCategory {
    Cpu,
    Gpu,
    Audio,
    Webcam,
    Input,
    Display,
    Network,
    Bluetooth,
    Storage,
    Usb,
    PrinterScanner
};

struct HardwareDeviceRow {
    DeviceCategory category{DeviceCategory::Gpu};
    std::string name;
    std::string vendorId;
    std::string deviceId;
    std::string activeDriver;
    std::string recommendedPackage;
    DriverStatus status{DriverStatus::Unsupported};
    std::string notes;
    bool vulkanSupported{false};
    bool legacyFallback{false};
};

// Pure C++20 hardware driver classifier, read-only sysfs enumerator, and
// allowlisted Debian 12 safety validator. Never executes shell commands or
// installs packages automatically.
class DriverCatalogModel {
public:
    static const char* statusName(DriverStatus s);
    static const char* categoryName(DeviceCategory c);

    static HardwareDeviceRow classifyGpuDriver(
        std::uint16_t vendorId,
        std::uint16_t deviceId,
        const std::string& model,
        const std::string& activeDriver,
        bool kmsActive,
        bool hasFirmwareHint = true,
        bool vulkanHw = false
    );

    static bool validateDriverInstallSafety(
        std::uint16_t vendorId,
        const std::string& arch,
        const std::string& osId,
        const std::string& pkgName,
        std::string& outReason
    );

    static std::vector<HardwareDeviceRow> discoverVideoDevices(const std::string& sysroot = "/");
    static std::vector<HardwareDeviceRow> discoverInputDevices(const std::string& sysroot = "/");
    static std::vector<HardwareDeviceRow> discoverPciControllers(const std::string& sysroot = "/");
    static std::vector<HardwareDeviceRow> discoverPrinterHints(const std::string& sysroot = "/");
};

}  // namespace giri::shell

#endif  // GIRISHELL_DRIVER_CATALOG_MODEL_HPP
