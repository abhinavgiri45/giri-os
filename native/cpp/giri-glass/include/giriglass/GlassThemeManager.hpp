#pragma once

#include "giriglass/GlassTokens.hpp"

#include <QObject>
#include <QString>

class QWidget;

namespace giri::glass {

enum class CompositorBackend {
    None = 0,
    Unknown = 1,
    XRender = 2,
    Glx = 3
};

class GlassThemeManager final : public QObject {
    Q_OBJECT

public:
    explicit GlassThemeManager(QObject* parent = nullptr);
    ~GlassThemeManager() override;

    // Requires an active QCoreApplication prior to closingDown(); throws std::logic_error otherwise.
    static GlassThemeManager& instance();
    static bool hasInstance() noexcept;
    // Idempotent explicit teardown; callers must destroy manager-dependent widgets beforehand.
    static void shutdown();

    ThemeMode themeMode() const noexcept { return m_themeMode; }
    GlassRenderTier effectiveTier() const noexcept { return m_effectiveTier; }
    GlassRenderTier hardwareTier() const noexcept { return m_hardwareTier; }
    bool reducedMotion() const noexcept { return m_reducedMotion; }
    bool compositorActive() const noexcept { return m_compositorActive; }
    CompositorBackend compositorBackend() const noexcept { return m_compositorBackend; }
    QString compositorBackendName() const;
    bool x11ScreenHasDepth32() const noexcept { return m_screenHasDepth32; }
    const giri_hw_system_profile_t& hardwareProfile() const noexcept { return m_hwProfile; }

    // Inspects whether an actual created QWidget has a 32-bit X11 window visual & alpha buffer.
    static bool probeWindowArgbVisual(const QWidget* window, int* outDepth = nullptr, int* outAlphaBits = nullptr);

    void setThemeMode(ThemeMode mode);
    void setManualTierOverride(GlassRenderTier tier);
    void clearTierOverride();
    void setManualCompositorOverride(bool active);
    void clearCompositorOverride();
    bool hasManualCompositorOverride() const noexcept { return m_hasManualCompositor; }
    void setReducedMotion(bool enabled);

    // Re-probes libgirihw + libgirisys compositor status and emits themeChanged().
    void refreshEnvironment(const char* sysrootOverride = nullptr, bool skipVulkanProbe = false);

    GlassSurfaceTokens tokensFor(GlassLevel level) const;
    GlassColorPalette currentPalette() const;
    int transitionMs() const noexcept;

    // Generates and applies cohesive QPalette + clean widget QSS (no GPU-blocking blur filters).
    QString buildApplicationStylesheet() const;
    void applyToApplication() const;

signals:
    void themeChanged();

private:
    void refreshEnvironmentInternal(const char* sysrootOverride, bool skipVulkanProbe, bool emitSignal);
    void recomputeEffectiveTier();
    bool probeX11ScreenDepth32() const;
    CompositorBackend probeX11CompositorBackend() const;

    ThemeMode m_themeMode{ThemeMode::Dark};
    GlassRenderTier m_hardwareTier{GlassRenderTier::Full};
    GlassRenderTier m_effectiveTier{GlassRenderTier::Full};
    bool m_hasManualTier{false};
    GlassRenderTier m_manualTier{GlassRenderTier::Full};
    bool m_hasManualCompositor{false};
    bool m_manualCompositorActive{false};
    bool m_reducedMotion{false};
    bool m_compositorActive{false};
    CompositorBackend m_compositorBackend{CompositorBackend::None};
    bool m_screenHasDepth32{false};
    giri_hw_system_profile_t m_hwProfile{};
};

}  // namespace giri::glass
