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

#include <QAction>
#include <QApplication>
#include <QCalendarWidget>
#include <QComboBox>
#include <QColor>
#include <QCursor>
#include <QDateTime>
#include <QLocale>
#include "girishell/GiriLocale.hpp"
#include <QDesktopServices>
#include <QDir>
#include <QDrag>
#include <QDragEnterEvent>
#include <QDragLeaveEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QElapsedTimer>
#include <QEnterEvent>
#include <QEvent>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QGridLayout>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QIcon>
#include <QImage>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QListWidgetItem>
#include <QMap>
#include <QMenu>
#include <QMessageBox>
#include <QMetaObject>
#include <QMimeData>
#include <QMouseEvent>
#include <QPaintEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QPixmap>
#include <QPoint>
#include <QPointer>
#include <QPolygonF>
#include <QProcess>
#include <QProgressBar>
#include <QPushButton>
#include <QRegion>
#include <QResizeEvent>
#include <QSaveFile>
#include <QRubberBand>
#include <QScreen>
#include <QScrollArea>
#include <QSet>
#include <QShowEvent>
#include <QSlider>
#include <QStandardPaths>
#include <QStringList>
#include <QStyle>
#include <QTimeZone>
#include <QTimer>
#include <QToolButton>
#include <QUrl>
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

#include "giriglass/GlassIcons.hpp"
#include "giriglass/GlassThemeManager.hpp"
#include "girishell/AppDiscovery.hpp"
#include "girishell/ConfigStore.hpp"
#include "girishell/DockModel.hpp"
#include "girishell/FileOpsModel.hpp"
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
    if (!proc.waitForFinished(350)) {
        proc.kill();
        (void)proc.waitForFinished(100);
        return {};
    }
    if (proc.exitStatus() != QProcess::NormalExit || proc.exitCode() != 0) {
        return {};
    }
    ok = true;
    return QString::fromUtf8(proc.readAllStandardOutput()).trimmed();
}

int queryUnreadNotificationCount() {
    auto readCount = [](const QString& kind) -> int {
        bool ok = false;
        const QString out = queryDunstOutput({QStringLiteral("count"), kind}, ok);
        if (!ok) return 0;
        bool numOk = false;
        const int n = out.toInt(&numOk);
        return (numOk && n > 0) ? n : 0;
    };
    return readCount(QStringLiteral("waiting")) + readCount(QStringLiteral("displayed"));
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

QPixmap renderGiriStorePixmap(int size) {
    QPixmap pm(size, size);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    const qreal s = static_cast<qreal>(size);
    QLinearGradient bg(0, 0, s, s);
    bg.setColorAt(0.0, QColor(14, 165, 233));
    bg.setColorAt(1.0, QColor(37, 99, 235));
    p.setPen(Qt::NoPen);
    p.setBrush(bg);
    p.drawRoundedRect(QRectF(s * 0.06, s * 0.06, s * 0.88, s * 0.88), s * 0.22, s * 0.22);
    p.setBrush(QColor(255, 255, 255, 238));
    p.drawRoundedRect(QRectF(s * 0.23, s * 0.36, s * 0.54, s * 0.44), s * 0.09, s * 0.09);
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(QColor(255, 255, 255, 242), std::max(1.4, s * 0.078), Qt::SolidLine, Qt::RoundCap));
    p.drawArc(QRectF(s * 0.33, s * 0.19, s * 0.34, s * 0.30), 0, 180 * 16);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(37, 99, 235));
    p.drawRoundedRect(QRectF(s * 0.38, s * 0.52, s * 0.24, s * 0.08), s * 0.03, s * 0.03);
    p.drawRoundedRect(QRectF(s * 0.46, s * 0.44, s * 0.08, s * 0.24), s * 0.03, s * 0.03);
    return pm;
}

