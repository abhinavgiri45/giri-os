/*
 * Giri OS — Native C++20 / Qt6 Desktop Shell (giri-space-native)
 *
 * Production native desktop shell integrating:
 * - Desktop wallpaper surface (_NET_WM_WINDOW_TYPE_DESKTOP, all-desktops, below)
 * - Simplified balanced Topbar (_NET_WM_WINDOW_TYPE_DOCK + _NET_WM_STRUT_PARTIAL)
 * - Rounded floating glass pill Dock (real bundled icons, active/running/minimized
 *   indicators, own-PID overlay separation, persistent pin/unpin, no 1Hz flicker)
 * - Modern centered Application Launcher (category pills, Escape/Enter/Down keys,
 *   empty-search state, honest compositor status badge, real XDG AppDiscovery)
 * - Quick Settings (honest libgirisys network/bluetooth/audio/battery/backlight)
 * - Session Control modal delegating auth strictly to giri-lock / PAM / logind
 * - Both GLX ARGB translucent glass and XRender/Intel HD 2000 rounded-mask fallback
 * - Zero Python runtime dependencies underneath.
 */

#include <QApplication>
#include <QColor>
#include <QDateTime>
#include <QDir>
#include <QEnterEvent>
#include <QEvent>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QIcon>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QListWidgetItem>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPaintEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QPoint>
#include <QPolygonF>
#include <QProcess>
#include <QPushButton>
#include <QRegion>
#include <QResizeEvent>
#include <QScreen>
#include <QShowEvent>
#include <QSlider>
#include <QStandardPaths>
#include <QStringList>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <iostream>
#include <string>
#include <vector>

#if defined(__linux__) || defined(__unix__)
#  include <unistd.h>
#endif

#ifdef GIRI_SPACE_HAVE_XCB
#  include <xcb/xcb.h>
#endif

#include "giriglass/GlassThemeManager.hpp"
#include "girishell/AppDiscovery.hpp"
#include "girishell/ConfigStore.hpp"
#include "girishell/DockModel.hpp"
#include "girishell/OverlayCoordinator.hpp"
#include "girishell/PersonalizationConfig.hpp"

extern "C" {
#include "girisys/girisys.h"
}

