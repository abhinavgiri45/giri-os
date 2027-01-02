/*
 * Giri OS — Redesigned Native C++20 / Qt6 System Settings (giri-control-native)
 *
 * 15-section searchable System Settings backed by real Linux system APIs:
 *   0. Appearance         (Theme, accent swatches, surface, corners, blur/alpha)
 *   1. Wallpaper          (Live thumbnail preview + atomic wallpaper.json persistence)
 *   2. Desktop & Dock     (Dock size, icon size, auto-hide, clock, restore pins)
 *   3. Display            (Real QScreen geometry/refresh + Night Light handoff)
 *   4. Sound              (libgirisys PipeWire/PulseAudio volume/mute)
 *   5. Network            (libgirisys network status + nm-connection-editor)
 *   6. Bluetooth          (libgirisys BlueZ adapter status)
 *   7. Notifications      (Persisted toggle + live Dunst status)
 *   8. Power              (Battery, backlight, power caps, idle lock timeout)
 *   9. Users & Accounts   (libgiriaccounts discovery + switcher/terminal passwd)
 *  10. Privacy & Security (Live sudoers/autologin audit + telemetry + APT policy)
 *  11. Applications       (Searchable real XDG AppDiscovery)
 *  12. Accessibility      (Reduced motion + honest contrast/keyboard guidance)
 *  13. System             (os-release, kernel, libgirihw, storage, Updater)
 *  14. Hardware & Drivers (libgirihw + libgirisys + DriverCatalogModel advisor)
 */

#include <QApplication>
#include <QCheckBox>
#include <QColor>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QFormLayout>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QIcon>
#include <QImage>
#include <QImageReader>
#include <QInputDialog>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QLocalServer>
#include <QLocalSocket>
#include <QMessageBox>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QPixmap>
#include <QPolygonF>
#include <QProcess>
#include <QPushButton>
#include <QScreen>
#include <QScrollArea>
#include <QSlider>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <QTimeZone>
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QVBoxLayout>
#include <QWidget>

#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <string>
#include <sys/utsname.h>
#include <vector>

#include "giriglass/GiriBranding.hpp"
#include "girishell/AccessibilityConfig.hpp"
#include "girishell/AppDiscovery.hpp"
#include "girishell/ConfigStore.hpp"
#include "girishell/DockModel.hpp"
#include "girishell/DriverCatalogModel.hpp"
#include "girishell/FileOpsModel.hpp"
#include "girishell/FirstBootModel.hpp"
#include "girishell/GiriLocale.hpp"
#include "girishell/PersonalizationConfig.hpp"
#include "girishell/TopbarModel.hpp"
#include "girishell/UpdateClient.hpp"

extern "C" {
#include "giriaccounts/giriaccounts.h"
#include "girihw/girihw.h"
#include "girisys/girisys.h"
}

namespace {

constexpr int kTotalSections = 17;

bool fileContainsText(const QString& path, const QString& needle) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return false;
    }
    return QString::fromUtf8(f.readAll()).contains(needle);
}

QString userWallpaperConfigPath() {
    const QString xdg = qEnvironmentVariable("XDG_CONFIG_HOME");
    if (!xdg.isEmpty()) {
        return xdg + QStringLiteral("/giri/wallpaper.json");
    }
    return QDir::homePath() + QStringLiteral("/.config/giri/wallpaper.json");
}

struct WallpaperConfigState {
    QString path;
    QString mode = QStringLiteral("Fill");
};

QString normalizeWallpaperMode(const QString& rawMode) {
    const QString lower = rawMode.trimmed().toLower();
    if (lower == QStringLiteral("fit")) return QStringLiteral("Fit");
    if (lower == QStringLiteral("stretch")) return QStringLiteral("Stretch");
    if (lower == QStringLiteral("center")) return QStringLiteral("Center");
    if (lower == QStringLiteral("span")) return QStringLiteral("Span");
    return QStringLiteral("Fill");
}

WallpaperConfigState readCurrentWallpaperState() {
    WallpaperConfigState state;
    for (const QString& p : {userWallpaperConfigPath(), QStringLiteral("/etc/giri-wallpaper.json")}) {
        QFile f(p);
        if (!f.open(QIODevice::ReadOnly)) continue;
        const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
        if (!doc.isObject()) continue;
        const QJsonObject obj = doc.object();
        const QString wp = obj.value(QStringLiteral("current_wallpaper")).toString();
        const QString mode = obj.value(QStringLiteral("mode")).toString();
        if (!mode.isEmpty()) {
            state.mode = normalizeWallpaperMode(mode);
        }
        if (!wp.isEmpty() && QFileInfo::exists(wp)) {
            state.path = wp;
            return state;
        }
    }
    for (const QString& fallback : {
             QStringLiteral("/usr/share/backgrounds/giri-os/wallpaper_001.png"),
             QStringLiteral("branding/wallpapers/wallpaper_001.png")}) {
        if (QFileInfo::exists(fallback)) {
            state.path = fallback;
            return state;
        }
    }
    return state;
}

QString resolveWallpaperCompanion(const QString& fullPath, const QString& subdir) {
    if (fullPath.isEmpty()) return {};
    const QFileInfo fi(fullPath);
    const QString candidate = fi.absolutePath() + QLatin1Char('/') + subdir + QLatin1Char('/') + fi.fileName();
    return QFileInfo::exists(candidate) ? candidate : QString();
}

bool saveCurrentWallpaper(const QString& path, const QString& mode, bool userSelected) {
    if (path.isEmpty() || !QFileInfo::exists(path)) {
        return false;
    }
    QJsonObject obj;
    QFile existing(userWallpaperConfigPath());
    if (existing.open(QIODevice::ReadOnly)) {
        const QJsonDocument doc = QJsonDocument::fromJson(existing.readAll());
        if (doc.isObject()) {
            obj = doc.object();
        }
    }
    const QFileInfo fi(path);
    const QString baseName = fi.baseName();
    QString displayName = baseName;
    if (baseName.startsWith(QStringLiteral("wallpaper_"))) {
        displayName = QStringLiteral("Wallpaper ") + baseName.mid(10);
    }
    obj.insert(QStringLiteral("schema_version"), 1);
    obj.insert(QStringLiteral("current_wallpaper"), path);
    obj.insert(QStringLiteral("current_name"), displayName);
    obj.insert(QStringLiteral("mode"), normalizeWallpaperMode(mode));
    obj.insert(QStringLiteral("is_solid_color"), false);
    obj.insert(QStringLiteral("user_manually_selected"), userSelected);
    return giri::shell::ConfigStore::atomicWriteFile(
        userWallpaperConfigPath().toStdString(),
        QJsonDocument(obj).toJson(QJsonDocument::Indented).toStdString());
}

QString findFirstExecutable(const QStringList& candidates) {
    for (const QString& c : candidates) {
        const QString found = QStandardPaths::findExecutable(c);
        if (!found.isEmpty()) {
            return found;
        }
    }
    return {};
}

