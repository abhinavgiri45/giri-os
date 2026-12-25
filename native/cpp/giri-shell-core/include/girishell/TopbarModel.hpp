#ifndef GIRISHELL_TOPBAR_MODEL_HPP
#define GIRISHELL_TOPBAR_MODEL_HPP

#include <string>
#include <vector>

namespace giri::shell {

struct TopbarPinEntry {
    std::string id;
    std::string label;
    std::string category{"app"};
    bool isSystemShortcut{false};
    bool available{true};
};

struct TopbarConfig {
    bool clock24h{true};
    bool showSeconds{false};
    std::string dateFormat{"ddd MMM d"};
    std::string timezone;  // Empty means system local timezone.
    bool showSearchShortcut{true};
    bool showNotificationsShortcut{false};
    bool showMicIndicator{true};
    bool showRecordingIndicator{true};
    bool showBluetoothIndicator{true};
    bool showBrightnessIndicator{true};
};

struct TopbarZoneRect {
    int x{0};
    int width{0};
};

struct TopbarZoneLayout {
    TopbarZoneRect left;
    TopbarZoneRect center;
    TopbarZoneRect right;
    bool leftClipped{false};
    bool rightClipped{false};
};

// Pure C++20 model for the mathematically centered three-zone Giri Topbar
// and persistent user pin/indicator configuration (~/.config/giri/topbar-pins.json).
class TopbarModel {
public:
    TopbarModel();

    static TopbarZoneLayout computeThreeZoneGeometry(
        int screenW,
        int leftReqW,
        int centerReqW,
        int rightReqW,
        int marginPx = 12,
        int gapPx = 8
    );

    static bool isValidPinId(const std::string& id);
    static bool isValidTimezoneId(const std::string& tz);
    static std::string sanitizeDateFormat(const std::string& fmt);
    static std::vector<std::string> supportedDateFormats();
    static bool isForbiddenModeLabel(const std::string& label);
    static std::string defaultConfigPath(const std::string& configDir = {});

    const std::vector<TopbarPinEntry>& pins() const noexcept { return m_pins; }
    const TopbarConfig& config() const noexcept { return m_config; }
    TopbarConfig& config() noexcept { return m_config; }

    bool isPinned(const std::string& id) const;
    bool pinApp(const TopbarPinEntry& entry);
    bool unpinApp(const std::string& id);
    bool movePin(std::size_t fromIndex, std::size_t toIndex);
    bool setPinAvailable(const std::string& id, bool available);
    void clearPins();
    void restoreDefaults();

    std::string toJson() const;
    bool fromJson(const std::string& json);
    bool loadFromFile(const std::string& path);
    bool saveToFile(const std::string& path) const;

private:
    std::vector<TopbarPinEntry> m_pins;
    TopbarConfig m_config;
};

}  // namespace giri::shell

#endif  // GIRISHELL_TOPBAR_MODEL_HPP