namespace {

constexpr int kTopbarHeight = 40;

void appendShellLog(const QString& line) {
    QString base = qEnvironmentVariable("XDG_DATA_HOME");
    if (base.isEmpty()) {
        base = QDir::homePath() + QStringLiteral("/.local/share");
    }
    const QString logDir = base + QStringLiteral("/giri/logs");
    QDir().mkpath(logDir);
    QFile f(logDir + QStringLiteral("/giri-space-native.log"));
    if (f.open(QIODevice::Append | QIODevice::Text)) {
        const QString ts = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
        const QByteArray payload = (QStringLiteral("[") + ts + QStringLiteral("] ") + line + QLatin1Char('\n')).toUtf8();
        (void)f.write(payload);
    }
}

QString resolveWallpaper() {
    QStringList cfgCandidates;
    const QString xdgCfg = qEnvironmentVariable("XDG_CONFIG_HOME");
    if (!xdgCfg.isEmpty()) {
        cfgCandidates.push_back(xdgCfg + QStringLiteral("/giri/wallpaper.json"));
    }
    cfgCandidates.push_back(QDir::homePath() + QStringLiteral("/.config/giri/wallpaper.json"));
    cfgCandidates.push_back(QStringLiteral("/etc/giri-wallpaper.json"));

    for (const QString& cfgPath : cfgCandidates) {
        QFile f(cfgPath);
        if (!f.open(QIODevice::ReadOnly)) {
            continue;
        }
        const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
        if (!doc.isObject()) {
            continue;
        }
        const QString wp = doc.object().value(QStringLiteral("current_wallpaper")).toString();
        if (!wp.isEmpty() && QFileInfo::exists(wp)) {
            return wp;
        }
    }

    const QStringList fallbacks = {
        QStringLiteral("/usr/share/backgrounds/giri-os-default-dark.png"),
        QStringLiteral("/usr/share/backgrounds/giri-origin.png"),
        QStringLiteral("branding/wallpapers/giri-os-default-dark.png"),
    };
    for (const QString& p : fallbacks) {
        if (QFileInfo::exists(p)) {
            return p;
        }
    }
    return {};
}

QString resolveShellIconPath(const QString& filename) {
    if (filename.isEmpty()) {
        return {};
    }
    const QStringList dirs = {
        QStringLiteral("/usr/share/giri-space/shell/icons"),
        QCoreApplication::applicationDirPath() + QStringLiteral("/../share/giri-space/shell/icons"),
        QStringLiteral("desktop/giri-space/shell/icons"),
    };
    for (const QString& dir : dirs) {
        const QString full = dir + QLatin1Char('/') + filename;
        if (QFileInfo::exists(full)) {
            return full;
        }
    }
    return {};
}

QPixmap renderMonogramIcon(const QString& label, int size, const QColor& accent) {
    QPixmap pm(size, size);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    QRectF r(1.0, 1.0, static_cast<qreal>(size - 2), static_cast<qreal>(size - 2));
    p.setPen(QPen(accent.lighter(115), 1.2));
    p.setBrush(QColor(17, 29, 54, 240));
    p.drawRoundedRect(r, static_cast<qreal>(size) * 0.28, static_cast<qreal>(size) * 0.28);
    p.setPen(QColor(235, 245, 255));
    QFont f = p.font();
    f.setBold(true);
    f.setPixelSize(std::max(10, static_cast<int>(size * 0.44)));
    p.setFont(f);
    const QString ch = label.trimmed().isEmpty() ? QStringLiteral("A") : label.trimmed().left(1).toUpper();
    p.drawText(r, Qt::AlignCenter, ch);
    return pm;
}

QString iconFileForPinId(const std::string& appId) {
    if (appId == "giri-files") return QStringLiteral("files.png");
    if (appId == "giri-terminal") return QStringLiteral("terminal.png");
    if (appId == "giri-editor") return QStringLiteral("editor.png");
    if (appId == "giri-images") return QStringLiteral("images.png");
    if (appId == "giri-monitor") return QStringLiteral("monitor.png");
    if (appId == "giri-control") return QStringLiteral("settings.png");
    return {};
}

struct LaunchSpec {
    QString program;
    QStringList args;
};

std::vector<LaunchSpec> launchCandidatesForPin(const std::string& appId) {
    if (appId == "giri-files") {
        return {
            {QStringLiteral("giri-files-native"), {}},
            {QStringLiteral("thunar"), {}},
            {QStringLiteral("pcmanfm"), {}},
        };
    }
    if (appId == "giri-terminal") {
        return {
            {QStringLiteral("kitty"), {}},
            {QStringLiteral("xfce4-terminal"), {}},
            {QStringLiteral("xterm"), {}},
        };
    }
    if (appId == "giri-editor") {
        return {
            {QStringLiteral("mousepad"), {}},
            {QStringLiteral("gedit"), {}},
            {QStringLiteral("featherpad"), {}},
        };
    }
    if (appId == "giri-images") {
        return {
            {QStringLiteral("viewnior"), {}},
            {QStringLiteral("eog"), {}},
        };
    }
    if (appId == "giri-monitor") {
        return {
            {QStringLiteral("kitty"), {QStringLiteral("-e"), QStringLiteral("htop")}},
            {QStringLiteral("xfce4-terminal"), {QStringLiteral("-e"), QStringLiteral("htop")}},
            {QStringLiteral("xterm"), {QStringLiteral("-e"), QStringLiteral("htop")}},
            {QStringLiteral("xfce4-taskmanager"), {}},
            {QStringLiteral("gnome-system-monitor"), {}},
        };
    }
    if (appId == "giri-control") {
        return {
            {QStringLiteral("giri-control-native"), {}},
            {QStringLiteral("giri-control"), {}},
        };
    }
    return {{QString::fromStdString(appId), {}}};
}

bool shouldExcludeOwnWindow(const giri_sys_window_info_t& w) {
#if defined(__linux__) || defined(__unix__)
    if (w.pid != 0U && w.pid == static_cast<std::uint32_t>(::getpid())) {
        return true;
    }
#endif
    const std::string title(w.title);
    return title == "Giri Top Bar" ||
           title == "Giri Floating Dock" ||
           title == "Giri Launcher" ||
           title == "Giri Quick Settings" ||
           title == "Session Actions" ||
           title == "Giri Space — Desktop Environment";
}

#ifdef GIRI_SPACE_HAVE_XCB
void xcbSetCardinalProp(xcb_connection_t* conn, xcb_window_t win, const char* atomName, const uint32_t* vals, uint32_t count) {
    const xcb_intern_atom_cookie_t ck = xcb_intern_atom(conn, 0, static_cast<uint16_t>(std::strlen(atomName)), atomName);
    xcb_intern_atom_reply_t* rep = xcb_intern_atom_reply(conn, ck, nullptr);
    if (!rep) {
        return;
    }
    xcb_change_property(conn, XCB_PROP_MODE_REPLACE, win, rep->atom, XCB_ATOM_CARDINAL, 32, count, vals);
    std::free(rep);
}

void xcbSetAtomListProp(xcb_connection_t* conn, xcb_window_t win, const char* propName, const char* const* atomNames, uint32_t count) {
    const xcb_intern_atom_cookie_t pck = xcb_intern_atom(conn, 0, static_cast<uint16_t>(std::strlen(propName)), propName);
    xcb_intern_atom_reply_t* prep = xcb_intern_atom_reply(conn, pck, nullptr);
    if (!prep) {
        return;
    }
    std::vector<xcb_atom_t> atoms;
    atoms.reserve(count);
    for (uint32_t i = 0; i < count; ++i) {
        const char* name = atomNames[i];
        const xcb_intern_atom_cookie_t ack = xcb_intern_atom(conn, 0, static_cast<uint16_t>(std::strlen(name)), name);
        xcb_intern_atom_reply_t* arep = xcb_intern_atom_reply(conn, ack, nullptr);
        if (arep) {
            atoms.push_back(arep->atom);
            std::free(arep);
        }
    }
    if (!atoms.empty()) {
        xcb_change_property(conn, XCB_PROP_MODE_REPLACE, win, prep->atom, XCB_ATOM_ATOM, 32,
                            static_cast<uint32_t>(atoms.size()), atoms.data());
    }
    std::free(prep);
}

void applyX11DesktopHints(QWidget& w) {
    if (!QGuiApplication::platformName().contains(QStringLiteral("xcb"), Qt::CaseInsensitive)) {
        return;
    }
    const auto win = static_cast<xcb_window_t>(w.winId());
    xcb_connection_t* conn = xcb_connect(nullptr, nullptr);
    if (!conn || xcb_connection_has_error(conn)) {
        if (conn) xcb_disconnect(conn);
        return;
    }
    const uint32_t allDesks = 0xFFFFFFFFU;
    const char* deskType[] = {"_NET_WM_WINDOW_TYPE_DESKTOP"};
    xcbSetAtomListProp(conn, win, "_NET_WM_WINDOW_TYPE", deskType, 1U);
    xcbSetCardinalProp(conn, win, "_NET_WM_DESKTOP", &allDesks, 1U);
    const char* states[] = {
        "_NET_WM_STATE_STICKY",
        "_NET_WM_STATE_SKIP_TASKBAR",
        "_NET_WM_STATE_SKIP_PAGER",
        "_NET_WM_STATE_BELOW"
    };
    xcbSetAtomListProp(conn, win, "_NET_WM_STATE", states, 4U);
    xcb_flush(conn);
    xcb_disconnect(conn);
}

void applyX11StrutHints(QWidget& w, uint32_t top, uint32_t bottom, uint32_t screenW, uint32_t screenH) {
    (void)screenH;
    if (!QGuiApplication::platformName().contains(QStringLiteral("xcb"), Qt::CaseInsensitive)) {
        return;
    }
    const auto win = static_cast<xcb_window_t>(w.winId());
    xcb_connection_t* conn = xcb_connect(nullptr, nullptr);
    if (!conn || xcb_connection_has_error(conn)) {
        if (conn) xcb_disconnect(conn);
        return;
    }
    const uint32_t allDesks = 0xFFFFFFFFU;
    const char* dockType[] = {"_NET_WM_WINDOW_TYPE_DOCK"};
    xcbSetAtomListProp(conn, win, "_NET_WM_WINDOW_TYPE", dockType, 1U);
    xcbSetCardinalProp(conn, win, "_NET_WM_DESKTOP", &allDesks, 1U);
    const char* states[] = {
        "_NET_WM_STATE_STICKY",
        "_NET_WM_STATE_SKIP_TASKBAR",
        "_NET_WM_STATE_SKIP_PAGER",
        "_NET_WM_STATE_ABOVE"
    };
    xcbSetAtomListProp(conn, win, "_NET_WM_STATE", states, 4U);

    const uint32_t strut[4] = {0U, 0U, top, bottom};
    xcbSetCardinalProp(conn, win, "_NET_WM_STRUT", strut, 4U);

    const uint32_t endX = screenW > 0U ? (screenW - 1U) : 0U;
    const uint32_t partial[12] = {
        0U, 0U, top, bottom,
        0U, 0U, 0U, 0U,
        0U, top > 0U ? endX : 0U,
        0U, bottom > 0U ? endX : 0U
    };
    xcbSetCardinalProp(conn, win, "_NET_WM_STRUT_PARTIAL", partial, 12U);
    xcb_flush(conn);
    xcb_disconnect(conn);
}

void applyX11OverlayHints(QWidget& w) {
    if (!QGuiApplication::platformName().contains(QStringLiteral("xcb"), Qt::CaseInsensitive)) {
        return;
    }
    const auto win = static_cast<xcb_window_t>(w.winId());
    xcb_connection_t* conn = xcb_connect(nullptr, nullptr);
    if (!conn || xcb_connection_has_error(conn)) {
        if (conn) xcb_disconnect(conn);
        return;
    }
    const char* dlgType[] = {"_NET_WM_WINDOW_TYPE_DIALOG"};
    xcbSetAtomListProp(conn, win, "_NET_WM_WINDOW_TYPE", dlgType, 1U);
    const char* states[] = {
        "_NET_WM_STATE_SKIP_TASKBAR",
        "_NET_WM_STATE_SKIP_PAGER",
        "_NET_WM_STATE_ABOVE"
    };
    xcbSetAtomListProp(conn, win, "_NET_WM_STATE", states, 3U);
    xcb_flush(conn);
    xcb_disconnect(conn);
}
#else
inline void applyX11DesktopHints(QWidget&) {}
inline void applyX11StrutHints(QWidget&, uint32_t, uint32_t, uint32_t, uint32_t) {}
inline void applyX11OverlayHints(QWidget&) {}
#endif

bool compositorSupportsArgbGlass() {
    if (!giri::glass::GlassThemeManager::hasInstance()) {
        return false;
    }
    const auto& mgr = giri::glass::GlassThemeManager::instance();
    return mgr.compositorActive() &&
           mgr.x11ScreenHasDepth32() &&
           mgr.effectiveTier() != giri::glass::GlassRenderTier::SolidFallback;
}

QString honestCompositorBadge() {
    if (!giri::glass::GlassThemeManager::hasInstance()) {
        return QStringLiteral("Solid (Uncomposited)");
    }
    const auto& mgr = giri::glass::GlassThemeManager::instance();
    if (!mgr.compositorActive()) {
        return QStringLiteral("Solid (Uncomposited)");
    }
    if (mgr.compositorBackend() == giri::glass::CompositorBackend::Glx &&
        mgr.effectiveTier() != giri::glass::GlassRenderTier::SolidFallback) {
        return QStringLiteral("GLX Blur Active (Picom)");
    }
    if (mgr.compositorBackend() == giri::glass::CompositorBackend::XRender) {
        return QStringLiteral("XRender Fallback (Opaque Glass)");
    }
    return QStringLiteral("Compositor Active (%1)").arg(mgr.compositorBackendName());
}

// Rounded glass surface that eliminates dark rectangular X11 corners in BOTH
// GLX depth-32 ARGB mode (true translucency) and XRender/uncomposited mode (QRegion mask).
class RoundedGlassWindow : public QWidget {
public:
    explicit RoundedGlassWindow(int radius, int fullAlpha, Qt::WindowFlags flags, QWidget* parent = nullptr)
        : QWidget(nullptr, flags)
        , m_radius(radius)
        , m_fullAlpha(fullAlpha)
        , m_useArgb(compositorSupportsArgbGlass())
        , m_borderColor(36, 62, 108, 220) {
        (void)parent;
        setAttribute(Qt::WA_TranslucentBackground, m_useArgb);
        setAutoFillBackground(false);
    }

    void setCornerRadius(int r) {
        m_radius = std::max(0, r);
        updateRoundedMask();
        update();
    }

    void setBorderColor(const QColor& c) {
        m_borderColor = c;
        update();
    }

    void setEscapeCallback(std::function<void()> cb) {
        m_onEscape = std::move(cb);
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        if (m_useArgb) {
            p.setCompositionMode(QPainter::CompositionMode_Source);
            p.fillRect(rect(), Qt::transparent);
            p.setCompositionMode(QPainter::CompositionMode_SourceOver);
        } else {
            p.fillRect(rect(), QColor(9, 15, 31));
        }

        const qreal rad = static_cast<qreal>(std::min({m_radius, width() / 2, height() / 2}));
        const QRectF outer(0.5, 0.5, static_cast<qreal>(width()) - 1.0, static_cast<qreal>(height()) - 1.0);
        int fillAlpha = 255;
        if (m_useArgb) {
            const bool restrained = giri::glass::GlassThemeManager::hasInstance() &&
                                    giri::glass::GlassThemeManager::instance().effectiveTier() == giri::glass::GlassRenderTier::Restrained;
            fillAlpha = restrained ? std::min(242, m_fullAlpha + 28) : m_fullAlpha;
        }
        QPainterPath path;
        path.addRoundedRect(outer, rad, rad);
        p.fillPath(path, QColor(10, 17, 34, fillAlpha));

        // Subtle top specular highlight for glass depth
        if (rad >= 6.0 && width() > 32) {
            p.setPen(QPen(QColor(180, 225, 255, m_useArgb ? 48 : 30), 1.0));
            p.drawLine(QPointF(rad + 2.0, 1.5), QPointF(static_cast<qreal>(width()) - rad - 2.0, 1.5));
        }

        p.setPen(QPen(m_borderColor, 1.0));
        p.drawPath(path);
    }