QIcon renderSectionIcon(const QString& key, int size = 18) {
    const int s = size * 2;
    QPixmap pm(s, s);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    const QColor cyan(56, 189, 248);
    const QColor fg(226, 238, 255);
    p.setPen(QPen(fg, 2.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(Qt::NoBrush);

    if (key == QStringLiteral("appearance")) {
        p.drawEllipse(QRectF(s * 0.16, s * 0.16, s * 0.68, s * 0.68));
        p.setPen(Qt::NoPen);
        p.setBrush(cyan);
        p.drawEllipse(QPointF(s * 0.38, s * 0.36), 3.0, 3.0);
        p.setBrush(QColor(167, 139, 250));
        p.drawEllipse(QPointF(s * 0.62, s * 0.36), 3.0, 3.0);
        p.setBrush(QColor(52, 211, 153));
        p.drawEllipse(QPointF(s * 0.42, s * 0.62), 3.0, 3.0);
    } else if (key == QStringLiteral("wallpaper")) {
        p.drawRoundedRect(QRectF(s * 0.12, s * 0.20, s * 0.76, s * 0.60), 4, 4);
        p.drawLine(QPointF(s * 0.18, s * 0.68), QPointF(s * 0.40, s * 0.46));
        p.drawLine(QPointF(s * 0.40, s * 0.46), QPointF(s * 0.62, s * 0.64));
        p.drawLine(QPointF(s * 0.62, s * 0.64), QPointF(s * 0.80, s * 0.48));
        p.setPen(Qt::NoPen); p.setBrush(cyan);
        p.drawEllipse(QPointF(s * 0.66, s * 0.36), 3.0, 3.0);
    } else if (key == QStringLiteral("dock")) {
        p.drawRoundedRect(QRectF(s * 0.12, s * 0.18, s * 0.76, s * 0.64), 4, 4);
        p.setPen(Qt::NoPen); p.setBrush(cyan);
        p.drawRoundedRect(QRectF(s * 0.24, s * 0.62, s * 0.52, s * 0.12), 4, 4);
    } else if (key == QStringLiteral("display")) {
        p.drawRoundedRect(QRectF(s * 0.12, s * 0.16, s * 0.76, s * 0.54), 4, 4);
        p.drawLine(QPointF(s * 0.50, s * 0.70), QPointF(s * 0.50, s * 0.84));
        p.drawLine(QPointF(s * 0.32, s * 0.84), QPointF(s * 0.68, s * 0.84));
    } else if (key == QStringLiteral("sound")) {
        QPolygonF c;
        c << QPointF(s * 0.16, s * 0.38) << QPointF(s * 0.32, s * 0.38)
          << QPointF(s * 0.52, s * 0.22) << QPointF(s * 0.52, s * 0.78)
          << QPointF(s * 0.32, s * 0.62) << QPointF(s * 0.16, s * 0.62);
        p.setBrush(fg); p.setPen(Qt::NoPen); p.drawPolygon(c);
        p.setBrush(Qt::NoBrush); p.setPen(QPen(cyan, 2.4, Qt::SolidLine, Qt::RoundCap));
        p.drawArc(QRectF(s * 0.38, s * 0.30, s * 0.36, s * 0.40), -45 * 16, 90 * 16);
    } else if (key == QStringLiteral("network")) {
        p.setPen(QPen(cyan, 2.4, Qt::SolidLine, Qt::RoundCap));
        const QPointF ctr(s * 0.50, s * 0.74);
        for (qreal r : {s * 0.22, s * 0.40, s * 0.56}) {
            p.drawArc(QRectF(ctr.x() - r, ctr.y() - r, r * 2.0, r * 2.0), 42 * 16, 96 * 16);
        }
        p.setPen(Qt::NoPen); p.setBrush(fg); p.drawEllipse(ctr, 2.2, 2.2);
    } else if (key == QStringLiteral("bluetooth")) {
        p.setPen(QPen(cyan, 2.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawLine(QPointF(s * 0.50, s * 0.14), QPointF(s * 0.50, s * 0.86));
        p.drawLine(QPointF(s * 0.50, s * 0.14), QPointF(s * 0.74, s * 0.34));
        p.drawLine(QPointF(s * 0.74, s * 0.34), QPointF(s * 0.28, s * 0.68));
        p.drawLine(QPointF(s * 0.50, s * 0.86), QPointF(s * 0.74, s * 0.66));
        p.drawLine(QPointF(s * 0.74, s * 0.66), QPointF(s * 0.28, s * 0.32));
    } else if (key == QStringLiteral("notifications")) {
        p.drawArc(QRectF(s * 0.26, s * 0.16, s * 0.48, s * 0.48), 0, 180 * 16);
        p.drawLine(QPointF(s * 0.26, s * 0.40), QPointF(s * 0.18, s * 0.70));
        p.drawLine(QPointF(s * 0.74, s * 0.40), QPointF(s * 0.82, s * 0.70));
        p.drawLine(QPointF(s * 0.14, s * 0.70), QPointF(s * 0.86, s * 0.70));
        p.drawArc(QRectF(s * 0.40, s * 0.70, s * 0.20, s * 0.14), 180 * 16, 180 * 16);
    } else if (key == QStringLiteral("power")) {
        p.setPen(QPen(QColor(248, 113, 113), 2.5, Qt::SolidLine, Qt::RoundCap));
        p.drawArc(QRectF(s * 0.20, s * 0.22, s * 0.60, s * 0.60), 125 * 16, 290 * 16);
        p.drawLine(QPointF(s * 0.50, s * 0.14), QPointF(s * 0.50, s * 0.48));
    } else if (key == QStringLiteral("users")) {
        p.drawEllipse(QPointF(s * 0.50, s * 0.34), s * 0.16, s * 0.16);
        p.drawArc(QRectF(s * 0.20, s * 0.54, s * 0.60, s * 0.48), 0, 180 * 16);
    } else if (key == QStringLiteral("security")) {
        QPolygonF sh;
        sh << QPointF(s * 0.50, s * 0.12) << QPointF(s * 0.82, s * 0.24)
           << QPointF(s * 0.78, s * 0.58) << QPointF(s * 0.50, s * 0.86)
           << QPointF(s * 0.22, s * 0.58) << QPointF(s * 0.18, s * 0.24);
        p.setPen(QPen(QColor(52, 211, 153), 2.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawPolygon(sh);
    } else if (key == QStringLiteral("apps")) {
        for (int r = 0; r < 2; ++r) {
            for (int c = 0; c < 2; ++c) {
                p.drawRoundedRect(QRectF(s * (0.18 + c * 0.36), s * (0.18 + r * 0.36), s * 0.26, s * 0.26), 3, 3);
            }
        }
    } else if (key == QStringLiteral("accessibility")) {
        p.drawEllipse(QPointF(s * 0.50, s * 0.22), 3.2, 3.2);
        p.drawLine(QPointF(s * 0.20, s * 0.40), QPointF(s * 0.80, s * 0.40));
        p.drawLine(QPointF(s * 0.50, s * 0.40), QPointF(s * 0.50, s * 0.62));
        p.drawLine(QPointF(s * 0.50, s * 0.62), QPointF(s * 0.32, s * 0.84));
        p.drawLine(QPointF(s * 0.50, s * 0.62), QPointF(s * 0.68, s * 0.84));
    } else if (key == QStringLiteral("drivers")) {
        p.setPen(QPen(cyan, 2.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawRoundedRect(QRectF(s * 0.26, s * 0.26, s * 0.48, s * 0.48), 4, 4);
        for (qreal frac : {0.38, 0.50, 0.62}) {
            p.drawLine(QPointF(s * frac, s * 0.14), QPointF(s * frac, s * 0.26));
            p.drawLine(QPointF(s * frac, s * 0.74), QPointF(s * frac, s * 0.86));
            p.drawLine(QPointF(s * 0.14, s * frac), QPointF(s * 0.26, s * frac));
            p.drawLine(QPointF(s * 0.74, s * frac), QPointF(s * 0.86, s * frac));
        }
    } else {
        p.drawEllipse(QRectF(s * 0.16, s * 0.16, s * 0.68, s * 0.68));
        p.drawLine(QPointF(s * 0.50, s * 0.42), QPointF(s * 0.50, s * 0.70));
        p.setPen(Qt::NoPen); p.setBrush(cyan);
        p.drawEllipse(QPointF(s * 0.50, s * 0.30), 2.5, 2.5);
    }
    pm.setDevicePixelRatio(2.0);
    return QIcon(pm);
}

class WheelGuardFilter final : public QObject {
public:
    explicit WheelGuardFilter(QObject* parent = nullptr) : QObject(parent) {}
protected:
    bool eventFilter(QObject* watched, QEvent* ev) override {
        if (ev->type() == QEvent::Wheel) {
            if (auto* w = qobject_cast<QWidget*>(watched); w && !w->hasFocus()) {
                ev->ignore();
                return true;
            }
        }
        return QObject::eventFilter(watched, ev);
    }
};

QWidget* wrapScrollable(QWidget* inner) {
    auto* scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setFrameShape(QFrame::NoFrame);
    auto* guard = new WheelGuardFilter(scroll);
    for (QComboBox* cb : inner->findChildren<QComboBox*>()) {
        cb->setFocusPolicy(Qt::StrongFocus);
        cb->installEventFilter(guard);
    }
    for (QSlider* sl : inner->findChildren<QSlider*>()) {
        sl->setFocusPolicy(Qt::StrongFocus);
        sl->installEventFilter(guard);
    }
    scroll->setWidget(inner);
    return scroll;
}

QPixmap renderAccountAvatar(const QString& avatarPath, const QString& fallbackInitial, int size) {
    QPixmap pm(size, size);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);
    const QRectF r(1.0, 1.0, static_cast<qreal>(size - 2), static_cast<qreal>(size - 2));
    QPainterPath clip;
    clip.addRoundedRect(r, std::max(8.0, size * 0.22), std::max(8.0, size * 0.22));
    bool drew = false;
    if (!avatarPath.isEmpty()) {
        const QFileInfo fi(avatarPath);
        if (fi.exists() && fi.isFile() && !fi.isSymLink() && fi.isReadable() && fi.size() <= 4 * 1024 * 1024) {
            QImage raw(avatarPath);
            if (!raw.isNull()) {
                QImage sc = raw.scaled(size, size, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
                const int sx = std::max(0, (sc.width() - size) / 2);
                const int sy = std::max(0, (sc.height() - size) / 2);
                p.save();
                p.setClipPath(clip);
                p.drawImage(r, sc.copy(sx, sy, size, size));
                p.restore();
                drew = true;
            }
        }
    }
    if (!drew) {
        p.fillPath(clip, QColor(18, 39, 74));
        QFont f = p.font();
        f.setBold(true);
        f.setPixelSize(std::max(14, size / 2));
        p.setFont(f);
        p.setPen(QColor(241, 245, 249));
        p.drawText(r, Qt::AlignCenter, fallbackInitial.isEmpty() ? QStringLiteral("U") : fallbackInitial.left(1).toUpper());
    }
    p.setPen(QPen(QColor(56, 189, 248, 175), 1.5));
    p.drawPath(clip);
    return pm;
}

bool runAccountHelper(const QStringList& helperArgs, QString& outMessage) {
    const QString pkexec = QStandardPaths::findExecutable(QStringLiteral("pkexec"));
    const QString helper = QStringLiteral("/usr/bin/giri-account-helper");
    if (pkexec.isEmpty() || !QFileInfo::exists(helper)) {
        outMessage = QStringLiteral("Account helper (/usr/bin/giri-account-helper) or pkexec is unavailable.");
        return false;
    }
    QProcess proc;
    QStringList args;
    args << helper;
    args.append(helperArgs);
    proc.start(pkexec, args);
    if (!proc.waitForFinished(60000)) {
        proc.kill();
        (void)proc.waitForFinished(500);
        outMessage = QStringLiteral("Account operation timed out waiting for authentication.");
        return false;
    }
    const QString err = QString::fromUtf8(proc.readAllStandardError()).trimmed();
    const QString out = QString::fromUtf8(proc.readAllStandardOutput()).trimmed();
    if (proc.exitStatus() != QProcess::NormalExit || proc.exitCode() != 0) {
        outMessage = !err.isEmpty() ? err : (!out.isEmpty() ? out : QStringLiteral("Operation cancelled or denied."));
        return false;
    }
    outMessage = out;
    return true;
}

bool pickAndCropAvatar(QWidget* parent, const QString& filePath, QImage& outCropped) {
    const QFileInfo fi(filePath);
    if (!fi.exists() || !fi.isFile() || fi.isSymLink() || fi.size() <= 0 || fi.size() > 4 * 1024 * 1024) {
        QMessageBox::warning(parent, QStringLiteral("Invalid Image"),
                             QStringLiteral("Please choose a regular PNG or JPEG file under 4 MiB."));
        return false;
    }
    QImageReader reader(filePath);
    const QByteArray fmt = reader.format().toLower();
    if (fmt != "png" && fmt != "jpeg" && fmt != "jpg") {
        QMessageBox::warning(parent, QStringLiteral("Unsupported Format"),
                             QStringLiteral("Only PNG and JPEG profile pictures are supported."));
        return false;
    }
    const QImage src = reader.read();
    if (src.isNull() || src.width() < 16 || src.height() < 16) {
        QMessageBox::warning(parent, QStringLiteral("Unreadable Image"),
                             QStringLiteral("The selected image could not be decoded safely."));
        return false;
    }

    QDialog dlg(parent);
    dlg.setWindowTitle(QStringLiteral("Position & Crop Profile Picture"));
    auto* lay = new QVBoxLayout(&dlg);
    auto* preview = new QLabel(&dlg);
    preview->setFixedSize(220, 220);
    preview->setAlignment(Qt::AlignCenter);
    lay->addWidget(preview, 0, Qt::AlignHCenter);

    auto* form = new QFormLayout;
    auto* zoom = new QSlider(Qt::Horizontal, &dlg);
    zoom->setRange(100, 250);
    zoom->setValue(100);
    auto* offX = new QSlider(Qt::Horizontal, &dlg);
    offX->setRange(-100, 100);
    offX->setValue(0);
    auto* offY = new QSlider(Qt::Horizontal, &dlg);
    offY->setRange(-100, 100);
    offY->setValue(0);
    form->addRow(QStringLiteral("Zoom:"), zoom);
    form->addRow(QStringLiteral("Horizontal:"), offX);
    form->addRow(QStringLiteral("Vertical:"), offY);
    lay->addLayout(form);

    auto makeCrop = [&src, zoom, offX, offY]() -> QImage {
        const double z = static_cast<double>(zoom->value()) / 100.0;
        const int baseSide = std::min(src.width(), src.height());
        const int cropSide = std::max(16, static_cast<int>(baseSide / z));
        const int maxDx = std::max(0, src.width() - cropSide);
        const int maxDy = std::max(0, src.height() - cropSide);
        const int x = std::clamp(maxDx / 2 + (maxDx * offX->value()) / 200, 0, maxDx);
        const int y = std::clamp(maxDy / 2 + (maxDy * offY->value()) / 200, 0, maxDy);
        return src.copy(x, y, cropSide, cropSide).scaled(256, 256, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    };
    auto refresh = [preview, &makeCrop]() {
        const QImage c = makeCrop();
        QPixmap pm(220, 220);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing, true);
        QPainterPath clip;
        clip.addRoundedRect(QRectF(2, 2, 216, 216), 36, 36);
        p.setClipPath(clip);
        p.drawImage(QRectF(2, 2, 216, 216), c);
        preview->setPixmap(pm);
    };
    QObject::connect(zoom, &QSlider::valueChanged, &dlg, refresh);
    QObject::connect(offX, &QSlider::valueChanged, &dlg, refresh);
    QObject::connect(offY, &QSlider::valueChanged, &dlg, refresh);
    refresh();

    auto* btns = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, &dlg);
    QObject::connect(btns, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    QObject::connect(btns, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    lay->addWidget(btns);
    if (dlg.exec() != QDialog::Accepted) {
        return false;
    }
    outCropped = makeCrop();
    return !outCropped.isNull();
}

QString readConfiguredAutologinUser() {
    QFile f(QStringLiteral("/etc/lightdm/lightdm.conf.d/01-giri-defaults.conf"));
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return {};
    }
    while (!f.atEnd()) {
        const QString line = QString::fromUtf8(f.readLine()).trimmed();
        if (line.startsWith(QStringLiteral("autologin-user="))) {
            return line.mid(15).trimmed();
        }
    }
    return {};
}

QWidget* makeCard(const QString& title, const QString& subtitle, QFormLayout*& outForm) {
    auto* card = new QWidget;
    card->setObjectName(QStringLiteral("Card"));
    auto* v = new QVBoxLayout(card);
    v->setContentsMargins(20, 16, 20, 18);
    v->setSpacing(10);
    if (!title.isEmpty()) {
        auto* t = new QLabel(title);
        t->setStyleSheet(QStringLiteral("font-size: 13px; font-weight: 700;"));
        v->addWidget(t);
    }
    if (!subtitle.isEmpty()) {
        auto* sub = new QLabel(subtitle);
        sub->setObjectName(QStringLiteral("Muted"));
        sub->setWordWrap(true);
        v->addWidget(sub);
    }
    outForm = new QFormLayout;
    outForm->setContentsMargins(0, 4, 0, 0);
    outForm->setHorizontalSpacing(18);
    outForm->setVerticalSpacing(11);
    outForm->setFieldGrowthPolicy(QFormLayout::FieldsStayAtSizeHint);
    v->addLayout(outForm);
    return card;
}

QWidget* makePageShell(const QString& subtitle, QVBoxLayout*& outBody) {
    auto* page = new QWidget;
    page->setObjectName(QStringLiteral("Page"));
    outBody = new QVBoxLayout(page);
    outBody->setContentsMargins(22, 16, 22, 20);
    outBody->setSpacing(14);
    if (!subtitle.isEmpty()) {
        auto* sub = new QLabel(subtitle);
        sub->setObjectName(QStringLiteral("Muted"));
        sub->setWordWrap(true);
        outBody->addWidget(sub);
    }
    return page;
}

QString queryDunstStatus() {
    const QString dunstctl = findFirstExecutable({QStringLiteral("dunstctl")});
    if (dunstctl.isEmpty()) {
        return QStringLiteral("Dunst notification daemon not found on PATH.");
    }
    QProcess p;
    p.start(dunstctl, {QStringLiteral("is-paused")});
    if (!p.waitForFinished(400) || p.exitStatus() != QProcess::NormalExit || p.exitCode() != 0) {
        if (p.state() != QProcess::NotRunning) {
            p.kill();
            p.waitForFinished(100);
        }
        return QStringLiteral("Dunst installed, but daemon is not currently running.");
    }
    const QString out = QString::fromUtf8(p.readAllStandardOutput()).trimmed();
    return (out == QStringLiteral("true"))
        ? QStringLiteral("Dunst active (Do Not Disturb enabled)")
        : QStringLiteral("Dunst active (delivering notifications)");
}

class GiriSettingsWindow final : public QWidget {
public:
    explicit GiriSettingsWindow(bool verifyMode = false) : QWidget(nullptr) {
        (void)verifyMode;
        m_store.load(m_cfg, m_dock);
        (void)m_topbarModel.loadFromFile(giri::shell::TopbarModel::defaultConfigPath(m_store.configDir()));
        (void)giri::shell::AccessibilityConfig::load(
            giri::shell::AccessibilityConfig::defaultPath(m_store.configDir()), m_a11yCfg);
        const WallpaperConfigState wpState = readCurrentWallpaperState();
        m_selectedWallpaper = wpState.path;
        m_selectedWallpaperMode = wpState.mode;
        m_cfg.beginPreview();

        setWindowTitle(QStringLiteral("Giri Settings"));
        const QIcon brandIc = giri::glass::GiriBranding::brandIcon();
        setWindowIcon(brandIc.isNull() ? renderSectionIcon(QStringLiteral("appearance"), 24) : brandIc);
        if (const QScreen* scr = QGuiApplication::primaryScreen()) {
            const QRect avail = scr->availableGeometry();
            resize(std::min(1100, std::max(820, avail.width() - 40)),
                   std::min(640, std::max(520, avail.height() - 32)));
        } else {
            resize(1100, 640);
        }
        setMinimumSize(820, 520);

        buildUi();
        applyTheme(m_cfg.appearance().themeMode == giri::shell::ThemeMode::Light);
        syncControlsFromConfig();
        if (!verifyMode) {
            const QString tbPath = QString::fromStdString(giri::shell::TopbarModel::defaultConfigPath(m_store.configDir()));
            const QString cfgDir = QFileInfo(tbPath).absolutePath();
            QDir().mkpath(cfgDir);
            m_tbWatcher.addPath(cfgDir);
            if (QFileInfo::exists(tbPath)) m_tbWatcher.addPath(tbPath);
            connect(&m_tbWatcher, &QFileSystemWatcher::directoryChanged, this, [this]() { reloadTopbarPinsFromDisk(); });
            connect(&m_tbWatcher, &QFileSystemWatcher::fileChanged, this, [this](const QString& p) {
                if (QFileInfo::exists(p) && !m_tbWatcher.files().contains(p)) m_tbWatcher.addPath(p);
                reloadTopbarPinsFromDisk();
            });
        }
    }

    void selectSection(int idx) {
        for (int i = 0; i < m_navList->count(); ++i) {
            QListWidgetItem* item = m_navList->item(i);
            const QVariant role = item->data(Qt::UserRole);
            if (role.isValid() && role.toInt() == idx) {
                m_navList->setCurrentRow(i);
                return;
            }
        }
    }

    bool selfVerify() {
        m_cfg.applyLowPowerPreset();
        const bool lpOk = (m_cfg.appearance().blurIntensity == 0 && m_cfg.appearance().reducedMotion);
        m_cfg.restoreDefaults();
        return lpOk && m_stack->count() == kTotalSections &&
               m_cfg.appearance().surfaceStyle == giri::shell::SurfaceStyle::Glass;
    }

private:
    giri::shell::PersonalizationConfig m_cfg;
    giri::shell::DockModel m_dock;
    giri::shell::TopbarModel m_topbarModel;
    giri::shell::ConfigStore m_store;
    giri::shell::AccessibilitySettings m_a11yCfg;
    QCheckBox* m_a11yOrcaChk = nullptr;
    QCheckBox* m_a11yOskChk = nullptr;
    QComboBox* m_a11yOskLayoutBox = nullptr;
    QCheckBox* m_a11yTtsChk = nullptr;
    QSlider* m_a11yTtsRateSlider = nullptr;
    QLineEdit* m_a11yTtsVoiceEdit = nullptr;
    QCheckBox* m_a11yTtsNotifChk = nullptr;
    QCheckBox* m_a11ySttConsentChk = nullptr;
    QCheckBox* m_a11ySttChk = nullptr;
    QCheckBox* m_a11yHighContrastChk = nullptr;
    QSpinBox* m_a11yTextScaleSpin = nullptr;
    QComboBox* m_a11yCursorSizeBox = nullptr;
    QCheckBox* m_a11yMagChk = nullptr;
    QSlider* m_a11yMagZoomSlider = nullptr;
    QCheckBox* m_a11yStickyChk = nullptr;
    QCheckBox* m_a11ySlowChk = nullptr;
    QCheckBox* m_a11yBounceChk = nullptr;
    QCheckBox* m_a11yMouseKeysChk = nullptr;
    QCheckBox* m_a11yVisualBellChk = nullptr;
    QCheckBox* m_a11yMonoAudioChk = nullptr;
    QCheckBox* m_a11yCaptionsChk = nullptr;
    QSpinBox* m_a11yCaptionSizeSpin = nullptr;
    QString m_selectedWallpaper;
    QString m_selectedWallpaperMode = QStringLiteral("Fill");
    bool m_wallpaperUserSelected = false;
    QString m_selectedAccent;

    QLineEdit* m_navSearch = nullptr;
    QListWidget* m_navList = nullptr;
    QStackedWidget* m_stack = nullptr;
    QLabel* m_brandLabel = nullptr;
    QLabel* m_sectionTitle = nullptr;
    QLabel* m_statusMsg = nullptr;

    QComboBox* m_themeBox = nullptr;
    QComboBox* m_surfaceBox = nullptr;
    QComboBox* m_cornerBox = nullptr;
    QSlider* m_transSlider = nullptr;
    QLabel* m_transValue = nullptr;
    QSlider* m_blurSlider = nullptr;
    QLabel* m_blurValue = nullptr;
    QCheckBox* m_reducedChk = nullptr;
    QCheckBox* m_a11yReducedChk = nullptr;
    std::vector<QPushButton*> m_accentButtons;

    QListWidget* m_wallpaperGallery = nullptr;
    QComboBox* m_wallpaperModeBox = nullptr;
    QLabel* m_wallpaperPreview = nullptr;
    QLabel* m_wallpaperMeta = nullptr;

    QComboBox* m_dockSizeBox = nullptr;
    QSpinBox* m_iconSpin = nullptr;
    QCheckBox* m_autoHideChk = nullptr;
    QCheckBox* m_clock24Chk = nullptr;
    QCheckBox* m_showSecChk = nullptr;
    QComboBox* m_dateFmtBox = nullptr;
    QCheckBox* m_tbSearchChk = nullptr;
    QCheckBox* m_tbNotifLeftChk = nullptr;
    QCheckBox* m_tbMicChk = nullptr;
    QCheckBox* m_tbBtChk = nullptr;
    QCheckBox* m_tbBrightChk = nullptr;
    QCheckBox* m_tbRecChk = nullptr;
    QFileSystemWatcher m_tbWatcher;
    QLabel* m_tbPinsCountLbl = nullptr;
    std::vector<std::pair<std::string, QCheckBox*>> m_tbPinChecks;
    bool m_suppressTbPinSignal = false;
    QTreeWidget* m_driversTree = nullptr;
    QLabel* m_driverSafetyLbl = nullptr;
    QLabel* m_driverMicLbl = nullptr;
    QCheckBox* m_notifChk = nullptr;
    QComboBox* m_lockTimeoutBox = nullptr;

    void applyTheme(bool light) {
        const QString bg = light ? QStringLiteral("#F4F7FB") : QStringLiteral("#070C18");
        const QString side = light ? QStringLiteral("#EBF0F7") : QStringLiteral("#0A1222");
        const QString card = light ? QStringLiteral("#FFFFFF") : QStringLiteral("#0E182D");
        const QString field = light ? QStringLiteral("#F8FAFC") : QStringLiteral("#091122");
        const QString fg = light ? QStringLiteral("#0F172A") : QStringLiteral("#E6EFFC");
        const QString muted = light ? QStringLiteral("#52647D") : QStringLiteral("#94A3B8");
        const QString border = light ? QStringLiteral("#D8E1EC") : QStringLiteral("rgba(148,163,184,38)");
        const QString brandColor = light ? QStringLiteral("#0369A1") : QStringLiteral("#38BDF8");
        if (m_brandLabel) {
            m_brandLabel->setStyleSheet(QStringLiteral("font-size: 19px; font-weight: 700; color: %1; padding-left: 2px;").arg(brandColor));
        }
        if (m_sectionTitle) {
            m_sectionTitle->setStyleSheet(QStringLiteral("font-size: 22px; font-weight: 700; color: %1; padding-left: 24px;").arg(fg));
        }
        setStyleSheet(QStringLiteral(
            "QWidget#Root { background: %1; color: %5; font-family: Inter, 'Noto Sans', sans-serif; font-size: 13px; }"
            "QListWidget#Nav { background: %2; color: %5; border: 1px solid %7; border-radius: 14px; padding: 8px 6px; outline: 0; }"
            "QListWidget#Nav::item { padding: 6px 10px; border-radius: 8px; margin: 1px 2px; }"
            "QListWidget#Nav::item:disabled { color: %6; font-size: 10px; font-weight: 700; padding: 10px 10px 3px 10px; background: transparent; }"
            "QListWidget#Nav::item:enabled:hover { background: rgba(56,189,248,22); }"
            "QListWidget#Nav::item:enabled:selected { background: #2563EB; color: #FFFFFF; font-weight: 600; }"
            "QWidget#Page, QScrollArea { background: transparent; color: %5; }"
            "QWidget#Card { background: %3; border: 1px solid %7; border-radius: 14px; }"
            "QListWidget#Card { background: %3; color: %5; border: 1px solid %7; border-radius: 12px; padding: 6px; outline: 0; }"
            "QListWidget#Card::item { color: %5; padding: 6px 10px; border-radius: 7px; }"
            "QListWidget#Card::item:hover { background: rgba(56,189,248,20); }"
            "QListWidget#Card::item:selected { background: #2563EB; color: #FFFFFF; }"
            "QTreeWidget#Card { background: %3; color: %5; border: 1px solid %7; border-radius: 12px; outline: 0; alternate-background-color: %4; }"
            "QTreeWidget#Card::item { color: %5; background: %3; padding: 5px 6px; border-bottom: 1px solid rgba(148,163,184,22); }"
            "QTreeWidget#Card::item:hover { background: rgba(56,189,248,20); color: %5; }"
            "QTreeWidget#Card::item:selected { background: #2563EB; color: #FFFFFF; }"
            "QTreeWidget#Card::branch { background: %3; }"
            "QHeaderView { background: %2; border: none; }"
            "QHeaderView::section { background: %2; color: %5; border: none; border-bottom: 1px solid %7; padding: 6px 8px; font-weight: 600; font-size: 11px; }"
            "QAbstractScrollArea::corner { background: %2; }"
            "QLineEdit, QComboBox, QSpinBox { background: %4; color: %5; border: 1px solid %7; border-radius: 9px; padding: 6px 12px; min-height: 20px; }"
            "QComboBox, QSpinBox { min-width: 170px; }"
            "QLineEdit:focus, QComboBox:focus, QSpinBox:focus { border-color: #2563EB; }"
            "QComboBox QAbstractItemView { background: %3; color: %5; selection-background-color: #2563EB; selection-color: #FFFFFF; border: 1px solid %7; }"
            "QPushButton { background: %3; color: %5; border: 1px solid %7; border-radius: 9px; padding: 7px 14px; font-weight: 600; min-height: 22px; }"
            "QPushButton#Primary { background: #2563EB; border-color: #2563EB; color: #FFFFFF; }"
            "QPushButton:hover { background: #1D4ED8; border-color: #38BDF8; color: #FFFFFF; }"
            "QPushButton:disabled { color: %6; border-color: rgba(148,163,184,30); }"
            "QLabel { color: %5; background: transparent; border: none; }"
            "QLabel#Muted { color: %6; font-size: 12px; }"
            "QCheckBox { color: %5; background: transparent; spacing: 8px; }"
            "QCheckBox::indicator { width: 17px; height: 17px; border: 1px solid %7; border-radius: 5px; background: %4; }"
            "QCheckBox::indicator:checked { background: #2563EB; border-color: #38BDF8; }"
            "QSlider::groove:horizontal { height: 5px; border-radius: 2px; background: rgba(148,163,184,60); }"
            "QSlider::sub-page:horizontal { height: 5px; border-radius: 2px; background: #2563EB; }"
            "QSlider::handle:horizontal { width: 16px; height: 16px; margin: -6px 0; border-radius: 8px; background: #FFFFFF; border: 2px solid #2563EB; }"
            "QScrollBar:vertical { background: transparent; width: 7px; margin: 2px; }"
            "QScrollBar::handle:vertical { background: rgba(148,163,184,75); border-radius: 3px; min-height: 24px; }"
            "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }"
            "QScrollBar:horizontal { background: transparent; height: 7px; margin: 2px; }"
            "QScrollBar::handle:horizontal { background: rgba(148,163,184,75); border-radius: 3px; min-width: 24px; }"
            "QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal { width: 0; }"
        ).arg(bg, side, card, field, fg, muted, border));
    }

    void buildUi() {
        setObjectName(QStringLiteral("Root"));
        auto* outer = new QHBoxLayout(this);
        outer->setContentsMargins(16, 16, 16, 14);
        outer->setSpacing(16);

        // Sidebar
        auto* leftCol = new QVBoxLayout;
        leftCol->setSpacing(10);
        auto* brandRow = new QHBoxLayout;
        brandRow->setSpacing(8);
        auto* brandMark = new QLabel;
        const QPixmap markPm = giri::glass::GiriBranding::loadLogoPixmap(giri::glass::BrandAssetVariant::SquareMarkIcon, 24, 1.0);
        if (!markPm.isNull()) brandMark->setPixmap(markPm);
        m_brandLabel = new QLabel(QStringLiteral("Giri Settings"));
        m_brandLabel->setStyleSheet(QStringLiteral("font-size: 19px; font-weight: 700; color: #38BDF8; padding-left: 2px;"));
        brandRow->addWidget(brandMark);
        brandRow->addWidget(m_brandLabel, 1);
        m_navSearch = new QLineEdit;
        m_navSearch->setPlaceholderText(QStringLiteral("Search settings..."));
        m_navSearch->setAccessibleName(QStringLiteral("Search settings"));
        m_navList = new QListWidget;
        m_navList->setObjectName(QStringLiteral("Nav"));
        m_navList->setAccessibleName(QStringLiteral("Settings categories"));
        m_navList->setFixedWidth(242);
        m_navList->setIconSize(QSize(18, 18));

        struct NavEntry { int pageIdx; const char* label; const char* icon; };
        const NavEntry entries[] = {
            {-1, "PERSONALIZATION", ""},
            {0,  "Appearance", "appearance"},
            {1,  "Wallpaper", "wallpaper"},
            {2,  "Desktop & Dock", "dock"},
            {-1, "NETWORK & DEVICES", ""},
            {5,  "Network & Internet", "network"},
            {6,  "Bluetooth", "bluetooth"},
            {14, "Printers & Input", "drivers"},
            {-1, "SYSTEM & DISPLAYS", ""},
            {3,  "Display", "display"},
            {4,  "Sound", "sound"},
            {8,  "Power & Battery", "power"},
            {7,  "Notifications", "notifications"},
            {16, "Date, Time & Language", "system"},
            {-1, "ACCOUNTS & PRIVACY", ""},
            {9,  "Users & Accounts", "users"},
            {10, "Privacy & Security", "security"},
            {12, "Accessibility", "accessibility"},
            {-1, "APPS & HARDWARE", ""},
            {11, "Applications", "apps"},
            {15, "Hardware & Drivers", "drivers"},
            {13, "System & Updates", "system"},
        };
        for (const auto& e : entries) {
            if (e.pageIdx < 0) {
                auto* hdr = new QListWidgetItem(QString::fromLatin1(e.label));
                hdr->setFlags(Qt::NoItemFlags);
                m_navList->addItem(hdr);
            } else {
                auto* item = new QListWidgetItem(renderSectionIcon(QString::fromLatin1(e.icon), 18), QString::fromLatin1(e.label));
                item->setData(Qt::UserRole, e.pageIdx);
                m_navList->addItem(item);
            }
        }
        leftCol->addLayout(brandRow);
        leftCol->addWidget(m_navSearch);
        leftCol->addWidget(m_navList, 1);
        outer->addLayout(leftCol);

        // Right panel
        auto* rightCol = new QVBoxLayout;
        rightCol->setSpacing(10);
        m_sectionTitle = new QLabel(QStringLiteral("Appearance"));
        m_sectionTitle->setStyleSheet(QStringLiteral("font-size: 20px; font-weight: 700; padding-left: 22px;"));
        rightCol->addWidget(m_sectionTitle);

        m_stack = new QStackedWidget;
        m_stack->addWidget(wrapScrollable(buildAppearancePage()));
        m_stack->addWidget(wrapScrollable(buildWallpaperPage()));
        m_stack->addWidget(wrapScrollable(buildDockPage()));
        m_stack->addWidget(wrapScrollable(buildDisplayPage()));
        m_stack->addWidget(wrapScrollable(buildSoundPage()));
        m_stack->addWidget(wrapScrollable(buildNetworkPage()));
        m_stack->addWidget(wrapScrollable(buildBluetoothPage()));
        m_stack->addWidget(wrapScrollable(buildNotificationsPage()));
        m_stack->addWidget(wrapScrollable(buildPowerPage()));
        m_stack->addWidget(wrapScrollable(buildUsersPage()));
        m_stack->addWidget(wrapScrollable(buildSecurityPage()));
        m_stack->addWidget(wrapScrollable(buildApplicationsPage()));
        m_stack->addWidget(wrapScrollable(buildAccessibilityPage()));
        m_stack->addWidget(wrapScrollable(buildSystemPage()));
        m_stack->addWidget(wrapScrollable(buildDevicesPage()));
        m_stack->addWidget(wrapScrollable(buildDriversPage()));
        m_stack->addWidget(wrapScrollable(buildDateTimePage()));
        rightCol->addWidget(m_stack, 1);

        // Persistent action bar (two rows prevent button clipping at 820px netbook width)
        auto* barCard = new QWidget;
        barCard->setObjectName(QStringLiteral("Card"));
        auto* barWrap = new QVBoxLayout(barCard);
        barWrap->setContentsMargins(14, 9, 14, 10);
        barWrap->setSpacing(8);
        m_statusMsg = new QLabel(QStringLiteral("Changes persist per user under ~/.config/giri/"));
        m_statusMsg->setObjectName(QStringLiteral("Muted"));
        m_statusMsg->setWordWrap(true);
        barWrap->addWidget(m_statusMsg);

        auto* barBtns = new QHBoxLayout;
        barBtns->setSpacing(8);
        barBtns->addStretch(1);
        auto* btnApply = new QPushButton(QStringLiteral("Apply && Save"));
        btnApply->setObjectName(QStringLiteral("Primary"));
        auto* btnRevert = new QPushButton(QStringLiteral("Revert"));
        auto* btnLowPwr = new QPushButton(QStringLiteral("HD 2000 Preset"));
        auto* btnReset = new QPushButton(QStringLiteral("Restore Defaults"));
        for (QPushButton* b : {btnReset, btnLowPwr, btnRevert, btnApply}) {
            b->setStyleSheet(QStringLiteral("padding: 6px 12px;"));
            barBtns->addWidget(b);
        }
        barWrap->addLayout(barBtns);
        rightCol->addWidget(barCard);
        outer->addLayout(rightCol, 1);

        connect(m_navList, &QListWidget::currentRowChanged, this, [this](int row) {
            if (row < 0 || row >= m_navList->count()) return;
            QListWidgetItem* item = m_navList->item(row);
            const QVariant role = item->data(Qt::UserRole);
            if (!role.isValid()) return;
            const int pageIdx = role.toInt();
            if (pageIdx >= 0 && pageIdx < m_stack->count()) {
                m_stack->setCurrentIndex(pageIdx);
                m_sectionTitle->setText(item->text());
            }
        });
        connect(m_navSearch, &QLineEdit::textChanged, this, [this](const QString& q) {
            const QString needle = q.trimmed().toLower();
            int lastHdrIdx = -1;
            bool groupHasVisible = false;
            for (int i = 0; i < m_navList->count(); ++i) {
                QListWidgetItem* item = m_navList->item(i);
                if (!item->data(Qt::UserRole).isValid()) {
                    if (lastHdrIdx >= 0) {
                        m_navList->item(lastHdrIdx)->setHidden(!needle.isEmpty() && !groupHasVisible);
                    }
                    lastHdrIdx = i;
                    groupHasVisible = false;
                } else {
                    const bool show = needle.isEmpty() || item->text().toLower().contains(needle);
                    item->setHidden(!show);
                    if (show) groupHasVisible = true;
                }
            }
            if (lastHdrIdx >= 0) {
                m_navList->item(lastHdrIdx)->setHidden(!needle.isEmpty() && !groupHasVisible);
            }
        });
        connect(btnApply, &QPushButton::clicked, this, &GiriSettingsWindow::applyAndSave);
        connect(btnRevert, &QPushButton::clicked, this, [this]() {
            if (m_cfg.revertPreview()) {
                const WallpaperConfigState wpState = readCurrentWallpaperState();
                m_selectedWallpaper = wpState.path;
                m_selectedWallpaperMode = wpState.mode;
                m_wallpaperUserSelected = false;
                syncControlsFromConfig();
                applyTheme(m_cfg.appearance().themeMode == giri::shell::ThemeMode::Light);
                m_cfg.beginPreview();
                m_statusMsg->setText(QStringLiteral("Reverted unsaved changes."));
            }
        });
        connect(btnLowPwr, &QPushButton::clicked, this, [this]() {
            m_cfg.applyLowPowerPreset();
            (void)m_store.save(m_cfg, m_dock);
            syncControlsFromConfig();
            m_cfg.beginPreview();
            m_statusMsg->setText(QStringLiteral("Applied & saved Intel HD 2000 Low-Power preset."));
        });
        connect(btnReset, &QPushButton::clicked, this, [this]() {
            m_cfg.restoreDefaults();
            (void)m_store.save(m_cfg, m_dock);
            syncControlsFromConfig();
            applyTheme(false);
            m_cfg.beginPreview();
            m_statusMsg->setText(QStringLiteral("Defaults restored and saved."));
        });

        selectSection(0);
    }

    QWidget* buildAppearancePage() {
        QVBoxLayout* body = nullptr;
        QWidget* page = makePageShell(QStringLiteral("Customize Giri OS theme, glass material, corners, and accent colour."), body);

        QFormLayout* themeForm = nullptr;
        body->addWidget(makeCard(QStringLiteral("Theme & Accent"), QStringLiteral("Controls apply across Giri Horizon and native Qt6 apps."), themeForm));

        m_themeBox = new QComboBox;
        m_themeBox->addItems({QStringLiteral("dark"), QStringLiteral("light"), QStringLiteral("auto")});
        connect(m_themeBox, &QComboBox::currentTextChanged, this, [this](const QString& t) {
            applyTheme(t == QStringLiteral("light"));
        });
        themeForm->addRow(QStringLiteral("Theme Mode:"), m_themeBox);

        auto* swatchRow = new QHBoxLayout;
        swatchRow->setSpacing(8);
        const QStringList accents = {
            QStringLiteral("#00d2ff"), QStringLiteral("#2563eb"),
            QStringLiteral("#7c3aed"), QStringLiteral("#10b981"),
            QStringLiteral("#f59e0b"), QStringLiteral("#f43f5e")
        };
        for (const QString& hex : accents) {
            auto* b = new QPushButton;
            b->setFixedSize(28, 28);
            b->setProperty("accentHex", hex);
            b->setToolTip(hex);
            b->setCursor(Qt::PointingHandCursor);
            connect(b, &QPushButton::clicked, this, [this, hex]() {
                m_selectedAccent = hex;
                updateAccentSwatchStyles();
            });
            m_accentButtons.push_back(b);
            swatchRow->addWidget(b);
        }
        swatchRow->addStretch();
        auto* swatchWrap = new QWidget;
        swatchWrap->setLayout(swatchRow);
        themeForm->addRow(QStringLiteral("Accent Colour:"), swatchWrap);

        QFormLayout* glassForm = nullptr;
        body->addWidget(makeCard(QStringLiteral("Glass Surface & Motion"),
                                 QStringLiteral("Real blur requires Picom GLX backend. Legacy GPUs fall back cleanly to XRender."),
                                 glassForm));

        m_surfaceBox = new QComboBox;
        m_surfaceBox->addItems({QStringLiteral("glass"), QStringLiteral("balanced"), QStringLiteral("solid")});
        glassForm->addRow(QStringLiteral("Surface Style:"), m_surfaceBox);

        m_cornerBox = new QComboBox;
        m_cornerBox->addItems({QStringLiteral("sharp"), QStringLiteral("rounded"), QStringLiteral("pill")});
        glassForm->addRow(QStringLiteral("Corner Radius:"), m_cornerBox);

        auto* transWrap = new QHBoxLayout;
        m_transSlider = new QSlider(Qt::Horizontal);
        m_transSlider->setRange(0, 100);
        m_transSlider->setMinimumWidth(260);
        m_transValue = new QLabel(QStringLiteral("72%"));
        m_transValue->setFixedWidth(44);
        connect(m_transSlider, &QSlider::valueChanged, this, [this](int v) { m_transValue->setText(QStringLiteral("%1%").arg(v)); });
        transWrap->addWidget(m_transSlider, 1);
        transWrap->addWidget(m_transValue);
        auto* transWidget = new QWidget;
        transWidget->setLayout(transWrap);
        glassForm->addRow(QStringLiteral("Transparency:"), transWidget);

        auto* blurWrap = new QHBoxLayout;
        m_blurSlider = new QSlider(Qt::Horizontal);
        m_blurSlider->setRange(0, 100);
        m_blurSlider->setMinimumWidth(260);
        m_blurValue = new QLabel(QStringLiteral("55%"));
        m_blurValue->setFixedWidth(44);
        connect(m_blurSlider, &QSlider::valueChanged, this, [this](int v) { m_blurValue->setText(QStringLiteral("%1%").arg(v)); });
        blurWrap->addWidget(m_blurSlider, 1);
        blurWrap->addWidget(m_blurValue);
        auto* blurWidget = new QWidget;
        blurWidget->setLayout(blurWrap);
        glassForm->addRow(QStringLiteral("Blur Intensity:"), blurWidget);

        m_reducedChk = new QCheckBox(QStringLiteral("Reduce animations (recommended for Intel HD 2000 and accessibility)"));
        connect(m_reducedChk, &QCheckBox::toggled, this, [this](bool c) {
            if (m_a11yReducedChk && m_a11yReducedChk->isChecked() != c) {
                m_a11yReducedChk->setChecked(c);
            }
        });
        glassForm->addRow(QStringLiteral("Motion:"), m_reducedChk);
        body->addStretch();
        return page;
    }

    void updateAccentSwatchStyles() {
        for (QPushButton* b : m_accentButtons) {
            const QString hex = b->property("accentHex").toString();
            const bool active = (hex.compare(m_selectedAccent, Qt::CaseInsensitive) == 0);
            b->setStyleSheet(QStringLiteral(
                "QPushButton { background: %1; border: %2; border-radius: 14px; padding: 0; }")
                .arg(hex, active ? QStringLiteral("3px solid #FFFFFF") : QStringLiteral("1px solid rgba(255,255,255,90)")));
        }
    }

    QWidget* buildWallpaperPage() {
        QVBoxLayout* body = nullptr;
        QWidget* page = makePageShell(
            QStringLiteral("Browse the official Giri OS wallpaper collection and save preferences to ~/.config/giri/wallpaper.json."),
            body);

        QFormLayout* form = nullptr;
        body->addWidget(makeCard(QStringLiteral("Desktop Background"),
                                 QStringLiteral("Official collection installed at /usr/share/backgrounds/giri-os/ (wallpaper_001 is the default)."),
                                 form));

        m_wallpaperModeBox = new QComboBox;
        m_wallpaperModeBox->addItems({
            QStringLiteral("Fill"),
            QStringLiteral("Fit"),
            QStringLiteral("Stretch"),
            QStringLiteral("Center"),
            QStringLiteral("Span"),
        });
        m_wallpaperModeBox->setCurrentText(m_selectedWallpaperMode);
        connect(m_wallpaperModeBox, &QComboBox::currentTextChanged, this, [this](const QString& mode) {
            m_selectedWallpaperMode = normalizeWallpaperMode(mode);
            refreshWallpaperPreview();
        });
        form->addRow(QStringLiteral("Positioning:"), m_wallpaperModeBox);

        auto* restoreBtn = new QPushButton(QStringLiteral("Restore Default (wallpaper_001)"));
        restoreBtn->setMinimumHeight(34);
        restoreBtn->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
        connect(restoreBtn, &QPushButton::clicked, this, [this] {
            if (!m_wallpaperGallery) return;
            for (int i = 0; i < m_wallpaperGallery->count(); ++i) {
                auto* item = m_wallpaperGallery->item(i);
                const QString path = item->data(Qt::UserRole).toString();
                if (QFileInfo(path).fileName() == QStringLiteral("wallpaper_001.png")) {
                    m_wallpaperGallery->setCurrentRow(i);
                    m_selectedWallpaper = path;
                    m_wallpaperUserSelected = false;
                    refreshWallpaperPreview();
                    m_statusMsg->setText(QStringLiteral("Selected official default wallpaper_001. Click Apply to persist."));
                    return;
                }
            }
        });
        auto* defaultRow = new QHBoxLayout;
        defaultRow->setContentsMargins(0, 4, 0, 2);
        defaultRow->addWidget(restoreBtn);
        defaultRow->addStretch();
        auto* defaultWrap = new QWidget;
        defaultWrap->setLayout(defaultRow);
        form->addRow(QStringLiteral("Default:"), defaultWrap);

        m_wallpaperPreview = new QLabel;
        m_wallpaperPreview->setAlignment(Qt::AlignCenter);
        m_wallpaperPreview->setMinimumHeight(190);
        const bool wpLight = (m_cfg.appearance().themeMode == giri::shell::ThemeMode::Light);
        m_wallpaperPreview->setStyleSheet(wpLight
            ? QStringLiteral("background: #E2E8F0; border: 1px solid rgba(2,132,199,60); border-radius: 12px; padding: 8px;")
            : QStringLiteral("background: #060B17; border: 1px solid rgba(56,189,248,46); border-radius: 12px; padding: 8px;"));
        body->addWidget(m_wallpaperPreview);

        m_wallpaperMeta = new QLabel;
        m_wallpaperMeta->setStyleSheet(QStringLiteral("color: %1; font-size: 12px; padding: 2px 0;")
            .arg(wpLight ? QStringLiteral("#475569") : QStringLiteral("#94A3B8")));
        body->addWidget(m_wallpaperMeta);

        m_wallpaperGallery = new QListWidget;
        m_wallpaperGallery->setViewMode(QListView::IconMode);
        m_wallpaperGallery->setResizeMode(QListView::Adjust);
        m_wallpaperGallery->setMovement(QListView::Static);
        m_wallpaperGallery->setWordWrap(true);
        m_wallpaperGallery->setIconSize(QSize(160, 90));
        m_wallpaperGallery->setGridSize(QSize(188, 138));
        m_wallpaperGallery->setSpacing(10);
        m_wallpaperGallery->setMinimumHeight(310);
        m_wallpaperGallery->setStyleSheet(wpLight
            ? QStringLiteral(
                "QListWidget { background: #F1F5F9; border: 1px solid rgba(2,132,199,50); border-radius: 12px; padding: 10px; }"
                "QListWidget::item { color: #0F172A; border: 2px solid transparent; border-radius: 10px; padding: 6px; }"
                "QListWidget::item:selected { background: rgba(2,132,199,36); border: 2px solid #0284C7; color: #0F172A; }")
            : QStringLiteral(
                "QListWidget { background: #060B17; border: 1px solid rgba(56,189,248,36); border-radius: 12px; padding: 10px; }"
                "QListWidget::item { color: #CBD5E1; border: 2px solid transparent; border-radius: 10px; padding: 6px; }"
                "QListWidget::item:selected { background: rgba(14,165,233,52); border: 2px solid #38BDF8; color: #FFFFFF; }"));

        const QStringList wpDirs = {
            QStringLiteral("/usr/share/backgrounds/giri-os"),
            QStringLiteral("branding/wallpapers"),
        };
        for (const QString& dirPath : wpDirs) {
            QDir wpDir(dirPath);
            if (!wpDir.exists()) continue;
            const auto files = wpDir.entryList(
                {QStringLiteral("*.png"), QStringLiteral("*.jpg"), QStringLiteral("*.jpeg"), QStringLiteral("*.webp")},
                QDir::Files,
                QDir::Name);
            for (const auto& f : files) {
                const QString fullPath = wpDir.absoluteFilePath(f);
                const QString thumbPath = resolveWallpaperCompanion(fullPath, QStringLiteral("thumbnails"));
                QImage thumbImg(!thumbPath.isEmpty() ? thumbPath : fullPath);
                QPixmap iconPm;
                if (!thumbImg.isNull()) {
                    iconPm = QPixmap::fromImage(thumbImg).scaled(QSize(160, 90), Qt::KeepAspectRatio, Qt::SmoothTransformation);
                } else {
                    iconPm = QPixmap(160, 90);
                    iconPm.fill(QColor(15, 23, 42));
                }
                const QFileInfo fi(f);
                QString label = fi.baseName();
                if (label.startsWith(QStringLiteral("wallpaper_"))) {
                    label = QStringLiteral("Wallpaper ") + label.mid(10);
                }
                if (f == QStringLiteral("wallpaper_001.png")) {
                    label += QStringLiteral(" (Default)");
                }
                auto* item = new QListWidgetItem(QIcon(iconPm), label);
                item->setData(Qt::UserRole, fullPath);
                item->setToolTip(fullPath);
                m_wallpaperGallery->addItem(item);
            }
            if (m_wallpaperGallery->count() > 0) break;
        }

        if (m_wallpaperGallery->count() == 0) {
            auto* emptyItem = new QListWidgetItem(QStringLiteral("No wallpapers installed in /usr/share/backgrounds/giri-os/"));
            emptyItem->setFlags(Qt::NoItemFlags);
            m_wallpaperGallery->addItem(emptyItem);
        }

        connect(m_wallpaperGallery, &QListWidget::currentItemChanged, this, [this](QListWidgetItem* cur, QListWidgetItem*) {
            if (!cur) return;
            const QString chosen = cur->data(Qt::UserRole).toString();
            if (!chosen.isEmpty()) {
                m_selectedWallpaper = chosen;
                m_wallpaperUserSelected = true;
                refreshWallpaperPreview();
            }
        });
        body->addWidget(m_wallpaperGallery);
        refreshWallpaperPreview();
        body->addStretch();
        return page;
    }

    void refreshWallpaperPreview() {
        if (!m_wallpaperPreview) return;
        const QString p = m_selectedWallpaper;
        if (!p.isEmpty() && QFileInfo::exists(p)) {
            const QString previewPath = resolveWallpaperCompanion(p, QStringLiteral("previews"));
            const QString loadPath = !previewPath.isEmpty() ? previewPath : p;
            QImage img(loadPath);
            if (!img.isNull()) {
                const Qt::AspectRatioMode aspectMode = (m_selectedWallpaperMode == QStringLiteral("Stretch"))
                    ? Qt::IgnoreAspectRatio
                    : Qt::KeepAspectRatio;
                m_wallpaperPreview->setPixmap(
                    QPixmap::fromImage(img).scaled(QSize(640, 174), aspectMode, Qt::SmoothTransformation));
                m_wallpaperPreview->setText(QString());
                if (m_wallpaperMeta) {
                    const QFileInfo fi(p);
                    const qint64 kb = fi.size() / 1024;
                    QImageReader reader(p);
                    const QSize fullSize = reader.size();
                    const QString dims = fullSize.isValid()
                        ? QStringLiteral("%1x%2").arg(fullSize.width()).arg(fullSize.height())
                        : QStringLiteral("Unknown dimensions");
                    m_wallpaperMeta->setText(QStringLiteral("Selected: %1  |  %2  |  %3 KB  |  Mode: %4")
                                                 .arg(fi.fileName(), dims)
                                                 .arg(kb)
                                                 .arg(m_selectedWallpaperMode));
                }
                return;
            }
        }
        m_wallpaperPreview->setPixmap(QPixmap());
        m_wallpaperPreview->setText(p.isEmpty()
            ? QStringLiteral("No wallpaper selected. Place images in /usr/share/backgrounds/giri-os/.")
            : QStringLiteral("Unable to decode wallpaper image (missing or corrupted file)."));
        if (m_wallpaperMeta) {
            m_wallpaperMeta->setText(p.isEmpty() ? QString() : QStringLiteral("Path: %1").arg(p));
        }
    }

    QWidget* buildDockPage() {
        QVBoxLayout* body = nullptr;
        QWidget* page = makePageShell(QStringLiteral("Configure the floating glass Dock, Topbar clock, and pinned apps."), body);

        QFormLayout* form = nullptr;
        body->addWidget(makeCard(QStringLiteral("Dock Geometry & Topbar"), QString(), form));

        m_dockSizeBox = new QComboBox;
        m_dockSizeBox->addItems({QStringLiteral("compact"), QStringLiteral("standard"), QStringLiteral("large")});
        form->addRow(QStringLiteral("Dock Size:"), m_dockSizeBox);

        m_iconSpin = new QSpinBox;
        m_iconSpin->setRange(22, 34);
        form->addRow(QStringLiteral("Dock Icon Size (px):"), m_iconSpin);

        m_autoHideChk = new QCheckBox(QStringLiteral("Auto-hide Dock on reload"));
        m_autoHideChk->setToolTip(QStringLiteral("Saved preference; shell reload applies."));
        form->addRow(QStringLiteral("Visibility:"), m_autoHideChk);

        m_clock24Chk = new QCheckBox(QStringLiteral("24-hour clock format"));
        form->addRow(QStringLiteral("Topbar Clock:"), m_clock24Chk);

        m_showSecChk = new QCheckBox(QStringLiteral("Show seconds"));
        form->addRow(QStringLiteral("Clock Detail:"), m_showSecChk);

        m_dateFmtBox = new QComboBox;
        for (const auto& df : giri::shell::TopbarModel::supportedDateFormats()) {
            m_dateFmtBox->addItem(QString::fromStdString(df));
        }
        form->addRow(QStringLiteral("Date Format:"), m_dateFmtBox);

        m_tbSearchChk = new QCheckBox(QStringLiteral("Search shortcut (left)"));
        m_tbSearchChk->setToolTip(QStringLiteral("Show Search shortcut on left Topbar zone."));
        form->addRow(QStringLiteral("Topbar Left:"), m_tbSearchChk);

        m_tbNotifLeftChk = new QCheckBox(QStringLiteral("Notifications shortcut (left)"));
        m_tbNotifLeftChk->setToolTip(QStringLiteral("Show optional Notifications shortcut on left Topbar zone."));
        form->addRow(QString(), m_tbNotifLeftChk);

        m_tbMicChk = new QCheckBox(QStringLiteral("Microphone indicator"));
        form->addRow(QStringLiteral("Topbar Right:"), m_tbMicChk);

        m_tbBtChk = new QCheckBox(QStringLiteral("Bluetooth indicator"));
        form->addRow(QString(), m_tbBtChk);

        m_tbBrightChk = new QCheckBox(QStringLiteral("Brightness indicator"));
        form->addRow(QString(), m_tbBrightChk);

        m_tbRecChk = new QCheckBox(QStringLiteral("Screen Recording pill (active only)"));
        m_tbRecChk->setToolTip(QStringLiteral("Only shown when an explicit user recording PID is running."));
        form->addRow(QString(), m_tbRecChk);

        auto* resetTopbarBtn = new QPushButton(QStringLiteral("Restore Default Topbar Pins"));
        resetTopbarBtn->setMinimumHeight(32);
        connect(resetTopbarBtn, &QPushButton::clicked, this, [this]() {
            m_topbarModel.restoreDefaults();
            (void)m_topbarModel.saveToFile(giri::shell::TopbarModel::defaultConfigPath(m_store.configDir()));
            syncControlsFromConfig();
            m_statusMsg->setText(QStringLiteral("Default Topbar layout & pins restored."));
        });
        m_tbPinsCountLbl = new QLabel(QStringLiteral("Topbar Pins (%1):").arg(m_topbarModel.pins().size()));
        form->addRow(m_tbPinsCountLbl, resetTopbarBtn);

        QFormLayout* pinForm = nullptr;
        body->addWidget(makeCard(
            QStringLiteral("Customizable Topbar Pins"),
            QStringLiteral("Updates the Topbar immediately and persists across logout/reboot independently of Dock pins (~/.config/giri/topbar-pins.json)."),
            pinForm));
        const std::vector<giri::shell::TopbarPinEntry> pinCatalog = {
            {"giri-control", "Control Center", "system", true, true},
            {"brave-browser", "Brave Browser", "app", false, true},
            {"giri-store", "Giri Store", "app", false, true},
            {"giri-files", "Giri Files", "app", false, true},
            {"giri-terminal", "Terminal", "app", false, true},
            {"giri-editor", "Editor", "app", false, true},
            {"giri-monitor", "Monitor", "system", true, true},
            {"giri-osk", "On-Screen Keyboard", "system", true, true},
        };
        m_tbPinChecks.clear();
        for (const auto& entry : pinCatalog) {
            auto* chk = new QCheckBox(QStringLiteral("Show %1 pin on Topbar").arg(QString::fromStdString(entry.label)));
            chk->setAccessibleName(QStringLiteral("Topbar pin: %1").arg(QString::fromStdString(entry.label)));
            chk->setChecked(m_topbarModel.isPinned(entry.id));
            const auto capEntry = entry;
            connect(chk, &QCheckBox::toggled, this, [this, capEntry](bool on) {
                if (m_suppressTbPinSignal) return;
                if (on) {
                    (void)m_topbarModel.pinApp(capEntry);
                } else {
                    (void)m_topbarModel.unpinApp(capEntry.id);
                }
                const bool saved = m_topbarModel.saveToFile(giri::shell::TopbarModel::defaultConfigPath(m_store.configDir()));
                if (m_tbPinsCountLbl) m_tbPinsCountLbl->setText(QStringLiteral("Topbar Pins (%1):").arg(m_topbarModel.pins().size()));
                m_statusMsg->setText(saved
                    ? QStringLiteral("Topbar pin '%1' %2 immediately.").arg(QString::fromStdString(capEntry.label), on ? QStringLiteral("enabled") : QStringLiteral("hidden"))
                    : QStringLiteral("Failed to save ~/.config/giri/topbar-pins.json"));
            });
            pinForm->addRow(QString::fromStdString(entry.label) + QLatin1Char(':'), chk);
            m_tbPinChecks.emplace_back(entry.id, chk);
        }

        auto* resetDockBtn = new QPushButton(QStringLiteral("Restore Default Dock Pins"));
        resetDockBtn->setMinimumHeight(32);
        connect(resetDockBtn, &QPushButton::clicked, this, [this]() {
            m_dock.restoreDefaults();
            (void)m_store.save(m_cfg, m_dock);
            m_statusMsg->setText(QStringLiteral("Default Dock pins restored & saved."));
        });
        form->addRow(QStringLiteral("Pinned Apps (%1):").arg(m_dock.pins().size()), resetDockBtn);
        body->addStretch();
        return page;
    }

    QWidget* buildDisplayPage() {
        QVBoxLayout* body = nullptr;
        QWidget* page = makePageShell(QStringLiteral("Connected monitors reported by Qt6 / XRandR and Night Light handoff."), body);

        QFormLayout* form = nullptr;
        body->addWidget(makeCard(QStringLiteral("Active Displays"), QString(), form));
        const auto screens = QApplication::screens();
        if (screens.isEmpty()) {
            form->addRow(QStringLiteral("Display:"), new QLabel(QStringLiteral("No active screens reported.")));
        } else {
            for (const QScreen* s : screens) {
                const QString info = QStringLiteral("%1×%2 @ %3 Hz  (Scale / DPR: %4)")
                    .arg(s->size().width()).arg(s->size().height())
                    .arg(s->refreshRate(), 0, 'f', 1).arg(s->devicePixelRatio(), 0, 'f', 2);
                const QString screenLabel = s->name().trimmed().isEmpty()
                    ? QStringLiteral("Display:")
                    : (s->name().trimmed() + QLatin1Char(':'));
                form->addRow(screenLabel, new QLabel(info));
            }
        }
        const QString nlBin = findFirstExecutable({QStringLiteral("giri-nightlight-native")});
        auto* nlBtn = new QPushButton(nlBin.isEmpty() ? QStringLiteral("Night Light (Unavailable)") : QStringLiteral("Open Night Light"));
        nlBtn->setMinimumHeight(32);
        nlBtn->setAccessibleName(QStringLiteral("Open Night Light"));
        nlBtn->setEnabled(!nlBin.isEmpty());
        connect(nlBtn, &QPushButton::clicked, this, [nlBin]() { (void)QProcess::startDetached(nlBin, {}); });
        form->addRow(QStringLiteral("Color Temperature:"), nlBtn);

        auto* brightSlider = new QSlider(Qt::Horizontal);
        brightSlider->setRange(20, 100);
        brightSlider->setValue(100);
        brightSlider->setMinimumWidth(240);
        brightSlider->setAccessibleName(QStringLiteral("Software display brightness"));
        connect(brightSlider, &QSlider::sliderReleased, this, [this, brightSlider]() {
            const double factor = static_cast<double>(brightSlider->value()) / 100.0;
            const bool ok = (giri_sys_set_xrandr_brightness(factor) == GIRI_SYS_OK);
            m_statusMsg->setText(ok ? QStringLiteral("Display brightness set to %1% (XRandR gamma).").arg(brightSlider->value())
                                    : QStringLiteral("XRandR brightness adjustment unavailable."));
        });
        form->addRow(QStringLiteral("Software Brightness:"), brightSlider);
        body->addStretch();
        return page;
    }

    QWidget* buildSoundPage() {
        QVBoxLayout* body = nullptr;
        QWidget* page = makePageShell(QStringLiteral("Live audio output & input controls via libgirisys (PipeWire / PulseAudio)."), body);

        QFormLayout* form = nullptr;
        body->addWidget(makeCard(QStringLiteral("Output Device & Volume"), QString(), form));
        giri_sys_audio_t aud{};
        if (giri_sys_query_audio(&aud) == GIRI_SYS_OK && aud.available) {
            auto* sinkCombo = new QComboBox;
            sinkCombo->setAccessibleName(QStringLiteral("Default output device"));
            giri_sys_audio_dev_t sinks[16]{};
            size_t sinkCnt = 0;
            if (giri_sys_list_audio_sinks(sinks, 16U, &sinkCnt) == GIRI_SYS_OK) {
                int defIdx = 0;
                for (size_t i = 0; i < sinkCnt; ++i) {
                    const QString lbl = sinks[i].description[0] ? QString::fromUtf8(sinks[i].description) : QString::fromUtf8(sinks[i].name);
                    sinkCombo->addItem(lbl, QString::fromUtf8(sinks[i].name));
                    if (sinks[i].is_default) defIdx = static_cast<int>(i);
                }
                if (sinkCnt > 0) sinkCombo->setCurrentIndex(defIdx);
            } else {
                sinkCombo->addItem(QString::fromUtf8(aud.sink_name), QString::fromUtf8(aud.sink_name));
            }
            connect(sinkCombo, &QComboBox::activated, this, [this, sinkCombo](int idx) {
                const QString nm = sinkCombo->itemData(idx).toString();
                if (!nm.isEmpty()) {
                    const bool ok = (giri_sys_set_default_sink(nm.toUtf8().constData()) == GIRI_SYS_OK);
                    m_statusMsg->setText(ok ? QStringLiteral("Default audio output switched.") : QStringLiteral("Failed to switch output device."));
                }
            });
            form->addRow(QStringLiteral("Output Device:"), sinkCombo);

            auto* volWrap = new QHBoxLayout;
            auto* volSlider = new QSlider(Qt::Horizontal);
            volSlider->setRange(0, 100);
            volSlider->setMinimumWidth(260);
            volSlider->setAccessibleName(QStringLiteral("Output volume"));
            volSlider->setValue(static_cast<int>(aud.volume_pct));
            auto* volVal = new QLabel(QStringLiteral("%1%").arg(aud.volume_pct));
            volVal->setFixedWidth(44);
            connect(volSlider, &QSlider::valueChanged, this, [this, volVal](int v) {
                volVal->setText(QStringLiteral("%1%").arg(v));
                (void)giri_sys_set_audio_volume(static_cast<uint32_t>(v));
            });
            volWrap->addWidget(volSlider, 1);
            volWrap->addWidget(volVal);
            auto* vw = new QWidget;
            vw->setLayout(volWrap);
            form->addRow(QStringLiteral("Output Volume:"), vw);
            auto* muteChk = new QCheckBox(QStringLiteral("Mute output"));
            muteChk->setAccessibleName(QStringLiteral("Mute audio output"));
            muteChk->setChecked(aud.muted);
            connect(muteChk, &QCheckBox::toggled, this, [this](bool m) {
                const bool ok = (giri_sys_set_audio_mute(m) == GIRI_SYS_OK);
                m_statusMsg->setText(ok ? (m ? QStringLiteral("Audio muted.") : QStringLiteral("Audio unmuted."))
                                        : QStringLiteral("Failed to change mute state."));
            });
            form->addRow(QStringLiteral("Mute:"), muteChk);
        } else {
            form->addRow(QStringLiteral("Audio Status:"),
                         new QLabel(QStringLiteral("Audio daemon (PipeWire/PulseAudio) is unavailable in this environment.")));
        }

        QFormLayout* inForm = nullptr;
        body->addWidget(makeCard(QStringLiteral("Microphone & Input"), QString(), inForm));
        giri_sys_mic_t mic{};
        const bool micOk = (giri_sys_query_mic(&mic) == GIRI_SYS_OK && mic.available);
        giri_sys_audio_dev_t srcs[16]{};
        size_t srcCnt = 0;
        const bool listedSrcs = (giri_sys_list_audio_sources(srcs, 16U, &srcCnt) == GIRI_SYS_OK && srcCnt > 0);
        if (micOk || listedSrcs) {
            auto* srcCombo = new QComboBox;
            srcCombo->setAccessibleName(QStringLiteral("Default input microphone"));
            int defIdx = 0;
            if (listedSrcs) {
                for (size_t i = 0; i < srcCnt; ++i) {
                    const QString lbl = srcs[i].description[0] ? QString::fromUtf8(srcs[i].description) : QString::fromUtf8(srcs[i].name);
                    srcCombo->addItem(lbl, QString::fromUtf8(srcs[i].name));
                    if (srcs[i].is_default) defIdx = static_cast<int>(i);
                }
                srcCombo->setCurrentIndex(defIdx);
            } else {
                srcCombo->addItem(QString::fromUtf8(mic.source_name), QString::fromUtf8(mic.source_name));
            }
            connect(srcCombo, &QComboBox::activated, this, [this, srcCombo](int idx) {
                const QString nm = srcCombo->itemData(idx).toString();
                if (!nm.isEmpty()) {
                    const bool ok = (giri_sys_set_default_source(nm.toUtf8().constData()) == GIRI_SYS_OK);
                    m_statusMsg->setText(ok ? QStringLiteral("Default microphone switched.") : QStringLiteral("Failed to switch input device."));
                }
            });
            inForm->addRow(QStringLiteral("Input Device:"), srcCombo);

            const int initVol = micOk ? static_cast<int>(mic.volume_pct) : srcs[defIdx].volume_pct;
            const bool initMute = micOk ? mic.muted : srcs[defIdx].muted;
            auto* micWrap = new QHBoxLayout;
            auto* micSlider = new QSlider(Qt::Horizontal);
            micSlider->setRange(0, 100);
            micSlider->setMinimumWidth(260);
            micSlider->setValue(initVol);
            micSlider->setAccessibleName(QStringLiteral("Microphone volume"));
            auto* micVal = new QLabel(QStringLiteral("%1%").arg(initVol));
            micVal->setFixedWidth(44);
            connect(micSlider, &QSlider::valueChanged, this, [this, micSlider, micVal](int v) {
                micVal->setText(QStringLiteral("%1%").arg(v));
                if (!micSlider->isSliderDown()) {
                    const bool ok = (giri_sys_set_mic_volume(static_cast<uint32_t>(v)) == GIRI_SYS_OK);
                    m_statusMsg->setText(ok ? QStringLiteral("Microphone volume updated.") : QStringLiteral("Failed to update microphone volume."));
                }
            });
            connect(micSlider, &QSlider::sliderReleased, this, [this, micSlider]() {
                const bool ok = (giri_sys_set_mic_volume(static_cast<uint32_t>(micSlider->value())) == GIRI_SYS_OK);
                m_statusMsg->setText(ok ? QStringLiteral("Microphone volume updated.") : QStringLiteral("Failed to update microphone volume."));
            });
            micWrap->addWidget(micSlider, 1);
            micWrap->addWidget(micVal);
            auto* mw = new QWidget;
            mw->setLayout(micWrap);
            inForm->addRow(QStringLiteral("Input Volume:"), mw);

            auto* micMuteChk = new QCheckBox(QStringLiteral("Mute microphone"));
            micMuteChk->setAccessibleName(QStringLiteral("Mute microphone"));
            micMuteChk->setChecked(initMute);
            connect(micMuteChk, &QCheckBox::toggled, this, [this](bool m) {
                const bool ok = (giri_sys_set_mic_mute(m) == GIRI_SYS_OK);
                m_statusMsg->setText(ok ? (m ? QStringLiteral("Microphone muted.") : QStringLiteral("Microphone unmuted."))
                                        : QStringLiteral("Failed to change microphone mute."));
            });
            inForm->addRow(QStringLiteral("Mic Mute:"), micMuteChk);

            auto* testMicBtn = new QPushButton(QStringLiteral("Test Microphone (3s)"));
            testMicBtn->setAccessibleName(QStringLiteral("Record and play back a 3-second microphone test"));
            auto* testMicLbl = new QLabel(QStringLiteral("Temporary test clip is deleted automatically after playback."));
            testMicLbl->setWordWrap(true);
            connect(testMicBtn, &QPushButton::clicked, this, [this, testMicBtn, testMicLbl]() {
                const QString arec = QStandardPaths::findExecutable(QStringLiteral("arecord"));
                const QString aplay = QStandardPaths::findExecutable(QStringLiteral("aplay"));
                if (arec.isEmpty()) {
                    testMicLbl->setText(QStringLiteral("Recording tool (arecord / alsa-utils) is not installed."));
                    return;
                }
                testMicBtn->setEnabled(false);
                testMicLbl->setText(QStringLiteral("Recording 3-second test clip..."));
                QApplication::processEvents();
                QTemporaryDir tmpDir;
                if (!tmpDir.isValid()) {
                    testMicLbl->setText(QStringLiteral("Unable to create temporary directory for microphone test."));
                    testMicBtn->setEnabled(true);
                    return;
                }
                const QString wavPath = tmpDir.filePath(QStringLiteral("mic-test.wav"));
                QProcess rec;
                rec.start(arec, {QStringLiteral("-q"), QStringLiteral("-d"), QStringLiteral("3"),
                                 QStringLiteral("-f"), QStringLiteral("S16_LE"), QStringLiteral("-r"),
                                 QStringLiteral("16000"), QStringLiteral("-c"), QStringLiteral("1"), wavPath});
                const bool finished = rec.waitForFinished(8000);
                QFile f(wavPath);
                if (!finished || rec.exitCode() != 0 || !f.open(QIODevice::ReadOnly) || f.size() <= 44) {
                    testMicLbl->setText(QStringLiteral("Microphone capture failed (check device mute, profile, and permissions)."));
                    testMicBtn->setEnabled(true);
                    return;
                }
                const QByteArray pcm = f.readAll().mid(44);
                f.close();
                int peak = 0;
                const auto* samples = reinterpret_cast<const qint16*>(pcm.constData());
                const int nSamp = static_cast<int>(pcm.size() / 2);
                for (int i = 0; i < nSamp; ++i) {
                    const int v = std::abs(static_cast<int>(samples[i]));
                    if (v > peak) peak = v;
                }
                const int peakPct = (peak * 100) / 32767;
                if (!aplay.isEmpty()) {
                    QProcess play;
                    play.start(aplay, {QStringLiteral("-q"), wavPath});
                    (void)play.waitForFinished(6000);
                }
                testMicLbl->setText(QStringLiteral("Captured %1 bytes • peak level %2% (temp clip deleted).")
                    .arg(pcm.size()).arg(peakPct));
                m_statusMsg->setText(QStringLiteral("Microphone test complete (peak %1%).").arg(peakPct));
                testMicBtn->setEnabled(true);
            });
            auto* testRow = new QHBoxLayout;
            testRow->setSpacing(12);
            testRow->addWidget(testMicBtn, 0);
            testRow->addWidget(testMicLbl, 1);
            auto* testWrap = new QWidget;
            testWrap->setLayout(testRow);
            inForm->addRow(QStringLiteral("Capture Test:"), testWrap);
        } else {
            inForm->addRow(QStringLiteral("Microphone:"), new QLabel(QStringLiteral("No physical microphone input device detected.")));
        }
        body->addStretch();
        return page;
    }

    QWidget* buildNetworkPage() {
        QVBoxLayout* body = nullptr;
        QWidget* page = makePageShell(QStringLiteral("Real NetworkManager status, Wi-Fi radio controls, Ethernet devices, and saved connections."), body);

        QFormLayout* form = nullptr;
        body->addWidget(makeCard(QStringLiteral("Network Status & Radios"), QString(), form));
        auto* connLbl = new QLabel;
        auto* detailsLbl = new QLabel;
        detailsLbl->setWordWrap(true);
        detailsLbl->setMinimumWidth(360);
        detailsLbl->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Minimum);
        auto* msgLbl = new QLabel;
        msgLbl->setWordWrap(true);
        msgLbl->setMinimumWidth(360);
        auto* wifiBtn = new QPushButton;
        auto* airBtn = new QPushButton;
        const bool isLight = (m_cfg.appearance().themeMode == giri::shell::ThemeMode::Light);
        const QString listCss = isLight
            ? QStringLiteral("QListWidget { background: #FFFFFF; color: #0F172A; border: 1px solid #CBD5E1; border-radius: 8px; padding: 4px; } QListWidget::item { padding: 6px 8px; border-radius: 6px; } QListWidget::item:selected { background: #2563EB; color: #FFFFFF; }")
            : QStringLiteral("QListWidget { background: #080D1A; color: #F1F5F9; border: 1px solid #1E293B; border-radius: 8px; padding: 4px; } QListWidget::item { padding: 6px 8px; border-radius: 6px; } QListWidget::item:selected { background: #2563EB; color: #FFFFFF; }");
        auto* devList = new QListWidget;
        devList->setMinimumHeight(140);
        devList->setStyleSheet(listCss);
        auto* savedList = new QListWidget;
        savedList->setMinimumHeight(120);
        savedList->setStyleSheet(listCss);

        auto refreshNet = [connLbl, detailsLbl, wifiBtn, airBtn, devList, savedList]() {
            giri_sys_network_t net{};
            devList->clear();
            savedList->clear();
            if (giri_sys_query_network(&net) != GIRI_SYS_OK || !net.available) {
                connLbl->setText(QStringLiteral("NetworkManager unavailable in this environment."));
                detailsLbl->setText(QStringLiteral("Start NetworkManager to manage Wi-Fi and Ethernet."));
                wifiBtn->setEnabled(false);
                wifiBtn->setText(QStringLiteral("Wi-Fi Unavailable"));
                airBtn->setEnabled(false);
                airBtn->setText(QStringLiteral("Airplane Mode Unavailable"));
                return;
            }
            connLbl->setText(net.connected ? QStringLiteral("Connected")
                : (net.connecting ? QStringLiteral("Connecting...") : QStringLiteral("Disconnected")));
            const QString typeStr = (net.type == GIRI_NET_WIFI) ? QStringLiteral("Wi-Fi")
                : (net.type == GIRI_NET_ETHERNET ? QStringLiteral("Ethernet") : QStringLiteral("Network"));
            detailsLbl->setText(QStringLiteral("Type: %1  •  IP: %2%3")
                .arg(typeStr, net.ip_addr[0] ? QString::fromUtf8(net.ip_addr) : QStringLiteral("N/A"),
                     net.ssid[0] ? QStringLiteral("  •  SSID: %1 (%2%)").arg(QString::fromUtf8(net.ssid)).arg(net.signal_pct) : QString()));
            wifiBtn->setEnabled(net.wifi_hw_enabled);
            wifiBtn->setText(!net.wifi_hw_enabled ? QStringLiteral("No Wi-Fi Hardware")
                : (net.wifi_enabled ? QStringLiteral("Disable Wi-Fi") : QStringLiteral("Enable Wi-Fi")));
            wifiBtn->setProperty("nextState", !net.wifi_enabled);
            airBtn->setEnabled(true);
            airBtn->setText(net.airplane_mode ? QStringLiteral("Turn Airplane Mode Off") : QStringLiteral("Turn Airplane Mode On"));
            airBtn->setProperty("nextState", !net.airplane_mode);

            giri_sys_net_device_t devs[16]{};
            size_t dcnt = 0;
            if (giri_sys_list_net_devices(devs, 16U, &dcnt) == GIRI_SYS_OK) {
                for (size_t i = 0; i < dcnt; ++i) {
                    const QString t = (devs[i].type == GIRI_NET_WIFI) ? QStringLiteral("Wi-Fi") : QStringLiteral("Ethernet");
                    devList->addItem(QStringLiteral("%1 (%2) — %3%4")
                        .arg(t, QString::fromUtf8(devs[i].iface),
                             devs[i].connected ? QStringLiteral("Connected") : QStringLiteral("Disconnected"),
                             devs[i].ip_addr[0] ? QStringLiteral(" • %1").arg(QString::fromUtf8(devs[i].ip_addr)) : QString()));
                }
            }
            giri_sys_saved_conn_t sc[32]{};
            size_t scnt = 0;
            if (giri_sys_list_saved_connections(sc, 32U, &scnt) == GIRI_SYS_OK) {
                for (size_t i = 0; i < scnt; ++i) {
                    auto* it = new QListWidgetItem(QStringLiteral("%1 (%2)")
                        .arg(QString::fromUtf8(sc[i].name), QString::fromUtf8(sc[i].type)));
                    it->setData(Qt::UserRole, QString::fromUtf8(sc[i].conn_path));
                    savedList->addItem(it);
                }
            }
        };
        connect(wifiBtn, &QPushButton::clicked, this, [wifiBtn, msgLbl, refreshNet]() {
            char err[256] = {0};
            const bool next = wifiBtn->property("nextState").toBool();
            const auto rc = giri_sys_set_wifi_enabled(next, err, sizeof(err));
            msgLbl->setText(rc == GIRI_SYS_OK ? (next ? QStringLiteral("Wi-Fi enabled.") : QStringLiteral("Wi-Fi disabled.")) : QString::fromUtf8(err));
            refreshNet();
        });
        connect(airBtn, &QPushButton::clicked, this, [airBtn, msgLbl, refreshNet]() {
            char err[256] = {0};
            const bool next = airBtn->property("nextState").toBool();
            const auto rc = giri_sys_set_airplane_mode(next, err, sizeof(err));
            msgLbl->setText(rc == GIRI_SYS_OK ? (next ? QStringLiteral("Airplane Mode enabled.") : QStringLiteral("Airplane Mode disabled.")) : QString::fromUtf8(err));
            refreshNet();
        });
        form->addRow(QStringLiteral("Connectivity:"), connLbl);
        form->addRow(QStringLiteral("Details:"), detailsLbl);
        auto* btnRow = new QHBoxLayout;
        btnRow->addWidget(wifiBtn);
        btnRow->addWidget(airBtn);
        auto* btnRowWrap = new QWidget;
        btnRowWrap->setLayout(btnRow);
        form->addRow(QStringLiteral("Radios:"), btnRowWrap);
        form->addRow(QStringLiteral("Status:"), msgLbl);

        QFormLayout* devForm = nullptr;
        body->addWidget(makeCard(QStringLiteral("Devices"), QStringLiteral("Active Ethernet and Wi-Fi adapters reported by NetworkManager."), devForm));
        devForm->addRow(devList);

        QFormLayout* savedForm = nullptr;
        body->addWidget(makeCard(QStringLiteral("Saved Connections"), QStringLiteral("Manage saved profiles or launch Advanced Connections for VPN/802.1X."), savedForm));
        savedForm->addRow(savedList);
        auto* forgetBtn = new QPushButton(QStringLiteral("Forget Selected"));
        connect(forgetBtn, &QPushButton::clicked, this, [savedList, msgLbl, refreshNet]() {
            auto* cur = savedList->currentItem();
            if (!cur) return;
            const QString cp = cur->data(Qt::UserRole).toString();
            char err[256] = {0};
            const auto rc = giri_sys_delete_connection(cp.toUtf8().constData(), err, sizeof(err));
            msgLbl->setText(rc == GIRI_SYS_OK ? QStringLiteral("Saved connection removed.") : QString::fromUtf8(err));
            refreshNet();
        });
        const QString nmBin = findFirstExecutable({QStringLiteral("nm-connection-editor")});
        auto* nmBtn = new QPushButton(nmBin.isEmpty() ? QStringLiteral("Advanced Connections (Not Installed)") : QStringLiteral("Advanced Connections..."));
        nmBtn->setEnabled(!nmBin.isEmpty());
        connect(nmBtn, &QPushButton::clicked, this, [nmBin]() { (void)QProcess::startDetached(nmBin, {}); });
        auto* actRow = new QHBoxLayout;
        actRow->addWidget(forgetBtn);
        actRow->addWidget(nmBtn);
        auto* actWrap = new QWidget;
        actWrap->setLayout(actRow);
        savedForm->addRow(actWrap);

        refreshNet();
        body->addStretch();
        return page;
    }

    QWidget* buildBluetoothPage() {
        QVBoxLayout* body = nullptr;
        QWidget* page = makePageShell(QStringLiteral("Live BlueZ Bluetooth adapter, discovery, pairing, and device controls."), body);

        QFormLayout* form = nullptr;
        body->addWidget(makeCard(QStringLiteral("Bluetooth Adapter"), QString(), form));
        auto* statusLbl = new QLabel;
        auto* pwrBtn = new QPushButton;
        auto* scanBtn = new QPushButton(QStringLiteral("Start Discovery"));
        auto* devList = new QListWidget;
        devList->setObjectName(QStringLiteral("Card"));
        devList->setMinimumHeight(160);
        devList->setAccessibleName(QStringLiteral("Bluetooth devices"));
        auto* msgLbl = new QLabel;
        msgLbl->setWordWrap(true);

        auto refreshBt = [statusLbl, pwrBtn, scanBtn, devList]() {
            devList->clear();
            giri_sys_bluetooth_t bt{};
            if (giri_sys_query_bluetooth(&bt) != GIRI_SYS_OK || !bt.available) {
                statusLbl->setText(QStringLiteral("No Bluetooth adapter or BlueZ service available."));
                pwrBtn->setEnabled(false);
                pwrBtn->setText(QStringLiteral("Bluetooth Unavailable"));
                scanBtn->setEnabled(false);
                return;
            }
            statusLbl->setText(bt.powered ? QStringLiteral("Enabled (%1 connected)").arg(bt.connected_count) : QStringLiteral("Disabled"));
            pwrBtn->setEnabled(true);
            pwrBtn->setText(bt.powered ? QStringLiteral("Turn Bluetooth Off") : QStringLiteral("Turn Bluetooth On"));
            pwrBtn->setProperty("nextPwr", !bt.powered);
            scanBtn->setEnabled(bt.powered);
            giri_sys_bt_device_t devs[32]{};
            size_t cnt = 0;
            if (giri_sys_list_bt_devices(devs, 32U, &cnt) == GIRI_SYS_OK) {
                for (size_t i = 0; i < cnt; ++i) {
                    const QString tag = devs[i].connected ? QStringLiteral("Connected")
                        : (devs[i].paired ? QStringLiteral("Paired") : QStringLiteral("Available"));
                    auto* it = new QListWidgetItem(QStringLiteral("%1 (%2) — %3")
                        .arg(QString::fromUtf8(devs[i].name), QString::fromUtf8(devs[i].address), tag));
                    it->setData(Qt::UserRole, QString::fromUtf8(devs[i].obj_path));
                    devList->addItem(it);
                }
            }
        };
        connect(pwrBtn, &QPushButton::clicked, this, [pwrBtn, msgLbl, refreshBt]() {
            char err[256] = {0};
            const bool next = pwrBtn->property("nextPwr").toBool();
            const auto rc = giri_sys_set_bt_powered(next, err, sizeof(err));
            msgLbl->setText(rc == GIRI_SYS_OK ? (next ? QStringLiteral("Bluetooth enabled.") : QStringLiteral("Bluetooth disabled.")) : QString::fromUtf8(err));
            refreshBt();
        });
        connect(scanBtn, &QPushButton::clicked, this, [msgLbl, refreshBt]() {
            char err[256] = {0};
            const auto rc = giri_sys_bt_start_scan(true, err, sizeof(err));
            msgLbl->setText(rc == GIRI_SYS_OK ? QStringLiteral("Bluetooth discovery started.") : QString::fromUtf8(err));
            refreshBt();
        });
        form->addRow(QStringLiteral("Status:"), statusLbl);
        auto* btBtns = new QHBoxLayout;
        btBtns->addWidget(pwrBtn);
        btBtns->addWidget(scanBtn);
        auto* btWrap = new QWidget;
        btWrap->setLayout(btBtns);
        form->addRow(QStringLiteral("Controls:"), btWrap);
        form->addRow(QStringLiteral("Feedback:"), msgLbl);

        QFormLayout* devForm = nullptr;
        body->addWidget(makeCard(QStringLiteral("Devices"), QStringLiteral("Select a device to pair, connect, disconnect, or remove."), devForm));
        devForm->addRow(devList);
        auto* actRow = new QHBoxLayout;
        for (const auto& [label, act] : std::vector<std::pair<QString, QString>>{
                 {QStringLiteral("Pair"), QStringLiteral("pair")},
                 {QStringLiteral("Connect"), QStringLiteral("connect")},
                 {QStringLiteral("Disconnect"), QStringLiteral("disconnect")},
                 {QStringLiteral("Remove"), QStringLiteral("remove")}}) {
            auto* b = new QPushButton(label);
            b->setAccessibleName(label + QStringLiteral(" Bluetooth device"));
            connect(b, &QPushButton::clicked, this, [devList, msgLbl, refreshBt, act]() {
                auto* cur = devList->currentItem();
                if (!cur) return;
                char err[256] = {0};
                const auto rc = giri_sys_bt_device_action(cur->data(Qt::UserRole).toString().toUtf8().constData(), act.toUtf8().constData(), err, sizeof(err));
                msgLbl->setText(rc == GIRI_SYS_OK ? QStringLiteral("Bluetooth '%1' succeeded.").arg(act) : QString::fromUtf8(err));
                refreshBt();
            });
            actRow->addWidget(b);
        }
        auto* actWrap = new QWidget;
        actWrap->setLayout(actRow);
        devForm->addRow(actWrap);
        refreshBt();
        body->addStretch();
        return page;
    }

    QWidget* buildNotificationsPage() {
        QVBoxLayout* body = nullptr;
        QWidget* page = makePageShell(QStringLiteral("Per-user notification preference, live Do Not Disturb, and Dunst daemon control."), body);

        QFormLayout* form = nullptr;
        body->addWidget(makeCard(QStringLiteral("Notification Delivery"), QString(), form));
        m_notifChk = new QCheckBox(QStringLiteral("Enable desktop notifications"));
        m_notifChk->setAccessibleName(QStringLiteral("Enable desktop notifications"));
        auto* dndBtn = new QPushButton(QStringLiteral("Toggle Do Not Disturb"));
        auto* clrBtn = new QPushButton(QStringLiteral("Clear History"));
        auto* daemonLbl = new QLabel(queryDunstStatus());
        connect(dndBtn, &QPushButton::clicked, this, [daemonLbl]() {
            const QString dunstctl = findFirstExecutable({QStringLiteral("dunstctl")});
            if (!dunstctl.isEmpty()) {
                QProcess::execute(dunstctl, {QStringLiteral("set-paused"), QStringLiteral("toggle")});
            }
            daemonLbl->setText(queryDunstStatus());
        });
        connect(clrBtn, &QPushButton::clicked, this, [this]() {
            const QString dunstctl = findFirstExecutable({QStringLiteral("dunstctl")});
            if (!dunstctl.isEmpty()) {
                QProcess::execute(dunstctl, {QStringLiteral("history-clear")});
                m_statusMsg->setText(QStringLiteral("Notification history cleared."));
            }
        });
        form->addRow(QStringLiteral("Notifications:"), m_notifChk);
        form->addRow(QStringLiteral("Daemon Status:"), daemonLbl);
        auto* nBtns = new QHBoxLayout;
        nBtns->addWidget(dndBtn);
        nBtns->addWidget(clrBtn);
        auto* nWrap = new QWidget;
        nWrap->setLayout(nBtns);
        form->addRow(QStringLiteral("Quick Actions:"), nWrap);
        body->addStretch();
        return page;
    }

    QWidget* buildPowerPage() {
        QVBoxLayout* body = nullptr;
        QWidget* page = makePageShell(QStringLiteral("Live battery, backlight, logind power actions, and screen lock timeout."), body);

        QFormLayout* form = nullptr;
        body->addWidget(makeCard(QStringLiteral("Power & Idle Lock"), QString(), form));
        giri_sys_battery_t bat{};
        if (giri_sys_query_battery(nullptr, &bat) == GIRI_SYS_OK && bat.available && bat.present) {
            form->addRow(QStringLiteral("Battery:"), new QLabel(QStringLiteral("%1%  (%2)")
                .arg(bat.percent).arg(QString::fromUtf8(bat.status[0] ? bat.status : (bat.charging ? "Charging" : "Discharging")))));
        } else {
            form->addRow(QStringLiteral("Battery:"), new QLabel(QStringLiteral("No battery detected (AC / desktop power).")));
        }
        giri_sys_backlight_t bl{};
        if (giri_sys_query_backlight(nullptr, &bl) == GIRI_SYS_OK && bl.available) {
            form->addRow(QStringLiteral("Panel Backlight:"), new QLabel(QStringLiteral("%1%").arg(bl.percent)));
        } else {
            form->addRow(QStringLiteral("Panel Backlight:"), new QLabel(QStringLiteral("Hardware backlight unavailable (use Display software brightness).")));
        }
        giri_sys_power_caps_t caps{};
        if (giri_sys_query_power_caps(&caps) == GIRI_SYS_OK && caps.available) {
            form->addRow(QStringLiteral("Capabilities:"), new QLabel(QStringLiteral("Suspend: %1 • Reboot: %2 • PowerOff: %3")
                .arg(caps.can_suspend ? "Yes" : "No", caps.can_reboot ? "Yes" : "No", caps.can_poweroff ? "Yes" : "No")));
            auto* susBtn = new QPushButton(QStringLiteral("Suspend Now"));
            susBtn->setEnabled(caps.can_suspend);
            connect(susBtn, &QPushButton::clicked, this, [this]() {
                char err[256] = {0};
                if (giri_sys_power_action("suspend", err, sizeof(err)) != GIRI_SYS_OK) {
                    m_statusMsg->setText(QString::fromUtf8(err));
                }
            });
            form->addRow(QStringLiteral("Sleep:"), susBtn);
        }
        m_lockTimeoutBox = new QComboBox;
        m_lockTimeoutBox->setAccessibleName(QStringLiteral("Idle lock timeout in seconds"));
        m_lockTimeoutBox->addItems({QStringLiteral("0"), QStringLiteral("300"), QStringLiteral("600"), QStringLiteral("900"), QStringLiteral("1800")});
        form->addRow(QStringLiteral("Idle Lock Timeout (s):"), m_lockTimeoutBox);
        body->addStretch();
        return page;
    }

    QWidget* buildUsersPage() {
        QVBoxLayout* body = nullptr;
        QWidget* page = makePageShell(QStringLiteral("Manage display name, Linux username, profile picture, password, and automatic login."), body);

        QFormLayout* form = nullptr;
        body->addWidget(makeCard(QStringLiteral("Local Accounts"),
            QStringLiteral("Administrative changes authenticate via Polkit (/usr/bin/giri-account-helper)."), form));
        const QString currentAutoUser = readConfiguredAutologinUser();
        auto* statusLbl = new QLabel(QStringLiteral("Ready."));
        statusLbl->setObjectName(QStringLiteral("Muted"));
        statusLbl->setWordWrap(true);

        giri_accounts_list_t list{};
        if (giri_accounts_discover(nullptr, &list) == GIRI_ACCOUNTS_OK && list.count > 0) {
            for (std::size_t i = 0; i < list.count; ++i) {
                const auto& u = list.entries[i];
                const QString uName = QString::fromUtf8(u.username);
                const QString dName = QString::fromUtf8(u.display_name).trimmed().isEmpty()
                    ? uName : QString::fromUtf8(u.display_name);
                const QString avPath = QString::fromUtf8(u.avatar_path);
                const bool isAuto = (!currentAutoUser.isEmpty() && currentAutoUser == uName);

                auto* rowWrap = new QWidget;
                auto* h = new QHBoxLayout(rowWrap);
                h->setContentsMargins(0, 4, 0, 4);
                h->setSpacing(12);
                auto* avLbl = new QLabel;
                avLbl->setFixedSize(52, 52);
                avLbl->setPixmap(renderAccountAvatar(avPath, dName.left(1), 52));
                h->addWidget(avLbl);

                auto* info = new QVBoxLayout;
                info->setSpacing(2);
                auto* titleLbl = new QLabel(QStringLiteral("%1  (@%2)").arg(dName, uName));
                titleLbl->setStyleSheet(QStringLiteral("font-weight: 700;"));
                const QString meta = QStringLiteral("UID %1  •  %2%3%4")
                    .arg(u.uid)
                    .arg(QString::fromUtf8(u.shell))
                    .arg(u.is_current ? QStringLiteral("  •  current session") : QString())
                    .arg(isAuto ? QStringLiteral("  •  autologin enabled") : QString());
                auto* metaLbl = new QLabel(meta);
                metaLbl->setObjectName(QStringLiteral("Muted"));
                info->addWidget(titleLbl);
                info->addWidget(metaLbl);

                auto* btnRow = new QHBoxLayout;
                btnRow->setSpacing(6);
                auto* nameBtn = new QPushButton(QStringLiteral("Display Name..."));
                connect(nameBtn, &QPushButton::clicked, this, [this, uName, dName, titleLbl, statusLbl]() {
                    bool ok = false;
                    const QString next = QInputDialog::getText(this, QStringLiteral("Change Display Name"),
                        QStringLiteral("Display name for @%1 (does not change Linux login username):").arg(uName),
                        QLineEdit::Normal, dName, &ok).trimmed();
                    if (!ok || next.isEmpty() || next == dName) return;
                    QString msg;
                    if (runAccountHelper({QStringLiteral("set-display-name"), uName, next}, msg)) {
                        titleLbl->setText(QStringLiteral("%1  (@%2)").arg(next, uName));
                        statusLbl->setText(QStringLiteral("Updated display name for @%1.").arg(uName));
                    } else {
                        statusLbl->setText(msg);
                    }
                });

                auto* renameBtn = new QPushButton(QStringLiteral("Linux Username..."));
                connect(renameBtn, &QPushButton::clicked, this, [this, uName, statusLbl]() {
                    const auto ans = QMessageBox::warning(this, QStringLiteral("Change Linux Login Username"),
                        QStringLiteral("Renaming @%1 changes the system login name, moves /home/%1, and preserves UID/ownership/groups.\n\n"
                                       "For safety, the account must NOT have an active session (sign out and use another administrator account). Continue?").arg(uName),
                        QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel);
                    if (ans != QMessageBox::Yes) return;
                    bool ok = false;
                    const QString nextU = QInputDialog::getText(this, QStringLiteral("New Linux Username"),
                        QStringLiteral("Enter new Linux username for @%1:").arg(uName),
                        QLineEdit::Normal, uName, &ok).trimmed();
                    if (!ok || nextU.isEmpty() || nextU == uName) return;
                    QString msg;
                    if (runAccountHelper({QStringLiteral("rename-user"), uName, nextU}, msg)) {
                        statusLbl->setText(QStringLiteral("Renamed @%1 to @%2. Reopen Settings to refresh list.").arg(uName, nextU));
                    } else {
                        statusLbl->setText(msg);
                    }
                });

                auto* picBtn = new QPushButton(QStringLiteral("Picture..."));
                connect(picBtn, &QPushButton::clicked, this, [this, uName, dName, avLbl, statusLbl]() {
                    const QString file = QFileDialog::getOpenFileName(this, QStringLiteral("Choose Profile Picture"),
                        QDir::homePath(), QStringLiteral("Images (*.png *.jpg *.jpeg)"));
                    if (file.isEmpty()) return;
                    QImage cropped;
                    if (!pickAndCropAvatar(this, file, cropped)) return;
                    QTemporaryFile tmp(QDir::tempPath() + QStringLiteral("/giri-avatar-XXXXXX.png"));
                    tmp.setAutoRemove(true);
                    if (!tmp.open() || !cropped.save(&tmp, "PNG")) {
                        statusLbl->setText(QStringLiteral("Failed to write temporary cropped PNG."));
                        return;
                    }
                    tmp.flush();
                    QString msg;
                    if (runAccountHelper({QStringLiteral("set-avatar"), uName, tmp.fileName()}, msg)) {
                        avLbl->setPixmap(renderAccountAvatar(tmp.fileName(), dName.left(1), 52));
                        statusLbl->setText(QStringLiteral("Updated profile picture for @%1 (greeter, lock screen, switcher).").arg(uName));
                    } else {
                        statusLbl->setText(msg);
                    }
                });

                auto* clrPicBtn = new QPushButton(QStringLiteral("Default Pic"));
                connect(clrPicBtn, &QPushButton::clicked, this, [uName, dName, avLbl, statusLbl]() {
                    QString msg;
                    if (runAccountHelper({QStringLiteral("clear-avatar"), uName}, msg)) {
                        avLbl->setPixmap(renderAccountAvatar({}, dName.left(1), 52));
                        statusLbl->setText(QStringLiteral("Restored default avatar for @%1.").arg(uName));
                    } else {
                        statusLbl->setText(msg);
                    }
                });

                auto* autoBtn = new QPushButton(isAuto ? QStringLiteral("Disable Autologin") : QStringLiteral("Enable Autologin"));
                autoBtn->setProperty("giriAutoOn", isAuto);
                connect(autoBtn, &QPushButton::clicked, this, [this, uName, autoBtn, statusLbl]() {
                    const bool curAuto = autoBtn->property("giriAutoOn").toBool();
                    if (!curAuto) {
                        const auto warn = QMessageBox::warning(this, QStringLiteral("Enable Automatic Login?"),
                            QStringLiteral("Automatic login signs into @%1 WITHOUT asking for a password when this computer turns on.\n\n"
                                           "Anyone with physical access can use this account immediately. Enable automatic login?").arg(uName),
                            QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel);
                        if (warn != QMessageBox::Yes) return;
                    }
                    QString msg;
                    if (runAccountHelper({QStringLiteral("set-autologin"), curAuto ? QStringLiteral("__off__") : uName}, msg)) {
                        const bool nextAuto = !curAuto;
                        autoBtn->setProperty("giriAutoOn", nextAuto);
                        autoBtn->setText(nextAuto ? QStringLiteral("Disable Autologin") : QStringLiteral("Enable Autologin"));
                        statusLbl->setText(nextAuto
                            ? QStringLiteral("Automatic login enabled for @%1.").arg(uName)
                            : QStringLiteral("Automatic login disabled. Password required at next boot."));
                    } else {
                        statusLbl->setText(msg);
                    }
                });

                auto* btnRow2 = new QHBoxLayout;
                btnRow2->setSpacing(6);
                btnRow->addWidget(nameBtn);
                btnRow->addWidget(renameBtn);
                btnRow->addStretch();
                btnRow2->addWidget(picBtn);
                btnRow2->addWidget(clrPicBtn);
                btnRow2->addWidget(autoBtn);
                btnRow2->addStretch();
                info->addLayout(btnRow);
                info->addLayout(btnRow2);
                h->addLayout(info, 1);
                form->addRow(rowWrap);
            }
        } else {
            form->addRow(QStringLiteral("Accounts:"), new QLabel(QStringLiteral("Unable to enumerate local interactive users.")));
        }

        const QString swBin = findFirstExecutable({QStringLiteral("giri-account-switcher-native")});
        auto* switchBtn = new QPushButton(swBin.isEmpty() ? QStringLiteral("Account Switcher (Unavailable)") : QStringLiteral("Open Account Switcher"));
        switchBtn->setMinimumHeight(32);
        switchBtn->setEnabled(!swBin.isEmpty());
        connect(switchBtn, &QPushButton::clicked, this, [swBin]() { (void)QProcess::startDetached(swBin, {}); });

        const QString curUser = !qEnvironmentVariable("USER").isEmpty()
            ? qEnvironmentVariable("USER")
            : QDir::home().dirName();
        const QString initPwMarker = QStringLiteral("/var/lib/giri/initial-password-unset-") + curUser;
        const bool initialPwUnset = !curUser.isEmpty() && QFileInfo::exists(initPwMarker);
        const QString termBin = findFirstExecutable({QStringLiteral("kitty"), QStringLiteral("xfce4-terminal"), QStringLiteral("xterm")});
        auto* passwdBtn = new QPushButton(initialPwUnset
            ? QStringLiteral("Set Initial Password...")
            : (termBin.isEmpty() ? QStringLiteral("Change Password (No Terminal)") : QStringLiteral("Change Password (PAM Terminal)")));
        passwdBtn->setMinimumHeight(32);
        passwdBtn->setEnabled(initialPwUnset || !termBin.isEmpty());
        auto* noteLbl = new QLabel(initialPwUnset
            ? QStringLiteral("No password is set yet (passwordless local setup). Set one now to unlock Screen Lock, sudo, updates, and account changes.")
            : QStringLiteral("Password changes run interactively via PAM (current password required; never logged)."));
        noteLbl->setWordWrap(true);
        noteLbl->setMinimumHeight(52);
        connect(passwdBtn, &QPushButton::clicked, this, [this, termBin, initPwMarker, passwdBtn, noteLbl, statusLbl]() {
            if (!QFileInfo::exists(initPwMarker)) {
                if (!termBin.isEmpty()) {
                    (void)QProcess::startDetached(termBin, {QStringLiteral("-e"), QStringLiteral("passwd")});
                }
                return;
            }
            const QString pkexec = QStandardPaths::findExecutable(QStringLiteral("pkexec"));
            const QString helper = QStringLiteral("/usr/bin/giri-set-initial-password");
            if (pkexec.isEmpty() || !QFileInfo::exists(helper)) {
                statusLbl->setText(QStringLiteral("Initial password helper is unavailable."));
                return;
            }
            QDialog dlg(this);
            dlg.setWindowTitle(QStringLiteral("Set Initial Password"));
            dlg.setMinimumWidth(380);
            auto* lay = new QVBoxLayout(&dlg);
            auto* intro = new QLabel(QStringLiteral("Create a password for your local account (8–256 characters, no ':'). Sent securely over stdin and never logged."), &dlg);
            intro->setWordWrap(true);
            lay->addWidget(intro);
            auto* pw1 = new QLineEdit(&dlg);
            pw1->setEchoMode(QLineEdit::Password);
            pw1->setPlaceholderText(QStringLiteral("New password"));
            auto* pw2 = new QLineEdit(&dlg);
            pw2->setEchoMode(QLineEdit::Password);
            pw2->setPlaceholderText(QStringLiteral("Confirm new password"));
            auto* err = new QLabel(&dlg);
            err->setStyleSheet(QStringLiteral("color:#fca5a5;"));
            err->setWordWrap(true);
            lay->addWidget(pw1);
            lay->addWidget(pw2);
            lay->addWidget(err);
            auto* bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
            bb->button(QDialogButtonBox::Ok)->setText(QStringLiteral("Set Password"));
            lay->addWidget(bb);
            connect(bb, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
            connect(bb, &QDialogButtonBox::accepted, &dlg, [&]() {
                QByteArray a = pw1->text().toUtf8();
                QByteArray b = pw2->text().toUtf8();
                if (a.size() < 8 || a.size() > 256 || a.contains(':') || a.contains('\n') || a.contains('\0')) {
                    a.fill('\0'); b.fill('\0');
                    err->setText(QStringLiteral("Password must be 8–256 characters and cannot contain ':' or newlines."));
                    return;
                }
                if (a != b) {
                    a.fill('\0'); b.fill('\0');
                    err->setText(QStringLiteral("Passwords do not match."));
                    return;
                }
                QProcess proc;
                proc.start(pkexec, {helper});
                if (!proc.waitForStarted(5000)) {
                    a.fill('\0'); b.fill('\0');
                    err->setText(QStringLiteral("Failed to launch pkexec helper."));
                    return;
                }
                a.append('\n');
                const qint64 written = proc.write(a);
                const bool flushed = (written == a.size()) && proc.waitForBytesWritten(5000);
                proc.closeWriteChannel();
                a.fill('\0');
                b.fill('\0');
                pw1->clear();
                pw2->clear();
                if (!flushed) {
                    proc.kill();
                    (void)proc.waitForFinished(500);
                    err->setText(QStringLiteral("Failed to transmit password to pkexec helper."));
                    return;
                }
                if (!proc.waitForFinished(30000) || proc.exitCode() != 0) {
                    const QString eMsg = QString::fromUtf8(proc.readAllStandardError()).trimmed();
                    err->setText(eMsg.isEmpty() ? QStringLiteral("Failed to set initial password.") : eMsg);
                    return;
                }
                dlg.accept();
            });
            if (dlg.exec() == QDialog::Accepted) {
                passwdBtn->setText(termBin.isEmpty() ? QStringLiteral("Change Password (No Terminal)") : QStringLiteral("Change Password (PAM Terminal)"));
                passwdBtn->setEnabled(!termBin.isEmpty());
                noteLbl->setText(QStringLiteral("Password changes run interactively via PAM (current password required; never logged)."));
                statusLbl->setText(QStringLiteral("Initial password set. Screen Lock, sudo, updates, and account controls are now enabled."));
            }
        });
        form->addRow(QStringLiteral("Switch User:"), switchBtn);
        form->addRow(QStringLiteral("Password:"), passwdBtn);
        form->addRow(QStringLiteral("Note:"), noteLbl);
        form->addRow(QStringLiteral("Status:"), statusLbl);
        body->addStretch();
        return page;
    }

    QWidget* buildSecurityPage() {
        QVBoxLayout* body = nullptr;
        QWidget* page = makePageShell(QStringLiteral("Live security posture audit of sudo, LightDM autologin, and updates."), body);

        QFormLayout* form = nullptr;
        body->addWidget(makeCard(QStringLiteral("Session & Package Security"), QString(), form));
        const bool liveSudo = QFileInfo::exists(QStringLiteral("/etc/sudoers.d/giri-live")) ||
                              QFileInfo::exists(QStringLiteral("/etc/sudoers.d/live"));
        const bool autoLogin = fileContainsText(QStringLiteral("/etc/lightdm/lightdm.conf.d/01-giri-defaults.conf"), QStringLiteral("autologin-user="));
        const QString secUser = !qEnvironmentVariable("USER").isEmpty()
            ? qEnvironmentVariable("USER")
            : QDir::home().dirName();
        const bool pwUnset = !secUser.isEmpty() && QFileInfo::exists(QStringLiteral("/var/lib/giri/initial-password-unset-") + secUser);
        form->addRow(QStringLiteral("Live NOPASSWD Sudo:"), new QLabel(liveSudo ? QStringLiteral("PRESENT (live session only — stripped by installer)") : QStringLiteral("Absent (clean)")));
        form->addRow(QStringLiteral("LightDM Autologin:"), new QLabel(!autoLogin
            ? QStringLiteral("Disabled (password required)")
            : (liveSudo
                ? QStringLiteral("ENABLED (live session only — stripped by installer)")
                : (pwUnset
                    ? QStringLiteral("ENABLED (passwordless local setup — set password in Users & Accounts)")
                    : QStringLiteral("ENABLED (local automatic login)")))));

        girishell::FirstBootConfig fb;
        const char* home = std::getenv("HOME");
        if (home) {
            (void)girishell::FirstBootModel::loadFromFile(std::string(home) + "/.config/giri/user-setup.json", fb);
        }
        form->addRow(QStringLiteral("Usage Telemetry:"), new QLabel(fb.privacyTelemetry ? QStringLiteral("Opted in") : QStringLiteral("Disabled (default)")));
        giri_sys_privacy_activity_t priv{};
        (void)giri_sys_query_privacy_activity(&priv);
        form->addRow(QStringLiteral("Microphone Capture:"), new QLabel(priv.mic_in_use
            ? QStringLiteral("ACTIVE (%1)").arg(QString::fromUtf8(priv.mic_proc[0] ? priv.mic_proc : "process"))
            : QStringLiteral("Idle")));
        form->addRow(QStringLiteral("Camera Capture:"), new QLabel(priv.cam_in_use
            ? QStringLiteral("ACTIVE (%1)").arg(QString::fromUtf8(priv.cam_proc[0] ? priv.cam_proc : "process"))
            : QStringLiteral("Idle")));
        form->addRow(QStringLiteral("Screen Recording:"), new QLabel(priv.recording_active ? QStringLiteral("ACTIVE") : QStringLiteral("Idle")));
        const bool portalFound = QFileInfo::exists(QStringLiteral("/usr/libexec/xdg-desktop-portal")) ||
                                 QFileInfo::exists(QStringLiteral("/usr/lib/xdg-desktop-portal"));
        const bool sharingFlag = QFileInfo::exists(qEnvironmentVariable("XDG_RUNTIME_DIR") + QStringLiteral("/giri-sharing.state"));
        form->addRow(QStringLiteral("Screen Sharing (Portal):"), new QLabel(sharingFlag
            ? QStringLiteral("ACTIVE (stop from Topbar)")
            : (portalFound ? QStringLiteral("Idle (portal available)")
                           : QStringLiteral("Portal unavailable"))));
        auto* portalNoteLbl = new QLabel(sharingFlag
            ? QStringLiteral("Separate from screen recording — stop active share from the Topbar.")
            : (portalFound ? QStringLiteral("xdg-desktop-portal is available for Flatpak/portal-aware apps. Note: X11 does not isolate screen or input capture between native apps.")
                           : QStringLiteral("Install xdg-desktop-portal & xdg-desktop-portal-gtk for portal-based screen sharing.")));
        portalNoteLbl->setWordWrap(true);
        portalNoteLbl->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Minimum);
        form->addRow(portalNoteLbl);
        const QString ufwBin = findFirstExecutable({QStringLiteral("ufw")});
        form->addRow(QStringLiteral("Firewall (UFW):"), new QLabel(ufwBin.isEmpty() ? QStringLiteral("UFW not installed (install via Giri Store)") : QStringLiteral("Installed (configure with sudo ufw status/enable)")));
        girishell::UpdateClient uc;
        const auto aptAudit = uc.inspectAptSources();
        auto* aptLbl = new QLabel(QString::fromStdString(aptAudit.summary));
        aptLbl->setWordWrap(true);
        aptLbl->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
        form->addRow(QStringLiteral("APT Repository Audit:"), new QLabel(aptAudit.officialDebianActive
            ? QStringLiteral("Official Debian 12 sources active (details below)")
            : QStringLiteral("Custom or unverified APT sources (details below)")));
        form->addRow(aptLbl);
        form->addRow(QStringLiteral("Lock Authentication:"), new QLabel(QStringLiteral("PAM via i3lock / light-locker / giri-lock (fail-closed wrapper)")));
        body->addStretch();
        return page;
    }

    QWidget* buildApplicationsPage() {
        QVBoxLayout* body = nullptr;
        QWidget* page = makePageShell(QStringLiteral("Installed desktop applications discovered from XDG .desktop entries."), body);

        auto* filter = new QLineEdit;
        filter->setPlaceholderText(QStringLiteral("Filter installed applications..."));
        auto* list = new QListWidget;
        list->setObjectName(QStringLiteral("Card"));
        const auto apps = giri::shell::discoverApplications({}, true);
        for (const auto& a : apps) {
            list->addItem(QString::fromStdString(a.name) + QStringLiteral("  —  ") + QString::fromStdString(a.desktopId));
        }
        if (apps.empty()) {
            list->addItem(QStringLiteral("No visible XDG applications found in this environment."));
        }
        connect(filter, &QLineEdit::textChanged, list, [list](const QString& q) {
            const QString n = q.trimmed().toLower();
            for (int i = 0; i < list->count(); ++i) {
                list->item(i)->setHidden(!n.isEmpty() && !list->item(i)->text().toLower().contains(n));
            }
        });
        body->addWidget(filter);
        body->addWidget(list, 1);
        return page;
    }

    QWidget* buildAccessibilityPage() {
        QVBoxLayout* body = nullptr;
        QWidget* page = makePageShell(QStringLiteral("Integrated Linux accessibility (Orca/AT-SPI2, OSK, TTS, STT, Magnifier, XKB). Saved to ~/.config/giri/accessibility.json."), body);

        // 1. Screen Reader & On-Screen Keyboard
        QFormLayout* srForm = nullptr;
        body->addWidget(makeCard(QStringLiteral("Screen Reader & On-Screen Keyboard"), QString(), srForm));
        m_a11yOrcaChk = new QCheckBox(QStringLiteral("Enable Orca screen reader (AT-SPI2)"));
        m_a11yOrcaChk->setAccessibleName(QStringLiteral("Enable Orca screen reader"));
        m_a11yOskChk = new QCheckBox(QStringLiteral("Enable Giri On-Screen Keyboard (non-focus-stealing)"));
        m_a11yOskChk->setAccessibleName(QStringLiteral("Enable on-screen keyboard"));
        m_a11yOskLayoutBox = new QComboBox;
        m_a11yOskLayoutBox->setAccessibleName(QStringLiteral("On-screen keyboard layout"));
        m_a11yOskLayoutBox->addItem(QStringLiteral("EN-US (QWERTY)"), QStringLiteral("en"));
        m_a11yOskLayoutBox->addItem(QStringLiteral("FR (AZERTY)"), QStringLiteral("fr"));
        m_a11yOskLayoutBox->addItem(QStringLiteral("Symbols"), QStringLiteral("sym"));
        srForm->addRow(QStringLiteral("Screen Reader:"), m_a11yOrcaChk);
        srForm->addRow(QStringLiteral("On-Screen Keyboard:"), m_a11yOskChk);
        srForm->addRow(QStringLiteral("OSK Layout:"), m_a11yOskLayoutBox);

        // 2. Text-to-Speech (Speech Dispatcher / espeak-ng)
        QFormLayout* ttsForm = nullptr;
        const QString spdBin = findFirstExecutable({QStringLiteral("spd-say")});
        const QString espeakBin = findFirstExecutable({QStringLiteral("espeak-ng"), QStringLiteral("espeak")});
        body->addWidget(makeCard(QStringLiteral("Text-to-Speech (TTS)"),
            (!spdBin.isEmpty() || !espeakBin.isEmpty())
                ? QStringLiteral("Offline speech engine detected: %1").arg(!spdBin.isEmpty() ? spdBin : espeakBin)
                : QStringLiteral("No speech engine found (install speech-dispatcher / espeak-ng)."), ttsForm));
        m_a11yTtsChk = new QCheckBox(QStringLiteral("Enable Text-to-Speech"));
        m_a11yTtsRateSlider = new QSlider(Qt::Horizontal);
        m_a11yTtsRateSlider->setRange(-100, 100);
        m_a11yTtsRateSlider->setAccessibleName(QStringLiteral("Speech rate"));
        m_a11yTtsVoiceEdit = new QLineEdit;
        m_a11yTtsVoiceEdit->setMinimumWidth(240);
        m_a11yTtsVoiceEdit->setPlaceholderText(QStringLiteral("Default engine voice (e.g. en)"));
        m_a11yTtsNotifChk = new QCheckBox(QStringLiteral("Speak incoming notifications"));
        auto* ttsRow = new QHBoxLayout;
        auto* ttsTestBtn = new QPushButton(QStringLiteral("Test Speech"));
        auto* ttsStopBtn = new QPushButton(QStringLiteral("Stop Speech"));
        ttsTestBtn->setEnabled(!spdBin.isEmpty() || !espeakBin.isEmpty());
        ttsStopBtn->setEnabled(!spdBin.isEmpty() || !espeakBin.isEmpty());
        connect(ttsTestBtn, &QPushButton::clicked, this, [this, spdBin, espeakBin]() {
            const QString msg = QStringLiteral("Giri OS text to speech is working.");
            if (!spdBin.isEmpty()) {
                QStringList args{QStringLiteral("-r"), QString::number(m_a11yTtsRateSlider->value())};
                const QString v = m_a11yTtsVoiceEdit->text().trimmed();
                if (!v.isEmpty()) args << QStringLiteral("-l") << v;
                args << msg;
                (void)QProcess::startDetached(spdBin, args);
            } else if (!espeakBin.isEmpty()) {
                (void)QProcess::startDetached(espeakBin, {msg});
            }
        });
        connect(ttsStopBtn, &QPushButton::clicked, this, [spdBin]() {
            if (!spdBin.isEmpty()) (void)QProcess::startDetached(spdBin, {QStringLiteral("-C")});
            else (void)QProcess::execute(QStringLiteral("pkill"), {QStringLiteral("-x"), QStringLiteral("espeak-ng")});
        });
        ttsRow->addWidget(ttsTestBtn);
        ttsRow->addWidget(ttsStopBtn);
        auto* ttsWrap = new QWidget;
        ttsWrap->setLayout(ttsRow);
        ttsForm->addRow(QStringLiteral("Enable TTS:"), m_a11yTtsChk);
        ttsForm->addRow(QStringLiteral("Speech Rate:"), m_a11yTtsRateSlider);
        ttsForm->addRow(QStringLiteral("Voice / Language:"), m_a11yTtsVoiceEdit);
        ttsForm->addRow(QStringLiteral("Notifications:"), m_a11yTtsNotifChk);
        ttsForm->addRow(QStringLiteral("Controls:"), ttsWrap);

        // 3. Speech-to-Text (SEPARATE from TTS — explicit consent + engine honesty)
        QFormLayout* sttForm = nullptr;
        const QString sttBin = findFirstExecutable({QStringLiteral("vosk-transcriber"), QStringLiteral("whisper-cli"), QStringLiteral("pocketsphinx_continuous")});
        body->addWidget(makeCard(QStringLiteral("Speech-to-Text (Voice Input)"),
            sttBin.isEmpty()
                ? QStringLiteral("No offline STT engine installed (vosk-transcriber / whisper-cli / pocketsphinx). Microphone is never recorded silently.")
                : QStringLiteral("Offline STT engine detected: %1").arg(sttBin), sttForm));
        m_a11ySttConsentChk = new QCheckBox(QStringLiteral("I explicitly consent to microphone capture when I start voice input"));
        m_a11ySttChk = new QCheckBox(QStringLiteral("Enable Speech-to-Text (requires explicit consent & engine)"));
        m_a11ySttChk->setEnabled(!sttBin.isEmpty());
        connect(m_a11ySttConsentChk, &QCheckBox::toggled, m_a11ySttChk, [this, sttBin](bool on) {
            if (!on) m_a11ySttChk->setChecked(false);
            m_a11ySttChk->setEnabled(on && !sttBin.isEmpty());
        });
        sttForm->addRow(QStringLiteral("Privacy Consent:"), m_a11ySttConsentChk);
        sttForm->addRow(QStringLiteral("Enable STT:"), m_a11ySttChk);

        // 4. Visual Accessibility & Magnifier
        QFormLayout* visForm = nullptr;
        body->addWidget(makeCard(QStringLiteral("Visual Accessibility & Magnifier"), QString(), visForm));
        m_a11yHighContrastChk = new QCheckBox(QStringLiteral("High contrast mode (solid surfaces & strong borders)"));
        m_a11yReducedChk = new QCheckBox(QStringLiteral("Prefer reduced motion across desktop and native apps"));
        connect(m_a11yReducedChk, &QCheckBox::toggled, this, [this](bool c) {
            if (m_reducedChk && m_reducedChk->isChecked() != c) m_reducedChk->setChecked(c);
        });
        m_a11yTextScaleSpin = new QSpinBox;
        m_a11yTextScaleSpin->setRange(100, 200);
        m_a11yTextScaleSpin->setSingleStep(10);
        m_a11yTextScaleSpin->setSuffix(QStringLiteral("%"));
        m_a11yCursorSizeBox = new QComboBox;
        m_a11yCursorSizeBox->addItems({QStringLiteral("24"), QStringLiteral("32"), QStringLiteral("48")});
        m_a11yMagChk = new QCheckBox(QStringLiteral("Enable live screen magnifier lens"));
        m_a11yMagZoomSlider = new QSlider(Qt::Horizontal);
        m_a11yMagZoomSlider->setRange(150, 400);
        visForm->addRow(QStringLiteral("High Contrast:"), m_a11yHighContrastChk);
        visForm->addRow(QStringLiteral("Reduced Motion:"), m_a11yReducedChk);
        visForm->addRow(QStringLiteral("Text Scaling:"), m_a11yTextScaleSpin);
        visForm->addRow(QStringLiteral("Cursor Size (px):"), m_a11yCursorSizeBox);
        visForm->addRow(QStringLiteral("Magnifier:"), m_a11yMagChk);
        visForm->addRow(QStringLiteral("Magnifier Zoom:"), m_a11yMagZoomSlider);

        // 5. Keyboard & Input Accessibility (real XKB)
        QFormLayout* kbForm = nullptr;
        body->addWidget(makeCard(QStringLiteral("Keyboard & Hearing Accessibility (XKB)"), QString(), kbForm));
        m_a11yStickyChk = new QCheckBox(QStringLiteral("Sticky Keys (sequential modifier keys)"));
        m_a11ySlowChk = new QCheckBox(QStringLiteral("Slow Keys"));
        m_a11yBounceChk = new QCheckBox(QStringLiteral("Bounce Keys"));
        m_a11yMouseKeysChk = new QCheckBox(QStringLiteral("Mouse Keys (numeric keypad moves pointer)"));
        m_a11yVisualBellChk = new QCheckBox(QStringLiteral("Visual Bell (disable audible X11 beep)"));
        m_a11yMonoAudioChk = new QCheckBox(QStringLiteral("Prefer Mono Audio"));
        m_a11yCaptionsChk = new QCheckBox(QStringLiteral("Enable live system caption overlay styling"));
        m_a11yCaptionSizeSpin = new QSpinBox;
        m_a11yCaptionSizeSpin->setRange(14, 32);
        m_a11yCaptionSizeSpin->setSuffix(QStringLiteral(" px"));
        kbForm->addRow(QStringLiteral("Sticky Keys:"), m_a11yStickyChk);
        kbForm->addRow(QStringLiteral("Slow Keys:"), m_a11ySlowChk);
        kbForm->addRow(QStringLiteral("Bounce Keys:"), m_a11yBounceChk);
        kbForm->addRow(QStringLiteral("Mouse Keys:"), m_a11yMouseKeysChk);
        kbForm->addRow(QStringLiteral("Visual Bell:"), m_a11yVisualBellChk);
        kbForm->addRow(QStringLiteral("Mono Audio:"), m_a11yMonoAudioChk);
        kbForm->addRow(QStringLiteral("Captions:"), m_a11yCaptionsChk);
        kbForm->addRow(QStringLiteral("Caption Font Size:"), m_a11yCaptionSizeSpin);

        body->addStretch();
        return page;
    }

    QWidget* buildDevicesPage() {
        QVBoxLayout* body = nullptr;
        QWidget* page = makePageShell(QStringLiteral("Mouse, touchpad, keyboard layout, printers (CUPS), and removable storage."), body);

        QFormLayout* kbForm = nullptr;
        body->addWidget(makeCard(QStringLiteral("Keyboard Layout & Repeat"), QString(), kbForm));
        auto* layoutBox = new QComboBox;
        layoutBox->setAccessibleName(QStringLiteral("Keyboard layout"));
        layoutBox->addItems({QStringLiteral("us"), QStringLiteral("gb"), QStringLiteral("in"), QStringLiteral("fr"), QStringLiteral("de"), QStringLiteral("es")});
        auto* applyKbBtn = new QPushButton(QStringLiteral("Apply Layout"));
        connect(applyKbBtn, &QPushButton::clicked, this, [this, layoutBox]() {
            const QString bin = findFirstExecutable({QStringLiteral("setxkbmap")});
            if (bin.isEmpty()) { m_statusMsg->setText(QStringLiteral("setxkbmap not installed.")); return; }
            const int rc = QProcess::execute(bin, {layoutBox->currentText()});
            m_statusMsg->setText(rc == 0 ? QStringLiteral("Keyboard layout set to '%1'.").arg(layoutBox->currentText()) : QStringLiteral("Failed to set keyboard layout."));
        });
        kbForm->addRow(QStringLiteral("Layout:"), layoutBox);
        kbForm->addRow(QStringLiteral("Apply:"), applyKbBtn);

        auto* delaySpin = new QSpinBox;
        delaySpin->setRange(150, 1000);
        delaySpin->setSingleStep(50);
        delaySpin->setValue(350);
        delaySpin->setSuffix(QStringLiteral(" ms"));
        auto* rateSpin = new QSpinBox;
        rateSpin->setRange(10, 80);
        rateSpin->setValue(30);
        rateSpin->setSuffix(QStringLiteral(" /s"));
        auto* applyRateBtn = new QPushButton(QStringLiteral("Apply Repeat Rate"));
        connect(applyRateBtn, &QPushButton::clicked, this, [this, delaySpin, rateSpin]() {
            const QString bin = findFirstExecutable({QStringLiteral("xset")});
            if (bin.isEmpty()) { m_statusMsg->setText(QStringLiteral("xset not installed.")); return; }
            const int rc = QProcess::execute(bin, {QStringLiteral("r"), QStringLiteral("rate"), QString::number(delaySpin->value()), QString::number(rateSpin->value())});
            m_statusMsg->setText(rc == 0 ? QStringLiteral("Keyboard repeat rate updated.") : QStringLiteral("Failed to update keyboard repeat rate."));
        });
        kbForm->addRow(QStringLiteral("Repeat Delay:"), delaySpin);
        kbForm->addRow(QStringLiteral("Repeat Rate:"), rateSpin);
        kbForm->addRow(QString(), applyRateBtn);

        QFormLayout* mouseForm = nullptr;
        body->addWidget(makeCard(QStringLiteral("Mouse & Touchpad"), QStringLiteral("Uses X11 pointer acceleration via xset."), mouseForm));
        auto* ptrSpeed = new QSlider(Qt::Horizontal);
        ptrSpeed->setRange(5, 30);
        ptrSpeed->setValue(10);
        ptrSpeed->setAccessibleName(QStringLiteral("Pointer speed"));
        auto* applyMouseBtn = new QPushButton(QStringLiteral("Apply Pointer Speed"));
        connect(applyMouseBtn, &QPushButton::clicked, this, [this, ptrSpeed]() {
            const QString bin = findFirstExecutable({QStringLiteral("xset")});
            if (bin.isEmpty()) { m_statusMsg->setText(QStringLiteral("xset not installed.")); return; }
            const int rc = QProcess::execute(bin, {QStringLiteral("m"), QStringLiteral("%1/10").arg(ptrSpeed->value()), QStringLiteral("4")});
            m_statusMsg->setText(rc == 0 ? QStringLiteral("Pointer speed updated.") : QStringLiteral("Failed to update pointer speed."));
        });
        mouseForm->addRow(QStringLiteral("Pointer Speed:"), ptrSpeed);
        mouseForm->addRow(QString(), applyMouseBtn);

        QFormLayout* ptrForm = nullptr;
        body->addWidget(makeCard(QStringLiteral("Input Devices & Printers"), QString(), ptrForm));
        QString inputSummary = QStringLiteral("xinput not installed.");
        const QString xinputBin = findFirstExecutable({QStringLiteral("xinput")});
        if (!xinputBin.isEmpty()) {
            QProcess p; p.start(xinputBin, {QStringLiteral("list"), QStringLiteral("--name-only")});
            if (p.waitForFinished(1000)) inputSummary = QString::fromUtf8(p.readAllStandardOutput()).trimmed().left(300);
            else { p.kill(); (void)p.waitForFinished(100); }
        }
        auto* inpLbl = new QLabel(inputSummary);
        inpLbl->setWordWrap(true);
        ptrForm->addRow(QStringLiteral("Input Devices:"), inpLbl);

        QString ptrSummary = QStringLiteral("CUPS (lpstat) not installed.");
        bool hasCupsPrinter = false;
        const QString lpBin = findFirstExecutable({QStringLiteral("lpstat")});
        if (!lpBin.isEmpty()) {
            QProcess p; p.start(lpBin, {QStringLiteral("-p"), QStringLiteral("-d")});
            if (p.waitForFinished(1200)) {
                const QString out = QString::fromUtf8(p.readAllStandardOutput()).trimmed();
                hasCupsPrinter = out.contains(QStringLiteral("printer "));
                ptrSummary = out.isEmpty() ? QStringLiteral("No printers configured.") : out.left(320);
            } else { p.kill(); (void)p.waitForFinished(100); }
        }
        auto* ptrLbl = new QLabel(ptrSummary);
        ptrLbl->setWordWrap(true);
        ptrForm->addRow(QStringLiteral("Printers (CUPS):"), ptrLbl);

        if (hasCupsPrinter) {
            auto* testPrintBtn = new QPushButton(QStringLiteral("Send Test Page (Default Printer)"));
            connect(testPrintBtn, &QPushButton::clicked, this, [this]() {
                const QString lp = findFirstExecutable({QStringLiteral("lp")});
                if (lp.isEmpty()) { m_statusMsg->setText(QStringLiteral("lp command unavailable.")); return; }
                m_statusMsg->setText(QStringLiteral("Ready: print a test file from Giri Files or run `lp /usr/share/cups/data/testprint`."));
            });
            ptrForm->addRow(QStringLiteral("Printer Queue:"), testPrintBtn);
        }

        QString scanSummary = QStringLiteral("SANE (scanimage) not installed (package: sane-utils / simple-scan).");
        const QString scanBin = findFirstExecutable({QStringLiteral("scanimage")});
        if (!scanBin.isEmpty()) {
            QProcess sp; sp.start(scanBin, {QStringLiteral("-L")});
            if (sp.waitForFinished(1800)) {
                const QString out = QString::fromUtf8(sp.readAllStandardOutput()).trimmed();
                scanSummary = out.isEmpty() ? QStringLiteral("No scanners detected.") : out.left(320);
            } else { sp.kill(); (void)sp.waitForFinished(100); }
        }
        auto* scanLbl = new QLabel(scanSummary);
        scanLbl->setWordWrap(true);
        ptrForm->addRow(QStringLiteral("Scanners (SANE):"), scanLbl);

        QFormLayout* usbForm = nullptr;
        body->addWidget(makeCard(QStringLiteral("Removable Storage"), QString(), usbForm));
        int volCount = 0;
        for (const QStorageInfo& v : QStorageInfo::mountedVolumes()) {
            if (!v.isValid() || !v.isReady()) continue;
            const QString mp = v.rootPath();
            if (mp == QStringLiteral("/") || mp.startsWith(QStringLiteral("/proc")) || mp.startsWith(QStringLiteral("/sys")) || mp.startsWith(QStringLiteral("/dev")) || mp.startsWith(QStringLiteral("/run"))) continue;
            usbForm->addRow(v.name().isEmpty() ? QStringLiteral("Volume:") : v.name(), new QLabel(mp));
            ++volCount;
        }
        if (volCount == 0) {
            usbForm->addRow(QStringLiteral("Volumes:"), new QLabel(QStringLiteral("No removable external media mounted.")));
        }
        body->addStretch();
        return page;
    }

    QWidget* buildSystemPage() {
        QVBoxLayout* body = nullptr;
        QWidget* page = makePageShell(QStringLiteral("Operating system identity, hardware detection, and storage capacity."), body);

        QFormLayout* form = nullptr;
        body->addWidget(makeCard(QStringLiteral("System & Hardware"), QString(), form));
        girishell::UpdateClient upd;
        const auto os = upd.readOsRelease();
        form->addRow(QStringLiteral("OS:"), new QLabel(QString::fromStdString(os.name + " " + os.version)));
        form->addRow(QStringLiteral("Tagline:"), new QLabel(giri::glass::GiriBranding::officialTagline()));
        form->addRow(QStringLiteral("Website:"), new QLabel(giri::glass::GiriBranding::websiteUrl()));
        form->addRow(QStringLiteral("Base Codename:"), new QLabel(QString::fromStdString(os.debianCodename)));

        struct utsname uts {};
        if (uname(&uts) == 0) {
            form->addRow(QStringLiteral("Kernel:"), new QLabel(QString::fromUtf8(uts.sysname) + QLatin1Char(' ') + QString::fromUtf8(uts.release)));
        }
        giri_hw_system_profile_t hw{};
        if (giri_hw_detect(nullptr, &hw) == GIRI_HW_OK) {
            form->addRow(QStringLiteral("CPU:"), new QLabel(QString::fromUtf8(hw.cpu.model)));
            form->addRow(QStringLiteral("RAM:"), new QLabel(QString::number(hw.ram.total_gib, 'f', 2) + QStringLiteral(" GiB")));
            form->addRow(QStringLiteral("GPU:"), new QLabel(QString::fromUtf8(hw.gpu.model) + QStringLiteral(" (") + QString::fromUtf8(hw.gpu.driver) + QLatin1Char(')')));
            form->addRow(QStringLiteral("Graphics Profile:"), new QLabel(QString::fromUtf8(hw.profile_name)));
            form->addRow(QStringLiteral("Recommended Glass:"), new QLabel(QString::fromUtf8(giri_hw_glass_tier_name(hw.glass_tier))));
        }
        const QStorageInfo rootFs = QStorageInfo::root();
        if (rootFs.isValid() && rootFs.isReady()) {
            const QString cap = QString::fromStdString(girishell::FileOpsModel::humanReadableSize(static_cast<std::uint64_t>(std::max<qint64>(0, rootFs.bytesAvailable()))))
                + QStringLiteral(" free of ")
                + QString::fromStdString(girishell::FileOpsModel::humanReadableSize(static_cast<std::uint64_t>(std::max<qint64>(0, rootFs.bytesTotal()))));
            form->addRow(QStringLiteral("Root Storage:"), new QLabel(cap));
        }
        const QString updBin = findFirstExecutable({QStringLiteral("giri-update-native")});
        auto* updBtn = new QPushButton(updBin.isEmpty() ? QStringLiteral("Update Manager (Unavailable)") : QStringLiteral("Open Giri Update Manager"));
        updBtn->setMinimumHeight(32);
        updBtn->setEnabled(!updBin.isEmpty());
        connect(updBtn, &QPushButton::clicked, this, [updBin]() { (void)QProcess::startDetached(updBin, {}); });
        form->addRow(QStringLiteral("Software Updates:"), updBtn);
        body->addStretch();
        return page;
    }

    QWidget* buildDriversPage() {
        QVBoxLayout* body = nullptr;
        QWidget* page = makePageShell(
            QStringLiteral("Read-only hardware detection and Debian 12 driver safety advisor. Zero arbitrary installers or auto-switching."),
            body);

        QFormLayout* summaryForm = nullptr;
        body->addWidget(makeCard(
            QStringLiteral("Safety Policy & Status Key"),
            QStringLiteral("Statuses: Installed | Available | Firmware Missing | Unsupported | Detected, Not Operational | Reboot Required. "
                           "Existing working drivers are always preserved. No shell commands are executed from this page."),
            summaryForm));

        summaryForm->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        m_driverMicLbl = new QLabel(QStringLiteral("Probing microphone..."));
        m_driverMicLbl->setWordWrap(true);
        auto* micBtn = new QPushButton(QStringLiteral("Toggle Mic Mute"));
        micBtn->setMinimumHeight(30);
        micBtn->setStyleSheet(QStringLiteral("padding: 5px 11px;"));
        micBtn->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
        connect(micBtn, &QPushButton::clicked, this, [this]() {
            giri_sys_mic_t mic{};
            if (giri_sys_query_mic(&mic) == GIRI_SYS_OK && mic.available) {
                (void)giri_sys_set_mic_mute(!mic.muted);
                populateDriversTree();
            } else {
                m_driverMicLbl->setText(QStringLiteral("Microphone unavailable (no PipeWire/PulseAudio source)."));
            }
        });
        auto* micRow = new QVBoxLayout;
        micRow->setContentsMargins(0, 0, 0, 0);
        micRow->setSpacing(6);
        micRow->addWidget(m_driverMicLbl);
        micRow->addWidget(micBtn, 0, Qt::AlignLeft);
        auto* micWrap = new QWidget;
        micWrap->setLayout(micRow);
        summaryForm->addRow(QStringLiteral("Microphone:"), micWrap);

        m_driversTree = new QTreeWidget;
        m_driversTree->setObjectName(QStringLiteral("Card"));
        m_driversTree->setColumnCount(5);
        m_driversTree->setHeaderLabels({
            QStringLiteral("Category"),
            QStringLiteral("Device"),
            QStringLiteral("Driver"),
            QStringLiteral("Status"),
            QStringLiteral("Package / Notes")
        });
        m_driversTree->setRootIsDecorated(false);
        m_driversTree->setAlternatingRowColors(false);
        m_driversTree->setUniformRowHeights(true);
        m_driversTree->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
        m_driversTree->setMinimumWidth(0);
        m_driversTree->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Expanding);
        m_driversTree->setMinimumHeight(200);
        m_driversTree->header()->setStretchLastSection(true);
        m_driversTree->header()->setSectionResizeMode(QHeaderView::Interactive);
        m_driversTree->setColumnWidth(0, 76);
        m_driversTree->setColumnWidth(1, 165);
        m_driversTree->setColumnWidth(2, 82);
        m_driversTree->setColumnWidth(3, 118);
        m_driversTree->header()->setStretchLastSection(true);
        body->addWidget(m_driversTree, 1);

        auto* actRow = new QHBoxLayout;
        auto* refreshBtn = new QPushButton(QStringLiteral("Refresh Hardware Scan"));
        refreshBtn->setMinimumHeight(30);
        refreshBtn->setStyleSheet(QStringLiteral("padding: 5px 11px;"));
        connect(refreshBtn, &QPushButton::clicked, this, [this]() { populateDriversTree(); });
        auto* validateBtn = new QPushButton(QStringLiteral("Validate Selected Package Safety"));
        validateBtn->setMinimumHeight(30);
        validateBtn->setStyleSheet(QStringLiteral("padding: 5px 11px;"));
        connect(validateBtn, &QPushButton::clicked, this, [this]() {
            if (!m_driversTree || !m_driverSafetyLbl) return;
            QTreeWidgetItem* item = m_driversTree->currentItem();
            if (!item) {
                m_driverSafetyLbl->setText(QStringLiteral("Select a hardware row first to validate its Debian 12 package safety."));
                return;
            }
            const auto vendorId = static_cast<std::uint16_t>(item->data(0, Qt::UserRole).toUInt());
            const QString pkg = item->data(0, Qt::UserRole + 1).toString();
            if (pkg.isEmpty()) {
                m_driverSafetyLbl->setText(QStringLiteral("No external package recommended for this device."));
                return;
            }
            girishell::UpdateClient upd;
            const auto os = upd.readOsRelease();
            std::string osId = os.id.empty() ? "debian" : os.id;
            std::string reason;
            const bool safe = giri::shell::DriverCatalogModel::validateDriverInstallSafety(
                vendorId, "amd64", osId, pkg.toStdString(), reason);
            m_driverSafetyLbl->setText((safe ? QStringLiteral("[ALLOWED] ") : QStringLiteral("[BLOCKED] "))
                                       + pkg + QStringLiteral(": ") + QString::fromStdString(reason));
        });
        actRow->addWidget(refreshBtn);
        actRow->addWidget(validateBtn);
        actRow->addStretch();
        body->addLayout(actRow);

        m_driverSafetyLbl = new QLabel(QStringLiteral("Safety check idle. Select a device and click Validate to inspect allowlist eligibility."));
        m_driverSafetyLbl->setObjectName(QStringLiteral("Muted"));
        m_driverSafetyLbl->setWordWrap(true);
        body->addWidget(m_driverSafetyLbl);

        // GPU / NVIDIA / Secure Boot / Safe Fallback Advisor (read-only)
        QFormLayout* gpuAdvForm = nullptr;
        body->addWidget(makeCard(
            QStringLiteral("Graphics Fallback & Secure Boot Advisor"),
            QStringLiteral("Existing working drivers are always kept. Proprietary NVIDIA drivers are never auto-installed."),
            gpuAdvForm));
        QString sbState = QStringLiteral("Not queried (mokutil absent or non-UEFI)");
        const QString mokBin = findFirstExecutable({QStringLiteral("mokutil")});
        if (!mokBin.isEmpty()) {
            QProcess mp; mp.start(mokBin, {QStringLiteral("--sb-state")});
            if (mp.waitForFinished(1000)) {
                const QString out = QString::fromUtf8(mp.readAllStandardOutput()).trimmed();
                if (!out.isEmpty()) sbState = out;
            } else { mp.kill(); (void)mp.waitForFinished(100); }
        }
        gpuAdvForm->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        auto* sbLbl = new QLabel(sbState);
        sbLbl->setWordWrap(true);
        gpuAdvForm->addRow(QStringLiteral("Secure Boot:"), sbLbl);
        auto* nvLbl = new QLabel(QStringLiteral(
            "nouveau stays default for safety. Proprietary nvidia-driver (Debian non-free) requires manual review, MOK/Secure Boot check, and fbdev/vesa fallback."));
        nvLbl->setWordWrap(true);
        gpuAdvForm->addRow(QStringLiteral("NVIDIA Guidance:"), nvLbl);
        const auto cams = giri::shell::DriverCatalogModel::discoverVideoDevices("/");
        auto* camBox = new QComboBox;
        camBox->setAccessibleName(QStringLiteral("Webcam device selector"));
        if (cams.empty()) {
            camBox->addItem(QStringLiteral("No V4L2 webcam detected (not tested)"));
            camBox->setEnabled(false);
        } else {
            for (const auto& c : cams) camBox->addItem(QString::fromStdString(c.name));
        }
        gpuAdvForm->addRow(QStringLiteral("Webcam (No Auto-Open):"), camBox);
        auto* tierLbl = new QLabel(QStringLiteral(
            "Detected • Configured • Functional • Partially Supported • Unsupported • Not Tested"));
        tierLbl->setWordWrap(true);
        gpuAdvForm->addRow(QStringLiteral("Compat Tiers:"), tierLbl);

        populateDriversTree();
        return page;
    }

    void populateDriversTree() {
        if (!m_driversTree) return;
        m_driversTree->clear();

        auto addRow = [this](const giri::shell::HardwareDeviceRow& r, std::uint16_t rawVendor) {
            auto* item = new QTreeWidgetItem(m_driversTree);
            item->setText(0, QString::fromUtf8(giri::shell::DriverCatalogModel::categoryName(r.category)));
            item->setText(1, QString::fromStdString(r.name));
            item->setText(2, QString::fromStdString(r.activeDriver));
            item->setText(3, QString::fromUtf8(giri::shell::DriverCatalogModel::statusName(r.status)));
            const QString pkgPrefix = r.recommendedPackage.empty()
                ? QString()
                : (QStringLiteral("[") + QString::fromStdString(r.recommendedPackage) + QStringLiteral("] "));
            item->setText(4, pkgPrefix + QString::fromStdString(r.notes));
            for (int col = 0; col < 5; ++col) {
                item->setToolTip(col, item->text(col));
            }
            item->setData(0, Qt::UserRole, static_cast<unsigned int>(rawVendor));
            item->setData(0, Qt::UserRole + 1, QString::fromStdString(r.recommendedPackage));
        };

        giri_hw_system_profile_t hw{};
        if (giri_hw_detect(nullptr, &hw) == GIRI_HW_OK) {
            giri::shell::HardwareDeviceRow cpuRow;
            cpuRow.category = giri::shell::DeviceCategory::Cpu;
            cpuRow.name = std::string(hw.cpu.model) + " (" + std::to_string(hw.cpu.cores_logical) + " threads)";
            cpuRow.activeDriver = hw.cpu.architecture;
            cpuRow.status = giri::shell::DriverStatus::Installed;
            cpuRow.notes = hw.cpu.sse4_2_supported ? "SSE4.2 supported." : "Legacy CPU instruction set.";
            addRow(cpuRow, 0x0000U);

            bool hasFwHint = true;
            if (hw.gpu.vendor_id == 0x1002U) {
                hasFwHint = QDir(QStringLiteral("/lib/firmware/amdgpu")).exists()
                         || QDir(QStringLiteral("/lib/firmware/radeon")).exists();
            } else if (hw.gpu.vendor_id == 0x8086U && !hw.gpu.is_intel_hd_2000 && !hw.gpu.is_intel_legacy) {
                hasFwHint = QDir(QStringLiteral("/lib/firmware/i915")).exists();
            }
            auto gpuRow = giri::shell::DriverCatalogModel::classifyGpuDriver(
                hw.gpu.vendor_id,
                hw.gpu.device_id,
                hw.gpu.model,
                hw.gpu.driver,
                hw.gpu.drm_kms_active,
                hasFwHint,
                hw.gpu.vulkan_hardware_supported);
            if (hw.gpu.is_intel_hd_2000 || (hw.gpu.vendor_id == 0x8086U && hw.gpu.device_id == 0x0102U)) {
                gpuRow.notes += " [Driver loaded: " + std::string(hw.gpu.driver[0] ? hw.gpu.driver : "none") + " | Hardware: NOT TESTED on bare-metal HD 2000]";
            } else if (!gpuRow.activeDriver.empty() && gpuRow.activeDriver != "none") {
                gpuRow.notes += " [Driver loaded: " + gpuRow.activeDriver + " | Hardware: Not independently tested]";
            }
            addRow(gpuRow, hw.gpu.vendor_id);
        }

        // Audio output & microphone
        giri_sys_audio_t aud{};
        giri::shell::HardwareDeviceRow spk;
        spk.category = giri::shell::DeviceCategory::Audio;
        if (giri_sys_query_audio(&aud) == GIRI_SYS_OK && aud.available) {
            spk.name = std::string("Output: ") + aud.sink_name;
            spk.activeDriver = "PipeWire/PulseAudio";
            spk.status = giri::shell::DriverStatus::Installed;
            spk.notes = aud.muted ? "Output currently muted." : ("Volume: " + std::to_string(aud.volume_pct) + "%");
        } else {
            spk.name = "Audio Output (Default Sink)";
            spk.activeDriver = "unavailable";
            spk.recommendedPackage = "pipewire-pulse";
            spk.status = giri::shell::DriverStatus::DetectedNotOperational;
            spk.notes = "PipeWire/PulseAudio sink unavailable in current environment.";
        }
        addRow(spk, 0x0000U);

        giri_sys_mic_t mic{};
        if (giri_sys_query_mic(&mic) == GIRI_SYS_OK && mic.available) {
            if (m_driverMicLbl) {
                m_driverMicLbl->setText(QString::fromUtf8(mic.source_name)
                    + (mic.muted ? QStringLiteral(" — Muted") : QStringLiteral(" — Active (%1%)").arg(mic.volume_pct)));
            }
        } else if (m_driverMicLbl) {
            m_driverMicLbl->setText(QStringLiteral("No active microphone source reported by PipeWire/PulseAudio."));
        }

        // Display outputs + brightness
        giri_sys_backlight_t bl{};
        const bool hasBl = (giri_sys_query_backlight(nullptr, &bl) == GIRI_SYS_OK && bl.available);
        for (const QScreen* s : QApplication::screens()) {
            giri::shell::HardwareDeviceRow disp;
            disp.category = giri::shell::DeviceCategory::Display;
            disp.name = (s->name().isEmpty() ? std::string("Display") : s->name().toStdString())
                        + " (" + std::to_string(s->size().width()) + "x" + std::to_string(s->size().height()) + ")";
            disp.activeDriver = hasBl ? bl.controller : "XRandR/KMS";
            disp.status = giri::shell::DriverStatus::Installed;
            disp.notes = hasBl ? ("Hardware backlight: " + std::to_string(bl.percent) + "%")
                               : "Software brightness fallback (no sysfs backlight node).";
            addRow(disp, 0x0000U);
        }

        // Network & Bluetooth status
        giri_sys_network_t net{};
        if (giri_sys_query_network(&net) == GIRI_SYS_OK && net.available) {
            giri::shell::HardwareDeviceRow nr;
            nr.category = giri::shell::DeviceCategory::Network;
            nr.name = net.connected ? (net.ssid[0] ? std::string("Network: ") + net.ssid : "Network Interface (Connected)")
                                    : (net.connecting ? "Network Interface (Connecting...)" : "Network Interface (Offline)");
            nr.activeDriver = "NetworkManager";
            nr.status = giri::shell::DriverStatus::Installed;
            nr.notes = net.ip_addr[0] ? ("IP: " + std::string(net.ip_addr)) : "Managed via NetworkManager.";
            addRow(nr, 0x0000U);
        }
        giri_sys_bluetooth_t bt{};
        if (giri_sys_query_bluetooth(&bt) == GIRI_SYS_OK && bt.available) {
            giri::shell::HardwareDeviceRow br;
            br.category = giri::shell::DeviceCategory::Bluetooth;
            br.name = bt.powered ? "Bluetooth Adapter (On)" : "Bluetooth Adapter (Off)";
            br.activeDriver = "BlueZ";
            br.status = giri::shell::DriverStatus::Installed;
            br.notes = "Connected devices: " + std::to_string(bt.connected_count);
            addRow(br, 0x0000U);
        }

        // Read-only sysfs enumeration (webcams, input, PCI controllers, printer hints)
        for (const auto& r : giri::shell::DriverCatalogModel::discoverVideoDevices("/")) {
            addRow(r, 0x0000U);
        }
        for (const auto& r : giri::shell::DriverCatalogModel::discoverInputDevices("/")) {
            addRow(r, 0x0000U);
        }
        for (const auto& r : giri::shell::DriverCatalogModel::discoverPciControllers("/")) {
            const auto v = static_cast<std::uint16_t>(std::strtoul(r.vendorId.c_str(), nullptr, 16));
            addRow(r, v);
        }
        for (const auto& r : giri::shell::DriverCatalogModel::discoverPrinterHints("/")) {
            addRow(r, 0x0000U);
        }
    }

    QWidget* buildDateTimePage() {
        QVBoxLayout* body = nullptr;
        QWidget* page = makePageShell(QStringLiteral("System time zone, NTP synchronization, locale, and regional formatting."), body);

        QFormLayout* form = nullptr;
        body->addWidget(makeCard(QStringLiteral("Date, Time & Time Zone"), QString(), form));
        const QTimeZone sysTz = QTimeZone::systemTimeZone();
        const QString tzId = QString::fromUtf8(sysTz.id());
        form->addRow(QStringLiteral("System Time Zone:"), new QLabel(tzId.isEmpty() ? QStringLiteral("System default") : tzId));

        QString tdSummary = QStringLiteral("timedatectl not available.");
        const QString tdBin = findFirstExecutable({QStringLiteral("timedatectl")});
        if (!tdBin.isEmpty()) {
            QProcess p;
            p.start(tdBin, {QStringLiteral("status")});
            if (p.waitForFinished(1000)) {
                tdSummary = QString::fromUtf8(p.readAllStandardOutput()).trimmed().left(450);
            } else {
                p.kill();
                (void)p.waitForFinished(100);
            }
        }
        auto* tdLbl = new QLabel(tdSummary);
        tdLbl->setWordWrap(true);
        tdLbl->setMinimumWidth(360);
        tdLbl->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Minimum);
        form->addRow(QStringLiteral("Clock && NTP Status:"), new QLabel(QStringLiteral("Live timedatectl readout below")));
        form->addRow(tdLbl);

        auto* tzEdit = new QComboBox;
        tzEdit->setAccessibleName(QStringLiteral("Preferred Topbar time zone"));
        tzEdit->addItem(QStringLiteral("System Local"), QString());
        for (const char* tz : {"UTC", "Asia/Kolkata", "America/New_York", "America/Los_Angeles", "Europe/London", "Europe/Berlin", "Asia/Tokyo"}) {
            tzEdit->addItem(QString::fromLatin1(tz), QString::fromLatin1(tz));
        }
        const int curTzIdx = tzEdit->findData(QString::fromStdString(m_topbarModel.config().timezone));
        if (curTzIdx >= 0) tzEdit->setCurrentIndex(curTzIdx);
        auto* applyTzBtn = new QPushButton(QStringLiteral("Apply Topbar Time Zone"));
        connect(applyTzBtn, &QPushButton::clicked, this, [this, tzEdit]() {
            const std::string tzVal = tzEdit->currentData().toString().toStdString();
            if (!giri::shell::TopbarModel::isValidTimezoneId(tzVal)) {
                m_statusMsg->setText(QStringLiteral("Invalid timezone identifier."));
                return;
            }
            m_topbarModel.config().timezone = tzVal;
            const bool ok = m_topbarModel.saveToFile(giri::shell::TopbarModel::defaultConfigPath(m_store.configDir()));
            m_statusMsg->setText(ok ? QStringLiteral("Topbar timezone updated.") : QStringLiteral("Failed to save timezone."));
        });
        form->addRow(QStringLiteral("Display Time Zone:"), tzEdit);
        form->addRow(QString(), applyTzBtn);

        QFormLayout* langForm = nullptr;
        body->addWidget(makeCard(QStringLiteral("Language & Regional (English + 22 Indian Languages)"), QString(), langForm));
        const QString langEnv = qEnvironmentVariable("LANG");
        langForm->addRow(QStringLiteral("Active Locale (LANG):"), new QLabel(langEnv.isEmpty() ? QStringLiteral("C.UTF-8 (default)") : langEnv));

        const std::string localeFile = girishell::GiriLocale::defaultConfigPath(m_store.configDir());
        const std::string activeBcp = girishell::GiriLocale::loadActiveLocale(localeFile);
        auto* langBox = new QComboBox;
        langBox->setAccessibleName(QStringLiteral("Giri OS display language"));
        for (const auto& loc : girishell::GiriLocale::allLocales()) {
            langBox->addItem(QString::fromStdString(girishell::GiriLocale::displayLabel(loc)), QString::fromUtf8(loc.bcp47));
        }
        const int curLangIdx = langBox->findData(QString::fromStdString(activeBcp));
        if (curLangIdx >= 0) langBox->setCurrentIndex(curLangIdx);
        auto* langMetaLbl = new QLabel;
        langMetaLbl->setWordWrap(true);
        auto updateLangMeta = [langBox, langMetaLbl]() {
            const std::string code = langBox->currentData().toString().toStdString();
            const auto& e = girishell::GiriLocale::findByBcp47(code);
            langMetaLbl->setText(QStringLiteral("Script: %1 • %2 • Fonts: %3 • Core keys: %4% (%5)")
                .arg(QString::fromUtf8(e.script),
                     e.rtl ? QStringLiteral("RTL") : QStringLiteral("LTR"),
                     QString::fromUtf8(e.preferredFonts))
                .arg(girishell::GiriLocale::coreCoveragePercent(e), 0, 'f', 0)
                .arg(QString::fromUtf8(e.reviewStatus)));
        };
        updateLangMeta();
        connect(langBox, &QComboBox::currentIndexChanged, this, [updateLangMeta](int) { updateLangMeta(); });
        auto* saveLangBtn = new QPushButton(QStringLiteral("Save Display Language"));
        connect(saveLangBtn, &QPushButton::clicked, this, [this, langBox, localeFile]() {
            const std::string code = langBox->currentData().toString().toStdString();
            const bool ok = girishell::GiriLocale::saveActiveLocale(localeFile, code);
            m_statusMsg->setText(ok
                ? QStringLiteral("Saved language '%1' to ~/.config/giri/locale.json (applies on next app launch/sign-in).").arg(QString::fromStdString(code))
                : QStringLiteral("Failed to save language preference."));
        });
        langForm->addRow(QStringLiteral("Display Language:"), langBox);
        langForm->addRow(QStringLiteral("Script / Review:"), langMetaLbl);
        langForm->addRow(QString(), saveLangBtn);
        QString lcOut = QStringLiteral("localectl not available.");
        const QString lcBin = findFirstExecutable({QStringLiteral("localectl")});
        if (!lcBin.isEmpty()) {
            QProcess p;
            p.start(lcBin, {QStringLiteral("status")});
            if (p.waitForFinished(1000)) {
                lcOut = QString::fromUtf8(p.readAllStandardOutput()).trimmed().left(300);
            } else {
                p.kill();
                (void)p.waitForFinished(100);
            }
        }
        auto* lcLbl = new QLabel(lcOut);
        lcLbl->setWordWrap(true);
        lcLbl->setMinimumWidth(360);
        lcLbl->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Minimum);
        langForm->addRow(lcLbl);
        body->addStretch();
        return page;
    }

    void reloadTopbarPinsFromDisk() {
        giri::shell::TopbarModel nextTb;
        if (!nextTb.loadFromFile(giri::shell::TopbarModel::defaultConfigPath(m_store.configDir()))) {
            return;
        }
        m_topbarModel = std::move(nextTb);
        m_suppressTbPinSignal = true;
        for (auto& [id, chk] : m_tbPinChecks) {
            if (chk) chk->setChecked(m_topbarModel.isPinned(id));
        }
        m_suppressTbPinSignal = false;
        if (m_tbPinsCountLbl) {
            m_tbPinsCountLbl->setText(QStringLiteral("Topbar Pins (%1):").arg(m_topbarModel.pins().size()));
        }
    }

    void syncControlsFromConfig() {
        m_themeBox->setCurrentIndex(static_cast<int>(m_cfg.appearance().themeMode));
        m_surfaceBox->setCurrentIndex(static_cast<int>(m_cfg.appearance().surfaceStyle));
        m_cornerBox->setCurrentIndex(static_cast<int>(m_cfg.appearance().cornerRadius));
        m_selectedAccent = QString::fromStdString(m_cfg.appearance().accentHex);
        updateAccentSwatchStyles();
        m_transSlider->setValue(m_cfg.appearance().transparencyIntensity);
        m_blurSlider->setValue(m_cfg.appearance().blurIntensity);
        m_reducedChk->setChecked(m_cfg.appearance().reducedMotion);
        if (m_a11yReducedChk) m_a11yReducedChk->setChecked(m_cfg.appearance().reducedMotion);
        m_dockSizeBox->setCurrentIndex(static_cast<int>(m_cfg.desktop().dockSize));
        m_iconSpin->setValue(m_cfg.desktop().dockIconSize);
        m_autoHideChk->setChecked(m_cfg.desktop().dockAutoHide);
        m_clock24Chk->setChecked(m_cfg.desktop().clock24h);
        m_showSecChk->setChecked(m_cfg.desktop().showSeconds);
        if (m_dateFmtBox) {
            m_dateFmtBox->setCurrentText(QString::fromStdString(giri::shell::TopbarModel::sanitizeDateFormat(m_topbarModel.config().dateFormat)));
        }
        if (m_tbSearchChk) m_tbSearchChk->setChecked(m_topbarModel.config().showSearchShortcut);
        if (m_tbNotifLeftChk) m_tbNotifLeftChk->setChecked(m_topbarModel.config().showNotificationsShortcut);
        if (m_tbMicChk) m_tbMicChk->setChecked(m_topbarModel.config().showMicIndicator);
        if (m_tbBtChk) m_tbBtChk->setChecked(m_topbarModel.config().showBluetoothIndicator);
        if (m_tbBrightChk) m_tbBrightChk->setChecked(m_topbarModel.config().showBrightnessIndicator);
        if (m_tbRecChk) m_tbRecChk->setChecked(m_topbarModel.config().showRecordingIndicator);
        m_suppressTbPinSignal = true;
        for (auto& [id, chk] : m_tbPinChecks) {
            if (chk) chk->setChecked(m_topbarModel.isPinned(id));
        }
        m_suppressTbPinSignal = false;
        if (m_tbPinsCountLbl) {
            m_tbPinsCountLbl->setText(QStringLiteral("Topbar Pins (%1):").arg(m_topbarModel.pins().size()));
        }
        if (m_notifChk) m_notifChk->setChecked(m_cfg.desktop().notificationsEnabled);
        if (m_a11yOrcaChk) m_a11yOrcaChk->setChecked(m_a11yCfg.screenReaderEnabled);
        if (m_a11yOskChk) m_a11yOskChk->setChecked(m_a11yCfg.oskEnabled);
        if (m_a11yOskLayoutBox) {
            const int li = m_a11yOskLayoutBox->findData(QString::fromStdString(m_a11yCfg.oskLayout));
            if (li >= 0) m_a11yOskLayoutBox->setCurrentIndex(li);
        }
        if (m_a11yTtsChk) m_a11yTtsChk->setChecked(m_a11yCfg.ttsEnabled);
        if (m_a11yTtsRateSlider) m_a11yTtsRateSlider->setValue(m_a11yCfg.ttsRate);
        if (m_a11yTtsVoiceEdit) m_a11yTtsVoiceEdit->setText(QString::fromStdString(m_a11yCfg.ttsVoice));
        if (m_a11yTtsNotifChk) m_a11yTtsNotifChk->setChecked(m_a11yCfg.ttsSpeakNotifications);
        if (m_a11ySttConsentChk) m_a11ySttConsentChk->setChecked(m_a11yCfg.sttConsentGranted);
        if (m_a11ySttChk) m_a11ySttChk->setChecked(m_a11yCfg.sttEnabled);
        if (m_a11yHighContrastChk) m_a11yHighContrastChk->setChecked(m_a11yCfg.highContrast);
        if (m_a11yTextScaleSpin) m_a11yTextScaleSpin->setValue(m_a11yCfg.textScalePct);
        if (m_a11yCursorSizeBox) m_a11yCursorSizeBox->setCurrentText(QString::number(m_a11yCfg.cursorSize));
        if (m_a11yMagChk) m_a11yMagChk->setChecked(m_a11yCfg.magnifierEnabled);
        if (m_a11yMagZoomSlider) m_a11yMagZoomSlider->setValue(m_a11yCfg.magnifierZoomPct);
        if (m_a11yStickyChk) m_a11yStickyChk->setChecked(m_a11yCfg.stickyKeys);
        if (m_a11ySlowChk) m_a11ySlowChk->setChecked(m_a11yCfg.slowKeys);
        if (m_a11yBounceChk) m_a11yBounceChk->setChecked(m_a11yCfg.bounceKeys);
        if (m_a11yMouseKeysChk) m_a11yMouseKeysChk->setChecked(m_a11yCfg.mouseKeys);
        if (m_a11yVisualBellChk) m_a11yVisualBellChk->setChecked(m_a11yCfg.visualBell);
        if (m_a11yMonoAudioChk) m_a11yMonoAudioChk->setChecked(m_a11yCfg.monoAudio);
        if (m_a11yCaptionsChk) m_a11yCaptionsChk->setChecked(m_a11yCfg.captionsEnabled);
        if (m_a11yCaptionSizeSpin) m_a11yCaptionSizeSpin->setValue(m_a11yCfg.captionFontSize);
        m_lockTimeoutBox->setCurrentText(QString::number(m_cfg.desktop().lockTimeoutSeconds));
        if (m_wallpaperModeBox) {
            m_wallpaperModeBox->setCurrentText(normalizeWallpaperMode(m_selectedWallpaperMode));
        }
        if (m_wallpaperGallery && !m_selectedWallpaper.isEmpty()) {
            const QString targetName = QFileInfo(m_selectedWallpaper).fileName();
            for (int i = 0; i < m_wallpaperGallery->count(); ++i) {
                auto* item = m_wallpaperGallery->item(i);
                const QString itemPath = item->data(Qt::UserRole).toString();
                if (itemPath == m_selectedWallpaper || (!targetName.isEmpty() && QFileInfo(itemPath).fileName() == targetName)) {
                    m_wallpaperGallery->blockSignals(true);
                    m_wallpaperGallery->setCurrentRow(i);
                    m_wallpaperGallery->blockSignals(false);
                    m_selectedWallpaper = itemPath;
                    refreshWallpaperPreview();
                    break;
                }
            }
        }
    }

    void applyAndSave() {
        m_cfg.appearance().themeMode = static_cast<giri::shell::ThemeMode>(m_themeBox->currentIndex());
        m_cfg.appearance().surfaceStyle = static_cast<giri::shell::SurfaceStyle>(m_surfaceBox->currentIndex());
        m_cfg.appearance().cornerRadius = static_cast<giri::shell::CornerRadiusStyle>(m_cornerBox->currentIndex());
        if (!m_selectedAccent.isEmpty()) {
            m_cfg.appearance().accentHex = m_selectedAccent.toStdString();
        }
        m_cfg.appearance().transparencyIntensity = m_transSlider->value();
        m_cfg.appearance().blurIntensity = m_blurSlider->value();
        m_cfg.appearance().reducedMotion = m_reducedChk->isChecked();
        m_cfg.desktop().dockSize = static_cast<giri::shell::DockSize>(m_dockSizeBox->currentIndex());
        m_cfg.desktop().dockIconSize = m_iconSpin->value();
        m_cfg.desktop().dockAutoHide = m_autoHideChk->isChecked();
        m_cfg.desktop().clock24h = m_clock24Chk->isChecked();
        m_cfg.desktop().showSeconds = m_showSecChk->isChecked();
        m_topbarModel.config().clock24h = m_clock24Chk->isChecked();
        m_topbarModel.config().showSeconds = m_showSecChk->isChecked();
        if (m_dateFmtBox) m_topbarModel.config().dateFormat = m_dateFmtBox->currentText().toStdString();
        if (m_tbSearchChk) m_topbarModel.config().showSearchShortcut = m_tbSearchChk->isChecked();
        if (m_tbNotifLeftChk) m_topbarModel.config().showNotificationsShortcut = m_tbNotifLeftChk->isChecked();
        if (m_tbMicChk) m_topbarModel.config().showMicIndicator = m_tbMicChk->isChecked();
        if (m_tbBtChk) m_topbarModel.config().showBluetoothIndicator = m_tbBtChk->isChecked();
        if (m_tbBrightChk) m_topbarModel.config().showBrightnessIndicator = m_tbBrightChk->isChecked();
        if (m_tbRecChk) m_topbarModel.config().showRecordingIndicator = m_tbRecChk->isChecked();
        if (m_notifChk) m_cfg.desktop().notificationsEnabled = m_notifChk->isChecked();
        m_cfg.desktop().lockTimeoutSeconds = m_lockTimeoutBox->currentText().toInt();
        if (m_a11yOrcaChk) m_a11yCfg.screenReaderEnabled = m_a11yOrcaChk->isChecked();
        if (m_a11yOskChk) m_a11yCfg.oskEnabled = m_a11yOskChk->isChecked();
        if (m_a11yOskLayoutBox) m_a11yCfg.oskLayout = m_a11yOskLayoutBox->currentData().toString().toStdString();
        if (m_a11yTtsChk) m_a11yCfg.ttsEnabled = m_a11yTtsChk->isChecked();
        if (m_a11yTtsRateSlider) m_a11yCfg.ttsRate = m_a11yTtsRateSlider->value();
        if (m_a11yTtsVoiceEdit) m_a11yCfg.ttsVoice = m_a11yTtsVoiceEdit->text().trimmed().toStdString();
        if (m_a11yTtsNotifChk) m_a11yCfg.ttsSpeakNotifications = m_a11yTtsNotifChk->isChecked();
        if (m_a11ySttConsentChk) m_a11yCfg.sttConsentGranted = m_a11ySttConsentChk->isChecked();
        if (m_a11ySttChk) m_a11yCfg.sttEnabled = m_a11ySttChk->isChecked();
        if (m_a11yHighContrastChk) m_a11yCfg.highContrast = m_a11yHighContrastChk->isChecked();
        if (m_a11yTextScaleSpin) m_a11yCfg.textScalePct = m_a11yTextScaleSpin->value();
        if (m_a11yCursorSizeBox) m_a11yCfg.cursorSize = m_a11yCursorSizeBox->currentText().toInt();
        if (m_a11yMagChk) m_a11yCfg.magnifierEnabled = m_a11yMagChk->isChecked();
        if (m_a11yMagZoomSlider) m_a11yCfg.magnifierZoomPct = m_a11yMagZoomSlider->value();
        m_a11yCfg.reducedMotion = m_reducedChk->isChecked();
        if (m_a11yStickyChk) m_a11yCfg.stickyKeys = m_a11yStickyChk->isChecked();
        if (m_a11ySlowChk) m_a11yCfg.slowKeys = m_a11ySlowChk->isChecked();
        if (m_a11yBounceChk) m_a11yCfg.bounceKeys = m_a11yBounceChk->isChecked();
        if (m_a11yMouseKeysChk) m_a11yCfg.mouseKeys = m_a11yMouseKeysChk->isChecked();
        if (m_a11yVisualBellChk) m_a11yCfg.visualBell = m_a11yVisualBellChk->isChecked();
        if (m_a11yMonoAudioChk) m_a11yCfg.monoAudio = m_a11yMonoAudioChk->isChecked();
        if (m_a11yCaptionsChk) m_a11yCfg.captionsEnabled = m_a11yCaptionsChk->isChecked();
        if (m_a11yCaptionSizeSpin) m_a11yCfg.captionFontSize = m_a11yCaptionSizeSpin->value();
        m_cfg.commitPreview();
        bool ok = m_store.save(m_cfg, m_dock);
        ok = m_topbarModel.saveToFile(giri::shell::TopbarModel::defaultConfigPath(m_store.configDir())) && ok;
        ok = giri::shell::AccessibilityConfig::save(
            giri::shell::AccessibilityConfig::defaultPath(m_store.configDir()), m_a11yCfg) && ok;
        // Apply live system backends (XKB, Dunst pause/unpause, Orca, OSK, Magnifier, xset idle timeout)
        if (!qEnvironmentVariableIsSet("QT_QPA_PLATFORM") || qEnvironmentVariable("QT_QPA_PLATFORM") != QStringLiteral("offscreen")) {
            giri_sys_a11y_xkb_t xkb{};
            xkb.sticky_keys = m_a11yCfg.stickyKeys;
            xkb.slow_keys = m_a11yCfg.slowKeys;
            xkb.bounce_keys = m_a11yCfg.bounceKeys;
            xkb.mouse_keys = m_a11yCfg.mouseKeys;
            xkb.visual_bell = m_a11yCfg.visualBell;
            (void)giri_sys_apply_a11y_xkb(&xkb);
            const QString dunstctl = findFirstExecutable({QStringLiteral("dunstctl")});
            if (!dunstctl.isEmpty()) {
                (void)QProcess::startDetached(dunstctl, {QStringLiteral("set-paused"), m_cfg.desktop().notificationsEnabled ? QStringLiteral("false") : QStringLiteral("true")});
            }
            const QString xset = findFirstExecutable({QStringLiteral("xset")});
            if (!xset.isEmpty()) {
                (void)QProcess::startDetached(xset, {QStringLiteral("s"), QString::number(m_cfg.desktop().lockTimeoutSeconds)});
            }
            if (m_a11yCfg.screenReaderEnabled) {
                if (QProcess::execute(QStringLiteral("pgrep"), {QStringLiteral("-x"), QStringLiteral("orca")}) != 0) {
                    const QString orca = findFirstExecutable({QStringLiteral("orca")});
                    if (!orca.isEmpty()) (void)QProcess::startDetached(orca, {QStringLiteral("--replace")});
                }
            } else {
                (void)QProcess::execute(QStringLiteral("pkill"), {QStringLiteral("-x"), QStringLiteral("orca")});
            }
            if (m_a11yCfg.oskEnabled) {
                if (QProcess::execute(QStringLiteral("pgrep"), {QStringLiteral("-x"), QStringLiteral("giri-osk-native")}) != 0) {
                    const QString osk = findFirstExecutable({QStringLiteral("giri-osk-native")});
                    if (!osk.isEmpty()) {
                        QStringList args{QStringLiteral("--layout"), QString::fromStdString(m_a11yCfg.oskLayout)};
                        if (m_a11yCfg.highContrast) args << QStringLiteral("--high-contrast");
                        (void)QProcess::startDetached(osk, args);
                    }
                }
            }
            if (m_a11yCfg.magnifierEnabled) {
                const QString osk = findFirstExecutable({QStringLiteral("giri-osk-native")});
                if (!osk.isEmpty()) {
                    (void)QProcess::startDetached(osk, {QStringLiteral("--magnifier"), QStringLiteral("--zoom"), QString::number(m_a11yCfg.magnifierZoomPct)});
                }
            }
            // Synchronize Openbox window-manager decorations with Light/Dark mode
            const bool isLight = (m_cfg.appearance().themeMode == giri::shell::ThemeMode::Light);
            const QString targetObTheme = isLight ? QStringLiteral("Giri-Elegance-Light") : QStringLiteral("Giri-Elegance");
            const bool themeExists =
                QFileInfo::exists(QStringLiteral("/usr/share/themes/") + targetObTheme + QStringLiteral("/openbox-3/themerc")) ||
                QFileInfo::exists(QDir::homePath() + QStringLiteral("/.themes/") + targetObTheme + QStringLiteral("/openbox-3/themerc"));
            if (themeExists) {
                const QString xdgCfg = qEnvironmentVariable("XDG_CONFIG_HOME");
                const QString rcPath = (xdgCfg.isEmpty() ? (QDir::homePath() + QStringLiteral("/.config")) : xdgCfg) + QStringLiteral("/openbox/rc.xml");
                if (!QFileInfo::exists(rcPath) && QFileInfo::exists(QStringLiteral("/etc/skel/.config/openbox/rc.xml"))) {
                    QDir().mkpath(QFileInfo(rcPath).absolutePath());
                    (void)QFile::copy(QStringLiteral("/etc/skel/.config/openbox/rc.xml"), rcPath);
                }
                QFileInfo rcInfo(rcPath);
                if (rcInfo.exists() && !rcInfo.isSymLink()) {
                    QFile rf(rcPath);
                    if (rf.open(QIODevice::ReadOnly | QIODevice::Text)) {
                        QString xml = QString::fromUtf8(rf.readAll());
                        rf.close();
                        const int tStart = xml.indexOf(QStringLiteral("<theme>"));
                        const int tEnd = (tStart >= 0) ? xml.indexOf(QStringLiteral("</theme>"), tStart) : -1;
                        if (tStart >= 0 && tEnd > tStart) {
                            const int nStart = xml.indexOf(QStringLiteral("<name>"), tStart);
                            const int nEnd = (nStart >= 0 && nStart < tEnd) ? xml.indexOf(QStringLiteral("</name>"), nStart) : -1;
                            if (nStart >= 0 && nEnd > nStart) {
                                xml.replace(nStart + 6, nEnd - (nStart + 6), targetObTheme);
                                (void)giri::shell::ConfigStore::atomicWriteFile(rcPath.toStdString(), xml.toStdString());
                                const QString obBin = findFirstExecutable({QStringLiteral("openbox")});
                                if (!obBin.isEmpty()) {
                                    (void)QProcess::startDetached(obBin, {QStringLiteral("--reconfigure")});
                                }
                            }
                        }
                    }
                }
            }
        }
        if (!m_selectedWallpaper.isEmpty() && QFileInfo::exists(m_selectedWallpaper)) {
            ok = saveCurrentWallpaper(m_selectedWallpaper, m_selectedWallpaperMode, m_wallpaperUserSelected) && ok;
        }
        m_cfg.beginPreview();
        m_statusMsg->setText(ok ? QStringLiteral("Settings saved to ~/.config/giri/") : QStringLiteral("Failed to save settings."));
    }
};

} // namespace

int main(int argc, char* argv[]) {
    bool verify = false;
    int sectionIdx = 0;
    std::string previewOut;
    for (int i = 1; i < argc; ++i) {
        std::string arg(argv[i]);
        if (arg == "--verify") {
            verify = true;
            if (std::getenv("QT_QPA_PLATFORM") == nullptr) {
                qputenv("QT_QPA_PLATFORM", QByteArrayLiteral("offscreen"));
            }
        } else if (arg == "--section" && i + 1 < argc) {
            const char* rawSection = argv[++i];
            errno = 0;
            char* endp = nullptr;
            const long v = std::strtol(rawSection, &endp, 10);
            if (errno == 0 && endp != rawSection && *endp == '\0') {
                sectionIdx = std::clamp(static_cast<int>(v), 0, kTotalSections - 1);
            }
        } else if (arg == "--preview-frame" && i + 1 < argc) {
            previewOut = argv[++i];
        }
    }
    QApplication app(argc, argv);
    const QString sockName = QStringLiteral("giri-settings-%1").arg(qEnvironmentVariable("USER", QStringLiteral("user")));
    if (!verify && previewOut.empty()) {
        QLocalSocket probe;
        probe.connectToServer(sockName);
        if (probe.waitForConnected(150)) {
            const QByteArray payload = QStringLiteral("ACTIVATE:%1\n").arg(sectionIdx).toUtf8();
            probe.write(payload);
            probe.flush();
            probe.waitForBytesWritten(150);
            probe.disconnectFromServer();
            return 0;
        }
    }
    GiriSettingsWindow win(verify);
    if (sectionIdx > 0) {
        win.selectSection(sectionIdx);
    }
    if (verify) {
        if (!win.selfVerify()) {
            return 1;
        }
        std::cout << "GIRI_CONTROL_NATIVE_OK sections=" << kTotalSections << "\n";
        return 0;
    }
    if (!previewOut.empty()) {
        QImage img(win.size(), QImage::Format_ARGB32_Premultiplied);
        win.render(&img);
        if (!img.save(QString::fromStdString(previewOut))) {
            return 1;
        }
        std::cout << "GIRI_CONTROL_NATIVE_PREVIEW_OK " << previewOut << "\n";
        return 0;
    }
    QLocalServer server;
    server.setSocketOptions(QLocalServer::UserAccessOption);
    QLocalServer::removeServer(sockName);
    if (server.listen(sockName)) {
        QObject::connect(&server, &QLocalServer::newConnection, &win, [&server, &win]() {
            while (QLocalSocket* client = server.nextPendingConnection()) {
                auto buf = std::make_shared<QByteArray>();
                auto handled = std::make_shared<bool>(false);
                auto process = [client, &win, buf, handled]() {
                    if (*handled) return;
                    buf->append(client->readAll());
                    const int nl = buf->indexOf('\n');
                    if (nl < 0 && client->state() == QLocalSocket::ConnectedState) {
                        return;
                    }
                    *handled = true;
                    const QString msg = QString::fromUtf8(nl >= 0 ? buf->left(nl) : *buf).trimmed();
                    if (msg.startsWith(QStringLiteral("ACTIVATE:"))) {
                        bool ok = false;
                        const int sec = msg.mid(9).toInt(&ok);
                        if (ok && sec >= 0 && sec < kTotalSections) {
                            win.selectSection(sec);
                        }
                    }
                    win.showNormal();
                    win.raise();
                    win.activateWindow();
                    client->deleteLater();
                };
                QObject::connect(client, &QLocalSocket::readyRead, &win, process);
                QObject::connect(client, &QLocalSocket::disconnected, &win, [client, process]() {
                    process();
                    client->deleteLater();
                });
                if (client->bytesAvailable() > 0) {
                    process();
                }
            }
        });
    }
    win.show();
    return app.exec();
}
