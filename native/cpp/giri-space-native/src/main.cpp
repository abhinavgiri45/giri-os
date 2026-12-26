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
#include <QFileSystemWatcher>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QIcon>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QListWidgetItem>
#include <QMenu>
#include <QMessageBox>
#include <QMetaObject>
#include <QMouseEvent>
#include <QPaintEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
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
#include <QStyle>
#include <QTimeZone>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

#if defined(__linux__) || defined(__unix__)
#  include <csignal>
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
#include "girishell/TopbarModel.hpp"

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

struct WallpaperSpec {
    QString path;
    QString mode = QStringLiteral("Fill");
};

WallpaperSpec resolveWallpaperSpec() {
    WallpaperSpec spec;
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
        const QJsonObject obj = doc.object();
        const QString mode = obj.value(QStringLiteral("mode")).toString().trimmed();
        if (!mode.isEmpty()) {
            spec.mode = mode;
        }
        const QString wp = obj.value(QStringLiteral("current_wallpaper")).toString();
        if (!wp.isEmpty() && QFileInfo::exists(wp)) {
            spec.path = wp;
            return spec;
        }
    }

    const QStringList fallbacks = {
        QStringLiteral("/usr/share/backgrounds/giri-os/wallpaper_001.png"),
        QStringLiteral("branding/wallpapers/wallpaper_001.png"),
    };
    for (const QString& p : fallbacks) {
        if (QFileInfo::exists(p)) {
            spec.path = p;
            return spec;
        }
    }
    return spec;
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