    void resizeEvent(QResizeEvent* ev) override {
        QWidget::resizeEvent(ev);
        updateRoundedMask();
    }

    void showEvent(QShowEvent* ev) override {
        QWidget::showEvent(ev);
        updateRoundedMask();
    }

    void keyPressEvent(QKeyEvent* ev) override {
        if (ev->key() == Qt::Key_Escape && m_onEscape) {
            m_onEscape();
            ev->accept();
            return;
        }
        QWidget::keyPressEvent(ev);
    }

private:
    void updateRoundedMask() {
        if (m_useArgb) {
            clearMask();
            return;
        }
        const qreal rad = static_cast<qreal>(std::min({m_radius, width() / 2, height() / 2}));
        QPainterPath path;
        path.addRoundedRect(QRectF(0, 0, width(), height()), rad, rad);
        setMask(QRegion(path.toFillPolygon().toPolygon()));
    }

    int m_radius{18};
    int m_fullAlpha{218};
    bool m_useArgb{false};
    QColor m_borderColor;
    std::function<void()> m_onEscape;
};

class DockIconButton final : public QPushButton {
public:
    DockIconButton(const QPixmap& iconPx,
                   const QString& tooltip,
                   giri_sys_window_state_t winState,
                   std::size_t winCount,
                   const QColor& accent,
                   QWidget* parent = nullptr)
        : QPushButton(parent)
        , m_icon(iconPx)
        , m_winState(winState)
        , m_winCount(winCount)
        , m_accent(accent) {
        setFixedSize(48, 46);
        setCursor(Qt::PointingHandCursor);
        setToolTip(tooltip);
        setContextMenuPolicy(Qt::CustomContextMenu);
        setFlat(true);
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setRenderHint(QPainter::SmoothPixmapTransform, true);

        if (underMouse() || m_winState == GIRI_WIN_ACTIVE) {
            const int bgAlpha = (m_winState == GIRI_WIN_ACTIVE) ? 46 : 28;
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(148, 197, 255, bgAlpha));
            p.drawRoundedRect(QRectF(3, 2, width() - 6, height() - 10), 11, 11);
        }

        if (!m_icon.isNull()) {
            p.save();
            if (m_winState == GIRI_WIN_MINIMIZED) {
                p.setOpacity(0.45);
            }
            const int sz = 28;
            const int ix = (width() - sz) / 2;
            const int iy = 6;
            p.drawPixmap(QRect(ix, iy, sz, sz), m_icon);
            p.restore();
        }

        // EWMH running / active / minimized indicator bar
        if (m_winState == GIRI_WIN_ACTIVE) {
            p.setPen(Qt::NoPen);
            p.setBrush(m_accent);
            p.drawRoundedRect(QRectF((width() - 18) / 2.0, height() - 5.0, 18.0, 3.0), 1.5, 1.5);
        } else if (m_winState == GIRI_WIN_RUNNING) {
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(180, 210, 255, 220));
            p.drawEllipse(QPointF(width() / 2.0, height() - 3.5), 2.5, 2.5);
        } else if (m_winState == GIRI_WIN_MINIMIZED) {
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(148, 163, 184, 180));
            p.drawRoundedRect(QRectF((width() - 10) / 2.0, height() - 4.5, 10.0, 2.0), 1.0, 1.0);
        }

        // Multi-window count pill badge
        if (m_winCount > 1U) {
            p.setPen(Qt::NoPen);
            p.setBrush(m_accent);
            p.drawEllipse(QRectF(width() - 15.0, 3.0, 12.0, 12.0));
            p.setPen(QColor(5, 10, 20));
            QFont f = p.font();
            f.setBold(true);
            f.setPixelSize(8);
            p.setFont(f);
            p.drawText(QRectF(width() - 15.0, 3.0, 12.0, 12.0), Qt::AlignCenter,
                       m_winCount > 9U ? QStringLiteral("+") : QString::number(m_winCount));
        }
    }

    void enterEvent(QEnterEvent* ev) override {
        QPushButton::enterEvent(ev);
        update();
    }

    void leaveEvent(QEvent* ev) override {
        QPushButton::leaveEvent(ev);
        update();
    }

private:
    QPixmap m_icon;
    giri_sys_window_state_t m_winState{GIRI_WIN_CLOSED};
    std::size_t m_winCount{0};
    QColor m_accent;
};

class DesktopSurface final : public QWidget {
public:
    explicit DesktopSurface(const QRect& geom) : QWidget(nullptr) {
        setWindowTitle(QStringLiteral("Giri Space — Desktop Environment"));
        setWindowFlags(Qt::Window | Qt::FramelessWindowHint | Qt::WindowStaysOnBottomHint);
        setAttribute(Qt::WA_X11NetWmWindowTypeDesktop, true);
        setGeometry(geom);
        reloadWallpaper();
        setContextMenuPolicy(Qt::CustomContextMenu);
    }

    void reloadWallpaper() {
        const QString wp = resolveWallpaper();
        if (!wp.isEmpty()) {
            m_wallpaper.load(wp);
        } else {
            m_wallpaper = QPixmap();
        }
        update();
    }

    bool hasWallpaper() const noexcept { return !m_wallpaper.isNull(); }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.fillRect(rect(), QColor(5, 8, 17));
        if (!m_wallpaper.isNull()) {
            const QPixmap scaled = m_wallpaper.scaled(size(), Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
            const int ox = (scaled.width() - width()) / 2;
            const int oy = (scaled.height() - height()) / 2;
            p.drawPixmap(0, 0, scaled, ox, oy, width(), height());
        }
    }

    void showEvent(QShowEvent* ev) override {
        QWidget::showEvent(ev);
        applyX11DesktopHints(*this);
        lower();
    }

private:
    QPixmap m_wallpaper;
};

class GiriSpaceNative final : public QObject {
public:
    explicit GiriSpaceNative(bool verifyMode = false)
        : m_verifyMode(verifyMode)
        , m_desktop(primaryGeom())
        , m_topbar(nullptr, Qt::Window | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint)
        , m_dock(32, 206, Qt::Window | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint)
        , m_launcher(20, 222, Qt::Dialog | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint)
        , m_quickSettings(18, 222, Qt::Dialog | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint)
        , m_sessionDialog(18, 228, Qt::Dialog | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint) {
        m_store.load(m_cfg, m_dockModel);
        m_apps = giri::shell::discoverApplications({}, true);
        m_overlays.subscribe([this](giri::shell::OverlayState, giri::shell::OverlayState next, std::uint64_t) {
            applyOverlayState(next);
        });

        setupDesktopMenu();
        setupTopbar();
        setupDock();
        setupLauncher();
        setupQuickSettings();
        setupSessionDialog();

        refreshTelemetry();
        refreshWindows(true);

        if (!m_verifyMode) {
            appendShellLog(QStringLiteral("giri-space-native starting (compositor=%1, argb_glass=%2, apps=%3, wallpaper=%4)")
                               .arg(honestCompositorBadge(),
                                    compositorSupportsArgbGlass() ? QStringLiteral("true") : QStringLiteral("false"),
                                    QString::number(m_apps.size()),
                                    m_desktop.hasWallpaper() ? QStringLiteral("loaded") : QStringLiteral("fallback-solid")));

            // Set EWMH DESKTOP/DOCK window types & struts BEFORE first map so Openbox & Picom
            // never treat the 1920x1080 wallpaper as WINDOW_TYPE_NORMAL or blur it to black.
            applyX11DesktopHints(m_desktop);
            applyPanelStruts();
            m_desktop.show();
            m_desktop.lower();
            m_topbar.show();
            m_dock.show();
            QTimer::singleShot(200, this, [this]() {
                const QRect g = primaryGeom();
                applyX11DesktopHints(m_desktop);
                applyPanelStruts();
                m_desktop.lower();
                m_topbar.raise();
                m_dock.raise();
                // Trigger GLX damage/pixmap rebind under Picom 9.1 (mirrors GiriGlassKit Fix C)
                m_desktop.resize(std::max(1, g.width() - 1), g.height());
                m_desktop.resize(g.width(), g.height());
                m_topbar.resize(std::max(1, g.width() - 1), kTopbarHeight);
                m_topbar.resize(g.width(), kTopbarHeight);
                m_dock.resize(std::max(1, m_dock.width() - 1), m_dock.height());
                m_dock.resize(m_dock.width() + 1, m_dock.height());
                m_desktop.update();
                m_topbar.update();
                m_dock.update();
            });

            if (QScreen* scr = QGuiApplication::primaryScreen()) {
                connect(scr, &QScreen::geometryChanged, this, [this](const QRect&) { syncLayoutToScreen(); });
            }

            connect(&m_clockTimer, &QTimer::timeout, this, [this]() { refreshClock(); });
            m_clockTimer.start(1000);
            connect(&m_telemetryTimer, &QTimer::timeout, this, [this]() { refreshTelemetry(); });
            m_telemetryTimer.start(3000);
            connect(&m_wmTimer, &QTimer::timeout, this, [this]() { refreshWindows(false); });
            m_wmTimer.start(1000);
        }
    }

