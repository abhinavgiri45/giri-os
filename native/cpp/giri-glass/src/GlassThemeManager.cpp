#include "giriglass/GlassThemeManager.hpp"

#include <QApplication>
#include <QCoreApplication>
#include <QGuiApplication>
#include <QPalette>
#include <QSurfaceFormat>
#include <QWidget>
#include <QWindow>
#include <cstdlib>
#include <cstring>
#include <stdexcept>

extern "C" {
#include "girisys/girisys.h"
}

#ifdef GIRI_HAVE_XCB
#  include <xcb/xcb.h>
#endif

namespace giri::glass {

namespace {
GlassThemeManager* s_instance = nullptr;
bool s_teardownInProgress = false;
}  // namespace

GlassThemeManager& GlassThemeManager::instance() {
    QCoreApplication* app = QCoreApplication::instance();
    if (!app || QCoreApplication::closingDown() || s_teardownInProgress) {
        throw std::logic_error(
            "GlassThemeManager::instance() requires an active QCoreApplication before teardown");
    }
    if (!s_instance) {
        s_instance = new GlassThemeManager(app);
    }
    return *s_instance;
}

bool GlassThemeManager::hasInstance() noexcept {
    return s_instance != nullptr;
}

void GlassThemeManager::shutdown() {
    if (!s_instance || s_teardownInProgress) {
        return;
    }
    s_teardownInProgress = true;
    GlassThemeManager* tmp = s_instance;
    s_instance = nullptr;
    tmp->disconnect();
    delete tmp;
    s_teardownInProgress = false;
}

GlassThemeManager::GlassThemeManager(QObject* parent) : QObject(parent) {
    std::memset(&m_hwProfile, 0, sizeof(m_hwProfile));
    refreshEnvironmentInternal(nullptr, true, false);
}

GlassThemeManager::~GlassThemeManager() {
    if (s_instance == this) {
        s_instance = nullptr;
    }
}

bool GlassThemeManager::probeX11ScreenDepth32() const {
    if (!qGuiApp) {
        return false;
    }
#if defined(GIRI_HAVE_XCB) && QT_CONFIG(xcb)
    if (auto* x11 = qGuiApp->nativeInterface<QNativeInterface::QX11Application>()) {
        xcb_connection_t* conn = x11->connection();
        if (!conn) {
            return false;
        }
        const xcb_setup_t* setup = xcb_get_setup(conn);
        if (!setup) {
            return false;
        }
        xcb_screen_iterator_t scrIt = xcb_setup_roots_iterator(setup);
        if (scrIt.rem <= 0) {
            return false;
        }
        xcb_depth_iterator_t depthIt = xcb_screen_allowed_depths_iterator(scrIt.data);
        for (; depthIt.rem > 0; xcb_depth_next(&depthIt)) {
            if (depthIt.data->depth == 32) {
                return true;
            }
        }
    }
#endif
    return false;
}

CompositorBackend GlassThemeManager::probeX11CompositorBackend() const {
    if (!m_compositorActive) {
        return CompositorBackend::None;
    }
#if defined(GIRI_HAVE_XCB) && QT_CONFIG(xcb)
    if (qGuiApp) {
        if (auto* x11 = qGuiApp->nativeInterface<QNativeInterface::QX11Application>()) {
            xcb_connection_t* conn = x11->connection();
            if (conn) {
                const char* atomName = "_GIRI_COMPOSITOR_BACKEND";
                xcb_intern_atom_cookie_t atomCookie =
                    xcb_intern_atom(conn, 1, static_cast<uint16_t>(std::strlen(atomName)), atomName);
                xcb_intern_atom_reply_t* atomReply = xcb_intern_atom_reply(conn, atomCookie, nullptr);
                if (atomReply && atomReply->atom != XCB_ATOM_NONE) {
                    const xcb_setup_t* setup = xcb_get_setup(conn);
                    if (setup) {
                        const int targetScr = std::max(0, static_cast<int>(
                            QGuiApplication::screens().indexOf(QGuiApplication::primaryScreen())));
                        xcb_screen_iterator_t scrIt = xcb_setup_roots_iterator(setup);
                        for (int s = 0; s < targetScr && scrIt.rem > 1; ++s) {
                            xcb_screen_next(&scrIt);
                        }
                        if (scrIt.rem > 0) {
                            xcb_get_property_cookie_t propCookie = xcb_get_property(
                                conn, 0, scrIt.data->root, atomReply->atom, XCB_ATOM_ANY, 0, 16);
                            xcb_get_property_reply_t* propReply =
                                xcb_get_property_reply(conn, propCookie, nullptr);
                            if (propReply) {
                                const int len = xcb_get_property_value_length(propReply);
                                const char* val = static_cast<const char*>(xcb_get_property_value(propReply));
                                QString backendStr;
                                if (val && len > 0) {
                                    backendStr = QString::fromUtf8(val, len).trimmed().toLower();
                                }
                                std::free(propReply);
                                std::free(atomReply);
                                if (backendStr == QStringLiteral("glx")) {
                                    return CompositorBackend::Glx;
                                }
                                if (backendStr == QStringLiteral("xrender")) {
                                    return CompositorBackend::XRender;
                                }
                                if (backendStr == QStringLiteral("none")) {
                                    return CompositorBackend::None;
                                }
                                return CompositorBackend::Unknown;
                            }
                        }
                    }
                }
                std::free(atomReply);
            }
        }
    }
#endif
    return CompositorBackend::Unknown;
}

QString GlassThemeManager::compositorBackendName() const {
    switch (m_compositorBackend) {
        case CompositorBackend::Glx:
            return QStringLiteral("glx");
        case CompositorBackend::XRender:
            return QStringLiteral("xrender");
        case CompositorBackend::Unknown:
            return QStringLiteral("unknown");
        case CompositorBackend::None:
        default:
            return QStringLiteral("none");
    }
}

bool GlassThemeManager::probeWindowArgbVisual(const QWidget* window, int* outDepth, int* outAlphaBits) {
    if (outDepth) {
        *outDepth = 0;
    }
    if (outAlphaBits) {
        *outAlphaBits = 0;
    }
    if (!window || !window->testAttribute(Qt::WA_WState_Created) || !qGuiApp) {
        return false;
    }

    int alphaBits = 0;
    if (const QWindow* handle = window->windowHandle()) {
        alphaBits = handle->format().alphaBufferSize();
    }
    if (outAlphaBits) {
        *outAlphaBits = alphaBits;
    }

#if defined(GIRI_HAVE_XCB) && QT_CONFIG(xcb)
    if (auto* x11 = qGuiApp->nativeInterface<QNativeInterface::QX11Application>()) {
        xcb_connection_t* conn = x11->connection();
        if (!conn) {
            return false;
        }
        const xcb_drawable_t xwin = static_cast<xcb_drawable_t>(window->winId());
        xcb_get_geometry_cookie_t geomCookie = xcb_get_geometry(conn, xwin);
        xcb_get_window_attributes_cookie_t attrCookie = xcb_get_window_attributes(conn, xwin);
        xcb_get_geometry_reply_t* geom = xcb_get_geometry_reply(conn, geomCookie, nullptr);
        xcb_get_window_attributes_reply_t* attr = xcb_get_window_attributes_reply(conn, attrCookie, nullptr);
        if (!geom || !attr) {
            std::free(geom);
            std::free(attr);
            return false;
        }
        const int depth = static_cast<int>(geom->depth);
        const xcb_visualid_t visualId = attr->visual;
        std::free(geom);
        std::free(attr);

        if (outDepth) {
            *outDepth = depth;
        }
        if (depth != 32) {
            return false;
        }

        // Verify the window's actual X11 visual ID belongs to a 32-bit TrueColor ARGB visual.
        const xcb_setup_t* setup = xcb_get_setup(conn);
        bool visualIsTrueColor = false;
        if (setup) {
            xcb_screen_iterator_t scrIt = xcb_setup_roots_iterator(setup);
            if (scrIt.rem > 0) {
                xcb_depth_iterator_t depthIt = xcb_screen_allowed_depths_iterator(scrIt.data);
                for (; depthIt.rem > 0 && !visualIsTrueColor; xcb_depth_next(&depthIt)) {
                    if (depthIt.data->depth != 32) {
                        continue;
                    }
                    xcb_visualtype_iterator_t visIt = xcb_depth_visuals_iterator(depthIt.data);
                    for (; visIt.rem > 0; xcb_visualtype_next(&visIt)) {
                        if (visIt.data->visual_id == visualId &&
                            visIt.data->_class == XCB_VISUAL_CLASS_TRUE_COLOR) {
                            visualIsTrueColor = true;
                            break;
                        }
                    }
                }
            }
        }
        return visualIsTrueColor && (alphaBits != 0);
    }
#endif
    return false;
}

void GlassThemeManager::recomputeEffectiveTier() {
    if (m_hasManualTier) {
        m_effectiveTier = m_manualTier;
    } else {
        m_effectiveTier = m_hardwareTier;
    }
}

void GlassThemeManager::refreshEnvironment(const char* sysrootOverride, bool skipVulkanProbe) {
    refreshEnvironmentInternal(sysrootOverride, skipVulkanProbe, true);
}

void GlassThemeManager::refreshEnvironmentInternal(
    const char* sysrootOverride,
    bool skipVulkanProbe,
    bool emitSignal
) {
    giri_hw_probe_options_t opts{};
    opts.sysroot = sysrootOverride;
    opts.skip_vulkan_runtime_probe = skipVulkanProbe;

    std::memset(&m_hwProfile, 0, sizeof(m_hwProfile));
    if (giri_hw_detect(&opts, &m_hwProfile) != GIRI_HW_OK) {
        m_hwProfile.glass_tier = GIRI_GLASS_TIER_SOLID_FALLBACK;
    }

    giri_sys_display_state_t disp{};
    if (giri_sys_query_display_state(&disp) == GIRI_SYS_OK && disp.x11_available) {
        m_compositorActive = disp.compositor_active;
    } else {
        m_compositorActive = false;
    }
    if (m_hasManualCompositor) {
        m_compositorActive = m_manualCompositorActive;
    }

    m_screenHasDepth32 = probeX11ScreenDepth32();
    m_compositorBackend = m_compositorActive ? probeX11CompositorBackend() : CompositorBackend::None;
    m_hardwareTier = tokens::mapHardwareTier(m_hwProfile.glass_tier, m_compositorActive);
    // Honest degradation: XRender or Unknown backend cannot guarantee GLX Dual-Kawase blur.
    if (m_compositorActive &&
        (m_compositorBackend == CompositorBackend::XRender ||
         m_compositorBackend == CompositorBackend::Unknown)) {
        m_hardwareTier = GlassRenderTier::SolidFallback;
    }
    if (!m_hasManualTier && m_hardwareTier != GlassRenderTier::Full && m_hwProfile.glass_tier == GIRI_GLASS_TIER_SOLID_FALLBACK) {
        m_reducedMotion = true;
    }
    recomputeEffectiveTier();
    if (emitSignal) {
        emit themeChanged();
    }
}

void GlassThemeManager::setThemeMode(ThemeMode mode) {
    if (m_themeMode == mode) {
        return;
    }
    m_themeMode = mode;
    emit themeChanged();
}

void GlassThemeManager::setManualTierOverride(GlassRenderTier tier) {
    m_hasManualTier = true;
    m_manualTier = tier;
    recomputeEffectiveTier();
    emit themeChanged();
}

void GlassThemeManager::clearTierOverride() {
    m_hasManualTier = false;
    recomputeEffectiveTier();
    emit themeChanged();
}

void GlassThemeManager::setManualCompositorOverride(bool active) {
    m_hasManualCompositor = true;
    m_manualCompositorActive = active;
    m_compositorActive = active;
    m_compositorBackend = active ? CompositorBackend::Glx : CompositorBackend::None;
    m_hardwareTier = tokens::mapHardwareTier(m_hwProfile.glass_tier, m_compositorActive);
    recomputeEffectiveTier();
    emit themeChanged();
}

void GlassThemeManager::clearCompositorOverride() {
    m_hasManualCompositor = false;
    refreshEnvironmentInternal(nullptr, true, true);
}

void GlassThemeManager::setReducedMotion(bool enabled) {
    if (m_reducedMotion == enabled) {
        return;
    }
    m_reducedMotion = enabled;
    emit themeChanged();
}

GlassSurfaceTokens GlassThemeManager::tokensFor(GlassLevel level) const {
    return tokens::surfaceTokens(m_themeMode, level, m_effectiveTier);
}

GlassColorPalette GlassThemeManager::currentPalette() const {
    return tokens::paletteFor(m_themeMode);
}

int GlassThemeManager::transitionMs() const noexcept {
    return tokens::transitionDurationMs(m_effectiveTier, m_reducedMotion);
}

QString GlassThemeManager::buildApplicationStylesheet() const {
    const auto pal = currentPalette();
    const auto l2 = tokensFor(GlassLevel::Level2_Standard);
    const auto l4 = tokensFor(GlassLevel::Level4_SolidContent);

    const QString textPri = pal.textPrimary.name();
    const QString textSec = pal.textSecondary.name();
    const QString accent = pal.accentBlue.name();
    const QString cyan = pal.accentCyan.name();
    const QString btnBg = l2.fill.name(QColor::HexArgb);
    const QString btnBorder = l2.border.name(QColor::HexArgb);
    const QString inputBg = l4.fill.name();
    const QString inputBorder = l4.border.name();
    const QString hoverBg = (m_themeMode == ThemeMode::Dark)
                                ? QStringLiteral("rgba(37, 99, 235, 0.28)")
                                : QStringLiteral("rgba(29, 78, 216, 0.14)");

    return QStringLiteral(
               "QWidget { color: %1; font-family: 'Inter', 'Noto Sans', sans-serif; }\n"
               "QLabel { background: transparent; }\n"
               "QScrollArea, QScrollArea > QWidget > QWidget { background: transparent; border: none; }\n"
               "QPushButton {\n"
               "  background-color: %2;\n"
               "  color: %1;\n"
               "  border: 1px solid %3;\n"
               "  border-radius: 10px;\n"
               "  padding: 7px 14px;\n"
               "  font-weight: 600;\n"
               "}\n"
               "QPushButton:hover { background-color: %7; border-color: %4; }\n"
               "QPushButton:pressed { border-color: %8; }\n"
               "QPushButton[giriPrimary=\"true\"] {\n"
               "  background-color: %4;\n"
               "  color: #F8FAFC;\n"
               "  border: 1px solid %8;\n"
               "}\n"
               "QPushButton[giriPrimary=\"true\"]:hover { background-color: %8; color: #060913; }\n"
               "QLineEdit, QComboBox {\n"
               "  background-color: %5;\n"
               "  color: %1;\n"
               "  border: 1px solid %6;\n"
               "  border-radius: 10px;\n"
               "  padding: 6px 10px;\n"
               "  selection-background-color: %4;\n"
               "}\n"
               "QLineEdit:focus, QComboBox:focus { border: 1px solid %4; }\n"
               "QSlider::groove:horizontal {\n"
               "  height: 6px; border-radius: 3px; background: %6;\n"
               "}\n"
               "QSlider::sub-page:horizontal {\n"
               "  height: 6px; border-radius: 3px; background: %4;\n"
               "}\n"
               "QSlider::handle:horizontal {\n"
               "  width: 16px; height: 16px; margin: -5px 0; border-radius: 8px;\n"
               "  background: %8; border: 2px solid #F8FAFC;\n"
               "}\n"
               "QProgressBar {\n"
               "  background: %5; border: 1px solid %6; border-radius: 6px;\n"
               "  text-align: center; color: %1; min-height: 14px;\n"
               "}\n"
               "QProgressBar::chunk { background-color: %4; border-radius: 5px; }\n"
               "QCheckBox { spacing: 8px; color: %9; background: transparent; }\n"
               "QCheckBox::indicator { width: 16px; height: 16px; border-radius: 5px; border: 1px solid %6; background: %5; }\n"
               "QCheckBox::indicator:checked { background: %4; border-color: %8; }\n"
               "QScrollBar:vertical { width: 8px; background: transparent; margin: 2px; }\n"
               "QScrollBar::handle:vertical { background: %6; border-radius: 4px; min-height: 24px; }\n"
               "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0px; }\n")
        .arg(textPri, btnBg, btnBorder, accent, inputBg, inputBorder, hoverBg, cyan, textSec);
}

void GlassThemeManager::applyToApplication() const {
    auto* app = qobject_cast<QApplication*>(QCoreApplication::instance());
    if (!app) {
        return;
    }
    const auto palColors = currentPalette();
    QPalette qtPal;
    qtPal.setColor(QPalette::Window, palColors.midnightCanvas);
    qtPal.setColor(QPalette::WindowText, palColors.textPrimary);
    qtPal.setColor(QPalette::Base, palColors.secondarySurface);
    qtPal.setColor(QPalette::Text, palColors.textPrimary);
    qtPal.setColor(QPalette::Button, palColors.deepSurface);
    qtPal.setColor(QPalette::ButtonText, palColors.textPrimary);
    qtPal.setColor(QPalette::Highlight, palColors.accentBlue);
    qtPal.setColor(QPalette::HighlightedText, QColor(0xF8, 0xFA, 0xFC));
    app->setPalette(qtPal);
    app->setFont(tokens::typography().body);
    app->setStyleSheet(buildApplicationStylesheet());
}

}  // namespace giri::glass