QIcon renderTopbarFallbackIcon(const QString& kind, int size = 16) {
    QPixmap pm(size * 2, size * 2);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    const qreal s = static_cast<qreal>(pm.width());
    const QColor fg(226, 238, 255);
    const QColor cyan(56, 189, 248);
    const QColor muted(148, 163, 184);
    const QColor dim(100, 116, 139);
    const QColor red(248, 113, 113);

    if (kind.startsWith(QStringLiteral("net-"))) {
        const bool online = (kind == QStringLiteral("net-online"));
        const bool na = (kind == QStringLiteral("net-na"));
        const QColor c = online ? cyan : (na ? dim : muted);
        p.setPen(QPen(c, 2.4, Qt::SolidLine, Qt::RoundCap));
        p.setBrush(Qt::NoBrush);
        const QPointF ctr(s * 0.5, s * 0.74);
        for (qreal r : {s * 0.24, s * 0.42, s * 0.60}) {
            p.drawArc(QRectF(ctr.x() - r, ctr.y() - r, r * 2.0, r * 2.0), 42 * 16, 96 * 16);
        }
        p.setPen(Qt::NoPen);
        p.setBrush(c);
        p.drawEllipse(ctr, 2.2, 2.2);
        if (!online) {
            p.setPen(QPen(na ? muted : red, 2.5, Qt::SolidLine, Qt::RoundCap));
            p.drawLine(QPointF(s * 0.20, s * 0.20), QPointF(s * 0.80, s * 0.80));
        }
    } else if (kind.startsWith(QStringLiteral("vol-"))) {
        const bool mutedVol = (kind == QStringLiteral("vol-muted"));
        const bool naVol = (kind == QStringLiteral("vol-na"));
        const QColor c = naVol ? dim : (mutedVol ? muted : fg);
        QPolygonF cone;
        cone << QPointF(s * 0.14, s * 0.38) << QPointF(s * 0.32, s * 0.38)
             << QPointF(s * 0.52, s * 0.20) << QPointF(s * 0.52, s * 0.80)
             << QPointF(s * 0.32, s * 0.62) << QPointF(s * 0.14, s * 0.62);
        p.setPen(Qt::NoPen);
        p.setBrush(c);
        p.drawPolygon(cone);
        if (mutedVol) {
            p.setPen(QPen(red, 2.6, Qt::SolidLine, Qt::RoundCap));
            p.drawLine(QPointF(s * 0.64, s * 0.36), QPointF(s * 0.86, s * 0.64));
            p.drawLine(QPointF(s * 0.86, s * 0.36), QPointF(s * 0.64, s * 0.64));
        } else if (kind == QStringLiteral("vol-low") || kind == QStringLiteral("vol-high")) {
            p.setPen(QPen(fg, 2.3, Qt::SolidLine, Qt::RoundCap));
            p.drawArc(QRectF(s * 0.36, s * 0.30, s * 0.38, s * 0.40), -46 * 16, 92 * 16);
            if (kind == QStringLiteral("vol-high")) {
                p.setPen(QPen(cyan, 2.3, Qt::SolidLine, Qt::RoundCap));
                p.drawArc(QRectF(s * 0.22, s * 0.16, s * 0.66, s * 0.68), -46 * 16, 92 * 16);
            }
        }
    } else if (kind.startsWith(QStringLiteral("bell"))) {
        p.setPen(QPen(fg, 2.3, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(Qt::NoBrush);
        p.drawArc(QRectF(s * 0.25, s * 0.16, s * 0.50, s * 0.50), 0, 180 * 16);
        p.drawLine(QPointF(s * 0.25, s * 0.41), QPointF(s * 0.18, s * 0.71));
        p.drawLine(QPointF(s * 0.75, s * 0.41), QPointF(s * 0.82, s * 0.71));
        p.drawLine(QPointF(s * 0.14, s * 0.71), QPointF(s * 0.86, s * 0.71));
        p.drawArc(QRectF(s * 0.40, s * 0.70, s * 0.20, s * 0.16), 180 * 16, 180 * 16);
        if (kind == QStringLiteral("bell-unread")) {
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(8, 13, 26));
            p.drawEllipse(QPointF(s * 0.76, s * 0.24), s * 0.14, s * 0.14);
            p.setBrush(cyan);
            p.drawEllipse(QPointF(s * 0.76, s * 0.24), s * 0.10, s * 0.10);
        }
    } else if (kind == QStringLiteral("controls")) {
        const qreal ys[3] = {s * 0.26, s * 0.50, s * 0.74};
        const qreal ks[3] = {s * 0.36, s * 0.66, s * 0.44};
        for (int i = 0; i < 3; ++i) {
            p.setPen(QPen(muted, 2.3, Qt::SolidLine, Qt::RoundCap));
            p.drawLine(QPointF(s * 0.14, ys[i]), QPointF(s * 0.86, ys[i]));
            p.setPen(QPen(cyan, 2.3, Qt::SolidLine, Qt::RoundCap));
            p.drawLine(QPointF(s * 0.14, ys[i]), QPointF(ks[i], ys[i]));
            p.setPen(QPen(cyan, 1.5));
            p.setBrush(fg);
            p.drawEllipse(QPointF(ks[i], ys[i]), 3.5, 3.5);
        }
    } else if (kind == QStringLiteral("power")) {
        p.setPen(QPen(red, 2.6, Qt::SolidLine, Qt::RoundCap));
        p.setBrush(Qt::NoBrush);
        p.drawArc(QRectF(s * 0.20, s * 0.22, s * 0.60, s * 0.60), 125 * 16, 290 * 16);
        p.drawLine(QPointF(s * 0.50, s * 0.14), QPointF(s * 0.50, s * 0.48));
    } else if (kind == QStringLiteral("search")) {
        p.setPen(QPen(fg, 2.4, Qt::SolidLine, Qt::RoundCap));
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(QPointF(s * 0.44, s * 0.44), s * 0.24, s * 0.24);
        p.drawLine(QPointF(s * 0.62, s * 0.62), QPointF(s * 0.84, s * 0.84));
    } else if (kind.startsWith(QStringLiteral("mic-"))) {
        const bool mutedMic = (kind == QStringLiteral("mic-muted"));
        const bool naMic = (kind == QStringLiteral("mic-na"));
        const QColor c = naMic ? dim : (mutedMic ? muted : cyan);
        p.setPen(QPen(c, 2.2, Qt::SolidLine, Qt::RoundCap));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(QRectF(s * 0.36, s * 0.14, s * 0.28, s * 0.44), s * 0.14, s * 0.14);
        p.drawArc(QRectF(s * 0.22, s * 0.30, s * 0.56, s * 0.42), 180 * 16, 180 * 16);
        p.drawLine(QPointF(s * 0.50, s * 0.72), QPointF(s * 0.50, s * 0.86));
        p.drawLine(QPointF(s * 0.34, s * 0.86), QPointF(s * 0.66, s * 0.86));
        if (mutedMic) {
            p.setPen(QPen(red, 2.5, Qt::SolidLine, Qt::RoundCap));
            p.drawLine(QPointF(s * 0.20, s * 0.20), QPointF(s * 0.80, s * 0.80));
        }
    } else if (kind.startsWith(QStringLiteral("bt-"))) {
        const bool onBt = (kind == QStringLiteral("bt-on"));
        const bool naBt = (kind == QStringLiteral("bt-na"));
        const QColor c = onBt ? cyan : (naBt ? dim : muted);
        p.setPen(QPen(c, 2.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawLine(QPointF(s * 0.50, s * 0.14), QPointF(s * 0.50, s * 0.86));
        p.drawLine(QPointF(s * 0.50, s * 0.14), QPointF(s * 0.74, s * 0.34));
        p.drawLine(QPointF(s * 0.74, s * 0.34), QPointF(s * 0.28, s * 0.68));
        p.drawLine(QPointF(s * 0.50, s * 0.86), QPointF(s * 0.74, s * 0.66));
        p.drawLine(QPointF(s * 0.74, s * 0.66), QPointF(s * 0.28, s * 0.32));
    } else if (kind == QStringLiteral("brightness")) {
        p.setPen(QPen(fg, 2.2, Qt::SolidLine, Qt::RoundCap));
        p.setBrush(QColor(251, 191, 36, 220));
        p.drawEllipse(QPointF(s * 0.50, s * 0.50), s * 0.18, s * 0.18);
        p.drawLine(QPointF(s * 0.50, s * 0.12), QPointF(s * 0.50, s * 0.24));
        p.drawLine(QPointF(s * 0.50, s * 0.76), QPointF(s * 0.50, s * 0.88));
        p.drawLine(QPointF(s * 0.12, s * 0.50), QPointF(s * 0.24, s * 0.50));
        p.drawLine(QPointF(s * 0.76, s * 0.50), QPointF(s * 0.88, s * 0.50));
    } else if (kind == QStringLiteral("rec-active")) {
        p.setPen(QPen(red, 2.0));
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(QPointF(s * 0.50, s * 0.50), s * 0.34, s * 0.34);
        p.setPen(Qt::NoPen);
        p.setBrush(red);
        p.drawEllipse(QPointF(s * 0.50, s * 0.50), s * 0.18, s * 0.18);
    }
    pm.setDevicePixelRatio(2.0);
    return QIcon(pm);
}

QIcon loadTopbarIcon(const QString& filename, const QString& fallbackKind, int size = 15) {
    const QString path = resolveShellIconPath(filename);
    if (!path.isEmpty()) {
        QIcon ic(path);
        if (!ic.isNull()) {
            return ic;
        }
    }
    return renderTopbarFallbackIcon(fallbackKind, size);
}

struct NotificationItem {
    QString appName;
    QString summary;
    QString body;
};

struct DunstSnapshot {
    bool cliAvailable{false};
    bool daemonRunning{false};
    bool paused{false};
    int waitingCount{0};
    std::vector<NotificationItem> history;
};

QString queryDunstOutput(const QStringList& args, bool& ok) {
    ok = false;
    const QString dunstctl = QStandardPaths::findExecutable(QStringLiteral("dunstctl"));
    if (dunstctl.isEmpty()) {
        return {};
    }
    QProcess proc;
    proc.start(dunstctl, args);
    if (!proc.waitForFinished(350) || proc.exitStatus() != QProcess::NormalExit || proc.exitCode() != 0) {
        return {};
    }
    ok = true;
    return QString::fromUtf8(proc.readAllStandardOutput()).trimmed();
}

int queryUnreadNotificationCount() {
    bool ok = false;
    const QString out = queryDunstOutput({QStringLiteral("count"), QStringLiteral("waiting")}, ok);
    if (!ok) {
        return 0;
    }
    bool numOk = false;
    const int n = out.toInt(&numOk);
    return (numOk && n > 0) ? n : 0;
}

DunstSnapshot queryDunstSnapshot() {
    DunstSnapshot snap;
    const QString dunstctl = QStandardPaths::findExecutable(QStringLiteral("dunstctl"));
    if (dunstctl.isEmpty()) {
        return snap;
    }
    snap.cliAvailable = true;
    bool okPaused = false;
    const QString pausedOut = queryDunstOutput({QStringLiteral("is-paused")}, okPaused);
    if (!okPaused) {
        return snap;
    }
    snap.daemonRunning = true;
    snap.paused = (pausedOut == QStringLiteral("true"));
    snap.waitingCount = queryUnreadNotificationCount();

    bool okHist = false;
    const QString histJson = queryDunstOutput({QStringLiteral("history")}, okHist);
    if (okHist && !histJson.isEmpty()) {
        const QJsonDocument doc = QJsonDocument::fromJson(histJson.toUtf8());
        if (doc.isObject()) {
            const QJsonArray outer = doc.object().value(QStringLiteral("data")).toArray();
            for (const QJsonValue& groupVal : outer) {
                const QJsonArray group = groupVal.toArray();
                for (const QJsonValue& itemVal : group) {
                    const QJsonObject obj = itemVal.toObject();
                    NotificationItem it;
                    it.appName = obj.value(QStringLiteral("appname")).toObject().value(QStringLiteral("data")).toString();
                    it.summary = obj.value(QStringLiteral("summary")).toObject().value(QStringLiteral("data")).toString();
                    it.body = obj.value(QStringLiteral("body")).toObject().value(QStringLiteral("data")).toString();
                    if (!it.summary.isEmpty() || !it.body.isEmpty()) {
                        snap.history.push_back(std::move(it));
                    }
                    if (snap.history.size() >= 12U) {
                        return snap;
                    }
                }
            }
        }
    }
    return snap;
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
    if (appId == "brave-browser") {
        return {
            {QStringLiteral("brave-browser"), {}},
            {QStringLiteral("brave-browser-stable"), {}},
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
           title == "Giri Notifications" ||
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

void xcbDeleteProp(xcb_connection_t* conn, xcb_window_t win, const char* atomName) {
    const xcb_intern_atom_cookie_t ck = xcb_intern_atom(conn, 1, static_cast<uint16_t>(std::strlen(atomName)), atomName);
    xcb_intern_atom_reply_t* rep = xcb_intern_atom_reply(conn, ck, nullptr);
    if (!rep) {
        return;
    }
    xcb_delete_property(conn, win, rep->atom);
    std::free(rep);
}

QSize queryX11RootSize() {
    xcb_connection_t* conn = xcb_connect(nullptr, nullptr);
    if (!conn || xcb_connection_has_error(conn)) {
        if (conn) xcb_disconnect(conn);
        return {};
    }
    const xcb_screen_t* scr = xcb_setup_roots_iterator(xcb_get_setup(conn)).data;
    const QSize sz = scr ? QSize(scr->width_in_pixels, scr->height_in_pixels) : QSize();
    xcb_disconnect(conn);
    return sz;
}

void applyX11StrutHints(QWidget& w, const giri::shell::EwmhStrutSpec& spec) {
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

    if (spec.active) {
        xcbSetCardinalProp(conn, win, "_NET_WM_STRUT", spec.strut.data(), 4U);
        xcbSetCardinalProp(conn, win, "_NET_WM_STRUT_PARTIAL", spec.partial.data(), 12U);
    } else {
        xcbDeleteProp(conn, win, "_NET_WM_STRUT");
        xcbDeleteProp(conn, win, "_NET_WM_STRUT_PARTIAL");
    }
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
inline QSize queryX11RootSize() { return {}; }
inline void applyX11StrutHints(QWidget&, const giri::shell::EwmhStrutSpec&) {}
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

    void setLightMode(bool light) {
        m_light = light;
        update();
    }

    void setSurfaceAlpha(int alpha) {
        m_fullAlpha = std::clamp(alpha, 120, 255);
        update();
    }

    void setEscapeCallback(std::function<void()> cb) {
        m_onEscape = std::move(cb);
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const QColor baseRgb = m_light ? QColor(241, 245, 251) : QColor(10, 17, 34);
        if (m_useArgb) {
            p.setCompositionMode(QPainter::CompositionMode_Clear);
            p.fillRect(rect(), Qt::transparent);
            p.setCompositionMode(QPainter::CompositionMode_SourceOver);
        } else {
            p.fillRect(rect(), m_light ? QColor(235, 240, 248) : QColor(9, 15, 31));
        }

        const qreal rad = static_cast<qreal>(std::min({m_radius, width() / 2, height() / 2}));
        const QRectF outer(0.5, 0.5, static_cast<qreal>(width()) - 1.0, static_cast<qreal>(height()) - 1.0);
        int fillAlpha = 255;
        if (m_useArgb) {
            const bool restrained = giri::glass::GlassThemeManager::hasInstance() &&
                                    giri::glass::GlassThemeManager::instance().effectiveTier() == giri::glass::GlassRenderTier::Restrained;
            fillAlpha = restrained ? std::min(246, m_fullAlpha + 24) : m_fullAlpha;
        }
        QPainterPath path;
        path.addRoundedRect(outer, rad, rad);
        p.fillPath(path, QColor(baseRgb.red(), baseRgb.green(), baseRgb.blue(), fillAlpha));

        // Subtle top specular highlight for glass depth
        if (rad >= 6.0 && width() > 32) {
            const QColor spec = m_light ? QColor(255, 255, 255, m_useArgb ? 165 : 120)
                                        : QColor(180, 225, 255, m_useArgb ? 52 : 30);
            p.setPen(QPen(spec, 1.0));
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
    bool m_light{false};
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
                   bool available = true,
                   QWidget* parent = nullptr,
                   int iconSizePx = 28,
                   bool lightMode = false,
                   bool reducedMotion = false)
        : QPushButton(parent)
        , m_icon(iconPx)
        , m_winState(winState)
        , m_winCount(winCount)
        , m_accent(accent)
        , m_available(available)
        , m_iconSizePx(std::clamp(iconSizePx, 22, 34))
        , m_light(lightMode)
        , m_reducedMotion(reducedMotion) {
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

        const bool hovered = underMouse();
        if (hovered || m_winState == GIRI_WIN_ACTIVE) {
            const int bgAlpha = (m_winState == GIRI_WIN_ACTIVE) ? (m_light ? 42 : 48) : (m_light ? 26 : 30);
            p.setPen(Qt::NoPen);
            p.setBrush(m_light ? QColor(37, 99, 235, bgAlpha) : QColor(148, 197, 255, bgAlpha));
            p.drawRoundedRect(QRectF(3, 2, width() - 6, height() - 10), 11, 11);
        }

        if (!m_icon.isNull()) {
            p.save();
            if (m_winState == GIRI_WIN_MINIMIZED) {
                p.setOpacity(0.45);
            } else if (!m_available && m_winState == GIRI_WIN_CLOSED) {
                p.setOpacity(0.50);
            }
            const int lift = (hovered && !m_reducedMotion) ? 3 : 0;
            const int sz = std::min(34, m_iconSizePx + ((hovered && !m_reducedMotion) ? 3 : 0));
            const int ix = (width() - sz) / 2;
            const int iy = std::max(2, 6 - lift);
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
            p.setBrush(m_light ? QColor(15, 23, 42, 190) : QColor(180, 210, 255, 220));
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
    bool m_available{true};
    int m_iconSizePx{28};
    bool m_light{false};
    bool m_reducedMotion{false};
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
        const WallpaperSpec spec = resolveWallpaperSpec();
        m_wallpaperMode = spec.mode.toLower();
        if (!spec.path.isEmpty()) {
            QPixmap loaded;
            if (loaded.load(spec.path)) {
                m_wallpaper = std::move(loaded);
            } else {
                m_wallpaper = QPixmap();
            }
        } else {
            m_wallpaper = QPixmap();
        }
        m_cachedSize = QSize();
        m_scaledCache = QPixmap();
        update();
    }

    bool hasWallpaper() const noexcept { return !m_wallpaper.isNull(); }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.fillRect(rect(), QColor(5, 8, 17));
        if (m_wallpaper.isNull()) {
            return;
        }
        if (m_cachedSize != size() || m_scaledCache.isNull()) {
            m_cachedSize = size();
            if (m_wallpaperMode == QStringLiteral("fit")) {
                m_scaledCache = m_wallpaper.scaled(size(), Qt::KeepAspectRatio, Qt::SmoothTransformation);
            } else if (m_wallpaperMode == QStringLiteral("stretch")) {
                m_scaledCache = m_wallpaper.scaled(size(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
            } else if (m_wallpaperMode == QStringLiteral("center")) {
                m_scaledCache = m_wallpaper;
            } else {
                // Fill / Span (default): preserves aspect ratio and covers entire viewport
                m_scaledCache = m_wallpaper.scaled(size(), Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
            }
        }
        if (m_wallpaperMode == QStringLiteral("fit") || m_wallpaperMode == QStringLiteral("center")) {
            const int dx = (width() - m_scaledCache.width()) / 2;
            const int dy = (height() - m_scaledCache.height()) / 2;
            p.drawPixmap(dx, dy, m_scaledCache);
        } else if (m_wallpaperMode == QStringLiteral("stretch")) {
            p.drawPixmap(0, 0, m_scaledCache);
        } else {
            const int ox = (m_scaledCache.width() - width()) / 2;
            const int oy = (m_scaledCache.height() - height()) / 2;
            p.drawPixmap(0, 0, m_scaledCache, ox, oy, width(), height());
        }
    }

    void showEvent(QShowEvent* ev) override {
        QWidget::showEvent(ev);
        applyX11DesktopHints(*this);
        lower();
    }

private:
    QPixmap m_wallpaper;
    QPixmap m_scaledCache;
    QSize m_cachedSize;
    QString m_wallpaperMode = QStringLiteral("fill");
};

class GiriSpaceNative final : public QObject {
public:
    explicit GiriSpaceNative(bool verifyMode = false, const QString& themeOverride = {})
        : m_verifyMode(verifyMode)
        , m_themeOverride(themeOverride.toLower())
        , m_desktop(primaryGeom())
        , m_topbar(nullptr, Qt::Window | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint)
        , m_dock(32, 206, Qt::Window | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint)
        , m_launcher(20, 222, Qt::Dialog | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint)
        , m_quickSettings(18, 222, Qt::Dialog | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint)
        , m_notifPanel(18, 222, Qt::Dialog | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint)
        , m_sessionDialog(18, 228, Qt::Dialog | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint) {
        m_store.load(m_cfg, m_dockModel);
        (void)m_topbarModel.loadFromFile(giri::shell::TopbarModel::defaultConfigPath(m_store.configDir()));
        if (m_themeOverride == QStringLiteral("light")) {
            m_cfg.appearance().themeMode = giri::shell::ThemeMode::Light;
        } else if (m_themeOverride == QStringLiteral("dark")) {
            m_cfg.appearance().themeMode = giri::shell::ThemeMode::Dark;
        }
        refreshPinAvailability();
        refreshTopbarPinAvailability();
        m_apps = giri::shell::discoverApplications({}, true);
        m_overlays.subscribe([this](giri::shell::OverlayState, giri::shell::OverlayState next, std::uint64_t) {
            applyOverlayState(next);
        });

        setupDesktopMenu();
        setupTopbar();
        setupDock();
        setupLauncher();
        setupQuickSettings();
        setupNotificationsPanel();
        setupSessionDialog();
        applyShellTheme();

        refreshWindows(true);

        if (!m_verifyMode) {
            appendShellLog(QStringLiteral("giri-space-native starting (compositor=%1, argb_glass=%2, apps=%3, wallpaper=%4, theme=%5)")
                               .arg(honestCompositorBadge(),
                                    compositorSupportsArgbGlass() ? QStringLiteral("true") : QStringLiteral("false"),
                                    QString::number(m_apps.size()),
                                    m_desktop.hasWallpaper() ? QStringLiteral("loaded") : QStringLiteral("fallback-solid"),
                                    isLightMode() ? QStringLiteral("light") : QStringLiteral("dark")));

            setupConfigWatcher();

            // Set EWMH DESKTOP/DOCK window types & struts BEFORE first map so Openbox & Picom
            // never treat the 1920x1080 wallpaper as WINDOW_TYPE_NORMAL or blur it to black.
            applyX11DesktopHints(m_desktop);
            applyPanelStruts();
            m_desktop.show();
            m_desktop.lower();
            m_topbar.show();
            m_dock.setVisible(!m_cfg.desktop().dockAutoHide);
            applyPanelStruts();
            m_shellReady = true;
            appendShellLog(QStringLiteral("giri-space-native mapped desktop/topbar/dock"));
            QTimer::singleShot(50, this, [this]() { refreshTelemetry(); });
            QTimer::singleShot(200, this, [this]() {
                const QRect g = primaryGeom();
                applyX11DesktopHints(m_desktop);
                applyPanelStruts();
                m_desktop.lower();
                m_topbar.raise();
                if (!m_cfg.desktop().dockAutoHide) {
                    m_dock.raise();
                }
                // Trigger GLX damage/pixmap rebind under Picom 9.1 (mirrors GiriGlassKit Fix C)
                m_desktop.resize(std::max(1, g.width() - 1), g.height());
                m_desktop.resize(g.width(), g.height());
                m_topbar.resize(std::max(1, g.width() - 1), kTopbarHeight);
                m_topbar.resize(g.width(), kTopbarHeight);
                layoutTopbarZones();
                const int origDockW = m_dock.width();
                const int origDockH = m_dock.height();
                if (!m_cfg.desktop().dockAutoHide && origDockW > 2) {
                    m_dock.resize(origDockW - 1, origDockH);
                    m_dock.repaint();
                    QTimer::singleShot(30, this, [this, origDockW, origDockH]() {
                        if (m_shuttingDown.load()) return;
                        m_dock.resize(origDockW, origDockH);
                        m_dock.update();
                        m_dock.repaint();
                        applyPanelStruts();
                    });
                }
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
        m_shuttingDown.store(true);
        m_clockTimer.stop();
        m_telemetryTimer.stop();
        m_wmTimer.stop();
        m_launcherSyncTimer.stop();
        m_configReloadTimer.stop();
        if (m_telemWorker.joinable()) {
            m_telemWorker.join();
        }
    }

    bool eventFilter(QObject* watched, QEvent* ev) override {
        if (watched == &m_topbar && ev->type() == QEvent::Resize) {
            layoutTopbarZones();
            return false;
        }
        if (ev->type() == QEvent::KeyPress) {
            auto* kev = static_cast<QKeyEvent*>(ev);
            if (watched == m_launcherSearch) {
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
            } else if (watched == m_launcherList) {
                if (kev->key() == Qt::Key_Escape) {
                    m_overlays.closeAll();
                    return true;
                }
                if (kev->key() == Qt::Key_Up && m_launcherList->currentRow() <= 0 && m_launcherSearch) {
                    m_launcherSearch->setFocus();
                    return true;
                }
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
        m_overlays.transition(giri::shell::OverlayState::Notifications);
        if (m_overlays.state() != giri::shell::OverlayState::Notifications) return false;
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

        // 5. All Topbar icons resolve non-null without network dependencies
        const QStringList reqIcons = {
            QStringLiteral("net-online.png"), QStringLiteral("net-offline.png"), QStringLiteral("net-na.png"),
            QStringLiteral("vol-high.png"), QStringLiteral("vol-low.png"), QStringLiteral("vol-muted.png"), QStringLiteral("vol-na.png"),
            QStringLiteral("bell.png"), QStringLiteral("bell-unread.png"),
            QStringLiteral("controls.png"), QStringLiteral("power.png")
        };
        for (const QString& name : reqIcons) {
            const QString kind = name.left(name.lastIndexOf(QLatin1Char('.')));
            if (loadTopbarIcon(name, kind).isNull()) {
                return false;
            }
        }

        // 6. Dock pin/unpin/persistence round-trip preserves matchers & empty lists
        {
            const QString tmpDir = QDir::tempPath() + QStringLiteral("/giri-dock-verify-%1").arg(QCoreApplication::applicationPid());
            QDir(tmpDir).removeRecursively();
            giri::shell::ConfigStore tmpStore(tmpDir.toStdString());
            giri::shell::PersonalizationConfig tmpCfg;
            giri::shell::DockModel d1;
            if (!d1.unpinApp("giri-editor")) return false;
            if (!d1.pinApp({"org.giri.custom", "CustomApp", "", {"customclass"}, true, true})) return false;
            if (d1.pinApp({"org.giri.custom", "CustomApp", "", {"customclass"}, true, true})) return false;
            if (!tmpStore.save(tmpCfg, d1)) return false;
            giri::shell::DockModel d2;
            if (!tmpStore.load(tmpCfg, d2)) return false;
            if (d2.isPinned("giri-editor") || !d2.isPinned("org.giri.custom")) return false;
            d2.clearPins();
            if (!tmpStore.save(tmpCfg, d2)) return false;
            giri::shell::DockModel d3;
            if (!tmpStore.load(tmpCfg, d3) || !d3.pins().empty()) return false;
            QDir(tmpDir).removeRecursively();
        }

        // 7. Three-zone Topbar mathematical centering + forbidden mode guard + persistence
        {
            const int widths[] = {800, 1024, 1280, 1920};
            for (int w : widths) {
                const auto lay = giri::shell::TopbarModel::computeThreeZoneGeometry(w, 260, 180, 420);
                const int expectedCenterX = (w - lay.center.width) / 2;
                if (lay.center.x != expectedCenterX) return false;
                if (lay.left.x + lay.left.width > lay.center.x) return false;
                if (lay.right.x < lay.center.x + lay.center.width) return false;
            }
            for (const QLabel* lbl : m_topbar.findChildren<QLabel*>()) {
                if (giri::shell::TopbarModel::isForbiddenModeLabel(lbl->text().toStdString())) return false;
            }
            for (const QPushButton* btn : m_topbar.findChildren<QPushButton*>()) {
                if (giri::shell::TopbarModel::isForbiddenModeLabel(btn->text().toStdString())) return false;
            }
            const QString tmpTb = QDir::tempPath() + QStringLiteral("/giri-topbar-verify-%1.json").arg(QCoreApplication::applicationPid());
            giri::shell::TopbarModel tm1;
            tm1.config().showSeconds = true;
            tm1.config().dateFormat = "yyyy-MM-dd";
            if (!tm1.pinApp({"giri-control", "Settings", "system", true, true})) return false;
            if (!tm1.movePin(2, 0)) return false;
            if (!tm1.saveToFile(tmpTb.toStdString())) return false;
            giri::shell::TopbarModel tm2;
            if (!tm2.loadFromFile(tmpTb.toStdString())) return false;
            if (!tm2.config().showSeconds || tm2.config().dateFormat != "yyyy-MM-dd") return false;
            if (tm2.pins().empty() || tm2.pins().front().id != "giri-control") return false;
            QFile::remove(tmpTb);
        }
        return true;
    }

    bool renderTopbarPreview(int widthPx, const QString& outPath) {
        const int w = std::clamp(widthPx, 640, 3840);
        m_topbar.resize(w, kTopbarHeight);
        refreshClock();
        layoutTopbarZones();
        const int leftReq = m_tbLeft->sizeHint().width();
        const int centerReq = m_tbCenter->sizeHint().width();
        const int rightReq = m_tbRight->sizeHint().width();
        const auto lay = giri::shell::TopbarModel::computeThreeZoneGeometry(w, leftReq, centerReq, rightReq, 12, 8);
        const int expectedCenterX = (w - m_tbCenter->width()) / 2;
        if (m_tbCenter->x() != expectedCenterX) {
            std::cerr << "FAIL: center mismatch w=" << w << " got=" << m_tbCenter->x() << " exp=" << expectedCenterX << "\n";
            return false;
        }
        if (lay.leftClipped || lay.rightClipped) {
            std::cerr << "FAIL: zone clipped w=" << w
                      << " leftReq=" << leftReq << " leftAvail=" << lay.left.width
                      << " rightReq=" << rightReq << " rightAvail=" << lay.right.width << "\n";
            return false;
        }
        if (m_tbLeft->x() + m_tbLeft->width() > m_tbCenter->x() ||
            m_tbRight->x() < m_tbCenter->x() + m_tbCenter->width()) {
            std::cerr << "FAIL: zone overlap w=" << w << "\n";
            return false;
        }
        QImage img(w, kTopbarHeight, QImage::Format_ARGB32_Premultiplied);
        m_topbar.render(&img);
        if (!img.save(outPath)) {
            return false;
        }
        std::cout << "TOPBAR_PREVIEW_OK w=" << w
                  << " left=" << m_tbLeft->x() << "+" << m_tbLeft->width()
                  << " center=" << m_tbCenter->x() << "+" << m_tbCenter->width()
                  << " right=" << m_tbRight->x() << "+" << m_tbRight->width() << "\n";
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

    bool isLightMode() const noexcept {
        return m_cfg.appearance().themeMode == giri::shell::ThemeMode::Light;
    }

    std::vector<LaunchSpec> resolveLaunchSpecs(const std::string& appId) const {
        for (const auto& app : m_apps) {
            if ((app.desktopId == appId || giri::shell::DockModel::normalizeAppId(app.desktopId) == appId) &&
                !app.argv.empty()) {
                LaunchSpec spec;
                spec.program = QString::fromStdString(app.argv[0]);
                for (std::size_t i = 1; i < app.argv.size(); ++i) {
                    spec.args.push_back(QString::fromStdString(app.argv[i]));
                }
                return {spec};
            }
        }
        return launchCandidatesForPin(appId);
    }

QString contextMenuStyleSheet(bool light) {
    if (light) {
        return QStringLiteral(
            "QMenu { background: #f8fafc; color: #0f172a; border: 1px solid #cbd5e1; border-radius: 10px; padding: 6px; }"
            "QMenu::item { padding: 6px 14px; border-radius: 6px; }"
            "QMenu::item:selected { background: #dbeafe; color: #0f172a; }"
            "QMenu::separator { height: 1px; background: #cbd5e1; margin: 4px 8px; }");
    }
    return QStringLiteral(
        "QMenu { background: #0f172a; color: #e2eeff; border: 1px solid #263a5f; border-radius: 10px; padding: 6px; }"
        "QMenu::item { padding: 6px 14px; border-radius: 6px; }"
        "QMenu::item:selected { background: #1d4ed8; color: #ffffff; }"
        "QMenu::separator { height: 1px; background: #1e2f52; margin: 4px 8px; }");
}

static QPixmap tintIconForLightMode(const QPixmap& src) {
    if (src.isNull()) {
        return src;
    }
    QImage img = src.toImage().convertToFormat(QImage::Format_ARGB32);
    for (int y = 0; y < img.height(); ++y) {
        for (int x = 0; x < img.width(); ++x) {
            const QRgb px = img.pixel(x, y);
            const int a = qAlpha(px);
            if (a < 16) continue;
            // Darken bright silver/white strokes so they remain crisp on Light glass surfaces
            const int luma = (qRed(px) * 299 + qGreen(px) * 587 + qBlue(px) * 114) / 1000;
            if (luma > 135) {
                img.setPixel(x, y, qRgba(30, 41, 59, a));
            }
        }
    }
    QPixmap out = QPixmap::fromImage(img);
    out.setDevicePixelRatio(src.devicePixelRatio());
    return out;
}

QIcon themedTopbarIcon(const QString& filename, const QString& fallbackKind, bool light, int size = 15) const {
    const QIcon ic = loadTopbarIcon(filename, fallbackKind, size);
    if (!light || ic.isNull()) {
        return ic;
    }
    return QIcon(tintIconForLightMode(ic.pixmap(size * 2, size * 2)));
}

QPixmap resolveDockIconPixmap(const giri::shell::DockSlotSnapshot& slot, int sizePx, const QColor& accent) const {
        const QString mapped = iconFileForPinId(slot.appId);
        const QString path1 = resolveShellIconPath(mapped);
        if (!path1.isEmpty()) {
            QPixmap pm(path1);
            if (!pm.isNull()) {
                return pm;
            }
        }
        if (!slot.iconFile.empty()) {
            const QString iconStr = QString::fromStdString(slot.iconFile);
            const QString path2 = resolveShellIconPath(iconStr);
            if (!path2.isEmpty()) {
                QPixmap pm(path2);
                if (!pm.isNull()) {
                    return pm;
                }
            }
            const QIcon themeIc = QIcon::fromTheme(iconStr);
            if (!themeIc.isNull()) {
                const QPixmap pm = themeIc.pixmap(sizePx * 2, sizePx * 2);
                if (!pm.isNull()) {
                    return pm;
                }
            }
        }
        return renderMonogramIcon(QString::fromStdString(slot.name), sizePx, accent);
    }

    void setupConfigWatcher() {
        QString cfgDir;
        const QString xdgCfg = qEnvironmentVariable("XDG_CONFIG_HOME");
        cfgDir = !xdgCfg.isEmpty() ? (xdgCfg + QStringLiteral("/giri"))
                                   : (QDir::homePath() + QStringLiteral("/.config/giri"));
        QDir().mkpath(cfgDir);
        m_configReloadTimer.setSingleShot(true);
        connect(&m_configReloadTimer, &QTimer::timeout, this, [this]() { reloadLiveConfig(); });
        m_configWatcher.addPath(cfgDir);
        for (const QString& f : {QStringLiteral("appearance.json"), QStringLiteral("desktop.json"),
                                 QStringLiteral("dock-pins.json"), QStringLiteral("topbar-pins.json"),
                                 QStringLiteral("wallpaper.json")}) {
            const QString fp = cfgDir + QLatin1Char('/') + f;
            if (QFileInfo::exists(fp)) {
                m_configWatcher.addPath(fp);
            }
        }
        connect(&m_configWatcher, &QFileSystemWatcher::directoryChanged, this, [this]() { m_configReloadTimer.start(180); });
        connect(&m_configWatcher, &QFileSystemWatcher::fileChanged, this, [this](const QString& p) {
            if (QFileInfo::exists(p) && !m_configWatcher.files().contains(p)) {
                m_configWatcher.addPath(p);
            }
            m_configReloadTimer.start(180);
        });
    }

    void reloadLiveConfig() {
        giri::shell::PersonalizationConfig nextCfg;
        giri::shell::DockModel nextDock;
        if (m_store.load(nextCfg, nextDock)) {
            if (m_themeOverride == QStringLiteral("light")) {
                nextCfg.appearance().themeMode = giri::shell::ThemeMode::Light;
            } else if (m_themeOverride == QStringLiteral("dark")) {
                nextCfg.appearance().themeMode = giri::shell::ThemeMode::Dark;
            }
            m_cfg = std::move(nextCfg);
            m_dockModel = std::move(nextDock);
            refreshPinAvailability();
        }
        giri::shell::TopbarModel nextTb;
        if (nextTb.loadFromFile(giri::shell::TopbarModel::defaultConfigPath(m_store.configDir()))) {
            m_topbarModel = std::move(nextTb);
            refreshTopbarPinAvailability();
        }
        m_desktop.reloadWallpaper();
        applyShellTheme();
        rebuildTopbarPins();
        rebuildDockWidgets();
        refreshClock();
        layoutTopbarZones();
        applyPanelStruts();
    }

    void applyShellTheme() {
        const bool light = isLightMode();
        const QString acc = accentColor().name();
        const int baseAlpha = std::clamp(160 + (m_cfg.appearance().transparencyIntensity * 72) / 100, 175, 238);
        const int elevAlpha = std::min(246, baseAlpha + 18);

        m_dock.setLightMode(light);
        m_dock.setSurfaceAlpha(baseAlpha);
        m_launcher.setLightMode(light);
        m_launcher.setSurfaceAlpha(elevAlpha);
        m_quickSettings.setLightMode(light);
        m_quickSettings.setSurfaceAlpha(elevAlpha);
        m_notifPanel.setLightMode(light);
        m_notifPanel.setSurfaceAlpha(elevAlpha);
        m_sessionDialog.setLightMode(light);
        m_sessionDialog.setSurfaceAlpha(std::min(250, elevAlpha + 6));

        const QString barBg = light ? QStringLiteral("#f1f5fb") : QStringLiteral("#080d1a");
        const QString barBorder = light ? QStringLiteral("#cbd5e1") : QStringLiteral("#192642");
        const QString fg = light ? QStringLiteral("#0f172a") : QStringLiteral("#e2eeff");
        const QString fgStrong = light ? QStringLiteral("#020617") : QStringLiteral("#f8fafc");
        const QString muted = light ? QStringLiteral("#475569") : QStringLiteral("#94a3b8");
        const QString btnBg = light ? QStringLiteral("#e2e8f0") : QStringLiteral("#101a30");
        const QString btnBd = light ? QStringLiteral("#cbd5e1") : QStringLiteral("#1e2f52");
        const QString btnHover = light ? QStringLiteral("#cbd5e1") : QStringLiteral("#19294d");
        const QString fieldBg = light ? QStringLiteral("#ffffff") : QStringLiteral("#0d1629");
        const QString pwrBg = light ? QStringLiteral("#fee2e2") : QStringLiteral("#241320");
        const QString pwrFg = light ? QStringLiteral("#b91c1c") : QStringLiteral("#f87171");
        const QString pwrBd = light ? QStringLiteral("#fca5a5") : QStringLiteral("#4c1d2e");

        m_topbar.setAttribute(Qt::WA_StyledBackground, true);
        m_topbar.setAutoFillBackground(true);
        QPalette tbPal = m_topbar.palette();
        tbPal.setColor(QPalette::Window, light ? QColor(241, 245, 251) : QColor(8, 13, 26));
        tbPal.setColor(QPalette::WindowText, light ? QColor(15, 23, 42) : QColor(226, 238, 255));
        m_topbar.setPalette(tbPal);
        const QString topbarCss = QStringLiteral(
            "QWidget#TopBarRoot { background-color: %1; color: %3; border-bottom: 1px solid %2; }"
            "QLabel { background-color: transparent; border: none; color: %3; }"
            "QPushButton { background-color: %4; color: %3; border: 1px solid %5; border-radius: 8px; padding: 4px 7px; font-weight: 600; font-size: 11px; min-width: 28px; min-height: 22px; }"
            "QPushButton:hover { background-color: %6; border-color: %7; }"
            "QPushButton:pressed { background-color: rgba(37, 99, 235, 195); color: #ffffff; border-color: %7; }"
            "QPushButton:focus { border: 1px solid %7; outline: none; }"
            "QPushButton:disabled { opacity: 0.45; }"
        ).arg(barBg, barBorder, fg, btnBg, btnBd, btnHover, acc);
        m_topbar.setStyleSheet(QString());
        m_topbar.setStyleSheet(topbarCss);
        if (QStyle* st = m_topbar.style()) {
            st->unpolish(&m_topbar);
            st->polish(&m_topbar);
        }
        for (QPushButton* tbBtn : m_topbar.findChildren<QPushButton*>()) {
            tbBtn->setStyleSheet(QStringLiteral(
                "QPushButton { background-color: %1; color: %2; border: 1px solid %3; border-radius: 7px; padding: 3px 4px; font-weight: 600; font-size: 11px; min-width: 20px; min-height: 22px; }"
                "QPushButton:hover { background-color: %4; border-color: %5; }"
                "QPushButton:pressed { background-color: rgba(37, 99, 235, 195); color: #ffffff; border-color: %5; }"
                "QPushButton:focus { border: 1px solid %5; outline: none; }"
                "QPushButton:disabled { opacity: 0.45; }"
            ).arg(btnBg, fg, btnBd, btnHover, acc));
            tbBtn->update();
        }
        m_topbar.update();

        if (m_clockLabel) {
            m_clockLabel->setStyleSheet(QStringLiteral("font-weight: 700; font-size: 13px; color: %1;").arg(fgStrong));
        }
        if (m_activeAppLabel) {
            m_activeAppLabel->setStyleSheet(QStringLiteral("font-size: 12px; font-weight: 600; color: %1; padding: 0 6px;").arg(muted));
        }
        if (m_batteryLabel) {
            m_batteryLabel->setStyleSheet(QStringLiteral("color: %1; font-size: 11px; padding: 0 4px;").arg(muted));
        }
        if (m_qsBtn) {
            m_qsBtn->setIcon(themedTopbarIcon(QStringLiteral("controls.png"), QStringLiteral("controls"), light));
            m_qsBtn->setStyleSheet(QStringLiteral(
                "QPushButton { background-color: %1; color: %2; border: 1px solid %3; border-radius: 7px; padding: 3px 4px; font-weight: 600; font-size: 11px; min-width: 20px; min-height: 22px; }"
                "QPushButton:hover { background-color: %4; border-color: %5; }"
                "QPushButton:pressed { background-color: rgba(37, 99, 235, 195); color: #ffffff; border-color: %5; }"
                "QPushButton:focus { border: 1px solid %5; outline: none; }")
                .arg(btnBg, light ? QStringLiteral("#0369a1") : acc, btnBd, btnHover, acc));
        }
        if (m_pwrBtn) {
            m_pwrBtn->setIcon(themedTopbarIcon(QStringLiteral("power.png"), QStringLiteral("power"), light));
            m_pwrBtn->setStyleSheet(QStringLiteral(
                "QPushButton { background-color: %1; color: %2; border: 1px solid %3; border-radius: 7px; padding: 3px 4px; font-weight: 600; font-size: 11px; min-width: 20px; min-height: 22px; }"
                "QPushButton:hover { background-color: %1; border-color: %2; }"
                "QPushButton:focus { border: 1px solid %2; outline: none; }")
                .arg(pwrBg, pwrFg, pwrBd));
        }
        if (m_recBtn) {
            m_recBtn->setIcon(renderTopbarFallbackIcon(QStringLiteral("rec-active")));
            m_recBtn->setStyleSheet(QStringLiteral(
                "QPushButton { background-color: %1; color: %2; border: 1px solid %3; border-radius: 8px; padding: 3px 7px; font-weight: 700; font-size: 11px; }"
                "QPushButton:hover { background-color: %1; border-color: %2; }"
                "QPushButton:focus { border: 1px solid %2; outline: none; }")
                .arg(pwrBg, pwrFg, pwrBd));
        }
        if (m_tbSearchBtn) {
            m_tbSearchBtn->setIcon(themedTopbarIcon(QStringLiteral("search.png"), QStringLiteral("search"), light));
        }
        if (m_tbNotifLeftBtn) {
            m_tbNotifLeftBtn->setIcon(themedTopbarIcon(QStringLiteral("bell.png"), QStringLiteral("bell"), light));
        }
        if (m_brightBtn) {
            m_brightBtn->setIcon(themedTopbarIcon(QStringLiteral("brightness.png"), QStringLiteral("brightness"), light));
        }
        if (m_shellReady && m_netBtn && m_audioBtn) {
            refreshTelemetry();
        }
        layoutTopbarZones();

        const QString overlayCss = QStringLiteral(
            "QLabel { background: transparent; border: none; color: %2; }"
            "QLineEdit { background: %3; color: %1; border: 1px solid %5; border-radius: 12px; padding: 9px 14px; font-size: 13px; }"
            "QLineEdit:focus { border-color: %7; }"
            "QListWidget { background: transparent; color: %1; border: none; outline: 0; }"
            "QListWidget::item { padding: 8px 12px; border-radius: 10px; margin: 2px 0; }"
            "QListWidget::item:selected { background: rgba(37, 99, 235, 210); color: #ffffff; }"
            "QListWidget::item:hover { background: rgba(56, 189, 248, 36); }"
            "QPushButton { background: %4; color: %1; border: 1px solid %5; border-radius: 9px; padding: 7px 12px; font-weight: 600; font-size: 12px; }"
            "QPushButton:hover { background: %6; border-color: %7; }"
            "QPushButton:disabled { color: %2; opacity: 0.6; }"
            "QSlider::groove:horizontal { height: 6px; border-radius: 3px; background: rgba(148,163,184,75); }"
            "QSlider::sub-page:horizontal { height: 6px; border-radius: 3px; background: %7; }"
            "QSlider::handle:horizontal { width: 14px; height: 14px; margin: -4px 0; border-radius: 7px; background: #ffffff; border: 2px solid %7; }"
        ).arg(fgStrong, muted, fieldBg, btnBg, btnBd, btnHover, acc);
        m_launcher.setStyleSheet(overlayCss);
        m_quickSettings.setStyleSheet(overlayCss);
        m_notifPanel.setStyleSheet(overlayCss);
        m_sessionDialog.setStyleSheet(overlayCss);

        if (m_launcherPowerBtn) {
            m_launcherPowerBtn->setStyleSheet(QStringLiteral("background: %1; color: %2; border: 1px solid %3;").arg(pwrBg, pwrFg, pwrBd));
        }
        if (m_sessionPowerBtn) {
            m_sessionPowerBtn->setStyleSheet(QStringLiteral("background: %1; color: %2; border: 1px solid %3;").arg(pwrBg, pwrFg, pwrBd));
        }
        if (m_qsThemeBtn) {
            m_qsThemeBtn->setText(light ? QStringLiteral("Switch to Dark Mode") : QStringLiteral("Switch to Light Mode"));
        }
        for (QPushButton* other : m_catButtons) {
            other->setStyleSheet(other->isChecked()
                ? QStringLiteral("background: #2563eb; color: #ffffff; border-color: %1; font-weight: 600;").arg(acc)
                : QString());
        }
        updateDockBorder();
    }

    void refreshPinAvailability() {
        for (const auto& pin : std::vector<giri::shell::DockPinEntry>(m_dockModel.pins())) {
            bool found = false;
            for (const LaunchSpec& spec : launchCandidatesForPin(pin.appId)) {
                if (!QStandardPaths::findExecutable(spec.program).isEmpty()) {
                    found = true;
                    break;
                }
            }
            if (!found) {
                for (const auto& m : pin.matchers) {
                    if (!m.empty() && !QStandardPaths::findExecutable(QString::fromStdString(m)).isEmpty()) {
                        found = true;
                        break;
                    }
                }
            }
            m_dockModel.setPinAvailable(pin.appId, found);
        }
    }

    void refreshTopbarPinAvailability() {
        for (const auto& pin : std::vector<giri::shell::TopbarPinEntry>(m_topbarModel.pins())) {
            bool found = pin.isSystemShortcut;
            if (!found) {
                for (const LaunchSpec& spec : resolveLaunchSpecs(pin.id)) {
                    if (!QStandardPaths::findExecutable(spec.program).isEmpty()) {
                        found = true;
                        break;
                    }
                }
            }
            m_topbarModel.setPinAvailable(pin.id, found);
        }
    }

    void stopActiveRecording() {
        giri_sys_recording_t rec{};
        if (giri_sys_query_recording_state(nullptr, &rec) == GIRI_SYS_OK && rec.active && rec.pid > 1U) {
#if defined(__linux__) || defined(__unix__)
            (void)::kill(static_cast<pid_t>(rec.pid), SIGTERM);
#endif
        }
        const QString rt = qEnvironmentVariable("XDG_RUNTIME_DIR");
        if (!rt.isEmpty()) {
            QFile::remove(rt + QStringLiteral("/giri-recording.state"));
        }
        refreshTelemetry();
    }

    void showTopbarPinMenu(const QPoint& globalPos, int pinIdx = -1) {
        QMenu menu;
        menu.setStyleSheet(contextMenuStyleSheet(isLightMode()));
        const auto& pins = m_topbarModel.pins();
        if (pinIdx >= 0 && static_cast<std::size_t>(pinIdx) < pins.size()) {
            const auto& entry = pins[static_cast<std::size_t>(pinIdx)];
            if (pinIdx > 0) {
                menu.addAction(QStringLiteral("Move Left"), [this, pinIdx]() {
                    if (m_topbarModel.movePin(static_cast<std::size_t>(pinIdx), static_cast<std::size_t>(pinIdx - 1))) {
                        (void)m_topbarModel.saveToFile(giri::shell::TopbarModel::defaultConfigPath(m_store.configDir()));
                        rebuildTopbarPins();
                        layoutTopbarZones();
                    }
                });
            }
            if (static_cast<std::size_t>(pinIdx + 1) < pins.size()) {
                menu.addAction(QStringLiteral("Move Right"), [this, pinIdx]() {
                    if (m_topbarModel.movePin(static_cast<std::size_t>(pinIdx), static_cast<std::size_t>(pinIdx + 1))) {
                        (void)m_topbarModel.saveToFile(giri::shell::TopbarModel::defaultConfigPath(m_store.configDir()));
                        rebuildTopbarPins();
                        layoutTopbarZones();
                    }
                });
            }
            menu.addAction(QStringLiteral("Unpin %1").arg(QString::fromStdString(entry.label)), [this, id = entry.id]() {
                if (m_topbarModel.unpinApp(id)) {
                    (void)m_topbarModel.saveToFile(giri::shell::TopbarModel::defaultConfigPath(m_store.configDir()));
                    rebuildTopbarPins();
                    layoutTopbarZones();
                }
            });
            menu.addSeparator();
        }
        const std::vector<giri::shell::TopbarPinEntry> catalog = {
            {"giri-files", "Files", "app", false, true},
            {"brave-browser", "Brave Browser", "app", false, true},
            {"giri-terminal", "Terminal", "app", false, true},
            {"giri-editor", "Editor", "app", false, true},
            {"giri-control", "Settings", "system", true, true},
            {"giri-monitor", "Monitor", "system", true, true},
        };
        for (const auto& cand : catalog) {
            if (!m_topbarModel.isPinned(cand.id)) {
                menu.addAction(QStringLiteral("Pin %1").arg(QString::fromStdString(cand.label)), [this, cand]() {
                    if (m_topbarModel.pinApp(cand)) {
                        refreshTopbarPinAvailability();
                        (void)m_topbarModel.saveToFile(giri::shell::TopbarModel::defaultConfigPath(m_store.configDir()));
                        rebuildTopbarPins();
                        layoutTopbarZones();
                    }
                });
            }
        }
        menu.addSeparator();
        menu.addAction(QStringLiteral("Restore Default Topbar"), [this]() {
            m_topbarModel.restoreDefaults();
            refreshTopbarPinAvailability();
            (void)m_topbarModel.saveToFile(giri::shell::TopbarModel::defaultConfigPath(m_store.configDir()));
            rebuildTopbarPins();
            refreshClock();
            layoutTopbarZones();
        });
        menu.exec(globalPos);
    }

    void rebuildTopbarPins() {
        if (!m_tbPinsLayout) {
            return;
        }
        while (QLayoutItem* item = m_tbPinsLayout->takeAt(0)) {
            delete item->widget();
            delete item;
        }
        const auto& pins = m_topbarModel.pins();
        for (std::size_t i = 0; i < pins.size(); ++i) {
            const auto& entry = pins[i];
            // Icon-first Topbar pin button: icon + tooltip + accessible name + keyboard focus
            auto* b = new QPushButton(m_tbPinsWrap);
            const QString iconFile = iconFileForPinId(entry.id);
            const QString iconPath = iconFile.isEmpty() ? QString() : resolveShellIconPath(iconFile);
            QIcon ic;
            if (!iconPath.isEmpty()) {
                ic = QIcon(iconPath);
            } else {
                ic = QIcon::fromTheme(QString::fromStdString(entry.id));
            }
            if (ic.isNull()) {
                ic = QIcon(renderMonogramIcon(QString::fromStdString(entry.label), 16, accentColor()));
            }
            b->setIcon(ic);
            b->setIconSize(QSize(15, 15));
            b->setFocusPolicy(Qt::TabFocus);
            b->setAccessibleName(QString::fromStdString(entry.label));
            b->setContextMenuPolicy(Qt::CustomContextMenu);
            b->setToolTip(entry.available
                ? QString::fromStdString(entry.label)
                : QString::fromStdString(entry.label) + QStringLiteral(" (Unavailable on this system)"));
            b->setEnabled(entry.available);
            const std::string appId = entry.id;
            const QString label = QString::fromStdString(entry.label);
            const int idx = static_cast<int>(i);
            connect(b, &QPushButton::clicked, this, [this, appId, label]() {
                launchSpecList(resolveLaunchSpecs(appId), label);
            });
            connect(b, &QPushButton::customContextMenuRequested, this, [this, b, idx](const QPoint& pos) {
                showTopbarPinMenu(b->mapToGlobal(pos), idx);
            });
            m_tbPinsLayout->addWidget(b);
        }
        if (m_tbSearchBtn) {
            m_tbSearchBtn->setVisible(m_topbarModel.config().showSearchShortcut);
        }
        if (m_tbNotifLeftBtn) {
            m_tbNotifLeftBtn->setVisible(m_topbarModel.config().showNotificationsShortcut);
        }
        if (m_tbPinsWrap) {
            m_tbPinsWrap->adjustSize();
        }
    }

    void layoutTopbarZones() {
        if (!m_tbLeft || !m_tbCenter || !m_tbRight) {
            return;
        }
        const int barW = m_topbar.width();
        const int barH = kTopbarHeight;
        // Icon-first layout keeps all useful controls visible with zero clipping across 800..1920px.
        if (m_audioBtn) {
            m_audioBtn->setText(QString());
        }
        if (m_bellBtn) {
            m_bellBtn->setText(QString());
        }
        if (m_qsBtn) {
            m_qsBtn->setText(QString());
        }
        if (m_pwrBtn) {
            m_pwrBtn->setText(QString());
        }
        if (m_tbPinsWrap) {
            m_tbPinsWrap->setVisible(barW >= 720);
        }
        if (m_tbRightLayout) {
            m_tbRightLayout->setSpacing(barW < 960 ? 3 : 5);
        }

        if (m_tbLeftLayout) { m_tbLeftLayout->invalidate(); m_tbLeftLayout->activate(); }
        if (m_tbCenterLayout) { m_tbCenterLayout->invalidate(); m_tbCenterLayout->activate(); }
        if (m_tbRightLayout) { m_tbRightLayout->invalidate(); m_tbRightLayout->activate(); }

        const int leftReq = m_tbLeft->sizeHint().width();
        const int centerReq = m_tbCenter->sizeHint().width();
        const int rightReq = m_tbRight->sizeHint().width();

        const auto lay = giri::shell::TopbarModel::computeThreeZoneGeometry(barW, leftReq, centerReq, rightReq, 12, 8);
        m_tbLeft->setGeometry(lay.left.x, 0, lay.left.width, barH);
        m_tbCenter->setGeometry(lay.center.x, 0, lay.center.width, barH);
        m_tbRight->setGeometry(lay.right.x, 0, lay.right.width, barH);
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
            if (QProcess::startDetached(lockBin, {})) {
                return;
            }
            if (!m_verifyMode) {
                QMessageBox::critical(nullptr, QStringLiteral("Session Lock Failed"),
                                      QStringLiteral("Failed to launch giri-lock. The session was NOT locked."));
            }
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
            menu.setStyleSheet(contextMenuStyleSheet(m_cfg.appearance().themeMode == giri::shell::ThemeMode::Light));
            menu.addAction(QStringLiteral("Open Files"), [this]() { launchSpecList(launchCandidatesForPin("giri-files"), QStringLiteral("Giri Files")); });
            menu.addAction(QStringLiteral("Open Brave Browser"), [this]() { launchSpecList(launchCandidatesForPin("brave-browser"), QStringLiteral("Brave Browser")); });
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
        m_topbar.installEventFilter(this);
        m_topbar.setGeometry(g.x(), g.y(), g.width(), kTopbarHeight);
        m_topbar.setContextMenuPolicy(Qt::CustomContextMenu);
        connect(&m_topbar, &QWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
            showTopbarPinMenu(m_topbar.mapToGlobal(pos), -1);
        });
        m_topbar.setStyleSheet(QStringLiteral(
            "QWidget#TopBarRoot { background: #080d1a; color: #f1f5f9; border-bottom: 1px solid #192642; }"
            "QLabel { background: transparent; border: none; color: #e2eeff; }"
            "QPushButton { background: #101a30; color: #e2eeff; border: 1px solid #1e2f52; border-radius: 8px; padding: 4px 10px; font-weight: 600; }"
            "QPushButton:hover { background: #19294d; border-color: #38bdf8; }"
        ));
        m_topbar.setObjectName(QStringLiteral("TopBarRoot"));

        // Explicit 3-zone containers guarantee the clock remains mathematically
        // centered at (screenW - centerW) / 2 regardless of left/right widths.
        m_tbLeft = new QWidget(&m_topbar);
        m_tbLeftLayout = new QHBoxLayout(m_tbLeft);
        m_tbLeftLayout->setContentsMargins(0, 4, 0, 4);
        m_tbLeftLayout->setSpacing(6);

        auto* btnGiri = new QPushButton(m_tbLeft);
        const QString markPath = resolveShellIconPath(QStringLiteral("giri-mark.png"));
        if (!markPath.isEmpty()) {
            btnGiri->setIcon(QIcon(markPath));
            btnGiri->setIconSize(QSize(16, 16));
        } else {
            btnGiri->setIcon(QIcon(renderMonogramIcon(QStringLiteral("G"), 16, accentColor())));
            btnGiri->setIconSize(QSize(16, 16));
        }
        btnGiri->setFocusPolicy(Qt::TabFocus);
        btnGiri->setAccessibleName(QStringLiteral("Giri Menu"));
        btnGiri->setToolTip(QStringLiteral("Giri Menu & Session Actions"));
        connect(btnGiri, &QPushButton::clicked, this, [this, btnGiri]() {
            QMenu menu;
            menu.setStyleSheet(contextMenuStyleSheet(isLightMode()));
            menu.addAction(QStringLiteral("Applications (Launcher)"), [this]() {
                toggleOverlay(giri::shell::OverlayState::Launcher);
            });
            menu.addSeparator();
            menu.addAction(QStringLiteral("Lock Session"), [this]() { engageLock(); });
            menu.addAction(QStringLiteral("Log Out"), []() {
                const QByteArray sid = qgetenv("XDG_SESSION_ID");
                if (!sid.isEmpty()) {
                    (void)QProcess::startDetached(QStringLiteral("loginctl"), {QStringLiteral("terminate-session"), QString::fromUtf8(sid)});
                } else {
                    QApplication::quit();
                }
            });
            menu.addAction(QStringLiteral("Restart"), []() {
                (void)QProcess::startDetached(QStringLiteral("systemctl"), {QStringLiteral("reboot")});
            });
            menu.addAction(QStringLiteral("Shut Down"), []() {
                (void)QProcess::startDetached(QStringLiteral("systemctl"), {QStringLiteral("poweroff")});
            });
            menu.exec(btnGiri->mapToGlobal(QPoint(0, btnGiri->height())));
        });
        m_tbLeftLayout->addWidget(btnGiri);

        m_tbPinsWrap = new QWidget(m_tbLeft);
        m_tbPinsLayout = new QHBoxLayout(m_tbPinsWrap);
        m_tbPinsLayout->setContentsMargins(0, 0, 0, 0);
        m_tbPinsLayout->setSpacing(4);
        m_tbLeftLayout->addWidget(m_tbPinsWrap);

        m_tbSearchBtn = new QPushButton(m_tbLeft);
        m_tbSearchBtn->setIcon(loadTopbarIcon(QStringLiteral("search.png"), QStringLiteral("search")));
        m_tbSearchBtn->setIconSize(QSize(14, 14));
        m_tbSearchBtn->setFocusPolicy(Qt::TabFocus);
        m_tbSearchBtn->setAccessibleName(QStringLiteral("Search and Launcher"));
        m_tbSearchBtn->setToolTip(QStringLiteral("Search & Launcher"));
        connect(m_tbSearchBtn, &QPushButton::clicked, this, [this]() { toggleOverlay(giri::shell::OverlayState::Launcher); });
        m_tbLeftLayout->addWidget(m_tbSearchBtn);

        m_tbNotifLeftBtn = new QPushButton(m_tbLeft);
        m_tbNotifLeftBtn->setIcon(loadTopbarIcon(QStringLiteral("bell.png"), QStringLiteral("bell")));
        m_tbNotifLeftBtn->setIconSize(QSize(14, 14));
        m_tbNotifLeftBtn->setFocusPolicy(Qt::TabFocus);
        m_tbNotifLeftBtn->setAccessibleName(QStringLiteral("Notifications Shortcut"));
        m_tbNotifLeftBtn->setToolTip(QStringLiteral("Notifications Shortcut"));
        connect(m_tbNotifLeftBtn, &QPushButton::clicked, this, [this]() { toggleOverlay(giri::shell::OverlayState::Notifications); });
        m_tbLeftLayout->addWidget(m_tbNotifLeftBtn);

        // CENTER ZONE (mathematically centered live clock/date — interface preserved)
        m_tbCenter = new QWidget(&m_topbar);
        m_tbCenterLayout = new QHBoxLayout(m_tbCenter);
        m_tbCenterLayout->setContentsMargins(0, 4, 0, 4);
        m_tbCenterLayout->setSpacing(6);
        m_clockLabel = new QLabel(m_tbCenter);
        m_clockLabel->setAlignment(Qt::AlignCenter);
        m_clockLabel->setAccessibleName(QStringLiteral("System Clock and Date"));
        m_tbCenterLayout->addWidget(m_clockLabel);

        // RIGHT ZONE (icon-first live system indicators + accessible controls)
        m_tbRight = new QWidget(&m_topbar);
        m_tbRightLayout = new QHBoxLayout(m_tbRight);
        m_tbRightLayout->setContentsMargins(0, 4, 0, 4);
        m_tbRightLayout->setSpacing(5);

        m_recBtn = new QPushButton(QStringLiteral("REC"), m_tbRight);
        m_recBtn->setIcon(renderTopbarFallbackIcon(QStringLiteral("rec-active")));
        m_recBtn->setIconSize(QSize(13, 13));
        m_recBtn->setFocusPolicy(Qt::TabFocus);
        m_recBtn->setAccessibleName(QStringLiteral("Stop Screen Recording"));
        m_recBtn->setToolTip(QStringLiteral("Screen recording active — click to stop"));
        m_recBtn->hide();
        connect(m_recBtn, &QPushButton::clicked, this, [this]() { stopActiveRecording(); });
        m_tbRightLayout->addWidget(m_recBtn);

        m_netBtn = new QPushButton(m_tbRight);
        m_netBtn->setIcon(loadTopbarIcon(QStringLiteral("net-na.png"), QStringLiteral("net-na")));
        m_netBtn->setIconSize(QSize(15, 15));
        m_netBtn->setFocusPolicy(Qt::TabFocus);
        m_netBtn->setAccessibleName(QStringLiteral("Network Status"));
        m_netBtn->setToolTip(QStringLiteral("Network: Unavailable"));
        connect(m_netBtn, &QPushButton::clicked, this, [this]() { toggleOverlay(giri::shell::OverlayState::QuickSettings); });
        m_tbRightLayout->addWidget(m_netBtn);

        m_btBtn = new QPushButton(m_tbRight);
        m_btBtn->setIcon(renderTopbarFallbackIcon(QStringLiteral("bt-na")));
        m_btBtn->setIconSize(QSize(14, 14));
        m_btBtn->setFocusPolicy(Qt::TabFocus);
        m_btBtn->setAccessibleName(QStringLiteral("Bluetooth Status"));
        m_btBtn->setToolTip(QStringLiteral("Bluetooth: Unavailable"));
        connect(m_btBtn, &QPushButton::clicked, this, [this]() { toggleOverlay(giri::shell::OverlayState::QuickSettings); });
        m_tbRightLayout->addWidget(m_btBtn);

        m_brightBtn = new QPushButton(m_tbRight);
        m_brightBtn->setIcon(renderTopbarFallbackIcon(QStringLiteral("brightness")));
        m_brightBtn->setIconSize(QSize(14, 14));
        m_brightBtn->setFocusPolicy(Qt::TabFocus);
        m_brightBtn->setAccessibleName(QStringLiteral("Display and Brightness"));
        m_brightBtn->setToolTip(QStringLiteral("Display & Brightness"));
        connect(m_brightBtn, &QPushButton::clicked, this, [this]() { toggleOverlay(giri::shell::OverlayState::QuickSettings); });
        m_tbRightLayout->addWidget(m_brightBtn);

        m_micBtn = new QPushButton(m_tbRight);
        m_micBtn->setIcon(renderTopbarFallbackIcon(QStringLiteral("mic-na")));
        m_micBtn->setIconSize(QSize(14, 14));
        m_micBtn->setFocusPolicy(Qt::TabFocus);
        m_micBtn->setAccessibleName(QStringLiteral("Microphone"));
        m_micBtn->setToolTip(QStringLiteral("Microphone: Unavailable"));
        connect(m_micBtn, &QPushButton::clicked, this, [this]() {
            giri_sys_mic_t mic{};
            if (giri_sys_query_mic(&mic) == GIRI_SYS_OK && mic.available) {
                (void)giri_sys_set_mic_mute(!mic.muted);
                refreshTelemetry();
            } else {
                toggleOverlay(giri::shell::OverlayState::QuickSettings);
            }
        });
        m_tbRightLayout->addWidget(m_micBtn);

        m_audioBtn = new QPushButton(m_tbRight);
        m_audioBtn->setIcon(loadTopbarIcon(QStringLiteral("vol-na.png"), QStringLiteral("vol-na")));
        m_audioBtn->setIconSize(QSize(15, 15));
        m_audioBtn->setFocusPolicy(Qt::TabFocus);
        m_audioBtn->setAccessibleName(QStringLiteral("Audio Volume"));
        m_audioBtn->setToolTip(QStringLiteral("Audio: Unavailable"));
        connect(m_audioBtn, &QPushButton::clicked, this, [this]() {
            giri_sys_audio_t aud{};
            if (giri_sys_query_audio(&aud) == GIRI_SYS_OK && aud.available) {
                (void)giri_sys_set_audio_mute(!aud.muted);
                refreshTelemetry();
            } else {
                toggleOverlay(giri::shell::OverlayState::QuickSettings);
            }
        });
        m_tbRightLayout->addWidget(m_audioBtn);

        m_batteryLabel = new QLabel(m_tbRight);
        m_batteryLabel->setAccessibleName(QStringLiteral("Battery Level"));
        m_batteryLabel->hide();
        m_tbRightLayout->addWidget(m_batteryLabel);

        m_bellBtn = new QPushButton(m_tbRight);
        m_bellBtn->setIcon(loadTopbarIcon(QStringLiteral("bell.png"), QStringLiteral("bell")));
        m_bellBtn->setIconSize(QSize(15, 15));
        m_bellBtn->setFocusPolicy(Qt::TabFocus);
        m_bellBtn->setAccessibleName(QStringLiteral("Notifications"));
        m_bellBtn->setToolTip(QStringLiteral("Notifications (Dunst)"));
        connect(m_bellBtn, &QPushButton::clicked, this, [this]() {
            toggleOverlay(giri::shell::OverlayState::Notifications);
        });
        m_tbRightLayout->addWidget(m_bellBtn);

        m_qsBtn = new QPushButton(m_tbRight);
        m_qsBtn->setIcon(loadTopbarIcon(QStringLiteral("controls.png"), QStringLiteral("controls")));
        m_qsBtn->setIconSize(QSize(15, 15));
        m_qsBtn->setFocusPolicy(Qt::TabFocus);
        m_qsBtn->setAccessibleName(QStringLiteral("Quick Settings and Controls"));
        m_qsBtn->setToolTip(QStringLiteral("Quick Settings & Controls"));
        connect(m_qsBtn, &QPushButton::clicked, this, [this]() { toggleOverlay(giri::shell::OverlayState::QuickSettings); });
        m_tbRightLayout->addWidget(m_qsBtn);

        m_pwrBtn = new QPushButton(m_tbRight);
        m_pwrBtn->setIcon(loadTopbarIcon(QStringLiteral("power.png"), QStringLiteral("power")));
        m_pwrBtn->setIconSize(QSize(15, 15));
        m_pwrBtn->setFocusPolicy(Qt::TabFocus);
        m_pwrBtn->setAccessibleName(QStringLiteral("Session and Power"));
        m_pwrBtn->setToolTip(QStringLiteral("Session & Power"));
        connect(m_pwrBtn, &QPushButton::clicked, this, [this]() { toggleOverlay(giri::shell::OverlayState::Session); });
        m_tbRightLayout->addWidget(m_pwrBtn);

        rebuildTopbarPins();
        refreshClock();
        layoutTopbarZones();
    }

    void setupDock() {
        m_dock.setWindowTitle(QStringLiteral("Giri Floating Dock"));
        m_dock.setAttribute(Qt::WA_X11NetWmWindowTypeDock, true);
        m_dock.setContextMenuPolicy(Qt::CustomContextMenu);
        connect(&m_dock, &QWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
            QMenu menu;
            menu.setStyleSheet(contextMenuStyleSheet(m_cfg.appearance().themeMode == giri::shell::ThemeMode::Light));
            menu.addAction(QStringLiteral("Restore Defaults"), [this]() {
                m_dockModel.restoreDefaults();
                refreshPinAvailability();
                (void)m_store.save(m_cfg, m_dockModel);
                rebuildDockWidgets();
                applyPanelStruts();
            });
            menu.exec(m_dock.mapToGlobal(pos));
        });
        m_dockLayout = new QHBoxLayout(&m_dock);
        m_dockLayout->setContentsMargins(16, 7, 16, 7);
        m_dockLayout->setSpacing(6);
        updateDockBorder();
        rebuildDockWidgets();
    }

    void updateDockBorder() {
        const bool light = isLightMode();
        if (m_overlays.state() == giri::shell::OverlayState::Launcher ||
            m_overlays.state() == giri::shell::OverlayState::Notifications) {
            m_dock.setBorderColor(accentColor());
        } else if (m_overlays.state() == giri::shell::OverlayState::QuickSettings) {
            m_dock.setBorderColor(QColor(59, 130, 246, 230));
        } else {
            m_dock.setBorderColor(light ? QColor(148, 163, 184, 210) : QColor(46, 76, 128, 210));
        }
    }

    void rebuildDockWidgets() {
        while (QLayoutItem* item = m_dockLayout->takeAt(0)) {
            delete item->widget();
            delete item;
        }

        const QColor acc = accentColor();
        const int iconSz = std::clamp(m_cfg.desktop().dockIconSize, 22, 34);
        const bool light = isLightMode();
        const bool reduced = m_cfg.appearance().reducedMotion;

        const QString markPath = resolveShellIconPath(QStringLiteral("giri-mark.png"));
        const QPixmap markPx = markPath.isEmpty() ? renderMonogramIcon(QStringLiteral("G"), iconSz, acc) : QPixmap(markPath);
        auto* launchBtn = new DockIconButton(markPx, QStringLiteral("Giri Launcher"), GIRI_WIN_CLOSED, 0, acc, true, &m_dock, iconSz, light, reduced);
        connect(launchBtn, &QPushButton::clicked, this, [this]() { toggleOverlay(giri::shell::OverlayState::Launcher); });
        m_dockLayout->addWidget(launchBtn);

        // Subtle vertical divider between Launcher mark and app pins
        auto* divider = new QWidget(&m_dock);
        divider->setFixedSize(1, 26);
        divider->setStyleSheet(light ? QStringLiteral("background: rgba(100, 116, 139, 95);")
                                     : QStringLiteral("background: rgba(148, 184, 235, 65);"));
        m_dockLayout->addWidget(divider);

        const auto dockSlots = m_dockModel.computeSlots(m_windows);
        for (const auto& slot : dockSlots) {
            QPixmap px = resolveDockIconPixmap(slot, iconSz, acc);
            if (light && slot.appId == "giri-control") {
                px = tintIconForLightMode(px);
            }
            QString tip = QString::fromStdString(slot.name);
            if (slot.pinned && !slot.available && slot.state == GIRI_WIN_CLOSED) {
                tip += QStringLiteral(" (Not installed)");
            }
            auto* btn = new DockIconButton(px, tip, slot.state, slot.windowCount, acc, slot.available, &m_dock, iconSz, light, reduced);
            const std::string appId = slot.appId;
            const std::string appName = slot.name;
            const bool isPinned = slot.pinned;
            const std::uint64_t primaryWid = slot.primaryWid;
            const giri_sys_window_state_t winState = slot.state;
            const std::vector<std::uint64_t> wids = slot.wids;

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
                        launchSpecList(resolveLaunchSpecs(appId), QString::fromStdString(appName));
                        break;
                }
            });

            connect(btn, &QPushButton::customContextMenuRequested, this,
                    [this, btn, appId, appName, isPinned, primaryWid, winState, wids](const QPoint& pos) {
                QMenu menu;
                menu.setStyleSheet(contextMenuStyleSheet(m_cfg.appearance().themeMode == giri::shell::ThemeMode::Light));
                if (wids.size() > 1U) {
                    for (std::uint64_t wid : wids) {
                        QString wLabel = QStringLiteral("Window");
                        for (const auto& wi : m_windows) {
                            if (wi.wid == wid) {
                                const QString t = QString::fromUtf8(wi.title).trimmed();
                                wLabel = t.isEmpty() ? QString::fromStdString(appName) : t.left(34);
                                if (wi.active) wLabel += QStringLiteral(" (Active)");
                                else if (wi.minimized) wLabel += QStringLiteral(" (Minimized)");
                                break;
                            }
                        }
                        menu.addAction(wLabel, [wid]() { (void)giri_sys_activate_window(wid); });
                    }
                    menu.addSeparator();
                }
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
                    menu.addAction(QStringLiteral("Unpin from Dock"), [this, appId]() {
                        m_dockModel.unpinApp(appId);
                        (void)m_store.save(m_cfg, m_dockModel);
                        rebuildDockWidgets();
                        applyPanelStruts();
                    });
                } else {
                    menu.addAction(QStringLiteral("Pin to Dock"), [this, appId, appName]() {
                        const std::string iconFile = iconFileForPinId(appId).toStdString();
                        m_dockModel.pinApp({appId, appName, iconFile, {appId, appName}, true, true});
                        refreshPinAvailability();
                        (void)m_store.save(m_cfg, m_dockModel);
                        rebuildDockWidgets();
                        applyPanelStruts();
                    });
                }
                menu.addSeparator();
                menu.addAction(QStringLiteral("Restore Defaults"), [this]() {
                    m_dockModel.restoreDefaults();
                    refreshPinAvailability();
                    (void)m_store.save(m_cfg, m_dockModel);
                    rebuildDockWidgets();
                    applyPanelStruts();
                });
                menu.exec(btn->mapToGlobal(pos));
            });
            m_dockLayout->addWidget(btn);
        }

        const QRect g = primaryGeom();
        const int dw = std::min(g.width() - 28, std::max(108, 108 + static_cast<int>(dockSlots.size()) * 56));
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
        m_launcherList->setIconSize(QSize(24, 24));
        m_launcherList->setContextMenuPolicy(Qt::CustomContextMenu);
        m_launcherList->installEventFilter(this);
        lay->addWidget(m_launcherList, 1);

        // Footer hints + quick session actions
        auto* foot = new QHBoxLayout;
        foot->setSpacing(6);
        auto* hint = new QLabel(QStringLiteral("Enter Launch  •  ↑↓ Navigate  •  Esc Close"), &m_launcher);
        hint->setStyleSheet(QStringLiteral("font-size: 11px;"));
        foot->addWidget(hint);
        foot->addStretch(1);
        auto* lockBtn = new QPushButton(QStringLiteral("Lock"), &m_launcher);
        connect(lockBtn, &QPushButton::clicked, this, [this]() { engageLock(); });
        m_launcherPowerBtn = new QPushButton(QStringLiteral("Power"), &m_launcher);
        connect(m_launcherPowerBtn, &QPushButton::clicked, this, [this]() { m_overlays.transition(giri::shell::OverlayState::Session); });
        foot->addWidget(lockBtn);
        foot->addWidget(m_launcherPowerBtn);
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
            const std::string normId = giri::shell::DockModel::normalizeAppId(app.desktopId);
            const bool pinned = m_dockModel.isPinned(normId);
            QMenu menu;
            menu.setStyleSheet(contextMenuStyleSheet(m_cfg.appearance().themeMode == giri::shell::ThemeMode::Light));
            if (pinned) {
                menu.addAction(QStringLiteral("Unpin %1 from Dock").arg(QString::fromStdString(app.name)), [this, normId]() {
                    if (m_dockModel.unpinApp(normId)) {
                        (void)m_store.save(m_cfg, m_dockModel);
                        rebuildDockWidgets();
                        applyPanelStruts();
                    }
                });
            } else {
                menu.addAction(QStringLiteral("Pin %1 to Dock").arg(QString::fromStdString(app.name)), [this, app, normId]() {
                    if (m_dockModel.pinApp({normId, app.name, app.icon, {app.name, app.desktopId, normId}, true, true})) {
                        refreshPinAvailability();
                        (void)m_store.save(m_cfg, m_dockModel);
                        rebuildDockWidgets();
                        applyPanelStruts();
                    }
                });
            }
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
            QIcon ic;
            if (!a.icon.empty()) {
                const QString bundled = resolveShellIconPath(QString::fromStdString(a.icon));
                if (!bundled.isEmpty()) {
                    ic = QIcon(bundled);
                } else {
                    ic = QIcon::fromTheme(QString::fromStdString(a.icon));
                }
            }
            if (ic.isNull()) {
                ic = QIcon(renderMonogramIcon(QString::fromStdString(a.name), 24, accentColor()));
            }
            item->setIcon(ic);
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
        m_quickSettings.setGeometry(g.x() + g.width() - 376, g.y() + kTopbarHeight + 8, 360, 444);
        auto* lay = new QVBoxLayout(&m_quickSettings);
        lay->setContentsMargins(18, 16, 18, 16);
        lay->setSpacing(9);

        auto* title = new QLabel(QStringLiteral("Quick Settings"), &m_quickSettings);
        title->setStyleSheet(QStringLiteral("font-size: 16px; font-weight: 700;"));
        lay->addWidget(title);

        m_qsStatusLabel = new QLabel(&m_quickSettings);
        m_qsStatusLabel->setStyleSheet(QStringLiteral("font-size: 12px;"));
        m_qsStatusLabel->setWordWrap(true);
        lay->addWidget(m_qsStatusLabel);

        auto* volRow = new QHBoxLayout;
        volRow->addWidget(new QLabel(QStringLiteral("Audio Volume"), &m_quickSettings));
        volRow->addStretch(1);
        m_qsVolPctLabel = new QLabel(QStringLiteral("N/A"), &m_quickSettings);
        volRow->addWidget(m_qsVolPctLabel);
        lay->addLayout(volRow);

        auto* volCtrl = new QHBoxLayout;
        m_qsVolSlider = new QSlider(Qt::Horizontal, &m_quickSettings);
        m_qsVolSlider->setRange(0, 100);
        connect(m_qsVolSlider, &QSlider::valueChanged, this, [this](int v) {
            if (m_qsVolPctLabel && m_qsVolSlider->isEnabled()) {
                m_qsVolPctLabel->setText(QStringLiteral("%1%").arg(v));
            }
        });
        connect(m_qsVolSlider, &QSlider::sliderReleased, this, [this]() {
            (void)giri_sys_set_audio_volume(static_cast<uint32_t>(m_qsVolSlider->value()));
            refreshTelemetry();
        });
        m_qsMuteBtn = new QPushButton(QStringLiteral("Mute"), &m_quickSettings);
        connect(m_qsMuteBtn, &QPushButton::clicked, this, [this]() {
            giri_sys_audio_t aud{};
            if (giri_sys_query_audio(&aud) == GIRI_SYS_OK && aud.available) {
                (void)giri_sys_set_audio_mute(!aud.muted);
                refreshQuickSettingsState();
                refreshTelemetry();
            }
        });
        volCtrl->addWidget(m_qsVolSlider, 1);
        volCtrl->addWidget(m_qsMuteBtn);
        lay->addLayout(volCtrl);

        auto* blRow = new QHBoxLayout;
        blRow->addWidget(new QLabel(QStringLiteral("Brightness"), &m_quickSettings));
        blRow->addStretch(1);
        m_qsBrightLabel = new QLabel(QStringLiteral("N/A"), &m_quickSettings);
        blRow->addWidget(m_qsBrightLabel);
        lay->addLayout(blRow);
        m_qsBrightSlider = new QSlider(Qt::Horizontal, &m_quickSettings);
        m_qsBrightSlider->setRange(30, 100);
        m_qsBrightSlider->setValue(100);
        connect(m_qsBrightSlider, &QSlider::valueChanged, this, [this](int v) {
            if (m_qsBrightLabel && m_qsBrightSlider->isEnabled()) {
                m_qsBrightLabel->setText(QStringLiteral("%1%").arg(v));
            }
        });
        connect(m_qsBrightSlider, &QSlider::sliderReleased, this, [this]() {
            (void)giri_sys_set_xrandr_brightness(static_cast<double>(m_qsBrightSlider->value()) / 100.0);
        });
        lay->addWidget(m_qsBrightSlider);

        auto* togglesRow = new QHBoxLayout;
        m_qsDndBtn = new QPushButton(QStringLiteral("DND: Off"), &m_quickSettings);
        connect(m_qsDndBtn, &QPushButton::clicked, this, [this]() {
            const QString dunstctl = QStandardPaths::findExecutable(QStringLiteral("dunstctl"));
            if (!dunstctl.isEmpty()) {
                QProcess p;
                p.start(dunstctl, {QStringLiteral("set-paused"), QStringLiteral("toggle")});
                (void)p.waitForFinished(350);
                refreshQuickSettingsState();
            }
        });
        m_qsThemeBtn = new QPushButton(isLightMode() ? QStringLiteral("Switch to Dark Mode") : QStringLiteral("Switch to Light Mode"), &m_quickSettings);
        connect(m_qsThemeBtn, &QPushButton::clicked, this, [this]() {
            m_themeOverride.clear();
            m_cfg.appearance().themeMode = isLightMode() ? giri::shell::ThemeMode::Dark : giri::shell::ThemeMode::Light;
            (void)m_store.save(m_cfg, m_dockModel);
            applyShellTheme();
            rebuildDockWidgets();
            refreshQuickSettingsState();
        });
        togglesRow->addWidget(m_qsDndBtn);
        togglesRow->addWidget(m_qsThemeBtn);
        lay->addLayout(togglesRow);

        auto* btnNight = new QPushButton(QStringLiteral("Night Light"), &m_quickSettings);
        const QString nlBin = QStandardPaths::findExecutable(QStringLiteral("giri-nightlight-native"));
        btnNight->setEnabled(!nlBin.isEmpty());
        if (nlBin.isEmpty()) {
            btnNight->setText(QStringLiteral("Night Light (Unavailable)"));
        }
        connect(btnNight, &QPushButton::clicked, this, [this, nlBin]() {
            if (!nlBin.isEmpty()) {
                m_overlays.closeAll();
                (void)QProcess::startDetached(nlBin, {});
            }
        });
        lay->addWidget(btnNight);

        auto* btnLock = new QPushButton(QStringLiteral("Lock Session (PAM)"), &m_quickSettings);
        connect(btnLock, &QPushButton::clicked, this, [this]() { engageLock(); });
        lay->addWidget(btnLock);

        auto* btnSettings = new QPushButton(QStringLiteral("Open Giri Settings"), &m_quickSettings);
        connect(btnSettings, &QPushButton::clicked, this, [this]() {
            m_overlays.closeAll();
            launchSpecList(resolveLaunchSpecs("giri-control"), QStringLiteral("Giri Settings"));
        });
        lay->addWidget(btnSettings);

        lay->addStretch(1);
        auto* compLbl = new QLabel(honestCompositorBadge(), &m_quickSettings);
        compLbl->setStyleSheet(QStringLiteral("font-size: 11px; color: #38bdf8;"));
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
        if (m_qsVolPctLabel) {
            m_qsVolPctLabel->setText(audOk ? (aud.muted ? QStringLiteral("Muted") : QStringLiteral("%1%").arg(aud.volume_pct))
                                           : QStringLiteral("N/A"));
        }
        if (m_qsMuteBtn) {
            m_qsMuteBtn->setEnabled(audOk);
            m_qsMuteBtn->setText(audOk && aud.muted ? QStringLiteral("Unmute") : QStringLiteral("Mute"));
        }
        giri_sys_backlight_t bl{};
        const bool blOk = (giri_sys_query_backlight(nullptr, &bl) == GIRI_SYS_OK && bl.available);
        const bool x11Ok = QGuiApplication::platformName().contains(QStringLiteral("xcb"), Qt::CaseInsensitive);
        if (m_qsBrightSlider && m_qsBrightLabel) {
            m_qsBrightSlider->setEnabled(blOk || x11Ok);
            if (blOk) {
                m_qsBrightSlider->setValue(std::clamp(static_cast<int>(bl.percent), 30, 100));
                m_qsBrightLabel->setText(QStringLiteral("%1%").arg(bl.percent));
            } else if (x11Ok) {
                m_qsBrightLabel->setText(QStringLiteral("%1% (Software / XRandR)").arg(m_qsBrightSlider->value()));
            } else {
                m_qsBrightLabel->setText(QStringLiteral("Unavailable"));
            }
        }
        if (m_qsDndBtn) {
            const DunstSnapshot ds = m_verifyMode ? DunstSnapshot{} : queryDunstSnapshot();
            m_qsDndBtn->setEnabled(ds.daemonRunning);
            if (!ds.cliAvailable) {
                m_qsDndBtn->setText(QStringLiteral("DND: N/A"));
            } else if (!ds.daemonRunning) {
                m_qsDndBtn->setText(QStringLiteral("DND: Offline"));
            } else {
                m_qsDndBtn->setText(ds.paused ? QStringLiteral("DND: On") : QStringLiteral("DND: Off"));
            }
        }
    }

    void setupNotificationsPanel() {
        const QRect g = primaryGeom();
        m_notifPanel.setWindowTitle(QStringLiteral("Giri Notifications"));
        m_notifPanel.setEscapeCallback([this]() { m_overlays.closeAll(); });
        m_notifPanel.setGeometry(g.x() + g.width() - 396, g.y() + kTopbarHeight + 8, 380, 420);
        auto* lay = new QVBoxLayout(&m_notifPanel);
        lay->setContentsMargins(18, 16, 18, 16);
        lay->setSpacing(10);

        auto* header = new QHBoxLayout;
        auto* title = new QLabel(QStringLiteral("Notifications"), &m_notifPanel);
        title->setStyleSheet(QStringLiteral("font-size: 16px; font-weight: 700;"));
        header->addWidget(title);
        header->addStretch(1);
        m_notifClearBtn = new QPushButton(QStringLiteral("Clear All"), &m_notifPanel);
        connect(m_notifClearBtn, &QPushButton::clicked, this, [this]() {
            const QString dunstctl = QStandardPaths::findExecutable(QStringLiteral("dunstctl"));
            if (!dunstctl.isEmpty()) {
                QProcess p;
                p.start(dunstctl, {QStringLiteral("history-clear")});
                (void)p.waitForFinished(350);
                refreshNotificationsPanel();
                refreshTelemetry();
            }
        });
        header->addWidget(m_notifClearBtn);
        lay->addLayout(header);

        m_notifStatusLabel = new QLabel(&m_notifPanel);
        m_notifStatusLabel->setStyleSheet(QStringLiteral("font-size: 12px;"));
        m_notifStatusLabel->setWordWrap(true);
        lay->addWidget(m_notifStatusLabel);

        m_notifList = new QListWidget(&m_notifPanel);
        m_notifList->setWordWrap(true);
        lay->addWidget(m_notifList, 1);

        auto* btns = new QHBoxLayout;
        m_notifPopBtn = new QPushButton(QStringLiteral("Pop Last"), &m_notifPanel);
        connect(m_notifPopBtn, &QPushButton::clicked, this, []() {
            const QString dunstctl = QStandardPaths::findExecutable(QStringLiteral("dunstctl"));
            if (!dunstctl.isEmpty()) {
                (void)QProcess::startDetached(dunstctl, {QStringLiteral("history-pop")});
            }
        });
        m_notifDndBtn = new QPushButton(QStringLiteral("Do Not Disturb"), &m_notifPanel);
        connect(m_notifDndBtn, &QPushButton::clicked, this, [this]() {
            const QString dunstctl = QStandardPaths::findExecutable(QStringLiteral("dunstctl"));
            if (!dunstctl.isEmpty()) {
                QProcess p;
                p.start(dunstctl, {QStringLiteral("set-paused"), QStringLiteral("toggle")});
                (void)p.waitForFinished(350);
                refreshNotificationsPanel();
            }
        });
        btns->addWidget(m_notifPopBtn);
        btns->addWidget(m_notifDndBtn);
        lay->addLayout(btns);
        refreshNotificationsPanel();
    }

    void refreshNotificationsPanel() {
        if (!m_notifList || !m_notifStatusLabel) {
            return;
        }
        m_notifList->clear();
        const DunstSnapshot snap = m_verifyMode ? DunstSnapshot{} : queryDunstSnapshot();
        if (!snap.cliAvailable) {
            m_notifStatusLabel->setText(QStringLiteral("Dunst (dunstctl) is not installed in this environment."));
        } else if (!snap.daemonRunning) {
            m_notifStatusLabel->setText(QStringLiteral("Dunst daemon is not currently running."));
        } else {
            m_notifStatusLabel->setText(
                QStringLiteral("%1  •  %2 waiting")
                    .arg(snap.paused ? QStringLiteral("Do Not Disturb active") : QStringLiteral("Delivering notifications"))
                    .arg(snap.waitingCount));
        }
        if (m_notifClearBtn) m_notifClearBtn->setEnabled(snap.daemonRunning);
        if (m_notifPopBtn) m_notifPopBtn->setEnabled(snap.daemonRunning);
        if (m_notifDndBtn) {
            m_notifDndBtn->setEnabled(snap.daemonRunning);
            m_notifDndBtn->setText(snap.paused ? QStringLiteral("Resume Alerts") : QStringLiteral("Do Not Disturb"));
        }
        if (snap.history.empty()) {
            auto* emp = new QListWidgetItem(snap.daemonRunning
                ? QStringLiteral("You're all caught up — no notification history yet.")
                : QStringLiteral("No live notification history available."));
            emp->setFlags(Qt::NoItemFlags);
            m_notifList->addItem(emp);
            return;
        }
        for (const auto& it : snap.history) {
            const QString header = it.appName.isEmpty() ? it.summary : (it.appName + QStringLiteral("  •  ") + it.summary);
            const QString text = it.body.isEmpty() ? header : (header + QLatin1Char('\n') + it.body);
            auto* row = new QListWidgetItem(text);
            row->setFlags(Qt::ItemIsEnabled);
            m_notifList->addItem(row);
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

        m_sessionPowerBtn = new QPushButton(QStringLiteral("Shut Down"), &m_sessionDialog);
        connect(m_sessionPowerBtn, &QPushButton::clicked, this, []() {
            (void)QProcess::startDetached(QStringLiteral("systemctl"), {QStringLiteral("poweroff")});
        });
        lay->addWidget(m_sessionPowerBtn);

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
        const bool showNotif = !m_verifyMode && next == giri::shell::OverlayState::Notifications;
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
        } else if (showNotif) {
            refreshNotificationsPanel();
            applyX11OverlayHints(m_notifPanel);
        } else if (showSess) {
            applyX11OverlayHints(m_sessionDialog);
        }

        m_launcher.setVisible(showLaunch);
        m_quickSettings.setVisible(showQs);
        m_notifPanel.setVisible(showNotif);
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
        } else if (showNotif) {
            applyX11OverlayHints(m_notifPanel);
            m_notifPanel.raise();
            m_notifPanel.activateWindow();
            rebindOverlaySurface(m_notifPanel, giri::shell::OverlayState::Notifications, false);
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
        const QSize rootSz = queryX11RootSize();
        const int rootW = rootSz.width() > 0 ? rootSz.width() : g.right() + 1;
        const int rootH = rootSz.height() > 0 ? rootSz.height() : g.bottom() + 1;
        const auto topSpec = giri::shell::DockModel::computeStrutPartial(
            rootW, rootH, g.x(), g.y(), g.width(), g.height(),
            kTopbarHeight, 0, true, false);
        const bool dockHidden = m_cfg.desktop().dockAutoHide;
        m_dock.setVisible(!dockHidden);
        const auto dockSpec = giri::shell::DockModel::computeStrutPartial(
            rootW, rootH, g.x(), g.y(), g.width(), g.height(),
            m_dock.height(), 14, false, dockHidden);
        applyX11StrutHints(m_topbar, topSpec);
        applyX11StrutHints(m_dock, dockSpec);
    }

    void syncLayoutToScreen() {
        const QRect g = primaryGeom();
        m_desktop.setGeometry(g);
        m_desktop.lower();
        m_topbar.setGeometry(g.x(), g.y(), g.width(), kTopbarHeight);
        layoutTopbarZones();
        rebuildDockWidgets();

        const int lw = std::min(640, g.width() - 32);
        const int lh = std::min(460, g.height() - 130);
        m_launcherBaseSize = QSize(lw, lh);
        m_launcher.setGeometry(g.x() + (g.width() - lw) / 2, g.y() + g.height() - lh - 90, lw, lh);
        m_quickSettings.setGeometry(g.x() + g.width() - 376, g.y() + kTopbarHeight + 8, 360, 444);
        m_notifPanel.setGeometry(g.x() + g.width() - 396, g.y() + kTopbarHeight + 8, 380, 420);
        m_sessionDialog.setGeometry(g.x() + (g.width() - 360) / 2, g.y() + (g.height() - 356) / 2, 360, 356);
        applyPanelStruts();
    }

    void refreshClock() {
        const auto& tb = m_topbarModel.config();
        giri::shell::TopbarConfig eff = tb;
        eff.clock24h = m_cfg.desktop().clock24h && tb.clock24h;
        eff.showSeconds = m_cfg.desktop().showSeconds || tb.showSeconds;
        eff.dateFormat = giri::shell::TopbarModel::sanitizeDateFormat(tb.dateFormat);

        QDateTime now = QDateTime::currentDateTime();
        if (!tb.timezone.empty()) {
            const QTimeZone tz(QByteArray::fromStdString(tb.timezone));
            if (tz.isValid()) {
                now = now.toTimeZone(tz);
            }
        }
        const QDate d = now.date();
        const QTime t = now.time();
        const giri::shell::ClockSnapshot snap{
            d.year(), d.month(), d.day(),
            t.hour(), t.minute(), t.second()
        };
        if (m_clockLabel) {
            const QString txt = QString::fromStdString(giri::shell::TopbarModel::formatClockDisplay(snap, eff));
            if (m_clockLabel->text() != txt) {
                m_clockLabel->setText(txt);
                layoutTopbarZones();
            }
            m_clockLabel->setToolTip(QStringLiteral("Time zone: %1").arg(QString::fromUtf8(now.timeZone().id())));
            m_clockLabel->update();
        }
    }

    struct TelemetrySnapshot {
        giri_sys_resources_t res{};
        bool resOk{false};
        giri_sys_network_t net{};
        bool netOk{false};
        giri_sys_audio_t aud{};
        bool audOk{false};
        int unread{0};
        giri_sys_battery_t bat{};
        bool batOk{false};
        giri_sys_bluetooth_t bt{};
        bool btOk{false};
        giri_sys_backlight_t bl{};
        bool blOk{false};
        giri_sys_mic_t mic{};
        bool micOk{false};
        giri_sys_recording_t rec{};
        bool recOk{false};
    };

    void applyTelemetrySnapshot(const TelemetrySnapshot& s) {
        const bool light = isLightMode();
        if (m_netBtn) {
            if (s.netOk && s.net.available) {
                const bool online = s.net.connected;
                const bool connecting = (!online && s.net.connecting);
                const QString icName = online ? QStringLiteral("net-online.png") : QStringLiteral("net-offline.png");
                const QString kind = online ? QStringLiteral("net-online") : QStringLiteral("net-offline");
                const QString desc = online
                    ? QStringLiteral("Network: Connected")
                    : (connecting ? QStringLiteral("Network: Connecting... (acquiring DHCP lease)") : QStringLiteral("Network: Disconnected"));
                m_netBtn->setIcon(themedTopbarIcon(icName, kind, light));
                m_netBtn->setToolTip(desc);
                m_netBtn->setAccessibleName(desc);
            } else {
                m_netBtn->setIcon(themedTopbarIcon(QStringLiteral("net-na.png"), QStringLiteral("net-na"), light));
                m_netBtn->setToolTip(QStringLiteral("Network: Unavailable"));
                m_netBtn->setAccessibleName(QStringLiteral("Network: Unavailable"));
            }
        }
        if (m_audioBtn) {
            if (s.audOk && s.aud.available) {
                const QString icName = s.aud.muted ? QStringLiteral("vol-muted.png") :
                                       (s.aud.volume_pct <= 40U ? QStringLiteral("vol-low.png") : QStringLiteral("vol-high.png"));
                const QString kind = s.aud.muted ? QStringLiteral("vol-muted") :
                                     (s.aud.volume_pct <= 40U ? QStringLiteral("vol-low") : QStringLiteral("vol-high"));
                const QString desc = s.aud.muted
                    ? QStringLiteral("Audio: Muted (Click to unmute)")
                    : QStringLiteral("Audio: %1% (Click to mute)").arg(s.aud.volume_pct);
                m_audioBtn->setText(QString());
                m_audioBtn->setIcon(themedTopbarIcon(icName, kind, light));
                m_audioBtn->setToolTip(desc);
                m_audioBtn->setAccessibleName(desc);
            } else {
                m_audioBtn->setText(QString());
                m_audioBtn->setIcon(themedTopbarIcon(QStringLiteral("vol-na.png"), QStringLiteral("vol-na"), light));
                m_audioBtn->setToolTip(QStringLiteral("Audio: Unavailable"));
                m_audioBtn->setAccessibleName(QStringLiteral("Audio: Unavailable"));
            }
        }
        if (m_bellBtn) {
            m_bellBtn->setIcon(themedTopbarIcon(s.unread > 0 ? QStringLiteral("bell-unread.png") : QStringLiteral("bell.png"),
                                                s.unread > 0 ? QStringLiteral("bell-unread") : QStringLiteral("bell"), light));
            const QString desc = s.unread > 0
                ? QStringLiteral("Notifications: %1 waiting (Dunst)").arg(s.unread)
                : QStringLiteral("Notifications (Dunst)");
            m_bellBtn->setToolTip(desc);
            m_bellBtn->setAccessibleName(desc);
        }
        if (m_tbNotifLeftBtn) {
            m_tbNotifLeftBtn->setIcon(themedTopbarIcon(s.unread > 0 ? QStringLiteral("bell-unread.png") : QStringLiteral("bell.png"),
                                                       s.unread > 0 ? QStringLiteral("bell-unread") : QStringLiteral("bell"), light, 14));
        }
        if (s.batOk && s.bat.available && s.bat.present) {
            m_batteryLabel->setText(QStringLiteral("%1%").arg(s.bat.percent));
            m_batteryLabel->show();
        } else {
            m_batteryLabel->hide();
        }
        if (m_btBtn) {
            m_btBtn->setVisible(m_topbarModel.config().showBluetoothIndicator);
            if (s.btOk && s.bt.available) {
                const QString kind = s.bt.powered ? QStringLiteral("bt-on") : QStringLiteral("bt-off");
                m_btBtn->setIcon(themedTopbarIcon(kind + QStringLiteral(".png"), kind, light, 14));
                m_btBtn->setToolTip(s.bt.powered
                    ? QStringLiteral("Bluetooth: On (%1 connected)").arg(s.bt.connected_count)
                    : QStringLiteral("Bluetooth: Off"));
            } else {
                m_btBtn->setIcon(themedTopbarIcon(QStringLiteral("bt-na.png"), QStringLiteral("bt-na"), light, 14));
                m_btBtn->setToolTip(QStringLiteral("Bluetooth: Unavailable"));
            }
        }
        if (m_brightBtn) {
            m_brightBtn->setVisible(m_topbarModel.config().showBrightnessIndicator);
            if (s.blOk && s.bl.available) {
                m_brightBtn->setToolTip(QStringLiteral("Brightness: %1% (%2)").arg(s.bl.percent).arg(QString::fromUtf8(s.bl.controller)));
            } else {
                m_brightBtn->setToolTip(QStringLiteral("Brightness: Software / XRandR"));
            }
        }
        if (m_micBtn) {
            m_micBtn->setVisible(m_topbarModel.config().showMicIndicator);
            if (s.micOk && s.mic.available) {
                const QString kind = s.mic.muted ? QStringLiteral("mic-muted") : QStringLiteral("mic-on");
                m_micBtn->setIcon(themedTopbarIcon(kind + QStringLiteral(".png"), kind, light, 14));
                m_micBtn->setToolTip(s.mic.muted
                    ? QStringLiteral("Microphone: Muted (Click to unmute)")
                    : QStringLiteral("Microphone: Active %1% (Click to mute)").arg(s.mic.volume_pct));
            } else {
                m_micBtn->setIcon(themedTopbarIcon(QStringLiteral("mic-na.png"), QStringLiteral("mic-na"), light, 14));
                m_micBtn->setToolTip(QStringLiteral("Microphone: Unavailable"));
            }
        }
        if (m_recBtn) {
            const bool active = m_topbarModel.config().showRecordingIndicator && s.recOk && s.rec.active;
            m_recBtn->setVisible(active);
            if (active) {
                m_recBtn->setToolTip(QStringLiteral("Recording active (%1, PID %2) — click to stop")
                                         .arg(QString::fromUtf8(s.rec.app_name)).arg(s.rec.pid));
            }
        }
        layoutTopbarZones();
    }

    // Run blocking D-Bus/PulseAudio/Dunst queries off the Qt UI thread so slow/absent
    // services (e.g. QEMU TCG or missing BlueZ/PipeWire) NEVER block shell startup.
    void refreshTelemetry() {
        if (m_verifyMode || m_shuttingDown.load()) {
            return;
        }
        if (m_telemInFlight.exchange(true)) {
            return;
        }
        if (m_telemWorker.joinable()) {
            m_telemWorker.join();
        }
        const bool queryBt = m_topbarModel.config().showBluetoothIndicator;
        const bool queryMic = m_topbarModel.config().showMicIndicator;
        const bool queryBl = m_topbarModel.config().showBrightnessIndicator;
        const bool queryRec = m_topbarModel.config().showRecordingIndicator;
        m_telemWorker = std::thread([this, queryBt, queryMic, queryBl, queryRec]() {
            TelemetrySnapshot s;
            s.resOk = (giri_sys_query_resources(nullptr, &m_cpuSample, &s.res) == GIRI_SYS_OK);
            s.netOk = (giri_sys_query_network(&s.net) == GIRI_SYS_OK);
            s.audOk = (giri_sys_query_audio(&s.aud) == GIRI_SYS_OK);
            s.unread = queryUnreadNotificationCount();
            s.batOk = (giri_sys_query_battery(nullptr, &s.bat) == GIRI_SYS_OK);
            if (queryBt) s.btOk = (giri_sys_query_bluetooth(&s.bt) == GIRI_SYS_OK);
            if (queryBl) s.blOk = (giri_sys_query_backlight(nullptr, &s.bl) == GIRI_SYS_OK);
            if (queryMic) s.micOk = (giri_sys_query_mic(&s.mic) == GIRI_SYS_OK);
            if (queryRec) s.recOk = (giri_sys_query_recording_state(nullptr, &s.rec) == GIRI_SYS_OK);
            if (!m_shuttingDown.load()) {
                QMetaObject::invokeMethod(this, [this, s]() {
                    m_telemInFlight.store(false);
                    if (!m_shuttingDown.load()) {
                        applyTelemetrySnapshot(s);
                    }
                }, Qt::QueuedConnection);
            } else {
                m_telemInFlight.store(false);
            }
        });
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
        QString activeTitle = QStringLiteral("Desktop");
        for (std::size_t i = 0; i < count; ++i) {
            if (shouldExcludeOwnWindow(buf[i])) {
                continue;
            }
            filtered.push_back(buf[i]);
            if (buf[i].active) {
                const QString t = QString::fromUtf8(buf[i].title).trimmed();
                const QString cls = QString::fromUtf8(buf[i].wm_class).trimmed();
                const QString best = !t.isEmpty() ? t : cls;
                if (!best.isEmpty()) {
                    activeTitle = best.left(34);
                }
            }
            sig += QStringLiteral("%1:%2:%3:%4;")
                       .arg(buf[i].wid)
                       .arg(buf[i].active ? 1 : 0)
                       .arg(buf[i].minimized ? 1 : 0)
                       .arg(QString::fromUtf8(buf[i].wm_class));
        }
        if (m_activeAppLabel && m_activeAppLabel->text() != activeTitle) {
            m_activeAppLabel->setText(activeTitle);
            m_activeAppLabel->update();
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
    bool m_shellReady{false};
    std::atomic<bool> m_telemInFlight{false};
    std::atomic<bool> m_shuttingDown{false};
    std::thread m_telemWorker;
    QString m_themeOverride;
    giri::shell::PersonalizationConfig m_cfg;
    giri::shell::DockModel m_dockModel;
    giri::shell::TopbarModel m_topbarModel;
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
    QPushButton* m_launcherPowerBtn{nullptr};
    std::vector<QPushButton*> m_catButtons;
    RoundedGlassWindow m_quickSettings;
    QLabel* m_qsStatusLabel{nullptr};
    QSlider* m_qsVolSlider{nullptr};
    QLabel* m_qsVolPctLabel{nullptr};
    QPushButton* m_qsMuteBtn{nullptr};
    QSlider* m_qsBrightSlider{nullptr};
    QLabel* m_qsBrightLabel{nullptr};
    QPushButton* m_qsDndBtn{nullptr};
    QPushButton* m_qsThemeBtn{nullptr};
    RoundedGlassWindow m_notifPanel;
    QLabel* m_notifStatusLabel{nullptr};
    QListWidget* m_notifList{nullptr};
    QPushButton* m_notifPopBtn{nullptr};
    QPushButton* m_notifClearBtn{nullptr};
    QPushButton* m_notifDndBtn{nullptr};
    RoundedGlassWindow m_sessionDialog;
    QPushButton* m_sessionPowerBtn{nullptr};

    QLabel* m_activeAppLabel{nullptr};
    QWidget* m_tbLeft{nullptr};
    QHBoxLayout* m_tbLeftLayout{nullptr};
    QWidget* m_tbPinsWrap{nullptr};
    QHBoxLayout* m_tbPinsLayout{nullptr};
    QPushButton* m_tbSearchBtn{nullptr};
    QPushButton* m_tbNotifLeftBtn{nullptr};
    QWidget* m_tbCenter{nullptr};
    QHBoxLayout* m_tbCenterLayout{nullptr};
    QWidget* m_tbRight{nullptr};
    QHBoxLayout* m_tbRightLayout{nullptr};
    QPushButton* m_recBtn{nullptr};
    QPushButton* m_btBtn{nullptr};
    QPushButton* m_brightBtn{nullptr};
    QPushButton* m_micBtn{nullptr};
    QLabel* m_clockLabel{nullptr};
    QPushButton* m_netBtn{nullptr};
    QPushButton* m_audioBtn{nullptr};
    QPushButton* m_bellBtn{nullptr};
    QPushButton* m_qsBtn{nullptr};
    QPushButton* m_pwrBtn{nullptr};
    QLabel* m_batteryLabel{nullptr};
    QFileSystemWatcher m_configWatcher;
    QTimer m_configReloadTimer;
    QTimer m_clockTimer;
    QTimer m_telemetryTimer;
    QTimer m_wmTimer;
    QTimer m_launcherSyncTimer;
    QSize m_launcherBaseSize{640, 460};
};

}  // namespace

int main(int argc, char* argv[]) {
    bool verify = false;
    int previewTopbarW = 0;
    QString previewTopbarOut;
    QString showOverlayArg;
    QString themeArg;
    for (int i = 1; i < argc; ++i) {
        const std::string arg(argv[i]);
        if (arg == "--verify") {
            verify = true;
            if (std::getenv("QT_QPA_PLATFORM") == nullptr) {
                qputenv("QT_QPA_PLATFORM", QByteArrayLiteral("offscreen"));
            }
        } else if (arg == "--preview-topbar" && i + 2 < argc) {
            verify = true;
            const char* rawW = argv[++i];
            errno = 0;
            char* endp = nullptr;
            const long v = std::strtol(rawW, &endp, 10);
            if (errno == 0 && endp != rawW && *endp == '\0' && v >= 320 && v <= 7680) {
                previewTopbarW = static_cast<int>(v);
            }
            previewTopbarOut = QString::fromLocal8Bit(argv[++i]);
            if (std::getenv("QT_QPA_PLATFORM") == nullptr) {
                qputenv("QT_QPA_PLATFORM", QByteArrayLiteral("offscreen"));
            }
        } else if (arg == "--open-overlay" && i + 1 < argc) {
            showOverlayArg = QString::fromLocal8Bit(argv[++i]);
        } else if (arg == "--theme" && i + 1 < argc) {
            themeArg = QString::fromLocal8Bit(argv[++i]);
        }
    }

    QApplication app(argc, argv);
    if (!verify) {
        giri::glass::GlassThemeManager::instance().refreshEnvironment(nullptr, true);
    }

    int rc = 0;
    {
        GiriSpaceNative shell(verify, themeArg);
        if (previewTopbarW > 0 && !previewTopbarOut.isEmpty()) {
            rc = shell.renderTopbarPreview(previewTopbarW, previewTopbarOut) ? 0 : 1;
        } else if (verify) {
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
            } else if (showOverlayArg == QStringLiteral("notifications")) {
                QTimer::singleShot(150, &shell, [&shell]() { shell.showOverlayForPreview(giri::shell::OverlayState::Notifications); });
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