    ~GiriSpaceNative() override {
        m_clockTimer.stop();
        m_telemetryTimer.stop();
        m_wmTimer.stop();
        m_launcherSyncTimer.stop();
    }

    bool eventFilter(QObject* watched, QEvent* ev) override {
        if (watched == m_launcherSearch && ev->type() == QEvent::KeyPress) {
            auto* kev = static_cast<QKeyEvent*>(ev);
            if (kev->key() == Qt::Key_Escape) {
                m_overlays.closeAll();
                return true;
            }
            if (kev->key() == Qt::Key_Down && m_launcherList && m_launcherList->count() > 0) {
                m_launcherList->setFocus();
                if (m_launcherList->currentRow() < 0) {
                    m_launcherList->setCurrentRow(0);
                }
                return true;
            }
        }
        return QObject::eventFilter(watched, ev);
    }

    void showOverlayForPreview(giri::shell::OverlayState target) {
        m_overlays.transition(target);
        QApplication::processEvents();
    }

    bool runSelfVerify() {
        // 1. Overlay transitions + strict Dock separation
        m_overlays.transition(giri::shell::OverlayState::Launcher);
        if (m_overlays.state() != giri::shell::OverlayState::Launcher) return false;
        m_overlays.transition(giri::shell::OverlayState::QuickSettings);
        if (m_overlays.state() != giri::shell::OverlayState::QuickSettings) return false;
        const auto dockSlots = m_dockModel.computeSlots({});
        for (const auto& s : dockSlots) {
            if (s.appId == "giri-control" && s.state != GIRI_WIN_CLOSED) return false;
        }
        m_overlays.closeAll();
        if (m_overlays.state() != giri::shell::OverlayState::Idle) return false;

        // 2. Own-window overlay filter
        giri_sys_window_info_t ownWin{};
        std::strncpy(ownWin.title, "Giri Quick Settings", sizeof(ownWin.title) - 1);
        if (!shouldExcludeOwnWindow(ownWin)) return false;

        // 3. Real Dock executable mapping (never nonexistent "giri-files"/"giri-terminal")
        const auto filesSpecs = launchCandidatesForPin("giri-files");
        if (filesSpecs.empty() || filesSpecs.front().program == QStringLiteral("giri-files")) return false;
        const auto termSpecs = launchCandidatesForPin("giri-terminal");
        if (termSpecs.empty() || termSpecs.front().program == QStringLiteral("giri-terminal")) return false;

        // 4. Launcher geometry within primary screen bounds
        const QRect g = primaryGeom();
        if (m_launcher.x() < g.x() || m_launcher.y() < g.y() ||
            m_launcher.x() + m_launcher.width() > g.x() + g.width() ||
            m_launcher.y() + m_launcher.height() > g.y() + g.height()) {
            return false;
        }
        return true;
    }

private:
    static QRect primaryGeom() {
        if (const QScreen* scr = QGuiApplication::primaryScreen()) {
            const QRect g = scr->geometry();
            if (g.width() >= 640 && g.height() >= 480) {
                return g;
            }
        }
        return QRect(0, 0, 1280, 720);
    }

    QColor accentColor() const {
        const QColor c(QString::fromStdString(m_cfg.appearance().accentHex));
        return c.isValid() ? c : QColor(0, 210, 255);
    }

    void launchSpecList(const std::vector<LaunchSpec>& candidates, const QString& friendlyName) {
        for (const LaunchSpec& spec : candidates) {
            const QString resolved = QStandardPaths::findExecutable(spec.program);
            if (!resolved.isEmpty()) {
                (void)QProcess::startDetached(resolved, spec.args);
                return;
            }
        }
        if (!m_verifyMode) {
            QMessageBox::warning(nullptr, QStringLiteral("Application Unavailable"),
                                 friendlyName + QStringLiteral(" is not installed on this system."));
        }
    }

    void engageLock() {
        m_overlays.closeAll();
        const QString lockBin = QStandardPaths::findExecutable(QStringLiteral("giri-lock"));
        if (!lockBin.isEmpty()) {
            (void)QProcess::startDetached(lockBin, {});
            return;
        }
        if (!m_verifyMode) {
            QMessageBox::critical(nullptr, QStringLiteral("Session Lock Unavailable"),
                                  QStringLiteral("giri-lock is unavailable. The session was NOT locked."));
        }
    }