QString iconFileForPinId(const std::string& appId) {
    if (appId == "giri-files") return QStringLiteral("files.png");
    if (appId == "giri-terminal") return QStringLiteral("terminal.png");
    if (appId == "giri-editor") return QStringLiteral("editor.png");
    if (appId == "giri-images") return QStringLiteral("images.png");
    if (appId == "giri-monitor") return QStringLiteral("monitor.png");
    if (appId == "giri-control") return QStringLiteral("settings.png");
    if (appId == "giri-store") return QStringLiteral("store.png");
    if (appId == "giri-osk") return QStringLiteral("keyboard.png");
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
    if (appId == "giri-store") {
        return {{QStringLiteral("giri-store-native"), {}}};
    }
    if (appId == "giri-osk") {
        return {{QStringLiteral("giri-osk-native"), {}}};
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
           title == "Giri Control Center" ||
           title == "Giri Network" ||
           title == "Giri Quick Settings" ||
           title == "Giri Calendar" ||
           title == "Giri Notifications" ||
           title == "Session Actions" ||
           title == "Giri Horizon — Desktop Environment" ||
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
    // Explicitly deny maximize, fullscreen, and resize on Dock/Topbar panels (prevents Alt+F10 maximizing the Dock)
    const char* allowed[] = {"_NET_WM_ACTION_CHANGE_DESKTOP"};
    xcbSetAtomListProp(conn, win, "_NET_WM_ALLOWED_ACTIONS", allowed, 1U);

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
    const char* allowed[] = {"_NET_WM_ACTION_CLOSE"};
    xcbSetAtomListProp(conn, win, "_NET_WM_ALLOWED_ACTIONS", allowed, 1U);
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
    // Both GLX and Picom XRender composite genuine 32-bit per-pixel ARGB translucency.
    // Hardware Dual-Kawase blur is still honestly reported only when GLX tier != SolidFallback.
    return mgr.compositorActive() && mgr.x11ScreenHasDepth32();
}

QString honestCompositorBadge() {
    if (!giri::glass::GlassThemeManager::hasInstance()) {
        return QStringLiteral("Solid Surface");
    }
    const auto& mgr = giri::glass::GlassThemeManager::instance();
    if (!mgr.compositorActive()) {
        return QStringLiteral("Solid Surface");
    }
    if (mgr.compositorBackend() == giri::glass::CompositorBackend::Glx &&
        mgr.effectiveTier() != giri::glass::GlassRenderTier::SolidFallback) {
        return QStringLiteral("Frosted Glass Active");
    }
    if (mgr.compositorBackend() == giri::glass::CompositorBackend::XRender) {
        return QStringLiteral("Translucent Glass");
    }
    return QStringLiteral("Compositor Active");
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

    void setForceClipMask(bool enable) {
        m_forceClipMask = enable;
        updateRoundedMask();
    }

    void setEscapeCallback(std::function<void()> cb) {
        m_onEscape = std::move(cb);
    }

    void setDeactivateCallback(std::function<void()> cb) {
        m_onDeactivate = std::move(cb);
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const bool allowAlpha = m_useArgb && m_fullAlpha < 255;
        const auto mode = m_light ? giri::glass::ThemeMode::Light : giri::glass::ThemeMode::Dark;
        const auto tier = giri::glass::GlassThemeManager::hasInstance()
            ? giri::glass::GlassThemeManager::instance().effectiveTier()
            : giri::glass::GlassRenderTier::SolidFallback;
        const auto tok = giri::glass::tokens::surfaceTokens(mode, giri::glass::GlassLevel::Level3_Elevated, tier);
        QColor baseRgb = tok.fill;
        if (allowAlpha) {
            p.setCompositionMode(QPainter::CompositionMode_Clear);
            p.fillRect(rect(), Qt::transparent);
            p.setCompositionMode(QPainter::CompositionMode_SourceOver);
        } else {
            baseRgb.setAlpha(255);
            p.fillRect(rect(), baseRgb);
        }

        const qreal rad = static_cast<qreal>(std::min({m_radius, width() / 2, height() / 2}));
        const QRectF outer(0.5, 0.5, static_cast<qreal>(width()) - 1.0, static_cast<qreal>(height()) - 1.0);
        int fillAlpha = 255;
        if (allowAlpha) {
            fillAlpha = std::clamp(m_fullAlpha, 148, 246);
        }
        QPainterPath path;
        path.addRoundedRect(outer, rad, rad);
        p.fillPath(path, QColor(baseRgb.red(), baseRgb.green(), baseRgb.blue(), fillAlpha));

        // Subtle top specular highlight for glass depth
        if (rad >= 6.0 && width() > 32 && allowAlpha) {
            const QColor spec = tok.specularTop.alpha() > 0
                ? tok.specularTop
                : (m_light ? QColor(255, 255, 255, 165)
                           : QColor(186, 230, 255, 62));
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
        m_shownTimer.restart();
        updateRoundedMask();
    }

    void changeEvent(QEvent* ev) override {
        QWidget::changeEvent(ev);
        if (ev->type() == QEvent::ActivationChange && !isActiveWindow() && m_onDeactivate && isVisible()) {
            if (m_shownTimer.isValid() && m_shownTimer.elapsed() < 120) {
                return;
            }
            if (const QWidget* pop = QApplication::activePopupWidget()) {
                if (pop == this || isAncestorOf(pop)) {
                    return;
                }
            }
            m_onDeactivate();
        }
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
        if (m_useArgb && !m_forceClipMask) {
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
    bool m_forceClipMask{false};
    bool m_light{false};
    QColor m_borderColor;
    std::function<void()> m_onEscape;
    std::function<void()> m_onDeactivate;
    QElapsedTimer m_shownTimer;
};

// Translucent RGBA Topbar container driven directly by GiriGlassKit tokens:
// keeps text/icons 100% opaque over real compositor blur with solid fallback.
class TopbarGlassWindow final : public QWidget {
public:
    explicit TopbarGlassWindow(QWidget* parent = nullptr, Qt::WindowFlags flags = {})
        : QWidget(parent, flags)
        , m_useArgb(compositorSupportsArgbGlass()) {
        setAttribute(Qt::WA_TranslucentBackground, m_useArgb);
        setAutoFillBackground(false);
        setGlassAppearance(false, 196);
    }

    void setGlassAppearance(bool light, int userAlphaHint) {
        m_light = light;
        m_useArgb = compositorSupportsArgbGlass();
        setAttribute(Qt::WA_TranslucentBackground, m_useArgb);
        const auto mode = light ? giri::glass::ThemeMode::Light : giri::glass::ThemeMode::Dark;
        const auto tier = giri::glass::GlassThemeManager::hasInstance()
            ? giri::glass::GlassThemeManager::instance().effectiveTier()
            : giri::glass::GlassRenderTier::SolidFallback;
        m_tier = tier;
        m_pal = giri::glass::tokens::paletteFor(mode);
        m_tokens = giri::glass::tokens::surfaceTokens(mode, giri::glass::GlassLevel::Level2_Standard, tier);
        // Honor user transparency slider within safe glass bounds while preserving WCAG contrast.
        if (m_useArgb && userAlphaHint < 255) {
            m_tokens.fill.setAlpha(std::clamp(userAlphaHint, 162, 238));
        } else {
            m_tokens.fill.setAlpha(255);
        }
        update();
    }

    const giri::glass::GlassSurfaceTokens& tokens() const noexcept { return m_tokens; }
    const giri::glass::GlassColorPalette& glassPalette() const noexcept { return m_pal; }
    void setOutsideClickCallback(std::function<void()> cb) { m_onOutsideClick = std::move(cb); }

protected:
    void mousePressEvent(QMouseEvent* ev) override {
        if (m_onOutsideClick) {
            m_onOutsideClick();
        }
        QWidget::mousePressEvent(ev);
    }

    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        if (m_useArgb && m_tokens.fill.alpha() < 255) {
            p.setCompositionMode(QPainter::CompositionMode_Clear);
            p.fillRect(rect(), Qt::transparent);
            p.setCompositionMode(QPainter::CompositionMode_SourceOver);
        }
        QColor fill = m_tokens.fill;
        if (!m_useArgb) {
            fill.setAlpha(255);
        }
        p.fillRect(rect(), fill);

        if (m_useArgb && fill.alpha() < 255) {
            p.setPen(m_light ? QColor(255, 255, 255, 160) : QColor(186, 230, 255, 45));
            p.drawLine(0, 0, width(), 0);
        }
        p.setPen(m_tokens.border);
        p.drawLine(0, height() - 1, width(), height() - 1);
    }

private:
    bool m_useArgb{false};
    bool m_light{false};
    giri::glass::GlassRenderTier m_tier{giri::glass::GlassRenderTier::SolidFallback};
    giri::glass::GlassColorPalette m_pal;
    giri::glass::GlassSurfaceTokens m_tokens;
    std::function<void()> m_onOutsideClick;
};

// Floating Dock pill accepting real XDND drags for pin reordering and
// Launcher-to-Dock pinning.
class DockGlassWindow final : public RoundedGlassWindow {
public:
    explicit DockGlassWindow(int radius, int fullAlpha, Qt::WindowFlags flags, QWidget* parent = nullptr)
        : RoundedGlassWindow(radius, fullAlpha, flags, parent) {
        setAcceptDrops(true);
    }

    void setReorderCallback(std::function<void(const QString&, int)> cb) {
        m_onReorderDrop = std::move(cb);
    }

    void setPinFromLauncherCallback(std::function<void(const QString&, int)> cb) {
        m_onLauncherPinDrop = std::move(cb);
    }

    void setFileDropCallback(std::function<void(const QStringList&, int)> cb) {
        m_onFileDrop = std::move(cb);
    }

    void setOutsideClickCallback(std::function<void()> cb) {
        m_onOutsideClick = std::move(cb);
    }

protected:
    void mousePressEvent(QMouseEvent* ev) override {
        if (ev->button() == Qt::LeftButton && m_onOutsideClick) {
            m_onOutsideClick();
        }
        RoundedGlassWindow::mousePressEvent(ev);
    }

    void dragEnterEvent(QDragEnterEvent* ev) override {
        const QMimeData* md = ev->mimeData();
        if (md && (md->hasFormat(QStringLiteral("application/x-giri-dock-pin")) ||
                   md->hasFormat(QStringLiteral("application/x-giri-desktop-id")) ||
                   md->hasUrls())) {
            ev->acceptProposedAction();
            return;
        }
        RoundedGlassWindow::dragEnterEvent(ev);
    }

    void dragMoveEvent(QDragMoveEvent* ev) override {
        const QMimeData* md = ev->mimeData();
        if (md && (md->hasFormat(QStringLiteral("application/x-giri-dock-pin")) ||
                   md->hasFormat(QStringLiteral("application/x-giri-desktop-id")) ||
                   md->hasUrls())) {
            m_insertIndicatorX = static_cast<int>(ev->position().x());
            update();
            ev->acceptProposedAction();
            return;
        }
        RoundedGlassWindow::dragMoveEvent(ev);
    }

    void dragLeaveEvent(QDragLeaveEvent* ev) override {
        m_insertIndicatorX = -1;
        update();
        RoundedGlassWindow::dragLeaveEvent(ev);
    }

    void paintEvent(QPaintEvent* ev) override {
        RoundedGlassWindow::paintEvent(ev);
        if (m_insertIndicatorX >= 8 && m_insertIndicatorX <= width() - 8) {
            QPainter p(this);
            p.setPen(QPen(QColor(56, 189, 248, 220), 2.0));
            p.drawLine(m_insertIndicatorX, 10, m_insertIndicatorX, height() - 10);
        }
    }

    void dropEvent(QDropEvent* ev) override {
        m_insertIndicatorX = -1;
        update();
        const QMimeData* md = ev->mimeData();
        if (!md) {
            return;
        }
        if (md->hasFormat(QStringLiteral("application/x-giri-dock-pin")) && m_onReorderDrop) {
            const QString fromId = QString::fromUtf8(md->data(QStringLiteral("application/x-giri-dock-pin"))).trimmed();
            if (!fromId.isEmpty()) {
                m_onReorderDrop(fromId, static_cast<int>(ev->position().x()));
                ev->acceptProposedAction();
                return;
            }
        }
        if (md->hasFormat(QStringLiteral("application/x-giri-desktop-id")) && m_onLauncherPinDrop) {
            const QString appId = QString::fromUtf8(md->data(QStringLiteral("application/x-giri-desktop-id"))).trimmed();
            if (!appId.isEmpty()) {
                m_onLauncherPinDrop(appId, static_cast<int>(ev->position().x()));
                ev->acceptProposedAction();
                return;
            }
        }
        if (md->hasUrls() && m_onFileDrop) {
            QStringList paths;
            for (const QUrl& u : md->urls()) {
                if (u.isLocalFile()) {
                    paths.append(u.toLocalFile());
                }
            }
            if (!paths.isEmpty()) {
                m_onFileDrop(paths, static_cast<int>(ev->position().x()));
                ev->acceptProposedAction();
                return;
            }
        }
        RoundedGlassWindow::dropEvent(ev);
    }

private:
    int m_insertIndicatorX{-1};
    std::function<void(const QString&, int)> m_onReorderDrop;
    std::function<void(const QString&, int)> m_onLauncherPinDrop;
    std::function<void(const QStringList&, int)> m_onFileDrop;
    std::function<void()> m_onOutsideClick;
};

// Launcher QListWidget emitting real XDND payloads so apps can be dragged onto the Dock.
class LauncherListWidget final : public QListWidget {
public:
    explicit LauncherListWidget(QWidget* parent = nullptr) : QListWidget(parent) {
        setDragEnabled(true);
        setDragDropMode(QAbstractItemView::DragOnly);
        setAccessibleName(QStringLiteral("Applications List"));
    }

protected:
    void mousePressEvent(QMouseEvent* ev) override {
        if (ev->button() == Qt::LeftButton) {
            m_dragPressPos = ev->position().toPoint();
        }
        QListWidget::mousePressEvent(ev);
    }

    void startDrag(Qt::DropActions) override {
        QListWidgetItem* item = itemAt(m_dragPressPos);
        if (!item) {
            item = currentItem();
        }
        if (!item) {
            return;
        }
        const QString normId = item->data(Qt::UserRole + 1).toString().trimmed();
        if (normId.isEmpty()) {
            return;
        }
        auto* md = new QMimeData;
        md->setData(QStringLiteral("application/x-giri-desktop-id"), normId.toUtf8());
        const QString df = item->data(Qt::UserRole + 2).toString().trimmed();
        if (!df.isEmpty() && QFileInfo::exists(df)) {
            md->setUrls({QUrl::fromLocalFile(df)});
        }
        auto* drag = new QDrag(this);
        drag->setMimeData(md);
        const QPixmap pm = item->icon().pixmap(32, 32);
        if (!pm.isNull()) {
            drag->setPixmap(pm);
            drag->setHotSpot(QPoint(pm.width() / 2, pm.height() / 2));
        }
        (void)drag->exec(Qt::CopyAction);
    }

private:
    QPoint m_dragPressPos;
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
                   bool reducedMotion = false,
                   const QString& dragAppId = {},
                   bool isPinned = false)
        : QPushButton(parent)
        , m_icon(iconPx)
        , m_winState(winState)
        , m_winCount(winCount)
        , m_accent(accent)
        , m_available(available)
        , m_iconSizePx(std::clamp(iconSizePx, 22, 34))
        , m_light(lightMode)
        , m_reducedMotion(reducedMotion)
        , m_dragAppId(dragAppId)
        , m_isPinned(isPinned) {
        setFixedSize(48, 46);
        setCursor(Qt::PointingHandCursor);
        setToolTip(tooltip);
        setAccessibleName(tooltip);
        setContextMenuPolicy(Qt::CustomContextMenu);
        setFlat(true);
    }

    const QString& appId() const noexcept { return m_dragAppId; }
    bool isPinned() const noexcept { return m_isPinned; }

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

    void mousePressEvent(QMouseEvent* ev) override {
        if (ev->button() == Qt::LeftButton) {
            m_pressPos = ev->position().toPoint();
            m_dragging = false;
        }
        QPushButton::mousePressEvent(ev);
    }

    void mouseMoveEvent(QMouseEvent* ev) override {
        if (!m_dragAppId.isEmpty() && m_isPinned && (ev->buttons() & Qt::LeftButton) && !m_dragging) {
            if ((ev->position().toPoint() - m_pressPos).manhattanLength() >= QApplication::startDragDistance()) {
                m_dragging = true;
                auto* md = new QMimeData;
                md->setData(QStringLiteral("application/x-giri-dock-pin"), m_dragAppId.toUtf8());
                auto* drag = new QDrag(this);
                drag->setMimeData(md);
                if (!m_icon.isNull()) {
                    const QPixmap pm = m_icon.scaled(32, 32, Qt::KeepAspectRatio, Qt::SmoothTransformation);
                    drag->setPixmap(pm);
                    drag->setHotSpot(QPoint(pm.width() / 2, pm.height() / 2));
                }
                setDown(false);
                // Guard against UAF: DockGlassWindow::dropEvent may schedule rebuildDockWidgets(),
                // destroying this button before drag->exec() returns.
                QPointer<DockIconButton> guard(this);
                (void)drag->exec(Qt::MoveAction);
                if (guard) {
                    guard->m_dragging = false;
                }
                return;
            }
        }
        QPushButton::mouseMoveEvent(ev);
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
    QString m_dragAppId;
    bool m_isPinned{false};
    QPoint m_pressPos;
    bool m_dragging{false};
};

// Crisp vector icons painted on DesktopSurface for Trash, folders, and files
// when no icon theme match is available.
QPixmap renderDesktopGlyph(const QString& kind, int size, bool fullTrash = false) {
    QPixmap pm(size * 2, size * 2);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    const qreal s = static_cast<qreal>(pm.width());
    if (kind == QStringLiteral("trash")) {
        p.setPen(QPen(QColor(226, 238, 255, 235), 3.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(fullTrash ? QColor(56, 189, 248, 95) : QColor(30, 41, 59, 175));
        QPolygonF bin;
        bin << QPointF(s * 0.24, s * 0.30) << QPointF(s * 0.76, s * 0.30)
            << QPointF(s * 0.70, s * 0.86) << QPointF(s * 0.30, s * 0.86);
        p.drawPolygon(bin);
        p.drawLine(QPointF(s * 0.16, s * 0.24), QPointF(s * 0.84, s * 0.24));
        p.drawRoundedRect(QRectF(s * 0.38, s * 0.14, s * 0.24, s * 0.10), 4.0, 4.0);
        p.setPen(QPen(QColor(186, 230, 253, fullTrash ? 240 : 140), 2.5, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(s * 0.40, s * 0.42), QPointF(s * 0.42, s * 0.74));
        p.drawLine(QPointF(s * 0.50, s * 0.42), QPointF(s * 0.50, s * 0.74));
        p.drawLine(QPointF(s * 0.60, s * 0.42), QPointF(s * 0.58, s * 0.74));
    } else if (kind == QStringLiteral("folder")) {
        p.setPen(QPen(QColor(125, 211, 252, 230), 2.5));
        p.setBrush(QColor(37, 99, 235, 215));
        QPainterPath tab;
        tab.addRoundedRect(QRectF(s * 0.10, s * 0.22, s * 0.36, s * 0.22), 6.0, 6.0);
        p.drawPath(tab);
        p.setBrush(QColor(56, 189, 248, 225));
        p.drawRoundedRect(QRectF(s * 0.10, s * 0.32, s * 0.80, s * 0.52), 10.0, 10.0);
    } else {
        p.setPen(QPen(QColor(203, 213, 225, 220), 2.5));
        p.setBrush(QColor(30, 41, 59, 225));
        p.drawRoundedRect(QRectF(s * 0.20, s * 0.12, s * 0.60, s * 0.76), 8.0, 8.0);
        p.setPen(QPen(QColor(125, 211, 252, 210), 2.8, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(s * 0.32, s * 0.36), QPointF(s * 0.68, s * 0.36));
        p.drawLine(QPointF(s * 0.32, s * 0.52), QPointF(s * 0.68, s * 0.52));
        p.drawLine(QPointF(s * 0.32, s * 0.68), QPointF(s * 0.56, s * 0.68));
    }
    pm.setDevicePixelRatio(2.0);
    return pm;
}

class DesktopSurface final : public QWidget {
public:
    struct DesktopItem {
        QString key;
        QString label;
        QString path;
        bool isTrash{false};
        bool isDir{false};
        bool isDesktopFile{false};
        std::vector<std::string> execArgv;
        int col{0};
        int row{0};
        QPixmap icon;
    };

    explicit DesktopSurface(const QRect& geom) : QWidget(nullptr) {
        setWindowTitle(QStringLiteral("Giri Horizon — Desktop Environment"));
        setWindowFlags(Qt::Window | Qt::FramelessWindowHint | Qt::WindowStaysOnBottomHint);
        setAttribute(Qt::WA_X11NetWmWindowTypeDesktop, true);
        setFocusPolicy(Qt::ClickFocus);
        setAcceptDrops(true);
        setMouseTracking(true);
        setAccessibleName(QStringLiteral("Desktop Workspace"));
        setGeometry(geom);
        m_rubberBand = new QRubberBand(QRubberBand::Rectangle, this);
        m_refreshDebounce.setSingleShot(true);
        connect(&m_refreshDebounce, &QTimer::timeout, this, [this]() { reloadIcons(); });
        reloadWallpaper();
        reloadIcons();
        setupWatchers();
        setContextMenuPolicy(Qt::PreventContextMenu);
    }

    static QString trashKey() { return QStringLiteral("__giri_trash__"); }

    void setLightMode(bool light) {
        m_light = light;
        update();
    }

    void setOpenCallback(std::function<void(const DesktopItem&)> cb) { m_onOpen = std::move(cb); }
    void setTrashCallback(std::function<void(const QStringList&)> cb) { m_onTrash = std::move(cb); }
    void setRenameCallback(std::function<void(const DesktopItem&)> cb) { m_onRename = std::move(cb); }
    void setRefreshCallback(std::function<void()> cb) { m_onRefresh = std::move(cb); }
    void setContextMenuCallback(std::function<void(const QPoint&, const QString&)> cb) { m_onContextMenu = std::move(cb); }
    void setOutsideClickCallback(std::function<void()> cb) { m_onOutsideClick = std::move(cb); }
    void setErrorCallback(std::function<void(const QString&, const QString&)> cb) { m_onError = std::move(cb); }

    QString desktopDir() const {
        QString dir = QStandardPaths::writableLocation(QStandardPaths::DesktopLocation);
        if (dir.isEmpty()) {
            dir = QDir::homePath() + QStringLiteral("/Desktop");
        }
        return dir;
    }

    const DesktopItem* findItemByKey(const QString& key) const {
        for (const auto& it : m_items) {
            if (it.key == key) return &it;
        }
        return nullptr;
    }

    QStringList selectedFilePaths() const {
        QStringList out;
        for (const auto& it : m_items) {
            if (!it.isTrash && m_selected.contains(it.key) && !it.path.isEmpty()) {
                out.push_back(it.path);
            }
        }
        return out;
    }

    std::size_t trashCount() const noexcept { return m_trashCount; }

    QString itemKeyAt(const QPoint& pos) const {
        for (int i = static_cast<int>(m_items.size()) - 1; i >= 0; --i) {
            if (cellRect(m_items[static_cast<std::size_t>(i)].col,
                         m_items[static_cast<std::size_t>(i)].row).contains(pos)) {
                return m_items[static_cast<std::size_t>(i)].key;
            }
        }
        return {};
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

    void reloadIcons() {
        const QMap<QString, QPoint> saved = loadLayoutMap();
        QDir dDir(desktopDir());
        QDir().mkpath(dDir.absolutePath());
        m_trashCount = girishell::FileOpsModel::trashItemCount();

        std::vector<DesktopItem> next;
        DesktopItem trash;
        trash.key = trashKey();
        trash.label = m_trashCount > 0U
            ? QStringLiteral("Trash (%1)").arg(m_trashCount)
            : QStringLiteral("Trash");
        trash.isTrash = true;
        trash.icon = renderDesktopGlyph(QStringLiteral("trash"), 44, m_trashCount > 0U);
        next.push_back(std::move(trash));

        const QFileInfoList entries = dDir.entryInfoList(
            QDir::Dirs | QDir::Files | QDir::NoDotAndDotDot,
            QDir::DirsFirst | QDir::Name | QDir::IgnoreCase);
        for (const QFileInfo& fi : entries) {
            if (fi.fileName().startsWith(QLatin1Char('.'))) {
                continue;
            }
            DesktopItem it;
            it.key = fi.fileName();
            it.path = fi.absoluteFilePath();
            it.isDir = fi.isDir();
            it.label = fi.fileName();
            if (!it.isDir && fi.fileName().endsWith(QStringLiteral(".desktop"), Qt::CaseInsensitive)) {
                it.isDesktopFile = true;
                giri::shell::DesktopAppEntry parsed;
                QString iconName;
                if (giri::shell::parseDesktopFile(fi.absoluteFilePath().toStdString(), parsed, false)) {
                    it.label = QString::fromStdString(parsed.name);
                    it.execArgv = std::move(parsed.argv);
                    iconName = QString::fromStdString(parsed.icon);
                } else {
                    // Display Name=/Icon= honestly even when Exec= uses a shell wrapper
                    // (never executes raw shell strings; maps known native targets safely).
                    QFile df(fi.absoluteFilePath());
                    if (df.open(QIODevice::ReadOnly | QIODevice::Text)) {
                        bool inEntry = false;
                        while (!df.atEnd()) {
                            const QString ln = QString::fromUtf8(df.readLine()).trimmed();
                            if (ln == QStringLiteral("[Desktop Entry]")) { inEntry = true; continue; }
                            if (ln.startsWith(QLatin1Char('['))) { if (inEntry) break; continue; }
                            if (!inEntry) continue;
                            if (ln.startsWith(QStringLiteral("Name=")) && it.label == fi.fileName()) {
                                it.label = ln.mid(5).trimmed();
                            } else if (ln.startsWith(QStringLiteral("Icon=")) && iconName.isEmpty()) {
                                iconName = ln.mid(5).trimmed();
                            }
                        }
                    }
                    const QString base = fi.completeBaseName().toLower();
                    if (base == QStringLiteral("giri-control")) it.execArgv = {"giri-control-native"};
                    else if (base == QStringLiteral("giri-search")) it.execArgv = {"giri-search-native"};
                    else if (base == QStringLiteral("giri-files")) it.execArgv = {"giri-files-native"};
                    else if (base == QStringLiteral("giri-update")) it.execArgv = {"giri-update-native"};
                    else if (base == QStringLiteral("giri-welcome")) it.execArgv = {"giri-welcome-native"};
                }
                const QString base = fi.completeBaseName().toLower();
                QString bundled;
                if (base == QStringLiteral("giri-files") || iconName.contains(QStringLiteral("file-manager"))) bundled = resolveShellIconPath(QStringLiteral("files.png"));
                else if (base == QStringLiteral("giri-control") || iconName.contains(QStringLiteral("preferences-system"))) bundled = resolveShellIconPath(QStringLiteral("settings.png"));
                else if (base == QStringLiteral("giri-search") || iconName.contains(QStringLiteral("search"))) {
                    it.icon = giri::glass::icons::renderSymbolic(giri::glass::SymbolicIconId::SearchGlass, QColor(56, 189, 248), 44);
                }
                else if (base == QStringLiteral("giri-snip") || iconName.contains(QStringLiteral("screenshooter"))) bundled = resolveShellIconPath(QStringLiteral("images.png"));
                else if (base == QStringLiteral("giri-update") || iconName.contains(QStringLiteral("update"))) bundled = resolveShellIconPath(QStringLiteral("monitor.png"));
                else if (base == QStringLiteral("giri-welcome")) bundled = resolveShellIconPath(QStringLiteral("giri-mark.png"));
                if (!iconName.isEmpty()) {
                    const QIcon ic = QIcon::fromTheme(iconName);
                    if (!ic.isNull()) {
                        it.icon = ic.pixmap(44, 44);
                    } else if (QFileInfo::exists(iconName)) {
                        it.icon = QPixmap(iconName).scaled(44, 44, Qt::KeepAspectRatio, Qt::SmoothTransformation);
                    }
                }
                if (it.icon.isNull() && !bundled.isEmpty()) {
                    it.icon = QPixmap(bundled).scaled(44, 44, Qt::KeepAspectRatio, Qt::SmoothTransformation);
                }
            }
            if (it.icon.isNull()) {
                if (it.isDir) {
                    const QIcon ic = QIcon::fromTheme(QStringLiteral("folder"));
                    it.icon = ic.isNull() ? renderDesktopGlyph(QStringLiteral("folder"), 44) : ic.pixmap(44, 44);
                } else {
                    const QIcon ic = QIcon::fromTheme(QStringLiteral("text-x-generic"));
                    it.icon = ic.isNull() ? renderDesktopGlyph(QStringLiteral("file"), 44) : ic.pixmap(44, 44);
                }
            }
            next.push_back(std::move(it));
        }

        const auto [maxCols, maxRows] = gridDimensions();
        QSet<QString> occupied;
        // First place items that have saved positions
        for (auto& it : next) {
            if (saved.contains(it.key)) {
                const QPoint cell = saved.value(it.key);
                const int cx = std::clamp(cell.x(), 0, std::max(0, maxCols - 1));
                const int cy = std::clamp(cell.y(), 0, std::max(0, maxRows - 1));
                const QString occ = QStringLiteral("%1,%2").arg(cx).arg(cy);
                if (!occupied.contains(occ)) {
                    it.col = cx;
                    it.row = cy;
                    occupied.insert(occ);
                } else {
                    it.col = -1;
                    it.row = -1;
                }
            } else {
                it.col = -1;
                it.row = -1;
            }
        }
        // Assign free column-major cells to unplaced items
        for (auto& it : next) {
            if (it.col >= 0 && it.row >= 0) continue;
            bool placed = false;
            for (int c = 0; c < maxCols && !placed; ++c) {
                for (int r = 0; r < maxRows && !placed; ++r) {
                    const QString occ = QStringLiteral("%1,%2").arg(c).arg(r);
                    if (!occupied.contains(occ)) {
                        it.col = c;
                        it.row = r;
                        occupied.insert(occ);
                        placed = true;
                    }
                }
            }
            if (!placed) {
                it.col = 0;
                it.row = 0;
            }
        }

        QSet<QString> validKeys;
        for (const auto& it : next) validKeys.insert(it.key);
        m_selected.intersect(validKeys);
        m_items = std::move(next);
        updateAccessibleSummary();
        update();
    }

    bool hasWallpaper() const noexcept { return !m_wallpaper.isNull(); }

    void setContextMenuItemKey(const QString& key) { m_ctxKey = key; }
    const QString& lastContextMenuItemKey() const noexcept { return m_ctxKey; }

    void selectKey(const QString& key) {
        m_selected.clear();
        if (!key.isEmpty()) m_selected.insert(key);
        updateAccessibleSummary();
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.fillRect(rect(), QColor(5, 8, 17));
        if (!m_wallpaper.isNull()) {
            if (m_cachedSize != size() || m_scaledCache.isNull()) {
                m_cachedSize = size();
                if (m_wallpaperMode == QStringLiteral("fit")) {
                    m_scaledCache = m_wallpaper.scaled(size(), Qt::KeepAspectRatio, Qt::SmoothTransformation);
                } else if (m_wallpaperMode == QStringLiteral("stretch")) {
                    m_scaledCache = m_wallpaper.scaled(size(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
                } else if (m_wallpaperMode == QStringLiteral("center")) {
                    m_scaledCache = m_wallpaper;
                } else {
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

        // Paint desktop icons + Trash with high-contrast drop-shadowed labels
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setRenderHint(QPainter::SmoothPixmapTransform, true);
        QFont lblFont = p.font();
        lblFont.setPixelSize(11);
        lblFont.setWeight(QFont::DemiBold);
        p.setFont(lblFont);

        for (const auto& it : m_items) {
            const QRect cr = cellRect(it.col, it.row);
            const bool selected = m_selected.contains(it.key);
            const bool hovered = (!m_hoverKey.isEmpty() && m_hoverKey == it.key);
            const bool dropTarget = (!m_dropHoverKey.isEmpty() && m_dropHoverKey == it.key);
            if (selected || hovered || dropTarget) {
                p.setPen(QPen(dropTarget ? QColor(56, 189, 248, 240)
                                         : (selected ? QColor(56, 189, 248, 200) : QColor(226, 238, 255, 110)),
                              dropTarget ? 2.0 : 1.0));
                p.setBrush(dropTarget ? QColor(37, 99, 235, 115)
                                      : (selected ? QColor(37, 99, 235, 92) : QColor(15, 23, 42, 72)));
                p.drawRoundedRect(cr.adjusted(4, 4, -4, -4), 12, 12);
            }
            if (!it.icon.isNull()) {
                const int ix = cr.x() + (cr.width() - 44) / 2;
                const int iy = cr.y() + 10;
                p.drawPixmap(QRect(ix, iy, 44, 44), it.icon);
            }
            if (it.isTrash && m_trashCount > 0U) {
                p.setPen(Qt::NoPen);
                p.setBrush(QColor(56, 189, 248));
                const QRectF b(cr.x() + cr.width() / 2.0 + 6.0, cr.y() + 8.0, 18.0, 18.0);
                p.drawEllipse(b);
                p.setPen(QColor(8, 13, 26));
                QFont bf = lblFont;
                bf.setPixelSize(9);
                bf.setBold(true);
                p.setFont(bf);
                p.drawText(b, Qt::AlignCenter, m_trashCount > 99U ? QStringLiteral("+") : QString::number(m_trashCount));
                p.setFont(lblFont);
            }
            const QRect textRect(cr.x() + 4, cr.y() + 58, cr.width() - 8, 36);
            const QFontMetrics fm(lblFont);
            const QString elided = fm.horizontalAdvance(it.label) <= textRect.width()
                ? it.label
                : fm.elidedText(it.label, Qt::ElideRight, textRect.width() * 2 - 12);
            // Subtle shadow keeps label readable over both dark and bright wallpapers
            p.setPen(QColor(0, 0, 0, 220));
            p.drawText(textRect.translated(1, 1), Qt::AlignHCenter | Qt::AlignTop | Qt::TextWordWrap, elided);
            p.setPen(QColor(248, 250, 252));
            p.drawText(textRect, Qt::AlignHCenter | Qt::AlignTop | Qt::TextWordWrap, elided);
        }
    }

    void mousePressEvent(QMouseEvent* ev) override {
        if (m_onOutsideClick) {
            m_onOutsideClick();
        }
        setFocus();
        const QPoint pos = ev->position().toPoint();
        const QString hit = itemKeyAt(pos);
        if (ev->button() == Qt::RightButton) {
            if (!hit.isEmpty() && !m_selected.contains(hit)) {
                m_selected.clear();
                m_selected.insert(hit);
                updateAccessibleSummary();
                update();
            }
            m_ctxKey = hit;
            if (m_onContextMenu) {
                m_onContextMenu(ev->globalPosition().toPoint(), hit);
            }
            ev->accept();
            return;
        }
        if (ev->button() == Qt::LeftButton) {
            m_pressPos = pos;
            m_pressKey = hit;
            m_dragStarted = false;
            if (!hit.isEmpty()) {
                if (ev->modifiers() & Qt::ControlModifier) {
                    if (m_selected.contains(hit)) m_selected.remove(hit);
                    else m_selected.insert(hit);
                } else if (!m_selected.contains(hit)) {
                    m_selected.clear();
                    m_selected.insert(hit);
                }
                m_rubberActive = false;
            } else {
                if (!(ev->modifiers() & Qt::ControlModifier)) {
                    m_selected.clear();
                }
                m_rubberActive = true;
                m_rubberOrigin = pos;
                if (m_rubberBand) {
                    m_rubberBand->setGeometry(QRect(pos, QSize()));
                    m_rubberBand->show();
                }
            }
            updateAccessibleSummary();
            update();
        }
    }

    void mouseMoveEvent(QMouseEvent* ev) override {
        const QPoint pos = ev->position().toPoint();
        const QString hov = itemKeyAt(pos);
        if (hov != m_hoverKey) {
            m_hoverKey = hov;
            update();
        }
        if (m_rubberActive && (ev->buttons() & Qt::LeftButton) && m_rubberBand) {
            const QRect box = QRect(m_rubberOrigin, pos).normalized();
            m_rubberBand->setGeometry(box);
            m_selected.clear();
            for (const auto& it : m_items) {
                if (cellRect(it.col, it.row).intersects(box)) {
                    m_selected.insert(it.key);
                }
            }
            updateAccessibleSummary();
            update();
            return;
        }
        if (!m_pressKey.isEmpty() && (ev->buttons() & Qt::LeftButton) && !m_dragStarted) {
            if ((pos - m_pressPos).manhattanLength() >= QApplication::startDragDistance()) {
                m_dragStarted = true;
                auto* md = new QMimeData;
                QByteArray keyPayload = m_pressKey.toUtf8();
                if (m_selected.size() > 1 && m_selected.contains(m_pressKey)) {
                    QStringList keys(m_selected.begin(), m_selected.end());
                    keyPayload = keys.join(QLatin1Char('\n')).toUtf8();
                }
                md->setData(QStringLiteral("application/x-giri-desktop-key"), keyPayload);
                QList<QUrl> urls;
                for (const QString& p : selectedFilePaths()) {
                    urls.push_back(QUrl::fromLocalFile(p));
                }
                if (!urls.isEmpty()) {
                    md->setUrls(urls);
                }
                auto* drag = new QDrag(this);
                drag->setMimeData(md);
                if (const DesktopItem* it = findItemByKey(m_pressKey)) {
                    if (!it->icon.isNull()) {
                        drag->setPixmap(it->icon);
                        drag->setHotSpot(QPoint(it->icon.width() / 2, it->icon.height() / 2));
                    }
                }
                (void)drag->exec(Qt::MoveAction | Qt::CopyAction);
                m_dropHoverKey.clear();
                update();
            }
        }
    }

    void mouseReleaseEvent(QMouseEvent* ev) override {
        if (ev->button() == Qt::LeftButton) {
            if (m_rubberActive) {
                m_rubberActive = false;
                if (m_rubberBand) m_rubberBand->hide();
            }
            m_pressKey.clear();
            m_dragStarted = false;
        }
        QWidget::mouseReleaseEvent(ev);
    }

    void mouseDoubleClickEvent(QMouseEvent* ev) override {
        if (ev->button() != Qt::LeftButton) return;
        const QString hit = itemKeyAt(ev->position().toPoint());
        if (hit.isEmpty()) return;
        if (const DesktopItem* it = findItemByKey(hit)) {
            if (m_onOpen) m_onOpen(*it);
        }
    }

    void dragEnterEvent(QDragEnterEvent* ev) override {
        const QMimeData* md = ev->mimeData();
        if (md && (md->hasFormat(QStringLiteral("application/x-giri-desktop-key")) || md->hasUrls())) {
            ev->acceptProposedAction();
        }
    }

    void dragMoveEvent(QDragMoveEvent* ev) override {
        const QMimeData* md = ev->mimeData();
        if (!md || (!md->hasFormat(QStringLiteral("application/x-giri-desktop-key")) && !md->hasUrls())) {
            return;
        }
        const QString hov = itemKeyAt(ev->position().toPoint());
        const DesktopItem* it = findItemByKey(hov);
        const QString nextDrop = (it && (it->isTrash || it->isDir)) ? hov : QString();
        if (nextDrop != m_dropHoverKey) {
            m_dropHoverKey = nextDrop;
            update();
        }
        ev->acceptProposedAction();
    }

    void dragLeaveEvent(QDragLeaveEvent*) override {
        if (!m_dropHoverKey.isEmpty()) {
            m_dropHoverKey.clear();
            update();
        }
    }

    void dropEvent(QDropEvent* ev) override {
        m_dropHoverKey.clear();
        const QMimeData* md = ev->mimeData();
        if (!md) return;
        const QPoint dropPos = ev->position().toPoint();
        const QString hit = itemKeyAt(dropPos);
        const DesktopItem* target = findItemByKey(hit);
        QStringList localFiles;
        if (md->hasUrls()) {
            for (const QUrl& u : md->urls()) {
                if (u.isLocalFile()) localFiles.push_back(u.toLocalFile());
            }
        }
        // Drop onto Trash icon -> FreeDesktop Trash 1.0 (zero silent permanent delete!)
        if (target && target->isTrash && !localFiles.isEmpty()) {
            if (m_onTrash) m_onTrash(localFiles);
            ev->acceptProposedAction();
            reloadIcons();
            return;
        }
        // Drop onto folder icon -> move entries inside folder
        if (target && target->isDir && !localFiles.isEmpty()) {
            QString errs;
            for (const QString& src : localFiles) {
                if (QDir::cleanPath(src) == QDir::cleanPath(target->path)) continue;
                const auto res = girishell::FileOpsModel::moveEntry(src.toStdString(), target->path.toStdString());
                if (!res.ok) errs += QString::fromStdString(res.error) + QLatin1Char('\n');
            }
            if (!errs.isEmpty() && m_onError) {
                m_onError(QStringLiteral("Move Failed"), errs.trimmed());
            }
            reloadIcons();
            ev->acceptProposedAction();
            return;
        }
        // Internal icon reposition to grid cell (moves full selection when multi-selected)
        if (md->hasFormat(QStringLiteral("application/x-giri-desktop-key"))) {
            const QStringList keys = QString::fromUtf8(md->data(QStringLiteral("application/x-giri-desktop-key")))
                .split(QLatin1Char('\n'), Qt::SkipEmptyParts);
            const QPoint cell = pointToCell(dropPos);
            int offsetRow = 0;
            for (const QString& key : keys) {
                placeItemAtCell(key, cell.x(), cell.y() + offsetRow);
                ++offsetRow;
            }
            saveLayoutMap();
            update();
            ev->acceptProposedAction();
            return;
        }
        // External file drop onto empty desktop -> move into ~/Desktop starting at drop cell
        if (!localFiles.isEmpty()) {
            const QString destDir = desktopDir();
            QString errs;
            QStringList movedNames;
            for (const QString& src : localFiles) {
                if (QDir::cleanPath(QFileInfo(src).absolutePath()) == QDir::cleanPath(destDir)) continue;
                const auto res = girishell::FileOpsModel::moveEntry(src.toStdString(), destDir.toStdString());
                if (res.ok) {
                    movedNames.push_back(QFileInfo(src).fileName());
                } else {
                    errs += QString::fromStdString(res.error) + QLatin1Char('\n');
                }
            }
            reloadIcons();
            const QPoint cell = pointToCell(dropPos);
            for (int i = 0; i < movedNames.size(); ++i) {
                placeItemAtCell(movedNames[i], cell.x(), cell.y() + i);
            }
            if (!movedNames.isEmpty()) {
                saveLayoutMap();
            }
            if (!errs.isEmpty() && m_onError) {
                m_onError(QStringLiteral("Move to Desktop Failed"), errs.trimmed());
            }
            update();
            ev->acceptProposedAction();
        }
    }

    void keyPressEvent(QKeyEvent* ev) override {
        if (ev->key() == Qt::Key_F5) {
            reloadIcons();
            if (m_onRefresh) m_onRefresh();
            return;
        }
        if ((ev->modifiers() & Qt::ControlModifier) && ev->key() == Qt::Key_A) {
            m_selected.clear();
            for (const auto& it : m_items) m_selected.insert(it.key);
            updateAccessibleSummary();
            update();
            return;
        }
        if (ev->key() == Qt::Key_Return || ev->key() == Qt::Key_Enter) {
            if (!m_selected.isEmpty() && m_onOpen) {
                if (const DesktopItem* it = findItemByKey(*m_selected.begin())) m_onOpen(*it);
            }
            return;
        }
        if (ev->key() == Qt::Key_Delete) {
            const QStringList files = selectedFilePaths();
            if (!files.isEmpty() && m_onTrash) m_onTrash(files);
            return;
        }
        if (ev->key() == Qt::Key_F2 && m_selected.size() == 1 && m_onRename) {
            if (const DesktopItem* it = findItemByKey(*m_selected.begin())) {
                if (!it->isTrash) m_onRename(*it);
            }
            return;
        }
        if (ev->key() == Qt::Key_Down || ev->key() == Qt::Key_Up ||
            ev->key() == Qt::Key_Right || ev->key() == Qt::Key_Left) {
            if (m_items.empty()) return;
            int idx = -1;
            if (!m_selected.isEmpty()) {
                const QString cur = *m_selected.begin();
                for (std::size_t i = 0; i < m_items.size(); ++i) {
                    if (m_items[i].key == cur) { idx = static_cast<int>(i); break; }
                }
            }
            const int step = (ev->key() == Qt::Key_Down || ev->key() == Qt::Key_Right) ? 1 : -1;
            const int nextIdx = (idx < 0) ? 0 : (idx + step + static_cast<int>(m_items.size())) % static_cast<int>(m_items.size());
            selectKey(m_items[static_cast<std::size_t>(nextIdx)].key);
            return;
        }
        QWidget::keyPressEvent(ev);
    }

    void resizeEvent(QResizeEvent* ev) override {
        QWidget::resizeEvent(ev);
        reloadIcons();
    }

    void showEvent(QShowEvent* ev) override {
        QWidget::showEvent(ev);
        applyX11DesktopHints(*this);
        lower();
    }

private:
    static constexpr int kCellW = 108;
    static constexpr int kCellH = 104;
    static constexpr int kOriginX = 20;
    static constexpr int kOriginY = kTopbarHeight + 18;
    static constexpr int kDockReserve = 94;

    std::pair<int, int> gridDimensions() const {
        const int cols = std::max(1, (width() - kOriginX * 2) / kCellW);
        const int rows = std::max(1, (height() - kOriginY - kDockReserve) / kCellH);
        return {cols, rows};
    }

    QRect cellRect(int col, int row) const {
        return QRect(kOriginX + col * kCellW, kOriginY + row * kCellH, kCellW, kCellH);
    }

    QPoint pointToCell(const QPoint& pos) const {
        const auto [cols, rows] = gridDimensions();
        const int c = std::clamp((pos.x() - kOriginX) / kCellW, 0, cols - 1);
        const int r = std::clamp((pos.y() - kOriginY) / kCellH, 0, rows - 1);
        return QPoint(c, r);
    }

    void placeItemAtCell(const QString& key, int col, int row) {
        DesktopItem* mover = nullptr;
        DesktopItem* occupant = nullptr;
        for (auto& it : m_items) {
            if (it.key == key) mover = &it;
            else if (it.col == col && it.row == row) occupant = &it;
        }
        if (!mover) return;
        const int oldC = mover->col;
        const int oldR = mover->row;
        mover->col = col;
        mover->row = row;
        if (occupant) {
            occupant->col = oldC;
            occupant->row = oldR;
        }
    }

    QString layoutConfigPath() const {
        QString cfg = qEnvironmentVariable("XDG_CONFIG_HOME");
        if (cfg.isEmpty()) cfg = QDir::homePath() + QStringLiteral("/.config");
        return cfg + QStringLiteral("/giri/desktop-layout.json");
    }

    QMap<QString, QPoint> loadLayoutMap() const {
        QMap<QString, QPoint> out;
        QFile f(layoutConfigPath());
        if (!f.open(QIODevice::ReadOnly)) return out;
        const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
        if (!doc.isObject()) return out;
        const QJsonObject obj = doc.object();
        for (auto it = obj.begin(); it != obj.end(); ++it) {
            const QJsonObject cell = it.value().toObject();
            if (cell.contains(QStringLiteral("col")) && cell.contains(QStringLiteral("row"))) {
                out.insert(it.key(), QPoint(cell.value(QStringLiteral("col")).toInt(),
                                            cell.value(QStringLiteral("row")).toInt()));
            }
        }
        return out;
    }

    void saveLayoutMap() const {
        QJsonObject obj;
        for (const auto& it : m_items) {
            QJsonObject cell;
            cell.insert(QStringLiteral("col"), it.col);
            cell.insert(QStringLiteral("row"), it.row);
            obj.insert(it.key, cell);
        }
        const QByteArray payload = QJsonDocument(obj).toJson(QJsonDocument::Compact);
        (void)giri::shell::ConfigStore::atomicWriteFile(layoutConfigPath().toStdString(), payload.toStdString());
    }

    void setupWatchers() {
        const QString dDir = desktopDir();
        QDir().mkpath(dDir);
        m_watcher.addPath(dDir);
        const QString trashBase = QString::fromStdString(girishell::FileOpsModel::trashBaseDir());
        QDir().mkpath(trashBase + QStringLiteral("/info"));
        m_watcher.addPath(trashBase + QStringLiteral("/info"));
        connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, [this]() {
            m_refreshDebounce.start(220);
        });
    }

    void updateAccessibleSummary() {
        if (m_selected.isEmpty()) {
            setAccessibleDescription(QStringLiteral("%1 desktop items, Trash has %2 items")
                                         .arg(m_items.size())
                                         .arg(m_trashCount));
            return;
        }
        if (m_selected.size() == 1) {
            if (const DesktopItem* it = findItemByKey(*m_selected.begin())) {
                setAccessibleDescription(QStringLiteral("Selected: %1").arg(it->label));
                return;
            }
        }
        setAccessibleDescription(QStringLiteral("%1 items selected").arg(m_selected.size()));
    }

    QPixmap m_wallpaper;
    QPixmap m_scaledCache;
    QSize m_cachedSize;
    QString m_wallpaperMode = QStringLiteral("fill");
    bool m_light{false};
    std::vector<DesktopItem> m_items;
    QSet<QString> m_selected;
    std::size_t m_trashCount{0};
    QString m_hoverKey;
    QString m_dropHoverKey;
    QString m_pressKey;
    QString m_ctxKey;
    QPoint m_pressPos;
    QPoint m_rubberOrigin;
    bool m_dragStarted{false};
    bool m_rubberActive{false};
    QRubberBand* m_rubberBand{nullptr};
    QFileSystemWatcher m_watcher;
    QTimer m_refreshDebounce;
    std::function<void(const DesktopItem&)> m_onOpen;
    std::function<void(const QStringList&)> m_onTrash;
    std::function<void(const DesktopItem&)> m_onRename;
    std::function<void()> m_onRefresh;
    std::function<void(const QPoint&, const QString&)> m_onContextMenu;
    std::function<void(const QString&, const QString&)> m_onError;
    std::function<void()> m_onOutsideClick;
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
        , m_networkPopup(18, 224, Qt::Dialog | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint)
        , m_notifPanel(18, 222, Qt::Dialog | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint)
        , m_sessionDialog(18, 228, Qt::Dialog | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint)
        , m_calendarPopup(18, 228, Qt::Dialog | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint)
        , m_audioPopup(18, 224, Qt::Dialog | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint) {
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
        setupNetworkPopup();
        setupNotificationsPanel();
        setupSessionDialog();
        setupCalendarPopup();
        setupAudioPopup();
        m_launcher.setDeactivateCallback([this]() {
            if (m_overlays.state() == giri::shell::OverlayState::Launcher) {
                m_launcherClosedTimer.restart();
                m_overlays.closeAll();
            }
        });
        m_quickSettings.setDeactivateCallback([this]() {
            if (m_overlays.state() == giri::shell::OverlayState::QuickSettings) {
                m_overlays.closeAll();
            }
        });
        m_networkPopup.setDeactivateCallback([this]() {
            if (m_overlays.state() == giri::shell::OverlayState::Network) {
                m_overlays.closeAll();
            }
        });
        m_notifPanel.setDeactivateCallback([this]() {
            if (m_overlays.state() == giri::shell::OverlayState::Notifications) {
                m_overlays.closeAll();
            }
        });
        m_sessionDialog.setDeactivateCallback([this]() {
            if (m_overlays.state() == giri::shell::OverlayState::Session) {
                m_overlays.closeAll();
            }
        });
        m_topbar.setOutsideClickCallback([this]() {
            if (m_overlays.state() != giri::shell::OverlayState::Idle) {
                m_overlays.closeAll();
            }
        });
        m_dock.setOutsideClickCallback([this]() {
            if (m_overlays.state() != giri::shell::OverlayState::Idle) {
                m_overlays.closeAll();
            }
        });
        m_calendarPopup.setDeactivateCallback([this]() { m_calendarPopup.hide(); });
        m_audioPopup.setDeactivateCallback([this]() { m_audioPopup.hide(); });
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
                // Trigger XComposite damage/pixmap rebind under Picom 9.1 (GLX full pass; Dock nudge on XRender too
                // so slow UEFI/TCG boot never leaves a stale black pre-map Dock pixmap).
                const bool hasComp = giri::glass::GlassThemeManager::hasInstance() &&
                    giri::glass::GlassThemeManager::instance().compositorBackend() != giri::glass::CompositorBackend::None;
                const bool isGlx = giri::glass::GlassThemeManager::hasInstance() &&
                    giri::glass::GlassThemeManager::instance().compositorBackend() == giri::glass::CompositorBackend::Glx;
                if (isGlx) {
                    m_desktop.resize(std::max(1, g.width() - 1), g.height());
                    m_desktop.resize(g.width(), g.height());
                    m_topbar.resize(std::max(1, g.width() - 1), kTopbarHeight);
                    m_topbar.resize(g.width(), kTopbarHeight);
                    layoutTopbarZones();
                }
                if (hasComp) {
                    const int origDockW = m_dock.width();
                    const int origDockH = m_dock.height();
                    if (!m_cfg.desktop().dockAutoHide && origDockW > 2) {
                        m_dock.setFixedSize(origDockW - 1, origDockH);
                        m_dock.repaint();
                        QTimer::singleShot(30, this, [this, origDockW, origDockH]() {
                            if (m_shuttingDown.load()) return;
                            m_dock.setFixedSize(origDockW, origDockH);
                            m_dock.update();
                            m_dock.repaint();
                            applyPanelStruts();
                        });
                    }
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
            connect(&m_dockHoverTimer, &QTimer::timeout, this, [this]() {
                if (!m_cfg.desktop().dockAutoHide || m_overlays.state() != giri::shell::OverlayState::Idle) {
                    return;
                }
                const QRect g = primaryGeom();
                const int cy = QCursor::pos().y();
                if (!m_dock.isVisible() && cy >= g.bottom() - 4) {
                    m_dock.show();
                    m_dock.raise();
                } else if (m_dock.isVisible() && cy < g.bottom() - m_dock.height() - 48) {
                    m_dock.hide();
                }
            });
            m_dockHoverTimer.start(150);
        }
    }

    ~GiriSpaceNative() override {
        m_shuttingDown.store(true);
        m_clockTimer.stop();
        m_telemetryTimer.stop();
        m_wmTimer.stop();
        m_dockHoverTimer.stop();
        m_launcherSyncTimer.stop();
        m_configReloadTimer.stop();
        if (m_telemWorker.joinable()) {
            m_telemWorker.join();
        }
        if (m_qsWorker.joinable()) {
            m_qsWorker.join();
        }
        if (m_notifWorker.joinable()) {
            m_notifWorker.join();
        }
        if (m_netWorker.joinable()) {
            m_netWorker.join();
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

        // 7. Three-zone Topbar mathematical centering + forbidden mode guard + fixed sizes + Light/Dark switch + persistence
        {
            const int widths[] = {800, 1024, 1280, 1366, 1920};
            for (int w : widths) {
                const auto lay1 = giri::shell::TopbarModel::computeThreeZoneGeometry(w, 40, 180, 160);
                const auto lay2 = giri::shell::TopbarModel::computeThreeZoneGeometry(w, 40, 180, 380);
                if (lay1.center.x != (w - lay1.center.width) / 2) return false;
                if (lay1.center.x != lay2.center.x) return false;
                if (lay1.left.x + lay1.left.width > lay1.center.x) return false;
                if (lay1.right.x < lay1.center.x + lay1.center.width) return false;
                if (lay2.right.x < lay2.center.x + lay2.center.width) return false;
            }
            if (!m_giriLogoBtn || !m_clockBtn || !m_bellBtn || !m_netBtn || !m_audioBtn || !m_controlBtn || !m_tbPinsWrap || !m_tbOverflowBtn) {
                return false;
            }
            // Verify required Topbar layout: Giri OS logo extreme left, Alerts/Notifications extreme right.
            if (m_tbLeftLayout && (m_tbLeftLayout->count() != 1 || m_tbLeftLayout->indexOf(m_giriLogoBtn) != 0)) return false;
            if (m_tbRightLayout) {
                const int rCount = m_tbRightLayout->count();
                if (m_tbRightLayout->indexOf(m_netBtn) != 0) return false;
                if (m_tbRightLayout->indexOf(m_audioBtn) != 1) return false;
                if (m_tbRightLayout->indexOf(m_controlBtn) != 2) return false;
                if (m_tbRightLayout->indexOf(m_bellBtn) != rCount - 1) return false;
            }
            for (const QLabel* lbl : m_topbar.findChildren<QLabel*>()) {
                if (giri::shell::TopbarModel::isForbiddenModeLabel(lbl->text().toStdString())) return false;
            }
            for (const QPushButton* btn : m_topbar.findChildren<QPushButton*>()) {
                if (giri::shell::TopbarModel::isForbiddenModeLabel(btn->text().toStdString())) return false;
            }
            // Verify Dark + live Light switch preserves exact un-squeezed icon button dimensions & clock center
            const auto origMode = m_cfg.appearance().themeMode;
            for (const auto mode : {giri::shell::ThemeMode::Dark, giri::shell::ThemeMode::Light, origMode}) {
                m_cfg.appearance().themeMode = mode;
                applyShellTheme();
                rebuildTopbarPins();
                m_topbar.resize(1280, kTopbarHeight);
                layoutTopbarZones();
                if (m_tbCenter->x() != (1280 - m_tbCenter->width()) / 2) return false;
                for (const QPushButton* btn : m_topbar.findChildren<QPushButton*>()) {
                    if (btn == m_clockBtn || !btn->isVisibleTo(&m_topbar)) continue;
                    if (btn->width() < 28 || btn->height() < 28) return false;
                }
            }
            const QString tmpTb = QDir::tempPath() + QStringLiteral("/giri-topbar-verify-%1.json").arg(QCoreApplication::applicationPid());
            giri::shell::TopbarModel tm1;
            tm1.config().showSeconds = true;
            tm1.config().dateFormat = "yyyy-MM-dd";
            if (!tm1.pinApp({"brave-browser", "Brave Browser", "app", false, true})) return false;
            if (!tm1.pinApp({"giri-editor", "Editor", "app", false, true})) return false;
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
        img.fill(m_topbar.glassPalette().deepSurface);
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
            // Darken bright neutral silver/white strokes on Light glass while preserving colored status dots (cyan/red).
            const int r = qRed(px);
            const int g = qGreen(px);
            const int b = qBlue(px);
            const int sat = std::max({r, g, b}) - std::min({r, g, b});
            const int luma = (r * 299 + g * 587 + b * 114) / 1000;
            if (sat < 38 && luma > 135) {
                img.setPixel(x, y, qRgba(15, 23, 42, a));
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
        if (slot.appId == "giri-store" || slot.appId == "giri-store-native" || slot.appId == "giristore") {
            return renderGiriStorePixmap(std::max(32, sizePx * 2));
        }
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
            if (QFileInfo::exists(iconStr)) {
                QPixmap pm(iconStr);
                if (!pm.isNull()) {
                    return pm;
                }
            }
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
        rebuildTopbarPins();
        applyShellTheme();
        rebuildDockWidgets();
        refreshClock();
        layoutTopbarZones();
        applyPanelStruts();
    }

    QString topbarIconButtonCss(bool light) const {
        const auto& tok = m_topbar.tokens();
        const auto& pal = m_topbar.glassPalette();
        const QString hoverBg = light ? QStringLiteral("rgba(15, 23, 42, 22)") : QStringLiteral("rgba(248, 250, 252, 28)");
        const QString pressBg = light ? QStringLiteral("rgba(29, 78, 216, 42)") : QStringLiteral("rgba(37, 99, 235, 115)");
        return QStringLiteral(
            "QPushButton { background: transparent; color: %1; border: 1px solid transparent; border-radius: 7px; padding: 0px; margin: 0px; }"
            "QPushButton:hover { background: %2; }"
            "QPushButton:pressed { background: %3; }"
            "QPushButton:focus { border: 1px solid %4; outline: none; }"
            "QPushButton:disabled { opacity: 0.42; }"
        ).arg(pal.textPrimary.name(), hoverBg, pressBg, tok.focusBorder.name());
    }

    void applyShellTheme() {
        const bool light = isLightMode();
        const QString acc = accentColor().name();
        const bool solidStyle = (m_cfg.appearance().surfaceStyle == giri::shell::SurfaceStyle::Solid);
        const int baseAlpha = solidStyle ? 255 : std::clamp(138 + (m_cfg.appearance().transparencyIntensity * 72) / 100, 146, 218);
        const int elevAlpha = solidStyle ? 255 : std::min(232, baseAlpha + 18);

        m_dock.setLightMode(light);
        m_dock.setSurfaceAlpha(baseAlpha);
        m_desktop.setLightMode(light);
        m_launcher.setLightMode(light);
        m_launcher.setSurfaceAlpha(elevAlpha);
        m_quickSettings.setLightMode(light);
        m_quickSettings.setSurfaceAlpha(elevAlpha);
        m_networkPopup.setLightMode(light);
        m_networkPopup.setSurfaceAlpha(elevAlpha);
        m_notifPanel.setLightMode(light);
        m_notifPanel.setSurfaceAlpha(elevAlpha);
        m_sessionDialog.setLightMode(light);
        m_sessionDialog.setSurfaceAlpha(std::min(236, elevAlpha + 6));
        m_calendarPopup.setLightMode(light);
        m_calendarPopup.setSurfaceAlpha(std::min(236, elevAlpha + 6));
        m_audioPopup.setLightMode(light);
        m_audioPopup.setSurfaceAlpha(elevAlpha);

        m_topbar.setGlassAppearance(light, solidStyle ? 255 : std::min(228, baseAlpha + 8));
        syncOpenboxTheme(light);
        const auto& tbPal = m_topbar.glassPalette();
        const auto& tbTok = m_topbar.tokens();
        const auto glassTypo = giri::glass::tokens::typography();

        const QString fg = tbPal.textPrimary.name();
        const QString fgStrong = tbPal.textPrimary.name();
        const QString muted = tbPal.textMuted.name();
        const QString btnBg = tbPal.secondarySurface.name();
        const QString btnBd = light ? QStringLiteral("#cbd5e1") : QStringLiteral("#1e2f52");
        const QString btnHover = light ? QStringLiteral("#cbd5e1") : QStringLiteral("#19294d");
        const QString fieldBg = light ? QStringLiteral("#ffffff") : QStringLiteral("#0d1629");
        const QString pwrBg = light ? QStringLiteral("#fee2e2") : QStringLiteral("#241320");
        const QString pwrFg = light ? QStringLiteral("#b91c1c") : QStringLiteral("#f87171");
        const QString pwrBd = light ? QStringLiteral("#fca5a5") : QStringLiteral("#4c1d2e");
        const QString scrollTrack = light ? QStringLiteral("rgba(203,213,225,110)") : QStringLiteral("rgba(15,23,42,95)");
        const QString scrollThumb = light ? QStringLiteral("rgba(100,116,139,170)") : QStringLiteral("rgba(71,105,156,195)");

        QPalette qTbPal = m_topbar.palette();
        qTbPal.setColor(QPalette::Window, tbTok.fill);
        qTbPal.setColor(QPalette::WindowText, tbPal.textPrimary);
        m_topbar.setPalette(qTbPal);
        const QString iconBtnCss = topbarIconButtonCss(light);
        m_topbar.setStyleSheet(QStringLiteral(
            "QWidget#TopBarRoot { background: transparent; color: %1; }"
            "QLabel { background-color: transparent; border: none; color: %1; }"
        ).arg(fg));

        if (m_giriLogoBtn) {
            m_giriLogoBtn->setStyleSheet(iconBtnCss);
            m_giriLogoBtn->setFixedSize(30, 28);
            m_giriLogoBtn->update();
        }
        if (m_clockBtn) {
            QFont clkFont = glassTypo.body;
            clkFont.setPixelSize(13);
            clkFont.setWeight(QFont::DemiBold);
            m_clockBtn->setFont(clkFont);
            const QString clkHover = light ? QStringLiteral("rgba(15, 23, 42, 18)") : QStringLiteral("rgba(248, 250, 252, 24)");
            m_clockBtn->setStyleSheet(QStringLiteral(
                "QPushButton { background: transparent; border: 1px solid transparent; border-radius: 7px; padding: 2px 10px; font-weight: 600; font-size: 13px; color: %1; }"
                "QPushButton:hover { background: %2; }"
                "QPushButton:focus { border: 1px solid %3; outline: none; }")
                .arg(fgStrong, clkHover, tbTok.focusBorder.name()));
        }
        for (QPushButton* sysBtn : {m_bellBtn, m_netBtn, m_audioBtn, m_controlBtn, m_tbOverflowBtn}) {
            if (!sysBtn) continue;
            sysBtn->setStyleSheet(iconBtnCss);
            sysBtn->setFixedSize(28, 28);
            sysBtn->update();
        }
        if (m_tbPinsWrap) {
            for (QPushButton* pinBtn : m_tbPinsWrap->findChildren<QPushButton*>()) {
                pinBtn->setStyleSheet(iconBtnCss);
                pinBtn->setFixedSize(28, 28);
                pinBtn->update();
            }
        }
        if (m_tbPinsSep) {
            m_tbPinsSep->setStyleSheet(light ? QStringLiteral("background: rgba(15, 23, 42, 38);")
                                             : QStringLiteral("background: rgba(248, 250, 252, 46);"));
        }
        if (m_shellReady && m_netBtn && m_audioBtn) {
            refreshTelemetry();
        }
        m_topbar.update();
        layoutTopbarZones();
        syncDunstAppearanceAndEnabled();

        const QString overlayCss = QStringLiteral(
            "QLabel { background: transparent; border: none; color: %2; }"
            "QLineEdit { background: %3; color: %1; border: 1px solid %5; border-radius: 12px; padding: 9px 14px; font-size: 13px; }"
            "QLineEdit:focus { border-color: %7; }"
            "QComboBox { background: %3; color: %1; border: 1px solid %5; border-radius: 9px; padding: 5px 10px; font-size: 12px; }"
            "QComboBox QAbstractItemView { background: %3; color: %1; selection-background-color: #2563eb; selection-color: #ffffff; border: 1px solid %5; }"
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
            "QScrollBar:vertical { background: %8; width: 8px; border-radius: 4px; margin: 2px 0; }"
            "QScrollBar::handle:vertical { background: %9; border-radius: 4px; min-height: 28px; }"
            "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }"
            "QScrollBar:horizontal { background: %8; height: 8px; border-radius: 4px; margin: 0 2px; }"
            "QScrollBar::handle:horizontal { background: %9; border-radius: 4px; min-width: 28px; }"
            "QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal { width: 0; }"
            "QCalendarWidget QWidget { background: %3; color: %1; alternate-background-color: %4; }"
            "QCalendarWidget QAbstractItemView:enabled { background: %3; color: %1; selection-background-color: #2563eb; selection-color: #ffffff; border: none; }"
            "QCalendarWidget QToolButton { background: %4; color: %1; border: 1px solid %5; border-radius: 6px; padding: 3px 6px; font-weight: 600; }"
            "QCalendarWidget QMenu { background: %3; color: %1; }"
        ).arg(fgStrong, muted, fieldBg, btnBg, btnBd, btnHover, acc, scrollTrack, scrollThumb);
        m_launcher.setStyleSheet(overlayCss);
        m_quickSettings.setStyleSheet(overlayCss);
        m_networkPopup.setStyleSheet(overlayCss);
        m_notifPanel.setStyleSheet(overlayCss);
        if (m_qsCompLabel) {
            m_qsCompLabel->setStyleSheet(QStringLiteral("font-size: 11px; color: %1;").arg(light ? QStringLiteral("#0284c7") : QStringLiteral("#38bdf8")));
        }
        m_sessionDialog.setStyleSheet(overlayCss);
        m_calendarPopup.setStyleSheet(overlayCss);
        m_audioPopup.setStyleSheet(overlayCss);

        if (m_launcherPowerBtn) {
            m_launcherPowerBtn->setStyleSheet(QStringLiteral(
                "QPushButton { background: %1; border: 1px solid %2; border-radius: 10px; padding: 0px; }"
                "QPushButton:hover { border-color: #f87171; }").arg(pwrBg, pwrBd));
            m_launcherPowerBtn->setIcon(giri::glass::icons::symbolicIcon(
                giri::glass::SymbolicIconId::PowerOff, QColor(pwrFg), 18));
        }
        if (m_launcherLockBtn) {
            m_launcherLockBtn->setStyleSheet(QStringLiteral(
                "QPushButton { background: %1; border: 1px solid %2; border-radius: 10px; padding: 0px; }"
                "QPushButton:hover { border-color: %3; }").arg(btnBg, btnBd, acc));
            m_launcherLockBtn->setIcon(giri::glass::icons::symbolicIcon(
                giri::glass::SymbolicIconId::LockPadlock, QColor(fgStrong), 18));
        }
        if (m_launcherPinnedWrap) {
            rebuildLauncherPinnedGrid();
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
            for (const LaunchSpec& spec : resolveLaunchSpecs(pin.appId)) {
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
            {"giri-control", "Control Center", "system", true, true},
            {"brave-browser", "Brave Browser", "app", false, true},
            {"giri-store", "Giri Store", "app", false, true},
            {"giri-files", "Giri Files", "app", false, true},
            {"giri-terminal", "Terminal", "app", false, true},
            {"giri-editor", "Editor", "app", false, true},
            {"giri-monitor", "Monitor", "system", true, true},
            {"giri-osk", "On-Screen Keyboard", "system", true, true},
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
        const bool light = isLightMode();
        const QString css = topbarIconButtonCss(light);
        const auto& pins = m_topbarModel.pins();
        for (std::size_t i = 0; i < pins.size(); ++i) {
            const auto& entry = pins[i];
            auto* b = new QPushButton(m_tbPinsWrap);
            b->setFlat(true);
            b->setCursor(Qt::PointingHandCursor);
            b->setStyleSheet(css);
            b->setFixedSize(28, 28);
            const QString iconFile = iconFileForPinId(entry.id);
            const QString iconPath = iconFile.isEmpty() ? QString() : resolveShellIconPath(iconFile);
            QIcon ic;
            if (entry.id == "giri-store") {
                ic = QIcon(renderGiriStorePixmap(32));
            } else if (!iconPath.isEmpty()) {
                if (entry.id == "giri-control") {
                    QPixmap pm(iconPath);
                    if (!pm.isNull()) {
                        QPixmap tinted(pm.size());
                        tinted.setDevicePixelRatio(pm.devicePixelRatio());
                        tinted.fill(Qt::transparent);
                        QPainter tp(&tinted);
                        tp.drawPixmap(0, 0, pm);
                        tp.setCompositionMode(QPainter::CompositionMode_SourceIn);
                        tp.fillRect(tinted.rect(), light ? QColor(15, 23, 42) : QColor(241, 245, 249));
                        tp.end();
                        ic = QIcon(tinted);
                    } else {
                        ic = QIcon(iconPath);
                    }
                } else {
                    ic = QIcon(iconPath);
                }
            } else {
                ic = QIcon::fromTheme(QString::fromStdString(entry.id));
            }
            if (ic.isNull()) {
                ic = QIcon(renderMonogramIcon(QString::fromStdString(entry.label), 16, accentColor()));
            }
            b->setIcon(ic);
            b->setIconSize(QSize(16, 16));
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
        m_tbPinsLayout->invalidate();
        m_tbPinsLayout->activate();
        if (m_tbPinsWrap) {
            m_tbPinsWrap->setMinimumSize(m_tbPinsLayout->sizeHint());
            m_tbPinsWrap->adjustSize();
            m_tbPinsWrap->updateGeometry();
        }
    }

    void layoutTopbarZones() {
        if (!m_tbLeft || !m_tbCenter || !m_tbRight) {
            return;
        }
        const int barW = m_topbar.width();
        const int barH = kTopbarHeight;
        const auto& pins = m_topbarModel.pins();
        const int totalPins = static_cast<int>(pins.size());

        if (m_tbLeftLayout) { m_tbLeftLayout->invalidate(); m_tbLeftLayout->activate(); }
        if (m_tbCenterLayout) { m_tbCenterLayout->invalidate(); m_tbCenterLayout->activate(); }
        const int leftReq = m_tbLeft->sizeHint().width();
        const int centerReq = m_tbCenter->sizeHint().width();
        const int centerX = (barW - centerReq) / 2;
        const int rightAvail = std::max(0, (barW - 12) - (centerX + centerReq + 8));

        m_overflowPins.clear();
        if (m_tbPinsWrap && m_tbPinsSep && m_tbOverflowBtn) {
            const int baseSysWidth = 4 * 28 + 3 * 4;
            const int sepReserve = (totalPins > 0) ? 9 : 0;
            const int fullPinsW = (totalPins > 0) ? (totalPins * 28 + (totalPins - 1) * 4) : 0;
            int visibleCount = 0;
            bool needOverflow = false;
            if (totalPins > 0) {
                if (baseSysWidth + sepReserve + fullPinsW <= rightAvail) {
                    visibleCount = totalPins;
                } else {
                    needOverflow = true;
                    const int availWithOverflow = rightAvail - baseSysWidth - sepReserve - 32;
                    if (availWithOverflow >= 28) {
                        visibleCount = std::min(totalPins, (availWithOverflow + 4) / 32);
                    }
                }
            }
            const auto pinButtons = m_tbPinsWrap->findChildren<QPushButton*>(QString(), Qt::FindDirectChildrenOnly);
            for (int i = 0; i < static_cast<int>(pinButtons.size()); ++i) {
                const bool show = (i < visibleCount);
                pinButtons[i]->setVisible(show);
                if (!show && static_cast<std::size_t>(i) < pins.size()) {
                    m_overflowPins.push_back(pins[static_cast<std::size_t>(i)]);
                }
            }
            m_tbPinsWrap->setVisible(visibleCount > 0);
            m_tbPinsSep->setVisible(totalPins > 0 && (visibleCount > 0 || needOverflow));
            m_tbOverflowBtn->setVisible(needOverflow);
            if (visibleCount > 0) {
                m_tbPinsWrap->setFixedSize(visibleCount * 28 + std::max(0, visibleCount - 1) * 4, 28);
            }
        }
        if (m_tbRightLayout) {
            m_tbRightLayout->setSpacing(4);
            m_tbRightLayout->invalidate();
            m_tbRightLayout->activate();
        }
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

    void openDesktopItem(const DesktopSurface::DesktopItem& it) {
        if (it.isTrash) {
            launchSpecList({{QStringLiteral("giri-files-native"), {QStringLiteral("--trash")}},
                            {QStringLiteral("giri-files-native"), {}}},
                           QStringLiteral("Giri Files Trash"));
            return;
        }
        if (it.isDir) {
            launchSpecList({{QStringLiteral("giri-files-native"), {QStringLiteral("--dir"), it.path}},
                            {QStringLiteral("thunar"), {it.path}}},
                           QStringLiteral("Giri Files"));
            return;
        }
        if (it.isDesktopFile && !it.execArgv.empty()) {
            QStringList args;
            for (std::size_t i = 1; i < it.execArgv.size(); ++i) {
                args.push_back(QString::fromStdString(it.execArgv[i]));
            }
            const QString prog = QString::fromStdString(it.execArgv[0]);
            if (!QProcess::startDetached(prog, args) && !m_verifyMode) {
                QMessageBox::warning(nullptr, QStringLiteral("Launch Failed"),
                                     QStringLiteral("Failed to launch %1 (%2).").arg(it.label, prog));
            }
            return;
        }
        (void)QDesktopServices::openUrl(QUrl::fromLocalFile(it.path));
    }

    void trashDesktopPaths(const QStringList& paths) {
        if (paths.isEmpty()) return;
        QString errs;
        for (const QString& p : paths) {
            const auto res = girishell::FileOpsModel::moveToTrash(p.toStdString());
            if (!res.ok) {
                errs += QString::fromStdString(res.error) + QLatin1Char('\n');
            }
        }
        m_desktop.reloadIcons();
        if (!errs.isEmpty() && !m_verifyMode) {
            QMessageBox::warning(nullptr, QStringLiteral("Move to Trash Failed"),
                                 QStringLiteral("Original file(s) were left untouched:\n") + errs.trimmed());
        }
    }

    void renameDesktopItem(const DesktopSurface::DesktopItem& it) {
        if (it.isTrash || it.path.isEmpty()) return;
        const QString oldName = QFileInfo(it.path).fileName();
        bool ok = false;
        const QString nextName = QInputDialog::getText(nullptr, QStringLiteral("Rename Item"),
                                                       QStringLiteral("New name for %1:").arg(oldName),
                                                       QLineEdit::Normal, oldName, &ok).trimmed();
        if (!ok || nextName.isEmpty() || nextName == oldName) return;
        const auto res = girishell::FileOpsModel::renameEntry(it.path.toStdString(), nextName.toStdString());
        if (!res.ok && !m_verifyMode) {
            QMessageBox::warning(nullptr, QStringLiteral("Rename Failed"), QString::fromStdString(res.error));
        }
        m_desktop.reloadIcons();
    }

    void setupDesktopMenu() {
        m_desktop.setOpenCallback([this](const DesktopSurface::DesktopItem& it) { openDesktopItem(it); });
        m_desktop.setTrashCallback([this](const QStringList& paths) { trashDesktopPaths(paths); });
        m_desktop.setRenameCallback([this](const DesktopSurface::DesktopItem& it) { renameDesktopItem(it); });
        m_desktop.setRefreshCallback([this]() {
            m_desktop.reloadWallpaper();
            m_desktop.reloadIcons();
            refreshTelemetry();
            refreshWindows(true);
        });
        m_desktop.setErrorCallback([this](const QString& title, const QString& msg) {
            if (!m_verifyMode) {
                QMessageBox::warning(nullptr, title, msg);
            }
        });
        m_desktop.setContextMenuCallback([this](const QPoint& globalPos, const QString& hitKey) {
            showDesktopContextMenu(globalPos, hitKey);
        });
        m_desktop.setOutsideClickCallback([this]() {
            if (m_overlays.state() != giri::shell::OverlayState::Idle) {
                m_overlays.closeAll();
            }
            if (m_calendarPopup.isVisible()) m_calendarPopup.hide();
            if (m_audioPopup.isVisible()) m_audioPopup.hide();
        });
    }

    void showDesktopContextMenu(const QPoint& globalPos, const QString& hitKey) {
        QMenu menu;
        menu.setStyleSheet(contextMenuStyleSheet(isLightMode()));
        const DesktopSurface::DesktopItem* hit = hitKey.isEmpty() ? nullptr : m_desktop.findItemByKey(hitKey);

        if (hit && hit->isTrash) {
            const std::size_t n = girishell::FileOpsModel::trashItemCount();
            menu.addAction(QStringLiteral("Open Trash"), [this, item = *hit]() { openDesktopItem(item); });
            QAction* emp = menu.addAction(QStringLiteral("Empty Trash (%1)").arg(n), [this, n]() {
                if (n == 0U) return;
                const auto rep = QMessageBox::warning(
                    nullptr, QStringLiteral("Empty Trash Permanently"),
                    QStringLiteral("Permanently delete %1 item(s) in Trash? This cannot be undone.").arg(n),
                    QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
                if (rep != QMessageBox::Yes) return;
                const auto res = girishell::FileOpsModel::emptyTrash();
                if (!res.ok && !m_verifyMode) {
                    QMessageBox::warning(nullptr, QStringLiteral("Empty Trash Failed"), QString::fromStdString(res.error));
                }
                m_desktop.reloadIcons();
            });
            emp->setEnabled(n > 0U);
            menu.exec(globalPos);
            return;
        }

        if (hit) {
            const auto itemCopy = *hit;
            menu.addAction(QStringLiteral("Open"), [this, itemCopy]() { openDesktopItem(itemCopy); });
            if (!itemCopy.isDir) {
                QMenu* ow = menu.addMenu(QStringLiteral("Open With"));
                ow->setStyleSheet(contextMenuStyleSheet(isLightMode()));
                ow->addAction(QStringLiteral("Mousepad (Text Editor)"), [this, p = itemCopy.path]() {
                    launchSpecList({{QStringLiteral("mousepad"), {p}}, {QStringLiteral("gedit"), {p}}}, QStringLiteral("Text Editor"));
                });
                ow->addAction(QStringLiteral("Brave Browser"), [this, p = itemCopy.path]() {
                    launchSpecList({{QStringLiteral("brave-browser"), {p}}}, QStringLiteral("Brave Browser"));
                });
                ow->addAction(QStringLiteral("Giri Files"), [this, p = itemCopy.path]() {
                    launchSpecList({{QStringLiteral("giri-files-native"), {QStringLiteral("--dir"), QFileInfo(p).absolutePath()}}}, QStringLiteral("Giri Files"));
                });
                ow->addAction(QStringLiteral("Choose Application..."), [this, p = itemCopy.path]() {
                    bool ok = false;
                    const QString cmd = QInputDialog::getText(nullptr, QStringLiteral("Open With"),
                                                              QStringLiteral("Executable name:"), QLineEdit::Normal, {}, &ok).trimmed();
                    if (ok && !cmd.isEmpty()) {
                        launchSpecList({{cmd, {p}}}, cmd);
                    }
                });
            }
            menu.addSeparator();
            const QStringList sel = m_desktop.selectedFilePaths();
            const QStringList targets = sel.isEmpty() ? QStringList{itemCopy.path} : sel;
            menu.addAction(QStringLiteral("Cut"), [this, targets]() {
                m_desktopClipPaths = targets;
                m_desktopClipCut = true;
            });
            menu.addAction(QStringLiteral("Copy"), [this, targets]() {
                m_desktopClipPaths = targets;
                m_desktopClipCut = false;
            });
            menu.addAction(QStringLiteral("Rename"), [this, itemCopy]() { renameDesktopItem(itemCopy); });
            menu.addAction(QStringLiteral("Move to Trash"), [this, targets]() { trashDesktopPaths(targets); });
            menu.addSeparator();
            menu.addAction(QStringLiteral("Properties"), [p = itemCopy.path]() {
                QFileInfo fi(p);
                QMessageBox::information(nullptr, QStringLiteral("Properties"),
                    QStringLiteral("Name: %1\nPath: %2\nType: %3\nSize: %4\nModified: %5")
                        .arg(fi.fileName(), fi.absoluteFilePath(),
                             fi.isDir() ? QStringLiteral("Folder") : QStringLiteral("File"),
                             QString::fromStdString(girishell::FileOpsModel::humanReadableSize(static_cast<std::uint64_t>(std::max<qint64>(0, fi.size())))),
                             fi.lastModified().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"))));
            });
            menu.exec(globalPos);
            return;
        }

        // Empty Desktop context menu
        menu.addAction(QStringLiteral("New Folder"), [this]() {
            bool ok = false;
            const QString name = QInputDialog::getText(nullptr, QStringLiteral("New Folder"),
                                                       QStringLiteral("Folder name:"), QLineEdit::Normal,
                                                       QStringLiteral("New Folder"), &ok).trimmed();
            if (!ok || name.isEmpty()) return;
            const auto res = girishell::FileOpsModel::createDirectory(m_desktop.desktopDir().toStdString(), name.toStdString());
            if (!res.ok && !m_verifyMode) {
                QMessageBox::warning(nullptr, QStringLiteral("New Folder Failed"), QString::fromStdString(res.error));
            }
            m_desktop.reloadIcons();
        });
        menu.addAction(QStringLiteral("New Text File"), [this]() {
            bool ok = false;
            const QString name = QInputDialog::getText(nullptr, QStringLiteral("New Text File"),
                                                       QStringLiteral("File name:"), QLineEdit::Normal,
                                                       QStringLiteral("Untitled.txt"), &ok).trimmed();
            if (!ok || name.isEmpty()) return;
            const auto res = girishell::FileOpsModel::createEmptyFile(m_desktop.desktopDir().toStdString(), name.toStdString());
            if (!res.ok && !m_verifyMode) {
                QMessageBox::warning(nullptr, QStringLiteral("New File Failed"), QString::fromStdString(res.error));
            }
            m_desktop.reloadIcons();
        });
        QAction* pasteAct = menu.addAction(QStringLiteral("Paste"), [this]() {
            QString errs;
            const std::string dest = m_desktop.desktopDir().toStdString();
            for (const QString& src : m_desktopClipPaths) {
                const auto res = m_desktopClipCut
                    ? girishell::FileOpsModel::moveEntry(src.toStdString(), dest)
                    : girishell::FileOpsModel::copyEntry(src.toStdString(), dest);
                if (!res.ok) errs += QString::fromStdString(res.error) + QLatin1Char('\n');
            }
            if (m_desktopClipCut) m_desktopClipPaths.clear();
            m_desktop.reloadIcons();
            if (!errs.isEmpty() && !m_verifyMode) {
                QMessageBox::warning(nullptr, QStringLiteral("Paste Failed"), errs.trimmed());
            }
        });
        pasteAct->setEnabled(!m_desktopClipPaths.isEmpty());
        menu.addSeparator();
        menu.addAction(QStringLiteral("Open Terminal Here"), [this]() {
            const QString dd = m_desktop.desktopDir();
            launchSpecList({{QStringLiteral("kitty"), {QStringLiteral("--directory"), dd}},
                            {QStringLiteral("xfce4-terminal"), {QStringLiteral("--working-directory=") + dd}},
                            {QStringLiteral("xterm"), {}}}, QStringLiteral("Terminal"));
        });
        menu.addAction(QStringLiteral("Open Files"), [this]() { launchSpecList(launchCandidatesForPin("giri-files"), QStringLiteral("Giri Files")); });
        menu.addAction(QStringLiteral("Change Wallpaper"), [this]() { launchSettingsSection(1); });
        menu.addAction(QStringLiteral("Desktop Settings"), [this]() { launchSettingsSection(2); });
        menu.addSeparator();
        menu.addAction(QStringLiteral("Refresh Desktop"), [this]() {
            m_desktop.reloadWallpaper();
            m_desktop.reloadIcons();
            refreshTelemetry();
            refreshWindows(true);
        });
        menu.addAction(QStringLiteral("Lock Session"), [this]() { engageLock(); });
        menu.exec(globalPos);
    }

    void setupTopbar() {
        const QRect g = primaryGeom();
        m_topbar.setWindowTitle(QStringLiteral("Giri Top Bar"));
        m_topbar.setObjectName(QStringLiteral("TopBarRoot"));
        m_topbar.setAttribute(Qt::WA_X11NetWmWindowTypeDock, true);
        m_topbar.installEventFilter(this);
        m_topbar.setGeometry(g.x(), g.y(), g.width(), kTopbarHeight);
        m_topbar.setContextMenuPolicy(Qt::CustomContextMenu);
        connect(&m_topbar, &QWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
            showTopbarPinMenu(m_topbar.mapToGlobal(pos), -1);
        });

        // 1. LEFT ZONE: Giri OS logo ONLY at extreme left (opens Session Menu)
        m_tbLeft = new QWidget(&m_topbar);
        m_tbLeftLayout = new QHBoxLayout(m_tbLeft);
        m_tbLeftLayout->setContentsMargins(0, 6, 0, 6);
        m_tbLeftLayout->setSpacing(4);

        m_giriLogoBtn = new QPushButton(m_tbLeft);
        m_giriLogoBtn->setFlat(true);
        m_giriLogoBtn->setFixedSize(30, 28);
        m_giriLogoBtn->setCursor(Qt::PointingHandCursor);
        const QString markPath = resolveShellIconPath(QStringLiteral("giri-mark.png"));
        if (!markPath.isEmpty()) {
            m_giriLogoBtn->setIcon(QIcon(markPath));
        } else {
            m_giriLogoBtn->setIcon(QIcon(renderMonogramIcon(QStringLiteral("G"), 18, accentColor())));
        }
        m_giriLogoBtn->setIconSize(QSize(18, 18));
        m_giriLogoBtn->setFocusPolicy(Qt::TabFocus);
        m_giriLogoBtn->setAccessibleName(QStringLiteral("Giri Menu"));
        m_giriLogoBtn->setToolTip(QStringLiteral("Giri OS Menu"));
        connect(m_giriLogoBtn, &QPushButton::clicked, this, [this]() {
            const QColor icCol = isLightMode() ? QColor(15, 23, 42) : QColor(226, 232, 240);
            const QColor pwrCol = isLightMode() ? QColor(185, 28, 28) : QColor(248, 113, 113);
            QMenu menu;
            menu.setStyleSheet(contextMenuStyleSheet(isLightMode()));
            menu.addAction(giri::glass::icons::symbolicIcon(giri::glass::SymbolicIconId::LauncherGrid, icCol, 16),
                           QStringLiteral("Launcher"), [this]() {
                toggleOverlay(giri::shell::OverlayState::Launcher);
            });
            menu.addSeparator();
            menu.addAction(giri::glass::icons::symbolicIcon(giri::glass::SymbolicIconId::LockPadlock, icCol, 16),
                           QStringLiteral("Lock"), [this]() { engageLock(); });
            menu.addAction(giri::glass::icons::symbolicIcon(giri::glass::SymbolicIconId::LogOutDoor, icCol, 16),
                           QStringLiteral("Log Out"), [this]() { confirmAndRunSessionAction(QStringLiteral("Log Out")); });
            menu.addAction(giri::glass::icons::symbolicIcon(giri::glass::SymbolicIconId::RestartArrow, icCol, 16),
                           QStringLiteral("Restart"), [this]() { confirmAndRunSessionAction(QStringLiteral("Restart")); });
            menu.addAction(giri::glass::icons::symbolicIcon(giri::glass::SymbolicIconId::PowerOff, pwrCol, 16),
                           QStringLiteral("Shut Down"), [this]() { confirmAndRunSessionAction(QStringLiteral("Shut Down")); });
            menu.exec(m_giriLogoBtn->mapToGlobal(QPoint(0, m_giriLogoBtn->height() + 4)));
        });
        m_tbLeftLayout->addWidget(m_giriLogoBtn);

        // 2. CENTER ZONE: mathematically centered clickable clock & date
        m_tbCenter = new QWidget(&m_topbar);
        m_tbCenterLayout = new QHBoxLayout(m_tbCenter);
        m_tbCenterLayout->setContentsMargins(0, 5, 0, 5);
        m_tbCenterLayout->setSpacing(0);
        m_clockBtn = new QPushButton(m_tbCenter);
        m_clockBtn->setFlat(true);
        m_clockBtn->setFocusPolicy(Qt::TabFocus);
        m_clockBtn->setCursor(Qt::PointingHandCursor);
        m_clockBtn->setAccessibleName(QStringLiteral("System Clock and Calendar"));
        connect(m_clockBtn, &QPushButton::clicked, this, [this]() { toggleCalendarPopup(); });
        m_tbCenterLayout->addWidget(m_clockBtn);

        m_sharingBtn = new QPushButton(QStringLiteral("Sharing"), m_tbCenter);
        m_sharingBtn->setFlat(false);
        m_sharingBtn->setFixedHeight(22);
        m_sharingBtn->setCursor(Qt::PointingHandCursor);
        m_sharingBtn->setAccessibleName(QStringLiteral("Active screen sharing indicator"));
        m_sharingBtn->setToolTip(QStringLiteral("Screen sharing is active (separate from screen recording). Click to stop."));
        m_sharingBtn->setStyleSheet(QStringLiteral(
            "QPushButton { background: #DC2626; color: #FFFFFF; border: 1px solid #FCA5A5; "
            "border-radius: 11px; padding: 0px 8px; font-size: 10px; font-weight: 700; margin-left: 6px; }"
            "QPushButton:hover { background: #B91C1C; }"));
        m_sharingBtn->setVisible(false);
        connect(m_sharingBtn, &QPushButton::clicked, this, [this]() {
            if (QMessageBox::question(nullptr, QStringLiteral("Stop Screen Sharing"),
                    QStringLiteral("Stop the active screen-sharing session now?\n\nThis clears $XDG_RUNTIME_DIR/giri-sharing.state."),
                    QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes) == QMessageBox::Yes) {
                const QString stPath = qEnvironmentVariable("XDG_RUNTIME_DIR") + QStringLiteral("/giri-sharing.state");
                QFile::remove(stPath);
                m_sharingBtn->setVisible(false);
                layoutTopbarZones();
            }
        });
        m_tbCenterLayout->addWidget(m_sharingBtn);

        // 3. RIGHT ZONE: Network, Volume, Control Center + Approved Customizable Pinned Icons
        m_tbRight = new QWidget(&m_topbar);
        m_tbRightLayout = new QHBoxLayout(m_tbRight);
        m_tbRightLayout->setContentsMargins(0, 6, 0, 6);
        m_tbRightLayout->setSpacing(4);

        m_netBtn = new QPushButton(m_tbRight);
        m_netBtn->setFlat(true);
        m_netBtn->setFixedSize(28, 28);
        m_netBtn->setCursor(Qt::PointingHandCursor);
        m_netBtn->setIcon(giri::glass::icons::symbolicIcon(
            giri::glass::SymbolicIconId::NetworkOffline, isLightMode() ? QColor(15, 23, 42) : QColor(241, 245, 249), 16));
        m_netBtn->setIconSize(QSize(16, 16));
        m_netBtn->setFocusPolicy(Qt::TabFocus);
        m_netBtn->setAccessibleName(QStringLiteral("Network and Wi-Fi"));
        m_netBtn->setToolTip(QStringLiteral("Network: Unavailable"));
        connect(m_netBtn, &QPushButton::clicked, this, [this]() {
            toggleOverlay(giri::shell::OverlayState::Network);
        });
        m_tbRightLayout->addWidget(m_netBtn);

        m_audioBtn = new QPushButton(m_tbRight);
        m_audioBtn->setFlat(true);
        m_audioBtn->setFixedSize(28, 28);
        m_audioBtn->setCursor(Qt::PointingHandCursor);
        m_audioBtn->setIcon(giri::glass::icons::symbolicIcon(
            giri::glass::SymbolicIconId::AudioVolume, isLightMode() ? QColor(15, 23, 42) : QColor(241, 245, 249), 16));
        m_audioBtn->setIconSize(QSize(16, 16));
        m_audioBtn->setFocusPolicy(Qt::TabFocus);
        m_audioBtn->setContextMenuPolicy(Qt::CustomContextMenu);
        m_audioBtn->setAccessibleName(QStringLiteral("Audio Volume"));
        m_audioBtn->setToolTip(QStringLiteral("Audio: Unavailable"));
        connect(m_audioBtn, &QPushButton::clicked, this, [this]() {
            toggleAudioPopup();
        });
        connect(m_audioBtn, &QPushButton::customContextMenuRequested, this, [this](const QPoint& pos) {
            QMenu menu;
            menu.setStyleSheet(contextMenuStyleSheet(isLightMode()));
            giri_sys_audio_t aud{};
            const bool ok = (giri_sys_query_audio(&aud) == GIRI_SYS_OK && aud.available);
            if (ok) {
                menu.addAction(aud.muted ? QStringLiteral("Unmute Audio") : QStringLiteral("Mute Audio"), [this, muted = aud.muted]() {
                    (void)giri_sys_set_audio_mute(!muted);
                    refreshTelemetry();
                });
            }
            menu.addAction(QStringLiteral("Control Center Audio"), [this]() {
                toggleOverlay(giri::shell::OverlayState::QuickSettings);
            });
            menu.addAction(QStringLiteral("Sound Settings..."), [this]() {
                m_overlays.closeAll();
                launchSettingsSection(4);
            });
            menu.exec(m_audioBtn->mapToGlobal(pos));
        });
        m_tbRightLayout->addWidget(m_audioBtn);

        m_controlBtn = new QPushButton(m_tbRight);
        m_controlBtn->setFlat(true);
        m_controlBtn->setFixedSize(28, 28);
        m_controlBtn->setCursor(Qt::PointingHandCursor);
        m_controlBtn->setIcon(giri::glass::icons::symbolicIcon(
            giri::glass::SymbolicIconId::ControlSliders, isLightMode() ? QColor(15, 23, 42) : QColor(241, 245, 249), 16));
        m_controlBtn->setIconSize(QSize(16, 16));
        m_controlBtn->setFocusPolicy(Qt::TabFocus);
        m_controlBtn->setContextMenuPolicy(Qt::CustomContextMenu);
        m_controlBtn->setAccessibleName(QStringLiteral("Control Center"));
        m_controlBtn->setToolTip(QStringLiteral("Control Center"));
        connect(m_controlBtn, &QPushButton::clicked, this, [this]() {
            toggleOverlay(giri::shell::OverlayState::QuickSettings);
        });
        connect(m_controlBtn, &QPushButton::customContextMenuRequested, this, [this](const QPoint& pos) {
            QMenu menu;
            menu.setStyleSheet(contextMenuStyleSheet(isLightMode()));
            menu.addAction(QStringLiteral("Open Control Center"), [this]() {
                toggleOverlay(giri::shell::OverlayState::QuickSettings);
            });
            menu.addAction(QStringLiteral("All Settings..."), [this]() {
                m_overlays.closeAll();
                launchSettingsSection(0);
            });
            menu.addSeparator();
            menu.addAction(QStringLiteral("Customize Topbar Pins..."), [this, pos]() {
                showTopbarPinMenu(m_controlBtn->mapToGlobal(pos), -1);
            });
            menu.exec(m_controlBtn->mapToGlobal(pos));
        });
        m_tbRightLayout->addWidget(m_controlBtn);

        m_tbPinsSep = new QWidget(m_tbRight);
        m_tbPinsSep->setFixedSize(1, 16);
        m_tbRightLayout->addWidget(m_tbPinsSep);

        m_tbPinsWrap = new QWidget(m_tbRight);
        m_tbPinsLayout = new QHBoxLayout(m_tbPinsWrap);
        m_tbPinsLayout->setContentsMargins(0, 0, 0, 0);
        m_tbPinsLayout->setSpacing(4);
        m_tbRightLayout->addWidget(m_tbPinsWrap);

        m_tbOverflowBtn = new QPushButton(QStringLiteral("\u00BB"), m_tbRight);
        m_tbOverflowBtn->setFlat(true);
        m_tbOverflowBtn->setFixedSize(28, 28);
        m_tbOverflowBtn->setCursor(Qt::PointingHandCursor);
        m_tbOverflowBtn->setFocusPolicy(Qt::TabFocus);
        m_tbOverflowBtn->setAccessibleName(QStringLiteral("More Topbar Pins"));
        m_tbOverflowBtn->setToolTip(QStringLiteral("More Topbar Pins"));
        m_tbOverflowBtn->setVisible(false);
        connect(m_tbOverflowBtn, &QPushButton::clicked, this, [this]() {
            QMenu menu;
            menu.setStyleSheet(contextMenuStyleSheet(isLightMode()));
            for (const auto& entry : m_overflowPins) {
                const QString icFile = iconFileForPinId(entry.id);
                const QString icPath = icFile.isEmpty() ? QString() : resolveShellIconPath(icFile);
                QIcon ic = (entry.id == "giri-store")
                    ? QIcon(renderGiriStorePixmap(32))
                    : (!icPath.isEmpty() ? QIcon(icPath) : QIcon::fromTheme(QString::fromStdString(entry.id)));
                if (ic.isNull()) ic = QIcon(renderMonogramIcon(QString::fromStdString(entry.label), 16, accentColor()));
                auto* act = menu.addAction(ic, QString::fromStdString(entry.label), [this, id = entry.id, lbl = QString::fromStdString(entry.label)]() {
                    launchSpecList(resolveLaunchSpecs(id), lbl);
                });
                act->setEnabled(entry.available);
            }
            menu.addSeparator();
            menu.addAction(QStringLiteral("Customize Topbar Pins..."), [this]() {
                launchSettingsSection(2);
            });
            menu.exec(m_tbOverflowBtn->mapToGlobal(QPoint(0, m_tbOverflowBtn->height() + 4)));
        });
        m_tbRightLayout->addWidget(m_tbOverflowBtn);

        m_bellBtn = new QPushButton(m_tbRight);
        m_bellBtn->setFlat(true);
        m_bellBtn->setFixedSize(28, 28);
        m_bellBtn->setCursor(Qt::PointingHandCursor);
        m_bellBtn->setIcon(giri::glass::icons::symbolicIcon(
            giri::glass::SymbolicIconId::BellAlert, isLightMode() ? QColor(15, 23, 42) : QColor(241, 245, 249), 16));
        m_bellBtn->setIconSize(QSize(16, 16));
        m_bellBtn->setFocusPolicy(Qt::TabFocus);
        m_bellBtn->setAccessibleName(QStringLiteral("Notifications"));
        m_bellBtn->setToolTip(QStringLiteral("Notifications (Dunst)"));
        connect(m_bellBtn, &QPushButton::clicked, this, [this]() {
            toggleOverlay(giri::shell::OverlayState::Notifications);
        });
        m_tbRightLayout->addWidget(m_bellBtn);

        rebuildTopbarPins();
        refreshClock();
        layoutTopbarZones();
    }

    void setupDock() {
        m_dock.setWindowTitle(QStringLiteral("Giri Floating Dock"));
        m_dock.setAttribute(Qt::WA_X11NetWmWindowTypeDock, true);
        m_dock.setReorderCallback([this](const QString& fromId, int dropX) {
            handleDockReorderDrop(fromId, dropX);
        });
        m_dock.setPinFromLauncherCallback([this](const QString& appId, int dropX) {
            handleLauncherDropOnDock(appId, dropX);
        });
        m_dock.setFileDropCallback([this](const QStringList& paths, int dropX) {
            handleFileDropOnDock(paths, dropX);
        });
        m_dock.setContextMenuPolicy(Qt::CustomContextMenu);
        connect(&m_dock, &QWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
            QMenu menu;
            menu.setStyleSheet(contextMenuStyleSheet(m_cfg.appearance().themeMode == giri::shell::ThemeMode::Light));
            menu.addAction(QStringLiteral("Dock Settings"), [this]() {
                launchSettingsSection(2);
            });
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

    void handleDockReorderDrop(const QString& fromId, int dropX) {
        std::string targetId;
        int bestDist = 1 << 30;
        for (DockIconButton* btn : m_dock.findChildren<DockIconButton*>()) {
            if (!btn->isPinned() || btn->appId().isEmpty()) continue;
            const int dist = std::abs(btn->geometry().center().x() - dropX);
            if (dist < bestDist) {
                bestDist = dist;
                targetId = btn->appId().toStdString();
            }
        }
        if (targetId.empty() || targetId == fromId.toStdString()) {
            return;
        }
        if (m_dockModel.reorderPin(fromId.toStdString(), targetId)) {
            (void)m_store.save(m_cfg, m_dockModel);
            // Defer widget deletion until drag->exec() returns cleanly (fixes UAF).
            QTimer::singleShot(0, this, [this]() {
                if (m_shuttingDown.load()) return;
                rebuildDockWidgets();
                applyPanelStruts();
            });
        }
    }

    void handleLauncherDropOnDock(const QString& appId, int dropX) {
        const std::string normId = giri::shell::DockModel::normalizeAppId(appId.toStdString());
        if (normId.empty() || m_dockModel.isPinned(normId)) {
            return;
        }
        giri::shell::DockPinEntry entry{normId, normId, iconFileForPinId(normId).toStdString(), {normId}, true, true};
        for (const auto& app : m_apps) {
            if (giri::shell::DockModel::normalizeAppId(app.desktopId) == normId) {
                entry = {normId, app.name, app.icon, {app.name, app.desktopId, normId}, true, true};
                break;
            }
        }
        std::string targetId;
        int bestDist = 1 << 30;
        for (DockIconButton* btn : m_dock.findChildren<DockIconButton*>()) {
            if (!btn->isPinned() || btn->appId().isEmpty()) continue;
            const int dist = std::abs(btn->geometry().center().x() - dropX);
            if (dist < bestDist) {
                bestDist = dist;
                targetId = btn->appId().toStdString();
            }
        }
        if (m_dockModel.pinApp(entry)) {
            if (!targetId.empty()) {
                (void)m_dockModel.reorderPin(normId, targetId);
            }
            refreshPinAvailability();
            (void)m_store.save(m_cfg, m_dockModel);
            QTimer::singleShot(0, this, [this]() {
                if (m_shuttingDown.load()) return;
                rebuildDockWidgets();
                applyPanelStruts();
            });
        }
    }

    void handleFileDropOnDock(const QStringList& paths, int dropX) {
        if (paths.isEmpty()) return;
        std::string appId;
        int bestDist = 1 << 30;
        for (DockIconButton* btn : m_dock.findChildren<DockIconButton*>()) {
            if (btn->appId().isEmpty()) continue;
            const int dist = std::abs(btn->geometry().center().x() - dropX);
            if (dist < bestDist && dist < 44) {
                bestDist = dist;
                appId = btn->appId().toStdString();
            }
        }
        if (appId.empty()) return;
        for (const LaunchSpec& spec : resolveLaunchSpecs(appId)) {
            const QString exe = QStandardPaths::findExecutable(spec.program);
            if (!exe.isEmpty()) {
                QStringList args = spec.args;
                args.append(paths);
                (void)QProcess::startDetached(exe, args);
                return;
            }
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
        connect(launchBtn, &QPushButton::clicked, this, [this]() {
            if (m_launcherClosedTimer.isValid() && m_launcherClosedTimer.elapsed() < 260 &&
                m_overlays.state() == giri::shell::OverlayState::Idle) {
                return;
            }
            toggleOverlay(giri::shell::OverlayState::Launcher);
        });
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
            auto* btn = new DockIconButton(px, tip, slot.state, slot.windowCount, acc, slot.available,
                                           &m_dock, iconSz, light, reduced, QString::fromStdString(slot.appId), slot.pinned);
            const std::string appId = slot.appId;
            const std::string appName = slot.name;
            const bool isPinned = slot.pinned;
            const std::uint64_t primaryWid = slot.primaryWid;
            const giri_sys_window_state_t winState = slot.state;
            const std::vector<std::uint64_t> wids = slot.wids;

            connect(btn, &QPushButton::clicked, this, [this, appId, appName]() {
                if (m_overlays.state() == giri::shell::OverlayState::Launcher) {
                    m_overlays.closeAll();
                }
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
                    menu.addAction(QStringLiteral("Toggle Maximize"), [primaryWid]() { (void)giri_sys_toggle_maximize_window(primaryWid); });
                    uint32_t dCount = 4U;
                    (void)giri_sys_get_desktop_count(&dCount);
                    dCount = std::clamp<uint32_t>(dCount, 1U, 8U);
                    QMenu* wsMenu = menu.addMenu(QStringLiteral("Move to Workspace"));
                    wsMenu->setStyleSheet(contextMenuStyleSheet(isLightMode()));
                    for (uint32_t ws = 0U; ws < dCount; ++ws) {
                        wsMenu->addAction(QStringLiteral("Space %1").arg(ws + 1U), [primaryWid, ws]() {
                            (void)giri_sys_move_window_to_desktop(primaryWid, ws);
                        });
                    }
                    menu.addAction(QStringLiteral("Close Window"), [primaryWid]() { (void)giri_sys_close_window(primaryWid); });
                    menu.addSeparator();
                }
                menu.addAction(QStringLiteral("Open New Window"), [this, appId, appName]() {
                    launchSpecList(resolveLaunchSpecs(appId), QString::fromStdString(appName));
                });
                if (isPinned) {
                    menu.addAction(QStringLiteral("Move Left"), [this, appId]() {
                        if (m_dockModel.movePinBy(appId, -1)) {
                            (void)m_store.save(m_cfg, m_dockModel);
                            rebuildDockWidgets();
                            applyPanelStruts();
                        }
                    });
                    menu.addAction(QStringLiteral("Move Right"), [this, appId]() {
                        if (m_dockModel.movePinBy(appId, 1)) {
                            (void)m_store.save(m_cfg, m_dockModel);
                            rebuildDockWidgets();
                            applyPanelStruts();
                        }
                    });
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
        m_dock.setFixedSize(dw, dh);
        m_dock.setGeometry(g.x() + (g.width() - dw) / 2, g.y() + g.height() - dh - 14, dw, dh);
    }

    void rebuildLauncherPinnedGrid() {
        if (!m_launcherPinnedWrap || !m_launcherPinnedGrid) return;
        while (QLayoutItem* it = m_launcherPinnedGrid->takeAt(0)) {
            delete it->widget();
            delete it;
        }
        const bool light = isLightMode();
        const QColor acc = accentColor();
        const auto pins = m_dockModel.pins();
        int col = 0;
        const int maxCols = 4;
        for (const auto& pin : pins) {
            if (col >= 8) break;
            auto* b = new QToolButton(m_launcherPinnedWrap);
            b->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
            b->setText(QString::fromStdString(pin.name));
            b->setIconSize(QSize(28, 28));
            b->setMinimumSize(112, 66);
            b->setMaximumHeight(72);
            b->setCursor(Qt::PointingHandCursor);
            b->setAccessibleName(QString::fromStdString(pin.name));
            b->setStyleSheet(QStringLiteral(
                "QToolButton { background: %1; border: 1px solid %2; border-radius: 12px; color: %3; padding: 6px 4px; font-size: 11px; font-weight: 600; }"
                "QToolButton:hover { background: rgba(37, 99, 235, 72); border-color: %4; }")
                .arg(light ? QStringLiteral("rgba(241,245,249,210)") : QStringLiteral("rgba(15,27,54,190)"),
                     light ? QStringLiteral("#cbd5e1") : QStringLiteral("rgba(56,189,248,48)"),
                     light ? QStringLiteral("#0f172a") : QStringLiteral("#e2eeff"),
                     acc.name()));
            giri::shell::DockSlotSnapshot snap{};
            snap.appId = pin.appId;
            snap.name = pin.name;
            snap.iconFile = pin.iconFile;
            QPixmap px = resolveDockIconPixmap(snap, 28, acc);
            if (light && pin.appId == "giri-control") {
                px = tintIconForLightMode(px);
            }
            b->setIcon(QIcon(px));
            const std::string appId = pin.appId;
            const std::string appName = pin.name;
            connect(b, &QToolButton::clicked, this, [this, appId, appName]() {
                m_overlays.closeAll();
                launchSpecList(resolveLaunchSpecs(appId), QString::fromStdString(appName));
            });
            m_launcherPinnedGrid->addWidget(b, col / maxCols, col % maxCols);
            ++col;
        }
    }

    void showLauncherPowerMenu(QWidget* anchor) {
        if (!anchor) return;
        QMenu menu;
        menu.setStyleSheet(contextMenuStyleSheet(isLightMode()));
        const QColor icCol = isLightMode() ? QColor(15, 23, 42) : QColor(226, 232, 240);
        const QColor pwrCol = isLightMode() ? QColor(185, 28, 28) : QColor(248, 113, 113);
        menu.addAction(QStringLiteral("Suspend"), [this]() {
            confirmAndRunSessionAction(QStringLiteral("Suspend"));
        });
        menu.addAction(giri::glass::icons::symbolicIcon(giri::glass::SymbolicIconId::RestartArrow, icCol, 16),
                       QStringLiteral("Restart"), [this]() {
            confirmAndRunSessionAction(QStringLiteral("Restart"));
        });
        menu.addAction(giri::glass::icons::symbolicIcon(giri::glass::SymbolicIconId::PowerOff, pwrCol, 16),
                       QStringLiteral("Shut Down"), [this]() {
            confirmAndRunSessionAction(QStringLiteral("Shut Down"));
        });
        const QPoint pt = anchor->mapToGlobal(QPoint(anchor->width() - 150, -menu.sizeHint().height() - 6));
        menu.exec(pt);
    }

    void setupLauncher() {
        const QRect g = primaryGeom();
        const int lw = std::min(620, g.width() - 28);
        const int lh = std::min(520, g.height() - kTopbarHeight - 102);
        const int lx = g.x() + (g.width() - lw) / 2;
        const int ly = g.y() + g.height() - lh - 88;
        m_launcherBaseSize = QSize(lw, lh);
        m_launcher.setForceClipMask(true);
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
                m_launcher.resize(m_launcherBaseSize.width() - 1, m_launcherBaseSize.height());
                m_launcher.resize(m_launcherBaseSize.width(), m_launcherBaseSize.height());
            }
            m_launcher.update();
            m_launcher.repaint();
        });
        m_launcher.setWindowTitle(QStringLiteral("Giri Launcher"));
        m_launcher.setEscapeCallback([this]() { m_overlays.closeAll(); });
        m_launcher.setGeometry(lx, ly, lw, lh);

        auto* lay = new QVBoxLayout(&m_launcher);
        lay->setContentsMargins(20, 18, 20, 14);
        lay->setSpacing(12);

        m_launcherSearch = new QLineEdit(&m_launcher);
        m_launcherSearch->setPlaceholderText(QStringLiteral("Search applications..."));
        m_launcherSearch->setClearButtonEnabled(true);
        m_launcherSearch->setMinimumHeight(40);
        m_launcherSearch->setAccessibleName(QStringLiteral("Search Applications"));
        m_launcherSearch->installEventFilter(this);
        lay->addWidget(m_launcherSearch);

        // Clean category pill strip including Other
        auto* catRow = new QHBoxLayout;
        catRow->setSpacing(6);
        const QStringList cats = {
            QStringLiteral("All"), QStringLiteral("System"), QStringLiteral("Dev"),
            QStringLiteral("Media"), QStringLiteral("Settings"), QStringLiteral("Office"),
            QStringLiteral("Other")
        };
        for (const QString& cat : cats) {
            auto* b = new QPushButton(cat, &m_launcher);
            b->setCheckable(true);
            b->setChecked(cat == QStringLiteral("All"));
            b->setCursor(Qt::PointingHandCursor);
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
            m_catButtons.push_back(b);
            catRow->addWidget(b);
        }
        catRow->addStretch(1);
        lay->addLayout(catRow);

        // Pinned quick-launch section (shown when query is empty and category is All)
        m_launcherPinnedWrap = new QWidget(&m_launcher);
        auto* pinV = new QVBoxLayout(m_launcherPinnedWrap);
        pinV->setContentsMargins(0, 0, 0, 4);
        pinV->setSpacing(6);
        auto* pinHdr = new QLabel(QStringLiteral("PINNED"), m_launcherPinnedWrap);
        pinHdr->setStyleSheet(QStringLiteral("font-size: 10px; font-weight: 700; letter-spacing: 1px;"));
        pinV->addWidget(pinHdr);
        m_launcherPinnedGrid = new QGridLayout;
        m_launcherPinnedGrid->setSpacing(8);
        pinV->addLayout(m_launcherPinnedGrid);
        lay->addWidget(m_launcherPinnedWrap);
        rebuildLauncherPinnedGrid();

        auto* allHdr = new QLabel(QStringLiteral("ALL APPLICATIONS"), &m_launcher);
        allHdr->setStyleSheet(QStringLiteral("font-size: 10px; font-weight: 700; letter-spacing: 1px;"));
        lay->addWidget(allHdr);

        m_launcherList = new LauncherListWidget(&m_launcher);
        m_launcherList->setIconSize(QSize(28, 28));
        m_launcherList->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
        m_launcherList->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        m_launcherList->setContextMenuPolicy(Qt::CustomContextMenu);
        m_launcherList->installEventFilter(this);
        lay->addWidget(m_launcherList, 1);

        // Subtle separator above footer
        auto* sep = new QFrame(&m_launcher);
        sep->setFrameShape(QFrame::HLine);
        sep->setStyleSheet(QStringLiteral("background: rgba(148,163,184,48); max-height: 1px; border: none;"));
        lay->addWidget(sep);

        // Footer: EXACTLY TWO icon-only controls — Lock Screen & Power (NO visible text labels)
        auto* foot = new QHBoxLayout;
        foot->setContentsMargins(0, 2, 0, 0);
        foot->setSpacing(10);
        foot->addStretch(1);

        m_launcherLockBtn = new QPushButton(&m_launcher);
        m_launcherLockBtn->setFixedSize(38, 38);
        m_launcherLockBtn->setIconSize(QSize(18, 18));
        m_launcherLockBtn->setCursor(Qt::PointingHandCursor);
        m_launcherLockBtn->setAccessibleName(QStringLiteral("Lock Screen"));
        connect(m_launcherLockBtn, &QPushButton::clicked, this, [this]() { engageLock(); });

        m_launcherPowerBtn = new QPushButton(&m_launcher);
        m_launcherPowerBtn->setFixedSize(38, 38);
        m_launcherPowerBtn->setIconSize(QSize(18, 18));
        m_launcherPowerBtn->setCursor(Qt::PointingHandCursor);
        m_launcherPowerBtn->setAccessibleName(QStringLiteral("Power"));
        connect(m_launcherPowerBtn, &QPushButton::clicked, this, [this]() {
            showLauncherPowerMenu(m_launcherPowerBtn);
        });

        foot->addWidget(m_launcherLockBtn);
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
            menu.addAction(QStringLiteral("Launch %1").arg(QString::fromStdString(app.name)), [this, idx]() {
                launchFilteredIndex(idx);
            });
            menu.addSeparator();
            if (pinned) {
                menu.addAction(QStringLiteral("Unpin %1 from Dock").arg(QString::fromStdString(app.name)), [this, normId]() {
                    if (m_dockModel.unpinApp(normId)) {
                        (void)m_store.save(m_cfg, m_dockModel);
                        rebuildDockWidgets();
                        rebuildLauncherPinnedGrid();
                        applyPanelStruts();
                    }
                });
            } else {
                menu.addAction(QStringLiteral("Pin %1 to Dock").arg(QString::fromStdString(app.name)), [this, app, normId]() {
                    if (m_dockModel.pinApp({normId, app.name, app.icon, {app.name, app.desktopId, normId}, true, true})) {
                        refreshPinAvailability();
                        (void)m_store.save(m_cfg, m_dockModel);
                        rebuildDockWidgets();
                        rebuildLauncherPinnedGrid();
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
        bool started = false;
        if (!ent.argv.empty()) {
            if (ent.terminal) {
                QString term = QStandardPaths::findExecutable(QStringLiteral("kitty"));
                if (term.isEmpty()) term = QStandardPaths::findExecutable(QStringLiteral("x-terminal-emulator"));
                if (term.isEmpty()) term = QStandardPaths::findExecutable(QStringLiteral("xterm"));
                if (!term.isEmpty()) {
                    QStringList args{QStringLiteral("-e")};
                    for (const auto& a : ent.argv) {
                        args.push_back(QString::fromStdString(a));
                    }
                    started = QProcess::startDetached(term, args);
                }
            } else {
                QStringList args;
                for (std::size_t i = 1; i < ent.argv.size(); ++i) {
                    args.push_back(QString::fromStdString(ent.argv[i]));
                }
                started = QProcess::startDetached(QString::fromStdString(ent.argv[0]), args);
            }
        }
        if (!started && !m_verifyMode) {
            QMessageBox::warning(nullptr, QStringLiteral("Unable to Launch"),
                QStringLiteral("Could not launch %1. Verify the application is installed.").arg(QString::fromStdString(ent.name)));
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
        if (m_launcherPinnedWrap) {
            m_launcherPinnedWrap->setVisible(query.empty() && m_launcherCategory == "All");
        }
        m_launcherList->clear();
        m_filteredApps = giri::shell::filterApplications(m_apps, m_launcherCategory, query);
        if (m_filteredApps.empty()) {
            auto* empty = new QListWidgetItem(query.empty()
                ? QStringLiteral("No applications in this category.")
                : QStringLiteral("No applications match \"%1\".").arg(QString::fromStdString(query)));
            empty->setFlags(Qt::NoItemFlags);
            m_launcherList->addItem(empty);
            scheduleLauncherGlxSync();
            return;
        }
        for (std::size_t i = 0; i < m_filteredApps.size(); ++i) {
            const auto& a = m_filteredApps[i];
            const QString label = QString::fromStdString(a.name + "  •  " + a.category);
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
                ic = QIcon(renderMonogramIcon(QString::fromStdString(a.name), 28, accentColor()));
            }
            item->setIcon(ic);
            item->setData(Qt::UserRole, static_cast<int>(i));
            item->setData(Qt::UserRole + 1, QString::fromStdString(giri::shell::DockModel::normalizeAppId(a.desktopId)));
            item->setData(Qt::UserRole + 2, QString::fromStdString(a.desktopFile));
            m_launcherList->addItem(item);
        }
        m_launcherList->setCurrentRow(0);
        scheduleLauncherGlxSync();
    }

    void launchSettingsSection(int sectionIdx) {
        const QString exe = QStandardPaths::findExecutable(QStringLiteral("giri-control-native"));
        if (!exe.isEmpty()) {
            (void)QProcess::startDetached(exe, {QStringLiteral("--section"), QString::number(sectionIdx)});
            return;
        }
        launchSpecList(resolveLaunchSpecs("giri-control"), QStringLiteral("Giri Settings"));
    }

    void showPowerTransition(const QString& action, std::function<bool()> triggerFn) {
        const QString msg = action == QStringLiteral("Restart")
            ? QStringLiteral("Restarting Giri OS…")
            : (action == QStringLiteral("Shut Down")
                ? QStringLiteral("Shutting down Giri OS…")
                : (action == QStringLiteral("Suspend")
                    ? QStringLiteral("Suspending Giri OS…")
                    : QStringLiteral("Logging out…")));
        auto* ov = new QWidget(nullptr, Qt::Window | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint);
        ov->setAttribute(Qt::WA_DeleteOnClose, true);
        ov->setGeometry(primaryGeom());
        ov->setStyleSheet(QStringLiteral("background: #050811; color: #f1f5f9;"));
        auto* v = new QVBoxLayout(ov);
        v->addStretch(1);
        auto* logo = new QLabel(ov);
        logo->setAlignment(Qt::AlignCenter);
        const QString markPath = resolveShellIconPath(QStringLiteral("giri-mark.png"));
        if (!markPath.isEmpty()) {
            logo->setPixmap(QPixmap(markPath).scaled(72, 72, Qt::KeepAspectRatio, Qt::SmoothTransformation));
        }
        v->addWidget(logo);
        auto* lbl = new QLabel(msg, ov);
        lbl->setAlignment(Qt::AlignCenter);
        lbl->setStyleSheet(QStringLiteral("font-size: 20px; font-weight: 600; color: #e2eeff; margin-top: 14px;"));
        v->addWidget(lbl);
        auto* bar = new QProgressBar(ov);
        bar->setRange(0, 0);
        bar->setTextVisible(false);
        bar->setFixedWidth(220);
        bar->setStyleSheet(QStringLiteral(
            "QProgressBar { background: #101b32; border: none; border-radius: 3px; max-height: 5px; }"
            "QProgressBar::chunk { background: #38bdf8; border-radius: 3px; }"));
        v->addSpacing(12);
        v->addWidget(bar, 0, Qt::AlignHCenter);
        v->addStretch(1);
        const bool reduced = m_cfg.appearance().reducedMotion;
        if (!reduced) {
            ov->setWindowOpacity(0.92);
        }
        ov->show();
        ov->raise();
        QTimer::singleShot(reduced ? 40 : 280, this, [ov, action, triggerFn]() {
            if (!triggerFn()) {
                ov->close();
                QMessageBox::warning(nullptr, action,
                    QStringLiteral("Failed to execute %1. Check system power permissions.").arg(action.toLower()));
            } else if (action == QStringLiteral("Suspend")) {
                QTimer::singleShot(900, ov, [ov]() { ov->close(); });
            }
        });
    }

    void confirmAndRunSessionAction(const QString& action) {
        m_overlays.closeAll();
        if (!m_verifyMode && action != QStringLiteral("Suspend")) {
            const auto ans = QMessageBox::question(
                nullptr,
                action,
                QStringLiteral("Are you sure you want to %1 now?").arg(action.toLower()),
                QMessageBox::Yes | QMessageBox::Cancel,
                QMessageBox::Cancel);
            if (ans != QMessageBox::Yes) {
                return;
            }
        }
        if (action == QStringLiteral("Log Out")) {
            showPowerTransition(action, [this]() {
                const QByteArray sid = qgetenv("XDG_SESSION_ID");
                if (!sid.isEmpty()) {
                    return QProcess::startDetached(QStringLiteral("loginctl"), {QStringLiteral("terminate-session"), QString::fromUtf8(sid)});
                }
                QApplication::quit();
                return true;
            });
        } else if (action == QStringLiteral("Suspend")) {
            showPowerTransition(action, []() {
                return QProcess::startDetached(QStringLiteral("systemctl"), {QStringLiteral("suspend")});
            });
        } else if (action == QStringLiteral("Restart")) {
            showPowerTransition(action, []() {
                return QProcess::startDetached(QStringLiteral("systemctl"), {QStringLiteral("reboot")});
            });
        } else if (action == QStringLiteral("Shut Down")) {
            showPowerTransition(action, []() {
                return QProcess::startDetached(QStringLiteral("systemctl"), {QStringLiteral("poweroff")});
            });
        }
    }

    void syncDunstAppearanceAndEnabled() {
        if (m_verifyMode) return;
        const QString dunstctl = QStandardPaths::findExecutable(QStringLiteral("dunstctl"));
        if (dunstctl.isEmpty()) return;
        const bool light = isLightMode();
        QString cfgDir = qEnvironmentVariable("XDG_CONFIG_HOME");
        if (cfgDir.isEmpty()) cfgDir = QDir::homePath() + QStringLiteral("/.config");
        const QString dunstDir = cfgDir + QStringLiteral("/dunst");
        QDir().mkpath(dunstDir);
        const QString bgN = light ? QStringLiteral("#F1F5FB") : QStringLiteral("#0A1122");
        const QString fgN = light ? QStringLiteral("#0F172A") : QStringLiteral("#F1F5F9");
        const QString sep = light ? QStringLiteral("#CBD5E1") : QStringLiteral("#1A2947");
        const QString bgL = light ? QStringLiteral("#FFFFFF") : QStringLiteral("#080D1A");
        const QString fgL = light ? QStringLiteral("#334155") : QStringLiteral("#CBD5E1");
        const QString bgC = light ? QStringLiteral("#FEE2E2") : QStringLiteral("#241320");
        const QString fgC = light ? QStringLiteral("#991B1B") : QStringLiteral("#FEE2E2");
        const QString rc = QStringLiteral(
            "[global]\n"
            "    monitor = 0\n"
            "    follow = mouse\n"
            "    width = 360\n"
            "    height = 220\n"
            "    origin = top-left\n"
            "    offset = 18x50\n"
            "    notification_limit = 5\n"
            "    indicate_hidden = yes\n"
            "    separator_height = 1\n"
            "    padding = 14\n"
            "    horizontal_padding = 16\n"
            "    frame_width = 1\n"
            "    frame_color = \"#2563EB\"\n"
            "    separator_color = \"%1\"\n"
            "    font = Inter 10\n"
            "    markup = full\n"
            "    format = \"<b>%s</b>\\n%b\"\n"
            "    word_wrap = yes\n"
            "    corner_radius = 14\n\n"
            "[urgency_low]\n"
            "    background = \"%2\"\n"
            "    foreground = \"%3\"\n"
            "    frame_color = \"%1\"\n"
            "    timeout = 4\n\n"
            "[urgency_normal]\n"
            "    background = \"%4\"\n"
            "    foreground = \"%5\"\n"
            "    frame_color = \"#2563EB\"\n"
            "    timeout = 6\n\n"
            "[urgency_critical]\n"
            "    background = \"%6\"\n"
            "    foreground = \"%7\"\n"
            "    frame_color = \"#F87171\"\n"
            "    timeout = 0\n").arg(sep, bgL, fgL, bgN, fgN, bgC, fgC);
        const QString dunstrcPath = dunstDir + QStringLiteral("/dunstrc");
        QString existingRc;
        {
            QFile rf(dunstrcPath);
            if (rf.open(QIODevice::ReadOnly | QIODevice::Text)) {
                existingRc = QString::fromUtf8(rf.readAll());
            }
        }
        if (existingRc != rc) {
            (void)giri::shell::ConfigStore::atomicWriteFile(dunstrcPath.toStdString(), rc.toStdString());
            // Debian 12 ships Dunst 1.9.0 which lacks `dunstctl reload`; restart dunst cleanly only when config changed.
            const QString dunstBin = QStandardPaths::findExecutable(QStringLiteral("dunst"));
            if (!dunstBin.isEmpty()) {
                QProcess pkill;
                pkill.start(QStringLiteral("pkill"), {QStringLiteral("-x"), QStringLiteral("dunst")});
                (void)pkill.waitForFinished(350);
                if (pkill.exitStatus() == QProcess::NormalExit && pkill.exitCode() == 0) {
                    (void)QProcess::startDetached(dunstBin, {});
                    if (!m_cfg.desktop().notificationsEnabled) {
                        QTimer::singleShot(400, this, [dunstctl]() {
                            (void)QProcess::startDetached(dunstctl, {QStringLiteral("set-paused"), QStringLiteral("true")});
                        });
                    }
                }
            }
        } else if (!m_cfg.desktop().notificationsEnabled) {
            (void)QProcess::startDetached(dunstctl, {QStringLiteral("set-paused"), QStringLiteral("true")});
        }
    }

    void setupQuickSettings() {
        const QRect g = primaryGeom();
        m_quickSettings.setWindowTitle(QStringLiteral("Giri Control Center"));
        m_quickSettings.setEscapeCallback([this]() { m_overlays.closeAll(); });
        m_quickSettings.setGeometry(g.x() + g.width() - 376, g.y() + kTopbarHeight + 8, 360, std::min(620, g.height() - 100));
        auto* outerLay = new QVBoxLayout(&m_quickSettings);
        outerLay->setContentsMargins(6, 6, 6, 6);
        outerLay->setSpacing(0);
        auto* scroll = new QScrollArea(&m_quickSettings);
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        scroll->setStyleSheet(QStringLiteral(
            "QScrollArea { background: transparent; border: none; }"
            "QWidget { background: transparent; }"
            "QScrollBar:vertical { width: 4px; background: transparent; margin: 2px 0px; }"
            "QScrollBar::handle:vertical { background: rgba(148,163,184,120); border-radius: 2px; min-height: 24px; }"
            "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0px; }"));
        auto* content = new QWidget(scroll);
        auto* lay = new QVBoxLayout(content);
        lay->setContentsMargins(12, 10, 12, 12);
        lay->setSpacing(8);
        scroll->setWidget(content);
        outerLay->addWidget(scroll);

        auto* title = new QLabel(QStringLiteral("Control Center"), content);
        title->setStyleSheet(QStringLiteral("font-size: 16px; font-weight: 700;"));
        lay->addWidget(title);

        auto* netCard = new QHBoxLayout;
        netCard->setSpacing(6);
        m_qsWifiToggleBtn = new QPushButton(QStringLiteral("Wi-Fi / Network"), content);
        m_qsWifiToggleBtn->setIcon(giri::glass::icons::symbolicIcon(
            giri::glass::SymbolicIconId::NetworkWifi, QColor(56, 189, 248), 16));
        connect(m_qsWifiToggleBtn, &QPushButton::clicked, this, [this]() {
            m_overlays.transition(giri::shell::OverlayState::Network);
        });
        m_qsAirplaneBtn = new QPushButton(QStringLiteral("Airplane"), content);
        m_qsAirplaneBtn->setIcon(giri::glass::icons::symbolicIcon(
            giri::glass::SymbolicIconId::AirplaneMode, QColor(148, 163, 184), 14));
        connect(m_qsAirplaneBtn, &QPushButton::clicked, this, [this]() {
            giri_sys_network_t net{};
            if (giri_sys_query_network(&net) == GIRI_SYS_OK && net.available) {
                char err[256] = {0};
                (void)giri_sys_set_airplane_mode(!net.airplane_mode, err, sizeof(err));
                refreshQuickSettingsState();
                refreshTelemetry();
            }
        });
        netCard->addWidget(m_qsWifiToggleBtn, 1);
        netCard->addWidget(m_qsAirplaneBtn);
        lay->addLayout(netCard);

        m_qsBtToggleBtn = new QPushButton(QStringLiteral("Bluetooth: Checking..."), content);
        m_qsBtToggleBtn->setEnabled(false);
        connect(m_qsBtToggleBtn, &QPushButton::clicked, this, [this]() {
            giri_sys_bluetooth_t bt{};
            if (giri_sys_query_bluetooth(&bt) == GIRI_SYS_OK && bt.available) {
                char err[256] = {0};
                (void)giri_sys_set_bluetooth_powered(!bt.powered, err, sizeof(err));
                refreshQuickSettingsState();
            }
        });
        lay->addWidget(m_qsBtToggleBtn);

        m_qsStatusLabel = new QLabel(content);
        m_qsStatusLabel->setStyleSheet(QStringLiteral("font-size: 12px;"));
        m_qsStatusLabel->setWordWrap(true);
        lay->addWidget(m_qsStatusLabel);

        auto* volRow = new QHBoxLayout;
        volRow->addWidget(new QLabel(QStringLiteral("Audio Volume"), content));
        volRow->addStretch(1);
        m_qsVolPctLabel = new QLabel(QStringLiteral("N/A"), content);
        volRow->addWidget(m_qsVolPctLabel);
        lay->addLayout(volRow);

        auto* volCtrl = new QHBoxLayout;
        m_qsVolSlider = new QSlider(Qt::Horizontal, content);
        m_qsVolSlider->setRange(0, 100);
        m_qsVolSlider->setAccessibleName(QStringLiteral("Audio Volume Slider"));
        connect(m_qsVolSlider, &QSlider::valueChanged, this, [this](int v) {
            if (m_qsVolPctLabel && m_qsVolSlider->isEnabled()) {
                m_qsVolPctLabel->setText(QStringLiteral("%1%").arg(v));
            }
        });
        connect(m_qsVolSlider, &QSlider::sliderReleased, this, [this]() {
            (void)giri_sys_set_audio_volume(static_cast<uint32_t>(m_qsVolSlider->value()));
            refreshTelemetry();
        });
        m_qsMuteBtn = new QPushButton(QStringLiteral("Mute"), content);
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
        blRow->addWidget(new QLabel(QStringLiteral("Brightness"), content));
        blRow->addStretch(1);
        m_qsBrightLabel = new QLabel(QStringLiteral("N/A"), content);
        blRow->addWidget(m_qsBrightLabel);
        lay->addLayout(blRow);
        m_qsBrightSlider = new QSlider(Qt::Horizontal, content);
        m_qsBrightSlider->setRange(30, 100);
        m_qsBrightSlider->setValue(100);
        m_qsBrightSlider->setAccessibleName(QStringLiteral("Display Brightness Slider"));
        connect(m_qsBrightSlider, &QSlider::valueChanged, this, [this](int v) {
            if (m_qsBrightLabel && m_qsBrightSlider->isEnabled()) {
                m_qsBrightLabel->setText(QStringLiteral("%1%").arg(v));
            }
        });
        connect(m_qsBrightSlider, &QSlider::sliderReleased, this, [this]() {
            const int pct = m_qsBrightSlider->value();
            if (giri_sys_set_backlight(nullptr, static_cast<uint32_t>(pct)) != GIRI_SYS_OK) {
                (void)giri_sys_set_xrandr_brightness(static_cast<double>(pct) / 100.0);
            }
        });
        lay->addWidget(m_qsBrightSlider);

        auto* togglesRow = new QHBoxLayout;
        m_qsDndBtn = new QPushButton(QStringLiteral("DND: Off"), content);
        connect(m_qsDndBtn, &QPushButton::clicked, this, [this]() {
            const QString dunstctl = QStandardPaths::findExecutable(QStringLiteral("dunstctl"));
            if (!dunstctl.isEmpty()) {
                QProcess p;
                p.start(dunstctl, {QStringLiteral("set-paused"), QStringLiteral("toggle")});
                (void)p.waitForFinished(350);
                refreshQuickSettingsState();
            }
        });
        m_qsThemeBtn = new QPushButton(isLightMode() ? QStringLiteral("Switch to Dark Mode") : QStringLiteral("Switch to Light Mode"), content);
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

        auto* btnNight = new QPushButton(QStringLiteral("Night Light"), content);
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

        auto* btnLock = new QPushButton(QStringLiteral("Lock Session (PAM)"), content);
        btnLock->setIcon(giri::glass::icons::symbolicIcon(
            giri::glass::SymbolicIconId::LockPadlock, QColor(56, 189, 248), 15));
        connect(btnLock, &QPushButton::clicked, this, [this]() { engageLock(); });
        lay->addWidget(btnLock);

        auto* pwrRow = new QHBoxLayout;
        pwrRow->setSpacing(6);
        auto* btnOut = new QPushButton(QStringLiteral("Log Out"), content);
        connect(btnOut, &QPushButton::clicked, this, [this]() { confirmAndRunSessionAction(QStringLiteral("Log Out")); });
        auto* btnRst = new QPushButton(QStringLiteral("Restart"), content);
        connect(btnRst, &QPushButton::clicked, this, [this]() { confirmAndRunSessionAction(QStringLiteral("Restart")); });
        auto* btnOff = new QPushButton(QStringLiteral("Shut Down"), content);
        connect(btnOff, &QPushButton::clicked, this, [this]() { confirmAndRunSessionAction(QStringLiteral("Shut Down")); });
        pwrRow->addWidget(btnOut);
        pwrRow->addWidget(btnRst);
        pwrRow->addWidget(btnOff);
        lay->addLayout(pwrRow);

        m_qsPinStatusLbl = new QLabel(content);
        m_qsPinStatusLbl->setStyleSheet(QStringLiteral("font-size: 11px;"));
        lay->addWidget(m_qsPinStatusLbl);

        auto* quickGrid = new QGridLayout;
        quickGrid->setSpacing(6);
        const struct { const char* label; int section; } kQuickLinks[] = {
            {"Wi-Fi / Net", 5},
            {"Bluetooth", 6},
            {"Sound", 4},
            {"Display", 3},
            {"Power", 8},
            {"Notifications", 7},
            {"Appearance", 0},
            {"Keybd && Mouse", 14},
            {"Accessibility", 12},
            {"Devices", 14},
            {"Accounts", 9},
            {"Privacy", 10},
            {"Date && Time", 16},
            {"All Settings...", 0},
        };
        for (int idx = 0; idx < 14; ++idx) {
            auto* b = new QPushButton(QString::fromLatin1(kQuickLinks[idx].label), content);
            b->setAccessibleName(QString::fromLatin1(kQuickLinks[idx].label).replace(QStringLiteral("&&"), QStringLiteral("&")));
            const int sec = kQuickLinks[idx].section;
            connect(b, &QPushButton::clicked, this, [this, sec]() {
                m_overlays.closeAll();
                launchSettingsSection(sec);
            });
            quickGrid->addWidget(b, idx / 2, idx % 2);
        }
        lay->addLayout(quickGrid);

        lay->addStretch(1);
        m_qsCompLabel = new QLabel(honestCompositorBadge(), content);
        m_qsCompLabel->setStyleSheet(QStringLiteral("font-size: 11px; color: %1;")
            .arg(isLightMode() ? QStringLiteral("#0284c7") : QStringLiteral("#38bdf8")));
        lay->addWidget(m_qsCompLabel);
        refreshQuickSettingsState();
    }

    struct QuickSettingsSnapshot {
        QString netTxt;
        QString btTxt;
        QString batTxt;
        bool audOk{false};
        giri_sys_audio_t aud{};
        bool blOk{false};
        giri_sys_backlight_t bl{};
        bool x11Ok{false};
        DunstSnapshot dunst;
    };

    void applyQuickSettingsSnapshot(const QuickSettingsSnapshot& snap) {
        const QString audTxt = snap.audOk
            ? (snap.aud.muted ? QStringLiteral("Muted") : QStringLiteral("%1%").arg(snap.aud.volume_pct))
            : QStringLiteral("Unavailable");
        if (m_qsStatusLabel) {
            m_qsStatusLabel->setText(
                QStringLiteral("Network: %1  •  Bluetooth: %2\nAudio: %3  •  Power: %4")
                    .arg(snap.netTxt, snap.btTxt, audTxt, snap.batTxt));
        }
        if (m_qsBtToggleBtn) {
            const bool btAvail = (snap.btTxt == QStringLiteral("On") || snap.btTxt == QStringLiteral("Off"));
            m_qsBtToggleBtn->setEnabled(btAvail);
            m_qsBtToggleBtn->setText(QStringLiteral("Bluetooth: %1").arg(snap.btTxt));
        }
        if (m_qsPinStatusLbl) {
            const std::size_t np = m_topbarModel.pins().size();
            m_qsPinStatusLbl->setText(np == 0
                ? QStringLiteral("Topbar Pins: none pinned (right-click Topbar to customize)")
                : QStringLiteral("Topbar Pins: %1 pinned shortcut%2").arg(np).arg(np == 1 ? QString() : QStringLiteral("s")));
        }
        if (m_qsVolSlider) {
            m_qsVolSlider->setEnabled(snap.audOk);
            if (snap.audOk) {
                m_qsVolSlider->setValue(static_cast<int>(snap.aud.volume_pct));
            }
        }
        if (m_qsVolPctLabel) {
            m_qsVolPctLabel->setText(snap.audOk ? audTxt : QStringLiteral("N/A"));
        }
        if (m_qsMuteBtn) {
            m_qsMuteBtn->setEnabled(snap.audOk);
            m_qsMuteBtn->setText(snap.audOk && snap.aud.muted ? QStringLiteral("Unmute") : QStringLiteral("Mute"));
        }
        if (m_qsBrightSlider && m_qsBrightLabel) {
            m_qsBrightSlider->setEnabled(snap.blOk || snap.x11Ok);
            if (snap.blOk) {
                m_qsBrightSlider->setValue(std::clamp(static_cast<int>(snap.bl.percent), 30, 100));
                m_qsBrightLabel->setText(QStringLiteral("%1%").arg(snap.bl.percent));
            } else if (snap.x11Ok) {
                m_qsBrightLabel->setText(QStringLiteral("%1% (Software / XRandR)").arg(m_qsBrightSlider->value()));
            } else {
                m_qsBrightLabel->setText(QStringLiteral("Unavailable"));
            }
        }
        if (m_qsDndBtn) {
            m_qsDndBtn->setEnabled(snap.dunst.daemonRunning);
            if (!snap.dunst.cliAvailable) {
                m_qsDndBtn->setText(QStringLiteral("DND: N/A"));
            } else if (!snap.dunst.daemonRunning) {
                m_qsDndBtn->setText(QStringLiteral("DND: Offline"));
            } else {
                m_qsDndBtn->setText(snap.dunst.paused ? QStringLiteral("DND: On") : QStringLiteral("DND: Off"));
            }
        }
    }

    // Probe hardware/D-Bus/Dunst off the Qt UI thread so Quick Settings opens instantaneously.
    void refreshQuickSettingsState() {
        if (m_verifyMode) {
            QuickSettingsSnapshot s;
            s.netTxt = QStringLiteral("Unavailable");
            s.btTxt = QStringLiteral("Unavailable");
            s.batTxt = QStringLiteral("AC / Desktop");
            applyQuickSettingsSnapshot(s);
            return;
        }
        if (m_shuttingDown.load() || m_qsInFlight.exchange(true)) {
            return;
        }
        if (m_qsWorker.joinable()) {
            m_qsWorker.join();
        }
        const bool x11Ok = QGuiApplication::platformName().contains(QStringLiteral("xcb"), Qt::CaseInsensitive);
        m_qsWorker = std::thread([this, x11Ok]() {
            QuickSettingsSnapshot snap;
            snap.x11Ok = x11Ok;
            giri_sys_network_t net{};
            snap.netTxt = (giri_sys_query_network(&net) == GIRI_SYS_OK && net.available)
                ? (net.connected ? QStringLiteral("Connected") : QStringLiteral("Disconnected"))
                : QStringLiteral("Unavailable");
            giri_sys_bluetooth_t bt{};
            snap.btTxt = (giri_sys_query_bluetooth(&bt) == GIRI_SYS_OK && bt.available)
                ? (bt.powered ? QStringLiteral("On") : QStringLiteral("Off"))
                : QStringLiteral("Unavailable");
            giri_sys_battery_t bat{};
            snap.batTxt = (giri_sys_query_battery(nullptr, &bat) == GIRI_SYS_OK && bat.available && bat.present)
                ? QStringLiteral("%1%").arg(bat.percent)
                : QStringLiteral("AC / Desktop");
            snap.audOk = (giri_sys_query_audio(&snap.aud) == GIRI_SYS_OK && snap.aud.available);
            snap.blOk = (giri_sys_query_backlight(nullptr, &snap.bl) == GIRI_SYS_OK && snap.bl.available);
            snap.dunst = queryDunstSnapshot();
            if (!m_shuttingDown.load()) {
                QMetaObject::invokeMethod(this, [this, snap]() {
                    m_qsInFlight.store(false);
                    if (!m_shuttingDown.load()) {
                        applyQuickSettingsSnapshot(snap);
                    }
                }, Qt::QueuedConnection);
            } else {
                m_qsInFlight.store(false);
            }
        });
    }

    void setupNetworkPopup() {
        const QRect g = primaryGeom();
        m_networkPopup.setWindowTitle(QStringLiteral("Giri Network"));
        m_networkPopup.setEscapeCallback([this]() { m_overlays.closeAll(); });
        m_networkPopup.setGeometry(g.x() + g.width() - 396, g.y() + kTopbarHeight + 8, 380, 468);
        auto* lay = new QVBoxLayout(&m_networkPopup);
        lay->setContentsMargins(18, 16, 18, 16);
        lay->setSpacing(9);

        auto* hdr = new QHBoxLayout;
        auto* title = new QLabel(QStringLiteral("Network & Wi-Fi"), &m_networkPopup);
        title->setStyleSheet(QStringLiteral("font-size: 16px; font-weight: 700;"));
        hdr->addWidget(title);
        hdr->addStretch(1);
        m_netScanBtn = new QPushButton(QStringLiteral("Scan"), &m_networkPopup);
        connect(m_netScanBtn, &QPushButton::clicked, this, [this]() {
            char err[256] = {0};
            const auto rc = giri_sys_wifi_scan(err, sizeof(err));
            if (m_netErrorLabel) {
                m_netErrorLabel->setText(rc == GIRI_SYS_OK ? QStringLiteral("Scanning for nearby Wi-Fi networks...") : QString::fromUtf8(err));
                m_netErrorLabel->setVisible(true);
            }
            QTimer::singleShot(900, this, [this]() { refreshNetworkPopup(); });
        });
        hdr->addWidget(m_netScanBtn);
        lay->addLayout(hdr);

        auto* toggles = new QHBoxLayout;
        toggles->setSpacing(6);
        m_netWifiBtn = new QPushButton(QStringLiteral("Wi-Fi: --"), &m_networkPopup);
        connect(m_netWifiBtn, &QPushButton::clicked, this, [this]() {
            char err[256] = {0};
            const auto rc = giri_sys_set_wifi_enabled(!m_netLastWifiEnabled, err, sizeof(err));
            if (rc != GIRI_SYS_OK && m_netErrorLabel) {
                m_netErrorLabel->setText(QString::fromUtf8(err));
                m_netErrorLabel->setVisible(true);
            }
            refreshNetworkPopup();
            refreshTelemetry();
        });
        m_netAirBtn = new QPushButton(QStringLiteral("Airplane: Off"), &m_networkPopup);
        connect(m_netAirBtn, &QPushButton::clicked, this, [this]() {
            char err[256] = {0};
            const auto rc = giri_sys_set_airplane_mode(!m_netLastAirplane, err, sizeof(err));
            if (rc != GIRI_SYS_OK && m_netErrorLabel) {
                m_netErrorLabel->setText(QString::fromUtf8(err));
                m_netErrorLabel->setVisible(true);
            }
            refreshNetworkPopup();
            refreshTelemetry();
        });
        toggles->addWidget(m_netWifiBtn, 1);
        toggles->addWidget(m_netAirBtn, 1);
        lay->addLayout(toggles);

        m_netStatusLabel = new QLabel(QStringLiteral("Checking NetworkManager..."), &m_networkPopup);
        m_netStatusLabel->setWordWrap(true);
        m_netStatusLabel->setStyleSheet(QStringLiteral("font-size: 12px;"));
        lay->addWidget(m_netStatusLabel);

        m_netList = new QListWidget(&m_networkPopup);
        m_netList->setAccessibleName(QStringLiteral("Available Networks and Connections"));
        m_netList->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(m_netList, &QListWidget::itemActivated, this, [this](QListWidgetItem* item) {
            if (!item) return;
            const QString kind = item->data(Qt::UserRole).toString();
            const QString idOrSsid = item->data(Qt::UserRole + 1).toString();
            const QString extra = item->data(Qt::UserRole + 2).toString();
            const bool secured = item->data(Qt::UserRole + 3).toBool();
            const bool active = item->data(Qt::UserRole + 4).toBool();
            char err[256] = {0};
            if (kind == QStringLiteral("device")) {
                if (active && !extra.isEmpty()) {
                    const auto rc = giri_sys_net_disconnect(extra.toUtf8().constData(), err, sizeof(err));
                    if (rc != GIRI_SYS_OK && m_netErrorLabel) {
                        m_netErrorLabel->setText(QString::fromUtf8(err));
                        m_netErrorLabel->setVisible(true);
                    }
                    refreshNetworkPopup();
                    refreshTelemetry();
                }
            } else if (kind == QStringLiteral("ap")) {
                if (active && !extra.isEmpty()) {
                    (void)giri_sys_net_disconnect(extra.toUtf8().constData(), err, sizeof(err));
                    refreshNetworkPopup();
                    refreshTelemetry();
                } else if (!extra.isEmpty()) {
                    const auto rc = giri_sys_net_activate_connection(extra.toUtf8().constData(), nullptr, err, sizeof(err));
                    if (rc != GIRI_SYS_OK && m_netErrorLabel) {
                        m_netErrorLabel->setText(QString::fromUtf8(err));
                        m_netErrorLabel->setVisible(true);
                    }
                    refreshNetworkPopup();
                    refreshTelemetry();
                } else if (secured) {
                    m_pendingWifiSsid = idOrSsid;
                    if (m_netPassPrompt) m_netPassPrompt->setText(QStringLiteral("Password for %1:").arg(idOrSsid));
                    if (m_netPassEdit) { m_netPassEdit->clear(); m_netPassEdit->setFocus(); }
                    if (m_netPassBox) m_netPassBox->setVisible(true);
                } else {
                    const auto rc = giri_sys_wifi_connect(idOrSsid.toUtf8().constData(), nullptr, err, sizeof(err));
                    if (rc != GIRI_SYS_OK && m_netErrorLabel) {
                        m_netErrorLabel->setText(QString::fromUtf8(err));
                        m_netErrorLabel->setVisible(true);
                    }
                    refreshNetworkPopup();
                    refreshTelemetry();
                }
            } else if (kind == QStringLiteral("saved") && !extra.isEmpty()) {
                const auto rc = giri_sys_net_activate_connection(extra.toUtf8().constData(), nullptr, err, sizeof(err));
                if (rc != GIRI_SYS_OK && m_netErrorLabel) {
                    m_netErrorLabel->setText(QString::fromUtf8(err));
                    m_netErrorLabel->setVisible(true);
                }
                refreshNetworkPopup();
                refreshTelemetry();
            }
        });
        connect(m_netList, &QListWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
            QListWidgetItem* item = m_netList->itemAt(pos);
            if (!item) return;
            const QString savedPath = item->data(Qt::UserRole + 2).toString();
            if (savedPath.isEmpty()) return;
            QMenu menu;
            menu.setStyleSheet(contextMenuStyleSheet(isLightMode()));
            if (item->data(Qt::UserRole + 4).toBool()) {
                menu.addAction(QStringLiteral("Disconnect"), [this, savedPath]() {
                    char err[256] = {0};
                    (void)giri_sys_net_disconnect(savedPath.toUtf8().constData(), err, sizeof(err));
                    refreshNetworkPopup();
                    refreshTelemetry();
                });
            } else {
                menu.addAction(QStringLiteral("Connect"), [this, savedPath]() {
                    char err[256] = {0};
                    (void)giri_sys_net_activate_connection(savedPath.toUtf8().constData(), nullptr, err, sizeof(err));
                    refreshNetworkPopup();
                    refreshTelemetry();
                });
            }
            if (item->data(Qt::UserRole).toString() == QStringLiteral("saved") ||
                item->data(Qt::UserRole).toString() == QStringLiteral("ap")) {
                menu.addAction(QStringLiteral("Forget Network"), [this, savedPath]() {
                    char err[256] = {0};
                    (void)giri_sys_delete_connection(savedPath.toUtf8().constData(), err, sizeof(err));
                    refreshNetworkPopup();
                });
            }
            menu.exec(m_netList->mapToGlobal(pos));
        });
        lay->addWidget(m_netList, 1);

        m_netPassBox = new QWidget(&m_networkPopup);
        auto* pLay = new QVBoxLayout(m_netPassBox);
        pLay->setContentsMargins(0, 4, 0, 0);
        pLay->setSpacing(6);
        m_netPassPrompt = new QLabel(QStringLiteral("Wi-Fi Password:"), m_netPassBox);
        m_netPassPrompt->setStyleSheet(QStringLiteral("font-size: 12px; font-weight: 600;"));
        pLay->addWidget(m_netPassPrompt);
        m_netPassEdit = new QLineEdit(m_netPassBox);
        m_netPassEdit->setEchoMode(QLineEdit::Password);
        m_netPassEdit->setPlaceholderText(QStringLiteral("Enter network password"));
        pLay->addWidget(m_netPassEdit);
        auto* pBtns = new QHBoxLayout;
        auto* btnCancel = new QPushButton(QStringLiteral("Cancel"), m_netPassBox);
        connect(btnCancel, &QPushButton::clicked, this, [this]() {
            if (m_netPassEdit) m_netPassEdit->clear();
            m_pendingWifiSsid.clear();
            if (m_netPassBox) m_netPassBox->setVisible(false);
        });
        auto* btnJoin = new QPushButton(QStringLiteral("Connect"), m_netPassBox);
        connect(btnJoin, &QPushButton::clicked, this, [this]() {
            const QString ssid = m_pendingWifiSsid;
            QByteArray psk = m_netPassEdit ? m_netPassEdit->text().toUtf8() : QByteArray();
            if (m_netPassEdit) m_netPassEdit->clear();
            if (m_netPassBox) m_netPassBox->setVisible(false);
            if (!ssid.isEmpty()) {
                char err[256] = {0};
                const auto rc = giri_sys_wifi_connect(ssid.toUtf8().constData(), psk.isEmpty() ? nullptr : psk.constData(), err, sizeof(err));
                volatile char* pskPtr = psk.data();
                for (int bi = 0; bi < psk.size(); ++bi) {
                    pskPtr[bi] = 0;
                }
                psk.clear();
                if (m_netErrorLabel) {
                    m_netErrorLabel->setText(rc == GIRI_SYS_OK ? QStringLiteral("Connected to %1.").arg(ssid) : QString::fromUtf8(err));
                    m_netErrorLabel->setVisible(true);
                }
                refreshNetworkPopup();
                refreshTelemetry();
            }
        });
        pBtns->addWidget(btnCancel);
        pBtns->addWidget(btnJoin);
        pLay->addLayout(pBtns);
        m_netPassBox->setVisible(false);
        lay->addWidget(m_netPassBox);

        m_netErrorLabel = new QLabel(&m_networkPopup);
        m_netErrorLabel->setWordWrap(true);
        m_netErrorLabel->setStyleSheet(QStringLiteral("font-size: 11px; color: #f87171;"));
        m_netErrorLabel->setVisible(false);
        lay->addWidget(m_netErrorLabel);

        auto* btnSettings = new QPushButton(QStringLiteral("Network Settings..."), &m_networkPopup);
        connect(btnSettings, &QPushButton::clicked, this, [this]() {
            m_overlays.closeAll();
            launchSettingsSection(5);
        });
        lay->addWidget(btnSettings);
    }

    struct NetworkPopupSnapshot {
        bool nmOk{false};
        giri_sys_network_t net{};
        std::vector<giri_sys_net_device_t> devs;
        std::vector<giri_sys_wifi_ap_t> aps;
        std::vector<giri_sys_saved_conn_t> saved;
    };

    void applyNetworkPopupSnapshot(const NetworkPopupSnapshot& snap) {
        if (!m_netList || !m_netStatusLabel) return;
        m_netLastWifiEnabled = snap.net.wifi_enabled;
        m_netLastAirplane = snap.net.airplane_mode;
        if (m_netWifiBtn) {
            m_netWifiBtn->setEnabled(snap.nmOk && snap.net.wifi_hw_enabled);
            m_netWifiBtn->setText(!snap.nmOk ? QStringLiteral("Wi-Fi: N/A")
                : (!snap.net.wifi_hw_enabled ? QStringLiteral("No Wi-Fi HW")
                : (snap.net.wifi_enabled ? QStringLiteral("Wi-Fi: On") : QStringLiteral("Wi-Fi: Off"))));
        }
        if (m_netAirBtn) {
            m_netAirBtn->setEnabled(snap.nmOk);
            m_netAirBtn->setText(snap.net.airplane_mode ? QStringLiteral("Airplane: On") : QStringLiteral("Airplane: Off"));
        }
        if (m_netScanBtn) {
            m_netScanBtn->setEnabled(snap.nmOk && snap.net.wifi_hw_enabled && snap.net.wifi_enabled);
        }
        m_netList->clear();
        if (!snap.nmOk) {
            m_netStatusLabel->setText(QStringLiteral("NetworkManager service is unavailable."));
            return;
        }
        const QString statusStr = snap.net.connected
            ? (snap.net.ssid[0] ? QStringLiteral("Connected to %1 (%2)").arg(QString::fromUtf8(snap.net.ssid), QString::fromUtf8(snap.net.ip_addr))
                                : QStringLiteral("Connected (%1)").arg(QString::fromUtf8(snap.net.ip_addr)))
            : (snap.net.connecting ? QStringLiteral("Connecting...") : QStringLiteral("Disconnected"));
        m_netStatusLabel->setText(statusStr);
        for (const auto& d : snap.devs) {
            const QString typeStr = (d.type == GIRI_NET_WIFI) ? QStringLiteral("Wi-Fi") : QStringLiteral("Ethernet");
            const QString line = d.connected
                ? QStringLiteral("%1 (%2) — Connected • %3").arg(typeStr, QString::fromUtf8(d.iface), QString::fromUtf8(d.ip_addr))
                : QStringLiteral("%1 (%2) — Disconnected").arg(typeStr, QString::fromUtf8(d.iface));
            auto* item = new QListWidgetItem(line);
            item->setData(Qt::UserRole, QStringLiteral("device"));
            item->setData(Qt::UserRole + 1, QString::fromUtf8(d.iface));
            item->setData(Qt::UserRole + 2, d.connected ? QString::fromUtf8(d.device_path) : QString());
            item->setData(Qt::UserRole + 3, false);
            item->setData(Qt::UserRole + 4, d.connected);
            m_netList->addItem(item);
        }
        if (snap.net.wifi_hw_enabled) {
            for (const auto& ap : snap.aps) {
                const QString lockTxt = ap.secured ? QStringLiteral(" • Locked") : QStringLiteral(" • Open");
                const QString actTxt = ap.active ? QStringLiteral(" (Connected)") : (ap.saved ? QStringLiteral(" (Saved)") : QString());
                auto* item = new QListWidgetItem(QStringLiteral("%1  %2%%%3%4")
                    .arg(QString::fromUtf8(ap.ssid)).arg(ap.signal_pct).arg(lockTxt, actTxt));
                item->setData(Qt::UserRole, QStringLiteral("ap"));
                item->setData(Qt::UserRole + 1, QString::fromUtf8(ap.ssid));
                item->setData(Qt::UserRole + 2, QString::fromUtf8(ap.saved_conn_path));
                item->setData(Qt::UserRole + 3, ap.secured);
                item->setData(Qt::UserRole + 4, ap.active);
                m_netList->addItem(item);
            }
            if (snap.aps.empty()) {
                auto* empty = new QListWidgetItem(snap.net.wifi_enabled
                    ? QStringLiteral("No Wi-Fi networks found yet — click Scan.")
                    : QStringLiteral("Wi-Fi is turned off."));
                empty->setFlags(Qt::NoItemFlags);
                m_netList->addItem(empty);
            }
        } else {
            auto* nohw = new QListWidgetItem(QStringLiteral("No Wi-Fi radio detected on this system."));
            nohw->setFlags(Qt::NoItemFlags);
            m_netList->addItem(nohw);
        }
        for (const auto& sc : snap.saved) {
            auto* item = new QListWidgetItem(QStringLiteral("Saved: %1 (%2)")
                .arg(QString::fromUtf8(sc.name), QString::fromUtf8(sc.type)));
            item->setData(Qt::UserRole, QStringLiteral("saved"));
            item->setData(Qt::UserRole + 1, QString::fromUtf8(sc.name));
            item->setData(Qt::UserRole + 2, QString::fromUtf8(sc.conn_path));
            item->setData(Qt::UserRole + 3, false);
            item->setData(Qt::UserRole + 4, sc.active);
            m_netList->addItem(item);
        }
    }

    void refreshNetworkPopup() {
        if (m_verifyMode || m_shuttingDown.load() || m_netInFlight.exchange(true)) return;
        if (m_netWorker.joinable()) m_netWorker.join();
        m_netWorker = std::thread([this]() {
            NetworkPopupSnapshot snap;
            snap.nmOk = (giri_sys_query_network(&snap.net) == GIRI_SYS_OK && snap.net.available);
            if (snap.nmOk) {
                giri_sys_net_device_t devBuf[16]{};
                size_t devCnt = 0;
                if (giri_sys_list_net_devices(devBuf, 16U, &devCnt) == GIRI_SYS_OK) {
                    snap.devs.assign(devBuf, devBuf + devCnt);
                }
                if (snap.net.wifi_hw_enabled && snap.net.wifi_enabled) {
                    giri_sys_wifi_ap_t apBuf[32]{};
                    size_t apCnt = 0;
                    if (giri_sys_list_wifi_aps(apBuf, 32U, &apCnt) == GIRI_SYS_OK) {
                        snap.aps.assign(apBuf, apBuf + apCnt);
                    }
                }
                giri_sys_saved_conn_t scBuf[32]{};
                size_t scCnt = 0;
                if (giri_sys_list_saved_connections(scBuf, 32U, &scCnt) == GIRI_SYS_OK) {
                    snap.saved.assign(scBuf, scBuf + scCnt);
                }
            }
            if (!m_shuttingDown.load()) {
                QMetaObject::invokeMethod(this, [this, snap]() {
                    m_netInFlight.store(false);
                    if (!m_shuttingDown.load()) applyNetworkPopupSnapshot(snap);
                }, Qt::QueuedConnection);
            } else {
                m_netInFlight.store(false);
            }
        });
    }

    void setupNotificationsPanel() {
        const QRect g = primaryGeom();
        m_notifPanel.setWindowTitle(QStringLiteral("Giri Notifications"));
        m_notifPanel.setEscapeCallback([this]() { m_overlays.closeAll(); });
        // Anchor top-right directly under the rightmost Alerts icon
        m_notifPanel.setGeometry(g.x() + g.width() - 392, g.y() + kTopbarHeight + 8, 380, 420);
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

        m_notifAppFilter = new QComboBox(&m_notifPanel);
        m_notifAppFilter->setAccessibleName(QStringLiteral("Filter notifications by application"));
        m_notifAppFilter->addItem(QStringLiteral("All Applications"));
        connect(m_notifAppFilter, &QComboBox::currentTextChanged, this, [this](const QString& appName) {
            if (!m_notifList) return;
            for (int i = 0; i < m_notifList->count(); ++i) {
                QListWidgetItem* item = m_notifList->item(i);
                const QString itemApp = item->data(Qt::UserRole).toString();
                const bool hide = (appName != QStringLiteral("All Applications") && !itemApp.isEmpty() && itemApp != appName);
                item->setHidden(hide);
            }
        });
        lay->addWidget(m_notifAppFilter);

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

    void applyNotificationsSnapshot(const DunstSnapshot& snap) {
        if (!m_notifList || !m_notifStatusLabel) {
            return;
        }
        m_notifList->clear();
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
        if (m_notifAppFilter) {
            const QString curFilter = m_notifAppFilter->currentText();
            m_notifAppFilter->blockSignals(true);
            m_notifAppFilter->clear();
            m_notifAppFilter->addItem(QStringLiteral("All Applications"));
            QSet<QString> seenApps;
            for (const auto& it : snap.history) {
                if (!it.appName.isEmpty() && !seenApps.contains(it.appName)) {
                    seenApps.insert(it.appName);
                    m_notifAppFilter->addItem(it.appName);
                }
            }
            const int fIdx = m_notifAppFilter->findText(curFilter);
            m_notifAppFilter->setCurrentIndex(fIdx >= 0 ? fIdx : 0);
            m_notifAppFilter->blockSignals(false);
        }
        for (const auto& it : snap.history) {
            const QString header = it.appName.isEmpty() ? it.summary : (it.appName + QStringLiteral("  •  ") + it.summary);
            const QString text = it.body.isEmpty() ? header : (header + QLatin1Char('\n') + it.body);
            auto* row = new QListWidgetItem(text);
            row->setData(Qt::UserRole, it.appName);
            row->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
            m_notifList->addItem(row);
        }
    }

    void refreshNotificationsPanel() {
        if (!m_notifList || !m_notifStatusLabel) {
            return;
        }
        if (m_verifyMode) {
            applyNotificationsSnapshot(DunstSnapshot{});
            return;
        }
        if (m_shuttingDown.load() || m_notifInFlight.exchange(true)) {
            return;
        }
        if (m_notifWorker.joinable()) {
            m_notifWorker.join();
        }
        m_notifWorker = std::thread([this]() {
            const DunstSnapshot snap = queryDunstSnapshot();
            if (!m_shuttingDown.load()) {
                QMetaObject::invokeMethod(this, [this, snap]() {
                    m_notifInFlight.store(false);
                    if (!m_shuttingDown.load()) {
                        applyNotificationsSnapshot(snap);
                    }
                }, Qt::QueuedConnection);
            } else {
                m_notifInFlight.store(false);
            }
        });
    }

    void setupSessionDialog() {
        const QRect g = primaryGeom();
        m_sessionDialog.setWindowTitle(QStringLiteral("Session Actions"));
        m_sessionDialog.setEscapeCallback([this]() { m_overlays.closeAll(); });
        m_sessionDialog.setGeometry(g.x() + (g.width() - 360) / 2, g.y() + (g.height() - 356) / 2, 360, 356);
        auto* lay = new QVBoxLayout(&m_sessionDialog);
        lay->setContentsMargins(20, 18, 20, 18);
        lay->setSpacing(8);

        auto* title = new QLabel(QStringLiteral("Session Control"), &m_sessionDialog);
        title->setAlignment(Qt::AlignCenter);
        title->setStyleSheet(QStringLiteral("font-size: 16px; font-weight: 700;"));
        lay->addWidget(title);

        const QColor icCol = isLightMode() ? QColor(15, 23, 42) : QColor(226, 232, 240);
        const QColor pwrCol = isLightMode() ? QColor(185, 28, 28) : QColor(248, 113, 113);

        auto* btnLock = new QPushButton(giri::glass::icons::symbolicIcon(
            giri::glass::SymbolicIconId::LockPadlock, icCol, 16), QStringLiteral("  Lock Session"), &m_sessionDialog);
        connect(btnLock, &QPushButton::clicked, this, [this]() { engageLock(); });
        lay->addWidget(btnLock);

        auto* btnSwitch = new QPushButton(giri::glass::icons::symbolicIcon(
            giri::glass::SymbolicIconId::SwitchAccount, icCol, 16), QStringLiteral("  Switch Account"), &m_sessionDialog);
        connect(btnSwitch, &QPushButton::clicked, this, [this]() {
            m_overlays.closeAll();
            launchSpecList({{QStringLiteral("giri-account-switcher-native"), {}}}, QStringLiteral("Account Switcher"));
        });
        lay->addWidget(btnSwitch);

        auto* btnLogout = new QPushButton(giri::glass::icons::symbolicIcon(
            giri::glass::SymbolicIconId::LogOutDoor, icCol, 16), QStringLiteral("  Log Out"), &m_sessionDialog);
        connect(btnLogout, &QPushButton::clicked, this, [this]() { confirmAndRunSessionAction(QStringLiteral("Log Out")); });
        lay->addWidget(btnLogout);

        auto* btnReboot = new QPushButton(giri::glass::icons::symbolicIcon(
            giri::glass::SymbolicIconId::RestartArrow, icCol, 16), QStringLiteral("  Restart System"), &m_sessionDialog);
        connect(btnReboot, &QPushButton::clicked, this, [this]() { confirmAndRunSessionAction(QStringLiteral("Restart")); });
        lay->addWidget(btnReboot);

        m_sessionPowerBtn = new QPushButton(giri::glass::icons::symbolicIcon(
            giri::glass::SymbolicIconId::PowerOff, pwrCol, 16), QStringLiteral("  Shut Down"), &m_sessionDialog);
        connect(m_sessionPowerBtn, &QPushButton::clicked, this, [this]() { confirmAndRunSessionAction(QStringLiteral("Shut Down")); });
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
            // Trigger GLX damage/pixmap rebind under Picom 9.1 GLX only (skip jitter on XRender)
            if (giri::glass::GlassThemeManager::hasInstance() &&
                giri::glass::GlassThemeManager::instance().compositorBackend() == giri::glass::CompositorBackend::Glx &&
                targetSize.width() > 2 && targetSize.height() > 2) {
                win.resize(targetSize.width() - 1, targetSize.height());
                win.resize(targetSize.width(), targetSize.height());
            }
            win.update();
            win.repaint();
            if (win.isActiveWindow() && focusSearch && m_launcherSearch && !m_launcherSearch->hasFocus()) {
                m_launcherSearch->setFocus();
                m_launcherSearch->selectAll();
            }
        });
    }

    void setupCalendarPopup() {
        const QRect g = primaryGeom();
        m_calendarPopup.setWindowTitle(QStringLiteral("Giri Calendar"));
        m_calendarPopup.setEscapeCallback([this]() { m_calendarPopup.hide(); });
        m_calendarPopup.setGeometry(g.x() + (g.width() - 328) / 2, g.y() + kTopbarHeight + 8, 328, 306);
        auto* lay = new QVBoxLayout(&m_calendarPopup);
        lay->setContentsMargins(14, 14, 14, 12);
        lay->setSpacing(8);
        m_calDateLabel = new QLabel(&m_calendarPopup);
        m_calDateLabel->setAlignment(Qt::AlignCenter);
        m_calDateLabel->setStyleSheet(QStringLiteral("font-size: 14px; font-weight: 700;"));
        lay->addWidget(m_calDateLabel);
        m_calendarWidget = new QCalendarWidget(&m_calendarPopup);
        m_calendarWidget->setGridVisible(false);
        m_calendarWidget->setVerticalHeaderFormat(QCalendarWidget::NoVerticalHeader);
        m_calendarWidget->setAccessibleName(QStringLiteral("Calendar"));
        lay->addWidget(m_calendarWidget, 1);
        m_calTzLabel = new QLabel(&m_calendarPopup);
        m_calTzLabel->setAlignment(Qt::AlignCenter);
        m_calTzLabel->setStyleSheet(QStringLiteral("font-size: 11px;"));
        lay->addWidget(m_calTzLabel);

        auto* calBtns = new QHBoxLayout;
        auto* todayBtn = new QPushButton(QStringLiteral("Today"), &m_calendarPopup);
        todayBtn->setAccessibleName(QStringLiteral("Jump to today"));
        connect(todayBtn, &QPushButton::clicked, this, [this]() {
            if (m_calendarWidget) m_calendarWidget->setSelectedDate(QDate::currentDate());
        });
        calBtns->addStretch();
        calBtns->addWidget(todayBtn);
        calBtns->addStretch();
        lay->addLayout(calBtns);
    }

    void setupAudioPopup() {
        const QRect g = primaryGeom();
        m_audioPopup.setWindowTitle(QStringLiteral("Giri Audio"));
        m_audioPopup.setEscapeCallback([this]() { m_audioPopup.hide(); });
        m_audioPopup.setGeometry(g.x() + g.width() - 360, g.y() + kTopbarHeight + 8, 330, 224);
        auto* lay = new QVBoxLayout(&m_audioPopup);
        lay->setContentsMargins(16, 14, 16, 14);
        lay->setSpacing(8);
        auto* title = new QLabel(QStringLiteral("Audio & Volume"), &m_audioPopup);
        title->setStyleSheet(QStringLiteral("font-size: 14px; font-weight: 700;"));
        lay->addWidget(title);
        m_audioDevLabel = new QLabel(QStringLiteral("Checking audio devices..."), &m_audioPopup);
        m_audioDevLabel->setWordWrap(true);
        m_audioDevLabel->setStyleSheet(QStringLiteral("font-size: 11px;"));
        lay->addWidget(m_audioDevLabel);
        auto* outHdr = new QHBoxLayout;
        outHdr->addWidget(new QLabel(QStringLiteral("Output"), &m_audioPopup));
        outHdr->addStretch(1);
        m_audioOutPct = new QLabel(QStringLiteral("N/A"), &m_audioPopup);
        outHdr->addWidget(m_audioOutPct);
        lay->addLayout(outHdr);
        auto* outRow = new QHBoxLayout;
        m_audioOutSlider = new QSlider(Qt::Horizontal, &m_audioPopup);
        m_audioOutSlider->setRange(0, 100);
        m_audioOutSlider->setAccessibleName(QStringLiteral("Output volume"));
        connect(m_audioOutSlider, &QSlider::valueChanged, this, [this](int v) {
            if (m_audioOutPct && m_audioOutSlider->isEnabled()) m_audioOutPct->setText(QStringLiteral("%1%").arg(v));
        });
        connect(m_audioOutSlider, &QSlider::sliderReleased, this, [this]() {
            (void)giri_sys_set_audio_volume(static_cast<uint32_t>(m_audioOutSlider->value()));
            refreshTelemetry();
        });
        m_audioOutMute = new QPushButton(QStringLiteral("Mute"), &m_audioPopup);
        connect(m_audioOutMute, &QPushButton::clicked, this, [this]() {
            giri_sys_audio_t aud{};
            if (giri_sys_query_audio(&aud) == GIRI_SYS_OK && aud.available) {
                (void)giri_sys_set_audio_mute(!aud.muted);
                refreshAudioPopup();
                refreshTelemetry();
            }
        });
        outRow->addWidget(m_audioOutSlider, 1);
        outRow->addWidget(m_audioOutMute);
        lay->addLayout(outRow);
        auto* micHdr = new QHBoxLayout;
        micHdr->addWidget(new QLabel(QStringLiteral("Microphone"), &m_audioPopup));
        micHdr->addStretch(1);
        m_audioMicPct = new QLabel(QStringLiteral("N/A"), &m_audioPopup);
        micHdr->addWidget(m_audioMicPct);
        lay->addLayout(micHdr);
        auto* micRow = new QHBoxLayout;
        m_audioMicSlider = new QSlider(Qt::Horizontal, &m_audioPopup);
        m_audioMicSlider->setRange(0, 100);
        m_audioMicSlider->setAccessibleName(QStringLiteral("Microphone volume"));
        connect(m_audioMicSlider, &QSlider::valueChanged, this, [this](int v) {
            if (m_audioMicPct && m_audioMicSlider->isEnabled()) m_audioMicPct->setText(QStringLiteral("%1%").arg(v));
        });
        connect(m_audioMicSlider, &QSlider::sliderReleased, this, [this]() {
            (void)giri_sys_set_mic_volume(static_cast<uint32_t>(m_audioMicSlider->value()));
        });
        m_audioMicMute = new QPushButton(QStringLiteral("Mute"), &m_audioPopup);
        connect(m_audioMicMute, &QPushButton::clicked, this, [this]() {
            giri_sys_mic_t mic{};
            if (giri_sys_query_mic(&mic) == GIRI_SYS_OK && mic.available) {
                (void)giri_sys_set_mic_mute(!mic.muted);
                refreshAudioPopup();
            }
        });
        micRow->addWidget(m_audioMicSlider, 1);
        micRow->addWidget(m_audioMicMute);
        lay->addLayout(micRow);
        auto* sndBtn = new QPushButton(QStringLiteral("Sound Settings..."), &m_audioPopup);
        connect(sndBtn, &QPushButton::clicked, this, [this]() {
            m_audioPopup.hide();
            launchSettingsSection(4);
        });
        lay->addWidget(sndBtn);
    }

    void refreshAudioPopup() {
        giri_sys_audio_t aud{};
        const bool audOk = (giri_sys_query_audio(&aud) == GIRI_SYS_OK && aud.available);
        if (m_audioDevLabel) {
            m_audioDevLabel->setText(audOk
                ? QStringLiteral("PipeWire / PulseAudio • %1").arg(aud.muted ? QStringLiteral("Muted") : QStringLiteral("Active"))
                : QStringLiteral("Audio service unavailable."));
        }
        if (m_audioOutSlider) {
            m_audioOutSlider->setEnabled(audOk);
            if (audOk) m_audioOutSlider->setValue(static_cast<int>(aud.volume_pct));
        }
        if (m_audioOutPct) m_audioOutPct->setText(audOk ? (aud.muted ? QStringLiteral("Muted") : QStringLiteral("%1%").arg(aud.volume_pct)) : QStringLiteral("N/A"));
        if (m_audioOutMute) {
            m_audioOutMute->setEnabled(audOk);
            m_audioOutMute->setText(audOk && aud.muted ? QStringLiteral("Unmute") : QStringLiteral("Mute"));
        }
        giri_sys_mic_t mic{};
        const bool micOk = (giri_sys_query_mic(&mic) == GIRI_SYS_OK && mic.available);
        if (m_audioMicSlider) {
            m_audioMicSlider->setEnabled(micOk);
            if (micOk) m_audioMicSlider->setValue(static_cast<int>(mic.volume_pct));
        }
        if (m_audioMicPct) m_audioMicPct->setText(micOk ? (mic.muted ? QStringLiteral("Muted") : QStringLiteral("%1%").arg(mic.volume_pct)) : QStringLiteral("N/A"));
        if (m_audioMicMute) {
            m_audioMicMute->setEnabled(micOk);
            m_audioMicMute->setText(micOk && mic.muted ? QStringLiteral("Unmute") : QStringLiteral("Mute"));
        }
    }

    void toggleAudioPopup() {
        if (m_audioPopup.isVisible()) {
            m_audioPopup.hide();
            return;
        }
        m_overlays.closeAll();
        if (m_calendarPopup.isVisible()) m_calendarPopup.hide();
        refreshAudioPopup();
        const QRect g = primaryGeom();
        const int anchorX = m_audioBtn ? (m_audioBtn->mapToGlobal(QPoint(m_audioBtn->width() / 2, 0)).x() - 165) : (g.x() + g.width() - 360);
        const int clampedX = std::clamp(anchorX, g.x() + 8, g.x() + g.width() - 338);
        m_audioPopup.setGeometry(clampedX, g.y() + kTopbarHeight + 8, 330, 224);
        applyX11OverlayHints(m_audioPopup);
        m_audioPopup.show();
        m_audioPopup.raise();
        m_audioPopup.activateWindow();
    }

    void toggleCalendarPopup() {
        if (m_calendarPopup.isVisible()) {
            m_calendarPopup.hide();
            return;
        }
        m_overlays.closeAll();
        if (m_audioPopup.isVisible()) m_audioPopup.hide();
        QDateTime now = QDateTime::currentDateTime();
        const auto& tzStr = m_topbarModel.config().timezone;
        if (!tzStr.empty()) {
            const QTimeZone tz(QByteArray::fromStdString(tzStr));
            if (tz.isValid()) now = now.toTimeZone(tz);
        }
        const std::string activeLoc = girishell::GiriLocale::loadActiveLocale(
            girishell::GiriLocale::defaultConfigPath(m_store.configDir()));
        const QLocale qLoc(QString::fromStdString(activeLoc));
        if (m_calDateLabel) m_calDateLabel->setText(qLoc.toString(now.date(), QLocale::LongFormat));
        if (m_calTzLabel) m_calTzLabel->setText(QStringLiteral("Time zone: %1  •  Locale: %2")
            .arg(QString::fromUtf8(now.timeZone().id()), QString::fromStdString(activeLoc)));
        if (m_calendarWidget) {
            m_calendarWidget->setLocale(qLoc);
            m_calendarWidget->setSelectedDate(now.date());
        }
        const QRect g = primaryGeom();
        m_calendarPopup.setGeometry(g.x() + (g.width() - 328) / 2, g.y() + kTopbarHeight + 8, 328, 306);
        applyX11OverlayHints(m_calendarPopup);
        m_calendarPopup.show();
        m_calendarPopup.raise();
        m_calendarPopup.activateWindow();
    }

    void applyOverlayState(giri::shell::OverlayState next) {
        const bool showLaunch = !m_verifyMode && next == giri::shell::OverlayState::Launcher;
        const bool showQs = !m_verifyMode && next == giri::shell::OverlayState::QuickSettings;
        const bool showNet = !m_verifyMode && next == giri::shell::OverlayState::Network;
        const bool showNotif = !m_verifyMode && next == giri::shell::OverlayState::Notifications;
        const bool showSess = !m_verifyMode && next == giri::shell::OverlayState::Session;
        if (next != giri::shell::OverlayState::Idle && m_calendarPopup.isVisible()) {
            m_calendarPopup.hide();
        }
        if (next != giri::shell::OverlayState::Idle && m_audioPopup.isVisible()) {
            m_audioPopup.hide();
        }

        // Apply EWMH _NET_WM_WINDOW_TYPE_DIALOG & _NET_WM_STATE_ABOVE BEFORE first map
        // so Openbox & Picom never bind the overlay as WINDOW_TYPE_NORMAL / blank shadow frame.
        if (showLaunch) {
            m_apps = giri::shell::discoverApplications({}, true);
            populateLauncher(m_launcherSearch ? m_launcherSearch->text().toStdString() : std::string());
            rebuildLauncherPinnedGrid();
            applyX11OverlayHints(m_launcher);
        } else if (showQs) {
            refreshQuickSettingsState();
            applyX11OverlayHints(m_quickSettings);
        } else if (showNet) {
            refreshNetworkPopup();
            applyX11OverlayHints(m_networkPopup);
        } else if (showNotif) {
            refreshNotificationsPanel();
            applyX11OverlayHints(m_notifPanel);
        } else if (showSess) {
            applyX11OverlayHints(m_sessionDialog);
        }

        m_launcher.setVisible(showLaunch);
        m_quickSettings.setVisible(showQs);
        m_networkPopup.setVisible(showNet);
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
        } else if (showNet) {
            applyX11OverlayHints(m_networkPopup);
            m_networkPopup.raise();
            m_networkPopup.activateWindow();
            rebindOverlaySurface(m_networkPopup, giri::shell::OverlayState::Network, false);
        } else if (showNotif) {
            const QString dunstctl = QStandardPaths::findExecutable(QStringLiteral("dunstctl"));
            if (!dunstctl.isEmpty()) {
                (void)QProcess::startDetached(dunstctl, {QStringLiteral("close-all")});
            }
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
            m_dock.height(), 24, false, dockHidden);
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

        const int lw = std::min(620, g.width() - 28);
        const int lh = std::min(520, g.height() - kTopbarHeight - 102);
        m_launcherBaseSize = QSize(lw, lh);
        m_launcher.setGeometry(g.x() + (g.width() - lw) / 2, g.y() + g.height() - lh - 88, lw, lh);
        m_quickSettings.setGeometry(g.x() + g.width() - 376, g.y() + kTopbarHeight + 8, 360, std::min(620, g.height() - 140));
        m_networkPopup.setGeometry(g.x() + g.width() - 396, g.y() + kTopbarHeight + 8, 380, 468);
        m_notifPanel.setGeometry(g.x() + g.width() - 392, g.y() + kTopbarHeight + 8, 380, 420);
        m_sessionDialog.setGeometry(g.x() + (g.width() - 360) / 2, g.y() + (g.height() - 356) / 2, 360, 356);
        m_calendarPopup.setGeometry(g.x() + (g.width() - 328) / 2, g.y() + kTopbarHeight + 8, 328, 306);
        m_audioPopup.setGeometry(g.x() + g.width() - 360, g.y() + kTopbarHeight + 8, 330, 224);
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
        if (m_clockBtn) {
            const QString txt = QString::fromStdString(giri::shell::TopbarModel::formatClockDisplay(snap, eff));
            if (m_clockBtn->text() != txt) {
                m_clockBtn->setText(txt);
                layoutTopbarZones();
            }
            m_clockBtn->setToolTip(QStringLiteral("Time zone: %1 (Click for Calendar)").arg(QString::fromUtf8(now.timeZone().id())));
            m_clockBtn->update();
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
        const QColor icTint = light ? QColor(15, 23, 42) : QColor(241, 245, 249);
        if (m_netBtn) {
            if (s.netOk && s.net.available) {
                const bool online = s.net.connected;
                const bool connecting = (!online && s.net.connecting);
                giri::glass::SymbolicIconId icId = giri::glass::SymbolicIconId::NetworkOffline;
                if (online) {
                    if (s.net.type == GIRI_NET_ETHERNET) {
                        icId = giri::glass::SymbolicIconId::NetworkEthernet;
                    } else if (s.net.signal_pct >= 0 && s.net.signal_pct < 35) {
                        icId = giri::glass::SymbolicIconId::NetworkWifiLow;
                    } else if (s.net.signal_pct >= 35 && s.net.signal_pct < 70) {
                        icId = giri::glass::SymbolicIconId::NetworkWifiMid;
                    } else {
                        icId = giri::glass::SymbolicIconId::NetworkWifi;
                    }
                }
                QString desc;
                if (online) {
                    const QString ssid = QString::fromUtf8(s.net.ssid).trimmed();
                    const QString ip = QString::fromUtf8(s.net.ip_addr).trimmed();
                    if (s.net.type == GIRI_NET_ETHERNET) {
                        desc = ip.isEmpty() ? QStringLiteral("Ethernet: Connected") : QStringLiteral("Ethernet: Connected (%1)").arg(ip);
                    } else {
                        desc = ssid.isEmpty()
                            ? (ip.isEmpty() ? QStringLiteral("Network: Connected") : QStringLiteral("Network: Connected (%1)").arg(ip))
                            : QStringLiteral("Wi-Fi: %1 (%2%)").arg(ssid).arg(std::max(0, s.net.signal_pct));
                    }
                } else {
                    desc = connecting
                        ? QStringLiteral("Network: Connecting... (acquiring DHCP lease)")
                        : (s.net.airplane_mode ? QStringLiteral("Airplane Mode On") : QStringLiteral("Network: Disconnected"));
                }
                const QColor netCol = online ? (light ? QColor(2, 132, 199) : QColor(56, 189, 248)) : icTint;
                m_netBtn->setIcon(giri::glass::icons::symbolicIcon(
                    s.net.airplane_mode ? giri::glass::SymbolicIconId::AirplaneMode : icId, netCol, 16));
                m_netBtn->setToolTip(desc);
                m_netBtn->setAccessibleName(desc);
            } else {
                m_netBtn->setIcon(giri::glass::icons::symbolicIcon(giri::glass::SymbolicIconId::NetworkOffline, icTint, 16));
                m_netBtn->setToolTip(QStringLiteral("Network: Unavailable"));
                m_netBtn->setAccessibleName(QStringLiteral("Network: Unavailable"));
            }
        }
        if (m_audioBtn) {
            if (s.audOk && s.aud.available) {
                const auto icId = s.aud.muted ? giri::glass::SymbolicIconId::AudioMuted : giri::glass::SymbolicIconId::AudioVolume;
                const QString desc = s.aud.muted
                    ? QStringLiteral("Audio: Muted (Click for controls, right-click to unmute)")
                    : QStringLiteral("Audio: %1% (Click for controls, right-click to mute)").arg(s.aud.volume_pct);
                m_audioBtn->setIcon(giri::glass::icons::symbolicIcon(icId, icTint, 16));
                m_audioBtn->setToolTip(desc);
                m_audioBtn->setAccessibleName(desc);
            } else {
                m_audioBtn->setIcon(giri::glass::icons::symbolicIcon(giri::glass::SymbolicIconId::AudioMuted, icTint, 16));
                m_audioBtn->setToolTip(QStringLiteral("Audio: Unavailable"));
                m_audioBtn->setAccessibleName(QStringLiteral("Audio: Unavailable"));
            }
        }
        if (m_bellBtn) {
            m_bellBtn->setIcon(giri::glass::icons::symbolicIcon(
                s.unread > 0 ? giri::glass::SymbolicIconId::BellUnread : giri::glass::SymbolicIconId::BellAlert,
                icTint, 16));
            const QString desc = s.unread > 0
                ? QStringLiteral("Notifications: %1 waiting (Dunst)").arg(s.unread)
                : QStringLiteral("Notifications (Dunst)");
            m_bellBtn->setToolTip(desc);
            m_bellBtn->setAccessibleName(desc);
        }
        if (m_controlBtn) {
            m_controlBtn->setIcon(giri::glass::icons::symbolicIcon(
                giri::glass::SymbolicIconId::ControlSliders, icTint, 16));
        }
        if (m_sharingBtn) {
            const QString rtDir = qEnvironmentVariable("XDG_RUNTIME_DIR");
            const bool sharingActive = !rtDir.isEmpty() && QFileInfo::exists(rtDir + QStringLiteral("/giri-sharing.state"));
            if (m_sharingBtn->isVisible() != sharingActive) {
                m_sharingBtn->setVisible(sharingActive);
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
        m_telemWorker = std::thread([this]() {
            TelemetrySnapshot s;
            s.resOk = (giri_sys_query_resources(nullptr, &m_cpuSample, &s.res) == GIRI_SYS_OK);
            s.netOk = (giri_sys_query_network(&s.net) == GIRI_SYS_OK);
            s.audOk = (giri_sys_query_audio(&s.aud) == GIRI_SYS_OK);
            s.micOk = (giri_sys_query_mic(&s.mic) == GIRI_SYS_OK);
            s.recOk = (giri_sys_query_recording_state(nullptr, &s.rec) == GIRI_SYS_OK);
            s.unread = queryUnreadNotificationCount();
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
    bool m_shellReady{false};
    std::atomic<bool> m_telemInFlight{false};
    std::atomic<bool> m_qsInFlight{false};
    std::atomic<bool> m_notifInFlight{false};
    std::atomic<bool> m_netInFlight{false};
    std::atomic<bool> m_shuttingDown{false};
    std::thread m_telemWorker;
    std::thread m_qsWorker;
    std::thread m_notifWorker;
    std::thread m_netWorker;
    bool m_netLastWifiEnabled{false};
    bool m_netLastAirplane{false};
    QString m_pendingWifiSsid;
    QStringList m_desktopClipPaths;
    bool m_desktopClipCut{false};
    QString m_themeOverride;
    int m_lastOpenboxLight{-1};

    void syncOpenboxTheme(bool light) {
        const int want = light ? 1 : 0;
        if (m_lastOpenboxLight == want) {
            return;
        }
        if (qEnvironmentVariable("QT_QPA_PLATFORM") == QStringLiteral("offscreen")) {
            return;
        }
        const QString lightThemeDir = QDir::homePath() + QStringLiteral("/.themes/Giri-Elegance-Light/openbox-3/themerc");
        const QString sysLightThemeDir = QStringLiteral("/etc/skel/.themes/Giri-Elegance-Light/openbox-3/themerc");
        if (light && !QFileInfo::exists(lightThemeDir) && !QFileInfo::exists(sysLightThemeDir)) {
            return;
        }
        const QString rcPath = QDir::homePath() + QStringLiteral("/.config/openbox/rc.xml");
        QFileInfo fi(rcPath);
        if (!fi.exists() || !fi.isFile() || fi.isSymLink()) {
            return;
        }
#if defined(__linux__) || defined(__unix__)
        if (fi.ownerId() != static_cast<uint>(::getuid())) {
            return;
        }
#endif
        QFile f(rcPath);
        if (!f.open(QIODevice::ReadOnly)) {
            return;
        }
        QString xml = QString::fromUtf8(f.readAll());
        f.close();
        const QString targetName = light ? QStringLiteral("Giri-Elegance-Light") : QStringLiteral("Giri-Elegance");
        const int tStart = xml.indexOf(QStringLiteral("<theme>"));
        const int tEnd = (tStart >= 0) ? xml.indexOf(QStringLiteral("</theme>"), tStart) : -1;
        if (tStart < 0 || tEnd < 0) {
            return;
        }
        const int nStart = xml.indexOf(QStringLiteral("<name>"), tStart);
        const int nEnd = (nStart >= 0 && nStart < tEnd) ? xml.indexOf(QStringLiteral("</name>"), nStart) : -1;
        if (nStart < 0 || nEnd < 0 || nEnd >= tEnd) {
            return;
        }
        const QString curName = xml.mid(nStart + 6, nEnd - (nStart + 6)).trimmed();
        if (curName != QStringLiteral("Giri-Elegance") && curName != QStringLiteral("Giri-Elegance-Light")) {
            return;
        }
        m_lastOpenboxLight = want;
        if (curName == targetName) {
            return;
        }
        xml.replace(nStart + 6, nEnd - (nStart + 6), targetName);
        QSaveFile out(rcPath);
        if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            return;
        }
        out.write(xml.toUtf8());
        if (!out.commit()) {
            return;
        }
        const QString obBin = QStandardPaths::findExecutable(QStringLiteral("openbox"));
        if (!obBin.isEmpty()) {
            (void)QProcess::startDetached(obBin, {QStringLiteral("--reconfigure")});
        }
    }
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
    TopbarGlassWindow m_topbar;
    DockGlassWindow m_dock;
    QHBoxLayout* m_dockLayout{nullptr};
    RoundedGlassWindow m_launcher;
    QLineEdit* m_launcherSearch{nullptr};
    QWidget* m_launcherPinnedWrap{nullptr};
    QGridLayout* m_launcherPinnedGrid{nullptr};
    LauncherListWidget* m_launcherList{nullptr};
    QPushButton* m_launcherLockBtn{nullptr};
    QPushButton* m_launcherPowerBtn{nullptr};
    QElapsedTimer m_launcherClosedTimer;
    std::vector<QPushButton*> m_catButtons;
    RoundedGlassWindow m_quickSettings;
    QPushButton* m_qsWifiToggleBtn{nullptr};
    QPushButton* m_qsAirplaneBtn{nullptr};
    QPushButton* m_qsBtToggleBtn{nullptr};
    QLabel* m_qsPinStatusLbl{nullptr};
    QLabel* m_qsStatusLabel{nullptr};
    QLabel* m_qsCompLabel{nullptr};
    QSlider* m_qsVolSlider{nullptr};
    QLabel* m_qsVolPctLabel{nullptr};
    QPushButton* m_qsMuteBtn{nullptr};
    QSlider* m_qsBrightSlider{nullptr};
    QLabel* m_qsBrightLabel{nullptr};
    QPushButton* m_qsDndBtn{nullptr};
    QPushButton* m_qsThemeBtn{nullptr};
    RoundedGlassWindow m_networkPopup;
    QPushButton* m_netScanBtn{nullptr};
    QPushButton* m_netWifiBtn{nullptr};
    QPushButton* m_netAirBtn{nullptr};
    QLabel* m_netStatusLabel{nullptr};
    QListWidget* m_netList{nullptr};
    QWidget* m_netPassBox{nullptr};
    QLabel* m_netPassPrompt{nullptr};
    QLineEdit* m_netPassEdit{nullptr};
    QLabel* m_netErrorLabel{nullptr};
    RoundedGlassWindow m_notifPanel;
    QLabel* m_notifStatusLabel{nullptr};
    QComboBox* m_notifAppFilter{nullptr};
    QListWidget* m_notifList{nullptr};
    QPushButton* m_notifPopBtn{nullptr};
    QPushButton* m_notifClearBtn{nullptr};
    QPushButton* m_notifDndBtn{nullptr};
    RoundedGlassWindow m_sessionDialog;
    QPushButton* m_sessionPowerBtn{nullptr};
    RoundedGlassWindow m_calendarPopup;
    QLabel* m_calDateLabel{nullptr};
    QCalendarWidget* m_calendarWidget{nullptr};
    QLabel* m_calTzLabel{nullptr};
    RoundedGlassWindow m_audioPopup;
    QLabel* m_audioDevLabel{nullptr};
    QSlider* m_audioOutSlider{nullptr};
    QLabel* m_audioOutPct{nullptr};
    QPushButton* m_audioOutMute{nullptr};
    QSlider* m_audioMicSlider{nullptr};
    QLabel* m_audioMicPct{nullptr};
    QPushButton* m_audioMicMute{nullptr};

    QWidget* m_tbLeft{nullptr};
    QHBoxLayout* m_tbLeftLayout{nullptr};
    QPushButton* m_giriLogoBtn{nullptr};
    QWidget* m_tbCenter{nullptr};
    QHBoxLayout* m_tbCenterLayout{nullptr};
    QPushButton* m_clockBtn{nullptr};
    QPushButton* m_sharingBtn{nullptr};
    QWidget* m_tbRight{nullptr};
    QHBoxLayout* m_tbRightLayout{nullptr};
    QPushButton* m_bellBtn{nullptr};
    QPushButton* m_netBtn{nullptr};
    QPushButton* m_audioBtn{nullptr};
    QPushButton* m_controlBtn{nullptr};
    QPushButton* m_tbOverflowBtn{nullptr};
    std::vector<giri::shell::TopbarPinEntry> m_overflowPins;
    QWidget* m_tbPinsSep{nullptr};
    QWidget* m_tbPinsWrap{nullptr};
    QHBoxLayout* m_tbPinsLayout{nullptr};
    QFileSystemWatcher m_configWatcher;
    QTimer m_configReloadTimer;
    QTimer m_clockTimer;
    QTimer m_telemetryTimer;
    QTimer m_wmTimer;
    QTimer m_dockHoverTimer;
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
    if (QIcon::themeName().isEmpty() && QDir(QStringLiteral("/usr/share/icons/Papirus-Dark")).exists()) {
        QIcon::setThemeName(QStringLiteral("Papirus-Dark"));
    } else if (QIcon::themeName().isEmpty() && QDir(QStringLiteral("/usr/share/icons/Papirus")).exists()) {
        QIcon::setThemeName(QStringLiteral("Papirus"));
    }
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
