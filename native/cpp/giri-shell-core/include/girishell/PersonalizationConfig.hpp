#ifndef GIRISHELL_PERSONALIZATION_CONFIG_HPP
#define GIRISHELL_PERSONALIZATION_CONFIG_HPP

#include <cstdint>
#include <optional>
#include <string>
#include <utility>

namespace giri::shell {

enum class ThemeMode {
    Dark = 0,
    Light = 1,
    Auto = 2
};

enum class SurfaceStyle {
    Glass = 0,
    Balanced = 1,
    Solid = 2
};

enum class CornerRadiusStyle {
    Sharp = 0,
    Rounded = 1,
    Pill = 2
};

enum class DockSize {
    Compact = 0,
    Standard = 1,
    Large = 2
};

struct AppearanceConfig {
    ThemeMode themeMode{ThemeMode::Dark};
    std::string accentHex{"#00d2ff"};
    int transparencyIntensity{72};
    int blurIntensity{55};
    SurfaceStyle surfaceStyle{SurfaceStyle::Glass};
    CornerRadiusStyle cornerRadius{CornerRadiusStyle::Rounded};
    bool reducedMotion{false};
};

struct DesktopConfig {
    DockSize dockSize{DockSize::Standard};
    int dockIconSize{26};
    bool dockAutoHide{false};
    bool topbarCompact{false};
    bool clock24h{true};
    bool showSeconds{true};
    bool notificationsEnabled{true};
    int workspaceCount{4};
    int lockTimeoutSeconds{600};
};

class PersonalizationConfig {
public:
    PersonalizationConfig() = default;

    AppearanceConfig& appearance() noexcept { return m_appearance; }
    const AppearanceConfig& appearance() const noexcept { return m_appearance; }

    DesktopConfig& desktop() noexcept { return m_desktop; }
    const DesktopConfig& desktop() const noexcept { return m_desktop; }

    void validate();
    void beginPreview();
    bool revertPreview();
    void commitPreview();
    void restoreDefaults();
    void applyLowPowerPreset();

    static bool isValidHexColor(const std::string& hex);

private:
    AppearanceConfig m_appearance{};
    DesktopConfig m_desktop{};
    std::optional<std::pair<AppearanceConfig, DesktopConfig>> m_snapshot;
};

}  // namespace giri::shell

#endif  // GIRISHELL_PERSONALIZATION_CONFIG_HPP