    void setupDesktopMenu() {
        connect(&m_desktop, &QWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
            QMenu menu;
            menu.addAction(QStringLiteral("Open Files"), [this]() { launchSpecList(launchCandidatesForPin("giri-files"), QStringLiteral("Giri Files")); });
            menu.addAction(QStringLiteral("Open Terminal"), [this]() { launchSpecList(launchCandidatesForPin("giri-terminal"), QStringLiteral("Terminal")); });
            menu.addAction(QStringLiteral("Open Settings"), [this]() { launchSpecList(launchCandidatesForPin("giri-control"), QStringLiteral("Giri Control")); });
            menu.addSeparator();
            menu.addAction(QStringLiteral("Refresh Desktop"), [this]() {
                m_desktop.reloadWallpaper();
                refreshTelemetry();
                refreshWindows(true);
            });
            menu.addAction(QStringLiteral("Lock Session"), [this]() { engageLock(); });
            menu.exec(m_desktop.mapToGlobal(pos));
        });
    }

    void setupTopbar() {
        const QRect g = primaryGeom();
        m_topbar.setWindowTitle(QStringLiteral("Giri Top Bar"));
        m_topbar.setAttribute(Qt::WA_X11NetWmWindowTypeDock, true);
        m_topbar.setGeometry(g.x(), g.y(), g.width(), kTopbarHeight);
        m_topbar.setStyleSheet(QStringLiteral(
            "QWidget#TopBarRoot { background: #080d1a; color: #f1f5f9; border-bottom: 1px solid #192642; }"
            "QLabel { background: transparent; border: none; color: #e2eeff; }"
            "QPushButton { background: #101a30; color: #e2eeff; border: 1px solid #1e2f52; border-radius: 8px; padding: 4px 10px; font-weight: 600; }"
            "QPushButton:hover { background: #19294d; border-color: #38bdf8; }"
        ));
        m_topbar.setObjectName(QStringLiteral("TopBarRoot"));

        auto* row = new QHBoxLayout(&m_topbar);
        row->setContentsMargins(12, 4, 12, 4);
        row->setSpacing(6);

        auto* btnGiri = new QPushButton(QStringLiteral("Giri"), &m_topbar);
        const QString markPath = resolveShellIconPath(QStringLiteral("giri-mark.png"));
        if (!markPath.isEmpty()) {
            btnGiri->setIcon(QIcon(markPath));
            btnGiri->setIconSize(QSize(16, 16));
        }
        connect(btnGiri, &QPushButton::clicked, this, [this]() { toggleOverlay(giri::shell::OverlayState::Launcher); });
        row->addWidget(btnGiri);

        row->addStretch(1);
        m_clockLabel = new QLabel(&m_topbar);
        m_clockLabel->setStyleSheet(QStringLiteral("font-weight: 700; font-size: 13px; color: #f8fafc;"));
        row->addWidget(m_clockLabel);
        row->addStretch(1);

        m_telemetryLabel = new QLabel(QStringLiteral("CPU N/A | RAM N/A"), &m_topbar);
        m_telemetryLabel->setStyleSheet(QStringLiteral("background: #0d1629; border: 1px solid #1a2947; border-radius: 8px; padding: 3px 10px; color: #94a3b8; font-size: 11px;"));
        row->addWidget(m_telemetryLabel);

        m_netLabel = new QLabel(QStringLiteral("Net"), &m_topbar);
        m_netLabel->setStyleSheet(QStringLiteral("color: #94a3b8; padding: 0 6px; font-size: 11px;"));
        row->addWidget(m_netLabel);

        m_audioBtn = new QPushButton(QStringLiteral("Vol"), &m_topbar);
        connect(m_audioBtn, &QPushButton::clicked, this, [this]() {
            giri_sys_audio_t aud{};
            if (giri_sys_query_audio(&aud) == GIRI_SYS_OK && aud.available) {
                (void)giri_sys_set_audio_mute(!aud.muted);
                refreshTelemetry();
            } else {
                toggleOverlay(giri::shell::OverlayState::QuickSettings);
            }
        });
        row->addWidget(m_audioBtn);

        m_bellBtn = new QPushButton(QStringLiteral("Alerts"), &m_topbar);
        m_bellBtn->setToolTip(QStringLiteral("Notifications (Dunst)"));
        connect(m_bellBtn, &QPushButton::clicked, this, []() {
            const QString dunstctl = QStandardPaths::findExecutable(QStringLiteral("dunstctl"));
            if (!dunstctl.isEmpty()) {
                (void)QProcess::startDetached(dunstctl, {QStringLiteral("history-pop")});
            }
        });
        row->addWidget(m_bellBtn);

        m_batteryLabel = new QLabel(&m_topbar);
        m_batteryLabel->setStyleSheet(QStringLiteral("color: #94a3b8; font-size: 11px; padding: 0 4px;"));
        m_batteryLabel->hide();
        row->addWidget(m_batteryLabel);

        auto* btnQs = new QPushButton(QStringLiteral("Controls"), &m_topbar);
        btnQs->setStyleSheet(QStringLiteral("color: %1;").arg(accentColor().name()));
        connect(btnQs, &QPushButton::clicked, this, [this]() { toggleOverlay(giri::shell::OverlayState::QuickSettings); });
        row->addWidget(btnQs);

        auto* btnPwr = new QPushButton(QStringLiteral("Power"), &m_topbar);
        btnPwr->setStyleSheet(QStringLiteral("background: #241320; color: #f87171; border: 1px solid #4c1d2e;"));
        connect(btnPwr, &QPushButton::clicked, this, [this]() { toggleOverlay(giri::shell::OverlayState::Session); });
        row->addWidget(btnPwr);

        refreshClock();
    }

    void setupDock() {
        m_dock.setWindowTitle(QStringLiteral("Giri Floating Dock"));
        m_dock.setAttribute(Qt::WA_X11NetWmWindowTypeDock, true);
        m_dockLayout = new QHBoxLayout(&m_dock);
        m_dockLayout->setContentsMargins(16, 7, 16, 7);
        m_dockLayout->setSpacing(6);
        updateDockBorder();
        rebuildDockWidgets();
    }

    void updateDockBorder() {
        if (m_overlays.state() == giri::shell::OverlayState::Launcher) {
            m_dock.setBorderColor(accentColor());
        } else if (m_overlays.state() == giri::shell::OverlayState::QuickSettings) {
            m_dock.setBorderColor(QColor(59, 130, 246, 230));
        } else {
            m_dock.setBorderColor(QColor(46, 76, 128, 210));
        }
    }

    void rebuildDockWidgets() {
        while (QLayoutItem* item = m_dockLayout->takeAt(0)) {
            delete item->widget();
            delete item;
        }

        const QColor acc = accentColor();
        const QString markPath = resolveShellIconPath(QStringLiteral("giri-mark.png"));
        const QPixmap markPx = markPath.isEmpty() ? renderMonogramIcon(QStringLiteral("G"), 28, acc) : QPixmap(markPath);
        auto* launchBtn = new DockIconButton(markPx, QStringLiteral("Giri Launcher"), GIRI_WIN_CLOSED, 0, acc, &m_dock);
        connect(launchBtn, &QPushButton::clicked, this, [this]() { toggleOverlay(giri::shell::OverlayState::Launcher); });
        m_dockLayout->addWidget(launchBtn);

        // Subtle vertical divider between Launcher mark and app pins
        auto* divider = new QWidget(&m_dock);
        divider->setFixedSize(1, 26);
        divider->setStyleSheet(QStringLiteral("background: rgba(148, 184, 235, 65);"));
        m_dockLayout->addWidget(divider);

        const auto dockSlots = m_dockModel.computeSlots(m_windows);
        for (const auto& slot : dockSlots) {
            const QString iconPath = resolveShellIconPath(iconFileForPinId(slot.appId));
            const QPixmap px = iconPath.isEmpty()
                ? renderMonogramIcon(QString::fromStdString(slot.name), 28, acc)
                : QPixmap(iconPath);
            auto* btn = new DockIconButton(px, QString::fromStdString(slot.name), slot.state, slot.windowCount, acc, &m_dock);
            const std::string appId = slot.appId;
            const std::string appName = slot.name;
            const bool isPinned = slot.pinned;
            const std::uint64_t primaryWid = slot.primaryWid;
            const giri_sys_window_state_t winState = slot.state;

            connect(btn, &QPushButton::clicked, this, [this, appId, appName]() {
                const auto dec = m_dockModel.decideClick(appId, m_windows);
                switch (dec.action) {
                    case giri::shell::DockClickAction::Restore:
                    case giri::shell::DockClickAction::Activate:
                    case giri::shell::DockClickAction::CycleNext:
                        (void)giri_sys_activate_window(dec.targetWid);
                        break;
                    case giri::shell::DockClickAction::Minimize:
                        (void)giri_sys_minimize_window(dec.targetWid);
                        break;
                    case giri::shell::DockClickAction::Unavailable:
                        if (!m_verifyMode) {
                            QMessageBox::warning(nullptr, QStringLiteral("Application Unavailable"),
                                                 QString::fromStdString(appName) + QStringLiteral(" is not installed."));
                        }
                        break;
                    case giri::shell::DockClickAction::Launch:
                    default:
                        launchSpecList(launchCandidatesForPin(appId), QString::fromStdString(appName));
                        break;
                }
            });

            connect(btn, &QPushButton::customContextMenuRequested, this,
                    [this, btn, appId, appName, isPinned, primaryWid, winState](const QPoint& pos) {
                QMenu menu;
                if (primaryWid != 0ULL) {
                    if (winState == GIRI_WIN_MINIMIZED) {
                        menu.addAction(QStringLiteral("Restore Window"), [primaryWid]() { (void)giri_sys_activate_window(primaryWid); });
                    } else {
                        menu.addAction(QStringLiteral("Minimize Window"), [primaryWid]() { (void)giri_sys_minimize_window(primaryWid); });
                    }
                    menu.addAction(QStringLiteral("Close Window"), [primaryWid]() { (void)giri_sys_close_window(primaryWid); });
                    menu.addSeparator();
                }
                if (isPinned) {
                    menu.addAction(QStringLiteral("Unpin %1").arg(QString::fromStdString(appName)), [this, appId]() {
                        m_dockModel.unpinApp(appId);
                        (void)m_store.save(m_cfg, m_dockModel);
                        rebuildDockWidgets();
                        applyPanelStruts();
                    });
                } else {
                    menu.addAction(QStringLiteral("Pin %1").arg(QString::fromStdString(appName)), [this, appId, appName]() {
                        m_dockModel.pinApp({appId, appName, "", {appName}, true, true});
                        (void)m_store.save(m_cfg, m_dockModel);
                        rebuildDockWidgets();
                        applyPanelStruts();
                    });
                }
                menu.addAction(QStringLiteral("Restore Default Dock"), [this]() {
                    m_dockModel.restoreDefaults();
                    (void)m_store.save(m_cfg, m_dockModel);
                    rebuildDockWidgets();
                    applyPanelStruts();
                });
                menu.exec(btn->mapToGlobal(pos));
            });
            m_dockLayout->addWidget(btn);
        }

        const QRect g = primaryGeom();
        const int dw = std::min(g.width() - 28, std::max(440, 108 + static_cast<int>(dockSlots.size()) * 56));
        const int dh = m_cfg.desktop().dockSize == giri::shell::DockSize::Compact ? 56 :
                       (m_cfg.desktop().dockSize == giri::shell::DockSize::Large ? 68 : 62);
        m_dock.setCornerRadius(dh / 2);
        m_dock.setGeometry(g.x() + (g.width() - dw) / 2, g.y() + g.height() - dh - 14, dw, dh);
    }

    void setupLauncher() {
        const QRect g = primaryGeom();
        const int lw = std::min(640, g.width() - 32);
        const int lh = std::min(460, g.height() - 130);
        const int lx = g.x() + (g.width() - lw) / 2;
        const int ly = g.y() + g.height() - lh - 90;
        m_launcherBaseSize = QSize(lw, lh);
        m_launcherSyncTimer.setSingleShot(true);
        connect(&m_launcherSyncTimer, &QTimer::timeout, this, [this]() {
            if (m_overlays.state() != giri::shell::OverlayState::Launcher || !m_launcher.isVisible()) {
                return;
            }
            if (giri::glass::GlassThemeManager::hasInstance() &&
                giri::glass::GlassThemeManager::instance().compositorBackend() != giri::glass::CompositorBackend::Glx) {
                m_launcher.update();
                return;
            }
            if (m_launcherBaseSize.width() > 2 && m_launcherBaseSize.height() > 2) {
                // Coalesced 1-px ConfigureNotify rebind for Picom 9.1 GLX + llvmpipe
                // (never touches search selection or cursor position).
                m_launcher.resize(m_launcherBaseSize.width() - 1, m_launcherBaseSize.height());
                m_launcher.resize(m_launcherBaseSize.width(), m_launcherBaseSize.height());
            }
            m_launcher.update();
            m_launcher.repaint();
        });
        m_launcher.setWindowTitle(QStringLiteral("Giri Launcher"));
        m_launcher.setEscapeCallback([this]() { m_overlays.closeAll(); });
        m_launcher.setGeometry(lx, ly, lw, lh);
        m_launcher.setStyleSheet(QStringLiteral(
            "QLabel { background: transparent; border: none; color: #94a3b8; }"
            "QLineEdit { background: #0d1629; color: #f8fafc; border: 1px solid #2b4678; border-radius: 12px; padding: 9px 14px; font-size: 13px; }"
            "QListWidget { background: transparent; color: #e2eeff; border: none; outline: 0; }"
            "QListWidget::item { padding: 9px 12px; border-radius: 10px; margin: 2px 0; }"
            "QListWidget::item:selected { background: rgba(37, 99, 235, 200); color: #ffffff; }"
            "QListWidget::item:hover { background: rgba(56, 189, 248, 36); }"
            "QPushButton { background: #101b32; color: #cbd5e1; border: 1px solid #1e2f52; border-radius: 8px; padding: 4px 10px; font-size: 11px; }"
            "QPushButton:hover { background: #1c2e54; color: #ffffff; border-color: #38bdf8; }"
        ));

        auto* lay = new QVBoxLayout(&m_launcher);
        lay->setContentsMargins(18, 16, 18, 14);
        lay->setSpacing(10);

        m_launcherSearch = new QLineEdit(&m_launcher);
        m_launcherSearch->setPlaceholderText(QStringLiteral("Search apps, tools, or actions..."));
        m_launcherSearch->installEventFilter(this);
        lay->addWidget(m_launcherSearch);

        // Category pills + honest compositor status badge
        auto* catRow = new QHBoxLayout;
        catRow->setSpacing(6);
        const QStringList cats = {
            QStringLiteral("All"), QStringLiteral("System"), QStringLiteral("Dev"),
            QStringLiteral("Media"), QStringLiteral("Settings"), QStringLiteral("Office")
        };
        for (const QString& cat : cats) {
            auto* b = new QPushButton(cat, &m_launcher);
            b->setCheckable(true);
            b->setChecked(cat == QStringLiteral("All"));
            connect(b, &QPushButton::clicked, this, [this, cat]() {
                m_launcherCategory = cat.toStdString();
                for (QPushButton* other : m_catButtons) {
                    other->setChecked(other->text() == cat);
                    other->setStyleSheet(other->isChecked()
                        ? QStringLiteral("background: #2563eb; color: #ffffff; border-color: #38bdf8; font-weight: 600;")
                        : QString());
                }
                populateLauncher(m_launcherSearch->text().toStdString());
            });
            if (cat == QStringLiteral("All")) {
                b->setStyleSheet(QStringLiteral("background: #2563eb; color: #ffffff; border-color: #38bdf8; font-weight: 600;"));
            }
            m_catButtons.push_back(b);
            catRow->addWidget(b);
        }
        catRow->addStretch(1);
        m_launcherStatus = new QLabel(honestCompositorBadge(), &m_launcher);
        m_launcherStatus->setStyleSheet(QStringLiteral("font-size: 11px; color: #7dd3fc;"));
        catRow->addWidget(m_launcherStatus);
        lay->addLayout(catRow);

        m_launcherList = new QListWidget(&m_launcher);
        m_launcherList->setContextMenuPolicy(Qt::CustomContextMenu);
        lay->addWidget(m_launcherList, 1);

        // Footer hints + quick session actions
        auto* foot = new QHBoxLayout;
        foot->setSpacing(6);
        auto* hint = new QLabel(QStringLiteral("Enter Launch  •  Esc Close"), &m_launcher);
        hint->setStyleSheet(QStringLiteral("font-size: 11px; color: #64748b;"));
        foot->addWidget(hint);
        foot->addStretch(1);
        auto* lockBtn = new QPushButton(QStringLiteral("Lock"), &m_launcher);
        connect(lockBtn, &QPushButton::clicked, this, [this]() { engageLock(); });
        auto* pwrBtn = new QPushButton(QStringLiteral("Power"), &m_launcher);
        pwrBtn->setStyleSheet(QStringLiteral("background: #241320; color: #f87171; border-color: #4c1d2e;"));
        connect(pwrBtn, &QPushButton::clicked, this, [this]() { m_overlays.transition(giri::shell::OverlayState::Session); });
        foot->addWidget(lockBtn);
        foot->addWidget(pwrBtn);
        lay->addLayout(foot);

        connect(m_launcherSearch, &QLineEdit::textChanged, this, [this](const QString& txt) {
            populateLauncher(txt.toStdString());
        });
        connect(m_launcherSearch, &QLineEdit::returnPressed, this, [this]() {
            if (!m_filteredApps.empty()) {
                launchFilteredIndex(0);
            }
        });
        connect(m_launcherList, &QListWidget::itemActivated, this, [this](QListWidgetItem* item) {
            if (item && item->data(Qt::UserRole).isValid()) {
                launchFilteredIndex(item->data(Qt::UserRole).toInt());
            }
        });
        connect(m_launcherList, &QListWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
            QListWidgetItem* item = m_launcherList->itemAt(pos);
            if (!item || !item->data(Qt::UserRole).isValid()) return;
            const int idx = item->data(Qt::UserRole).toInt();
            if (idx < 0 || static_cast<std::size_t>(idx) >= m_filteredApps.size()) return;
            const auto app = m_filteredApps[static_cast<std::size_t>(idx)];
            QMenu menu;
            menu.addAction(QStringLiteral("Pin %1 to Dock").arg(QString::fromStdString(app.name)), [this, app]() {
                if (m_dockModel.pinApp({app.desktopId, app.name, app.icon, {app.name, app.desktopId}, true, true})) {
                    (void)m_store.save(m_cfg, m_dockModel);
                    rebuildDockWidgets();
                    applyPanelStruts();
                }
            });
            menu.exec(m_launcherList->mapToGlobal(pos));
        });
        populateLauncher({});
    }

    void launchFilteredIndex(int idx) {
        if (idx < 0 || static_cast<std::size_t>(idx) >= m_filteredApps.size()) {
            return;
        }
        const auto ent = m_filteredApps[static_cast<std::size_t>(idx)];
        m_overlays.closeAll();
        if (!ent.argv.empty()) {
            QStringList args;
            for (std::size_t i = 1; i < ent.argv.size(); ++i) {
                args.push_back(QString::fromStdString(ent.argv[i]));
            }
            (void)QProcess::startDetached(QString::fromStdString(ent.argv[0]), args);
        }
    }

    void scheduleLauncherGlxSync() {
        if (m_verifyMode || !m_launcher.isVisible()) {
            return;
        }
        m_launcher.update();
        m_launcherSyncTimer.start(35);
    }

    void populateLauncher(const std::string& query) {
        m_launcherList->clear();
        m_filteredApps = giri::shell::filterApplications(m_apps, m_launcherCategory, query);
        if (m_filteredApps.empty()) {
            auto* empty = new QListWidgetItem(QStringLiteral("No matching applications found."));
            empty->setFlags(Qt::NoItemFlags);
            m_launcherList->addItem(empty);
            scheduleLauncherGlxSync();
            return;
        }
        for (std::size_t i = 0; i < m_filteredApps.size(); ++i) {
            const auto& a = m_filteredApps[i];
            const QString label = QString::fromStdString(a.name + "  —  " + a.category);
            auto* item = new QListWidgetItem(label);
            if (!a.icon.empty()) {
                QIcon ic = QIcon::fromTheme(QString::fromStdString(a.icon));
                if (!ic.isNull()) {
                    item->setIcon(ic);
                }
            }
            item->setData(Qt::UserRole, static_cast<int>(i));
            m_launcherList->addItem(item);
        }
        m_launcherList->setCurrentRow(0);
        scheduleLauncherGlxSync();
    }

    void setupQuickSettings() {
        const QRect g = primaryGeom();
        m_quickSettings.setWindowTitle(QStringLiteral("Giri Quick Settings"));
        m_quickSettings.setEscapeCallback([this]() { m_overlays.closeAll(); });
        m_quickSettings.setGeometry(g.x() + g.width() - 376, g.y() + kTopbarHeight + 8, 360, 348);
        m_quickSettings.setStyleSheet(QStringLiteral(
            "QLabel { background: transparent; border: none; color: #cbd5e1; }"
            "QPushButton { background: #101a30; color: #e2eeff; border: 1px solid #1e2f52; border-radius: 10px; padding: 8px 12px; font-weight: 600; }"
            "QPushButton:hover { background: #1a2d52; border-color: #38bdf8; }"
        ));
        auto* lay = new QVBoxLayout(&m_quickSettings);
        lay->setContentsMargins(18, 16, 18, 16);
        lay->setSpacing(10);

        auto* title = new QLabel(QStringLiteral("Quick Settings"), &m_quickSettings);
        title->setStyleSheet(QStringLiteral("font-size: 16px; font-weight: 700; color: #f8fafc;"));
        lay->addWidget(title);

        m_qsStatusLabel = new QLabel(&m_quickSettings);
        m_qsStatusLabel->setStyleSheet(QStringLiteral("font-size: 12px; color: #94a3b8;"));
        m_qsStatusLabel->setWordWrap(true);
        lay->addWidget(m_qsStatusLabel);

        auto* volLbl = new QLabel(QStringLiteral("Audio Volume"), &m_quickSettings);
        lay->addWidget(volLbl);
        m_qsVolSlider = new QSlider(Qt::Horizontal, &m_quickSettings);
        m_qsVolSlider->setRange(0, 100);
        connect(m_qsVolSlider, &QSlider::sliderReleased, this, [this]() {
            (void)giri_sys_set_audio_volume(static_cast<uint32_t>(m_qsVolSlider->value()));
        });
        lay->addWidget(m_qsVolSlider);

        auto* btnLock = new QPushButton(QStringLiteral("Lock Session (PAM)"), &m_quickSettings);
        connect(btnLock, &QPushButton::clicked, this, [this]() { engageLock(); });
        lay->addWidget(btnLock);

        auto* btnSettings = new QPushButton(QStringLiteral("Open Giri Settings"), &m_quickSettings);
        connect(btnSettings, &QPushButton::clicked, this, [this]() {
            m_overlays.closeAll();
            launchSpecList(launchCandidatesForPin("giri-control"), QStringLiteral("Giri Settings"));
        });
        lay->addWidget(btnSettings);

        lay->addStretch(1);
        auto* compLbl = new QLabel(honestCompositorBadge(), &m_quickSettings);
        compLbl->setStyleSheet(QStringLiteral("font-size: 11px; color: #7dd3fc;"));
        lay->addWidget(compLbl);
        refreshQuickSettingsState();
    }

    void refreshQuickSettingsState() {
        giri_sys_network_t net{};
        const QString netTxt = (giri_sys_query_network(&net) == GIRI_SYS_OK && net.available)
            ? (net.connected ? QStringLiteral("Connected") : QStringLiteral("Disconnected"))
            : QStringLiteral("Unavailable");
        giri_sys_bluetooth_t bt{};
        const QString btTxt = (giri_sys_query_bluetooth(&bt) == GIRI_SYS_OK && bt.available)
            ? (bt.powered ? QStringLiteral("On") : QStringLiteral("Off"))
            : QStringLiteral("Unavailable");
        giri_sys_battery_t bat{};
        const QString batTxt = (giri_sys_query_battery(nullptr, &bat) == GIRI_SYS_OK && bat.available && bat.present)
            ? QStringLiteral("%1%").arg(bat.percent)
            : QStringLiteral("AC / Desktop");
        giri_sys_audio_t aud{};
        const bool audOk = (giri_sys_query_audio(&aud) == GIRI_SYS_OK && aud.available);
        const QString audTxt = audOk
            ? (aud.muted ? QStringLiteral("Muted") : QStringLiteral("%1%").arg(aud.volume_pct))
            : QStringLiteral("Unavailable");
        if (m_qsStatusLabel) {
            m_qsStatusLabel->setText(
                QStringLiteral("Network: %1  •  Bluetooth: %2\nAudio: %3  •  Power: %4")
                    .arg(netTxt, btTxt, audTxt, batTxt));
        }
        if (m_qsVolSlider) {
            m_qsVolSlider->setEnabled(audOk);
            if (audOk) {
                m_qsVolSlider->setValue(static_cast<int>(aud.volume_pct));
            }
        }
    }

    void setupSessionDialog() {
        const QRect g = primaryGeom();
        m_sessionDialog.setWindowTitle(QStringLiteral("Session Actions"));
        m_sessionDialog.setEscapeCallback([this]() { m_overlays.closeAll(); });
        m_sessionDialog.setGeometry(g.x() + (g.width() - 360) / 2, g.y() + (g.height() - 356) / 2, 360, 356);
        m_sessionDialog.setStyleSheet(QStringLiteral(
            "QLabel { background: transparent; border: none; color: #f8fafc; }"
            "QPushButton { background: #101a30; color: #e2eeff; border: 1px solid #1e2f52; border-radius: 10px; padding: 10px; font-weight: 600; }"
            "QPushButton:hover { background: #1a2d52; border-color: #38bdf8; }"
        ));
        auto* lay = new QVBoxLayout(&m_sessionDialog);
        lay->setContentsMargins(20, 18, 20, 18);
        lay->setSpacing(8);

        auto* title = new QLabel(QStringLiteral("Session Control"), &m_sessionDialog);
        title->setAlignment(Qt::AlignCenter);
        title->setStyleSheet(QStringLiteral("font-size: 16px; font-weight: 700;"));
        lay->addWidget(title);

        auto* btnLock = new QPushButton(QStringLiteral("Lock Session"), &m_sessionDialog);
        connect(btnLock, &QPushButton::clicked, this, [this]() { engageLock(); });
        lay->addWidget(btnLock);

        auto* btnSwitch = new QPushButton(QStringLiteral("Switch Account"), &m_sessionDialog);
        connect(btnSwitch, &QPushButton::clicked, this, [this]() {
            m_overlays.closeAll();
            launchSpecList({{QStringLiteral("giri-account-switcher-native"), {}}}, QStringLiteral("Account Switcher"));
        });
        lay->addWidget(btnSwitch);

        auto* btnLogout = new QPushButton(QStringLiteral("Log Out"), &m_sessionDialog);
        connect(btnLogout, &QPushButton::clicked, this, []() {
            const QByteArray sid = qgetenv("XDG_SESSION_ID");
            if (!sid.isEmpty()) {
                (void)QProcess::startDetached(QStringLiteral("loginctl"), {QStringLiteral("terminate-session"), QString::fromUtf8(sid)});
            } else {
                QApplication::quit();
            }
        });
        lay->addWidget(btnLogout);

        auto* btnReboot = new QPushButton(QStringLiteral("Restart System"), &m_sessionDialog);
        btnReboot->setStyleSheet(QStringLiteral("color: #fbbf24;"));
        connect(btnReboot, &QPushButton::clicked, this, []() {
            (void)QProcess::startDetached(QStringLiteral("systemctl"), {QStringLiteral("reboot")});
        });
        lay->addWidget(btnReboot);

        auto* btnPower = new QPushButton(QStringLiteral("Shut Down"), &m_sessionDialog);
        btnPower->setStyleSheet(QStringLiteral("background: #241320; color: #f87171; border: 1px solid #4c1d2e;"));
        connect(btnPower, &QPushButton::clicked, this, []() {
            (void)QProcess::startDetached(QStringLiteral("systemctl"), {QStringLiteral("poweroff")});
        });
        lay->addWidget(btnPower);

        auto* btnCancel = new QPushButton(QStringLiteral("Cancel"), &m_sessionDialog);
        connect(btnCancel, &QPushButton::clicked, this, [this]() { m_overlays.closeAll(); });
        lay->addWidget(btnCancel);
    }

    void toggleOverlay(giri::shell::OverlayState target) {
        if (m_overlays.state() == target) {
            m_overlays.closeAll();
        } else {
            m_overlays.transition(target);
        }
    }

    void rebindOverlaySurface(RoundedGlassWindow& win, giri::shell::OverlayState expectedState, bool focusSearch = false) {
        const QSize targetSize = win.size();
        win.update();
        win.repaint();
        QTimer::singleShot(120, this, [this, &win, expectedState, targetSize, focusSearch]() {
            if (m_overlays.state() != expectedState || !win.isVisible()) {
                return;
            }
            // Trigger GLX damage/pixmap rebind under Picom 9.1 (mirrors GiriGlassKit Fix C)
            if (targetSize.width() > 2 && targetSize.height() > 2) {
                win.resize(targetSize.width() - 1, targetSize.height());
                win.resize(targetSize.width(), targetSize.height());
            }
            win.raise();
            win.activateWindow();
            win.update();
            win.repaint();
            if (focusSearch && m_launcherSearch) {
                m_launcherSearch->setFocus();
                m_launcherSearch->selectAll();
            }
        });
    }

    void applyOverlayState(giri::shell::OverlayState next) {
        const bool showLaunch = !m_verifyMode && next == giri::shell::OverlayState::Launcher;
        const bool showQs = !m_verifyMode && next == giri::shell::OverlayState::QuickSettings;
        const bool showSess = !m_verifyMode && next == giri::shell::OverlayState::Session;

        // Apply EWMH _NET_WM_WINDOW_TYPE_DIALOG & _NET_WM_STATE_ABOVE BEFORE first map
        // so Openbox & Picom never bind the overlay as WINDOW_TYPE_NORMAL / blank shadow frame.
        if (showLaunch) {
            if (m_launcherStatus) {
                m_launcherStatus->setText(honestCompositorBadge());
            }
            applyX11OverlayHints(m_launcher);
        } else if (showQs) {
            refreshQuickSettingsState();
            applyX11OverlayHints(m_quickSettings);
        } else if (showSess) {
            applyX11OverlayHints(m_sessionDialog);
        }

        m_launcher.setVisible(showLaunch);
        m_quickSettings.setVisible(showQs);
        m_sessionDialog.setVisible(showSess);

        if (showLaunch) {
            applyX11OverlayHints(m_launcher);
            m_launcher.raise();
            m_launcher.activateWindow();
            if (m_launcherSearch) {
                m_launcherSearch->setFocus();
                m_launcherSearch->selectAll();
            }
            rebindOverlaySurface(m_launcher, giri::shell::OverlayState::Launcher, true);
        } else if (showQs) {
            applyX11OverlayHints(m_quickSettings);
            m_quickSettings.raise();
            m_quickSettings.activateWindow();
            rebindOverlaySurface(m_quickSettings, giri::shell::OverlayState::QuickSettings, false);
        } else if (showSess) {
            applyX11OverlayHints(m_sessionDialog);
            m_sessionDialog.raise();
            m_sessionDialog.activateWindow();
            rebindOverlaySurface(m_sessionDialog, giri::shell::OverlayState::Session, false);
        }
        updateDockBorder();
    }

    void applyPanelStruts() {
        if (m_verifyMode) {
            return;
        }
        const QRect g = primaryGeom();
        const uint32_t sw = static_cast<uint32_t>(std::max(0, g.width()));
        const uint32_t sh = static_cast<uint32_t>(std::max(0, g.height()));
        applyX11StrutHints(m_topbar, static_cast<uint32_t>(kTopbarHeight), 0U, sw, sh);
        applyX11StrutHints(m_dock, 0U, static_cast<uint32_t>(m_dock.height() + 14), sw, sh);
    }

    void syncLayoutToScreen() {
        const QRect g = primaryGeom();
        m_desktop.setGeometry(g);
        m_desktop.lower();
        m_topbar.setGeometry(g.x(), g.y(), g.width(), kTopbarHeight);
        rebuildDockWidgets();

        const int lw = std::min(640, g.width() - 32);
        const int lh = std::min(460, g.height() - 130);
        m_launcherBaseSize = QSize(lw, lh);
        m_launcher.setGeometry(g.x() + (g.width() - lw) / 2, g.y() + g.height() - lh - 90, lw, lh);
        m_quickSettings.setGeometry(g.x() + g.width() - 376, g.y() + kTopbarHeight + 8, 360, 348);
        m_sessionDialog.setGeometry(g.x() + (g.width() - 360) / 2, g.y() + (g.height() - 356) / 2, 360, 356);
        applyPanelStruts();
    }

    void refreshClock() {
        const QString fmt = m_cfg.desktop().clock24h
            ? (m_cfg.desktop().showSeconds ? QStringLiteral("ddd MMM d  •  HH:mm:ss") : QStringLiteral("ddd MMM d  •  HH:mm"))
            : (m_cfg.desktop().showSeconds ? QStringLiteral("ddd MMM d  •  hh:mm:ss AP") : QStringLiteral("ddd MMM d  •  hh:mm AP"));
        m_clockLabel->setText(QDateTime::currentDateTime().toString(fmt));
    }

    void refreshTelemetry() {
        giri_sys_resources_t res{};
        if (giri_sys_query_resources(nullptr, &m_cpuSample, &res) == GIRI_SYS_OK) {
            const QString cpuTxt = res.cpu_available ? QStringLiteral("CPU %1%").arg(qRound(res.cpu_pct)) : QStringLiteral("CPU N/A");
            const QString ramTxt = res.ram_available ? QStringLiteral("RAM %1/%2M").arg(res.ram_used_mib).arg(res.ram_total_mib) : QStringLiteral("RAM N/A");
            m_telemetryLabel->setText(cpuTxt + QStringLiteral(" | ") + ramTxt);
        }
        giri_sys_network_t net{};
        if (giri_sys_query_network(&net) == GIRI_SYS_OK && net.available) {
            m_netLabel->setText(net.connected ? QStringLiteral("Online") : QStringLiteral("Offline"));
        } else {
            m_netLabel->setText(QStringLiteral("Net N/A"));
        }
        giri_sys_audio_t aud{};
        if (giri_sys_query_audio(&aud) == GIRI_SYS_OK && aud.available) {
            m_audioBtn->setText(aud.muted ? QStringLiteral("Muted") : QStringLiteral("%1%").arg(aud.volume_pct));
        } else {
            m_audioBtn->setText(QStringLiteral("Vol N/A"));
        }
        giri_sys_battery_t bat{};
        if (giri_sys_query_battery(nullptr, &bat) == GIRI_SYS_OK && bat.available && bat.present) {
            m_batteryLabel->setText(QStringLiteral("%1%").arg(bat.percent));
            m_batteryLabel->show();
        } else {
            m_batteryLabel->hide();
        }
    }

    void refreshWindows(bool forceRebuild) {
        giri_sys_window_info_t buf[64]{};
        std::size_t count = 0;
        std::uint64_t activeWid = 0;
        if (giri_sys_list_windows(buf, 64U, &count, &activeWid) != GIRI_SYS_OK) {
            return;
        }
        std::vector<giri_sys_window_info_t> filtered;
        filtered.reserve(count);
        QString sig;
        for (std::size_t i = 0; i < count; ++i) {
            if (shouldExcludeOwnWindow(buf[i])) {
                continue;
            }
            filtered.push_back(buf[i]);
            sig += QStringLiteral("%1:%2:%3:%4;")
                       .arg(buf[i].wid)
                       .arg(buf[i].active ? 1 : 0)
                       .arg(buf[i].minimized ? 1 : 0)
                       .arg(QString::fromUtf8(buf[i].wm_class));
        }
        if (forceRebuild || sig != m_lastWindowsSig) {
            m_lastWindowsSig = sig;
            m_windows = std::move(filtered);
            rebuildDockWidgets();
            if (!m_verifyMode) {
                applyPanelStruts();
            }
        }
    }

    bool m_verifyMode{false};
    giri::shell::PersonalizationConfig m_cfg;
    giri::shell::DockModel m_dockModel;
    giri::shell::ConfigStore m_store;
    giri::shell::OverlayCoordinator m_overlays;
    giri_sys_cpu_sample_t m_cpuSample{};
    std::vector<giri::shell::DesktopAppEntry> m_apps;
    std::vector<giri::shell::DesktopAppEntry> m_filteredApps;
    std::vector<giri_sys_window_info_t> m_windows;
    QString m_lastWindowsSig;
    std::string m_launcherCategory{"All"};

    DesktopSurface m_desktop;
    QWidget m_topbar;
    RoundedGlassWindow m_dock;
    QHBoxLayout* m_dockLayout{nullptr};
    RoundedGlassWindow m_launcher;
    QLineEdit* m_launcherSearch{nullptr};
    QLabel* m_launcherStatus{nullptr};
    QListWidget* m_launcherList{nullptr};
    std::vector<QPushButton*> m_catButtons;
    RoundedGlassWindow m_quickSettings;
    QLabel* m_qsStatusLabel{nullptr};
    QSlider* m_qsVolSlider{nullptr};
    RoundedGlassWindow m_sessionDialog;

    QLabel* m_clockLabel{nullptr};
    QLabel* m_telemetryLabel{nullptr};
    QLabel* m_netLabel{nullptr};
    QPushButton* m_audioBtn{nullptr};
    QPushButton* m_bellBtn{nullptr};
    QLabel* m_batteryLabel{nullptr};
    QTimer m_clockTimer;
    QTimer m_telemetryTimer;
    QTimer m_wmTimer;
    QTimer m_launcherSyncTimer;
    QSize m_launcherBaseSize{640, 460};
};

}  // namespace

int main(int argc, char* argv[]) {
    bool verify = false;
    QString showOverlayArg;
    for (int i = 1; i < argc; ++i) {
        const std::string arg(argv[i]);
        if (arg == "--verify") {
            verify = true;
            if (std::getenv("QT_QPA_PLATFORM") == nullptr) {
                qputenv("QT_QPA_PLATFORM", QByteArrayLiteral("offscreen"));
            }
        } else if (arg == "--open-overlay" && i + 1 < argc) {
            showOverlayArg = QString::fromLocal8Bit(argv[++i]);
        }
    }

    QApplication app(argc, argv);
    if (!verify) {
        giri::glass::GlassThemeManager::instance().refreshEnvironment(nullptr, true);
    }

    int rc = 0;
    {
        GiriSpaceNative shell(verify);
        if (verify) {
            if (!shell.runSelfVerify()) {
                std::cerr << "FAIL: giri-space-native self-verify failed\n";
                rc = 1;
            } else {
                std::cout << "GIRI_SPACE_NATIVE_OK\n";
            }
        } else {
            if (showOverlayArg == QStringLiteral("launcher")) {
                QTimer::singleShot(150, &shell, [&shell]() { shell.showOverlayForPreview(giri::shell::OverlayState::Launcher); });
            } else if (showOverlayArg == QStringLiteral("quick-settings")) {
                QTimer::singleShot(150, &shell, [&shell]() { shell.showOverlayForPreview(giri::shell::OverlayState::QuickSettings); });
            } else if (showOverlayArg == QStringLiteral("session")) {
                QTimer::singleShot(150, &shell, [&shell]() { shell.showOverlayForPreview(giri::shell::OverlayState::Session); });
            }
            rc = app.exec();
        }
    }

    if (giri::glass::GlassThemeManager::hasInstance()) {
        giri::glass::GlassThemeManager::shutdown();
    }
    return rc;
}
