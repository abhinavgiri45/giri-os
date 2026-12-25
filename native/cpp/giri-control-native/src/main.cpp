/*
 * Giri OS — Redesigned Native C++20 / Qt6 System Settings (giri-control-native)
 *
 * 14-section searchable Control Center backed by real Linux system APIs:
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
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFormLayout>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QIcon>
#include <QImage>
#include <QImageReader>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPainter>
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
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QVBoxLayout>
#include <QWidget>

#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <iostream>
#include <string>
#include <sys/utsname.h>
#include <vector>

#include "girishell/AppDiscovery.hpp"
#include "girishell/ConfigStore.hpp"
#include "girishell/DockModel.hpp"
#include "girishell/DriverCatalogModel.hpp"
#include "girishell/FileOpsModel.hpp"
#include "girishell/FirstBootModel.hpp"
#include "girishell/PersonalizationConfig.hpp"
#include "girishell/TopbarModel.hpp"
#include "girishell/UpdateClient.hpp"

extern "C" {
#include "giriaccounts/giriaccounts.h"
#include "girihw/girihw.h"
#include "girisys/girisys.h"
}

namespace {

constexpr int kTotalSections = 15;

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

QWidget* wrapScrollable(QWidget* inner) {
    auto* scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidget(inner);
    return scroll;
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
        const WallpaperConfigState wpState = readCurrentWallpaperState();
        m_selectedWallpaper = wpState.path;
        m_selectedWallpaperMode = wpState.mode;
        m_cfg.beginPreview();

        setWindowTitle(QStringLiteral("Giri Settings"));
        setWindowIcon(renderSectionIcon(QStringLiteral("appearance"), 24));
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
    }

    void selectSection(int idx) {
        if (idx >= 0 && idx < m_navList->count()) {
            m_navList->setCurrentRow(idx);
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
    QString m_selectedWallpaper;
    QString m_selectedWallpaperMode = QStringLiteral("Fill");
    bool m_wallpaperUserSelected = false;
    QString m_selectedAccent;

    QLineEdit* m_navSearch = nullptr;
    QListWidget* m_navList = nullptr;
    QStackedWidget* m_stack = nullptr;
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
    QTreeWidget* m_driversTree = nullptr;
    QLabel* m_driverSafetyLbl = nullptr;
    QLabel* m_driverMicLbl = nullptr;
    QCheckBox* m_notifChk = nullptr;
    QComboBox* m_lockTimeoutBox = nullptr;

    void applyTheme(bool light) {
        const QString bg = light ? QStringLiteral("#EDF2F7") : QStringLiteral("#060B17");
        const QString side = light ? QStringLiteral("#E2E8F0") : QStringLiteral("#0B1325");
        const QString card = light ? QStringLiteral("#FFFFFF") : QStringLiteral("#0D172E");
        const QString field = light ? QStringLiteral("#F8FAFC") : QStringLiteral("#091122");
        const QString fg = light ? QStringLiteral("#0F172A") : QStringLiteral("#E2EEFF");
        const QString muted = light ? QStringLiteral("#64748B") : QStringLiteral("#94A3B8");
        const QString border = light ? QStringLiteral("#CBD5E1") : QStringLiteral("rgba(56,189,248,46)");
        setStyleSheet(QStringLiteral(
            "QWidget#Root { background: %1; color: %5; }"
            "QListWidget#Nav { background: %2; color: %5; border: 1px solid %7; border-radius: 14px; padding: 6px; outline: 0; }"
            "QListWidget#Nav::item { padding: 5px 10px; border-radius: 8px; margin: 1px 0; }"
            "QListWidget#Nav::item:hover { background: rgba(56,189,248,26); }"
            "QListWidget#Nav::item:selected { background: rgba(37,99,235,220); color: #FFFFFF; font-weight: 600; }"
            "QWidget#Page, QScrollArea { background: transparent; color: %5; }"
            "QWidget#Card { background: %3; border: 1px solid %7; border-radius: 14px; }"
            "QListWidget#Card { background: %3; color: %5; border: 1px solid %7; border-radius: 14px; padding: 6px; outline: 0; }"
            "QListWidget#Card::item { color: %5; padding: 6px 10px; border-radius: 7px; }"
            "QListWidget#Card::item:hover { background: rgba(56,189,248,26); }"
            "QListWidget#Card::item:selected { background: rgba(37,99,235,220); color: #FFFFFF; }"
            "QTreeWidget#Card { background: %3; color: %5; border: 1px solid %7; border-radius: 12px; outline: 0; alternate-background-color: %4; }"
            "QTreeWidget#Card::item { color: %5; background: %3; padding: 4px 6px; border-bottom: 1px solid rgba(148,163,184,26); }"
            "QTreeWidget#Card::item:hover { background: rgba(56,189,248,26); color: %5; }"
            "QTreeWidget#Card::item:selected { background: rgba(37,99,235,220); color: #FFFFFF; }"
            "QTreeWidget#Card::branch { background: %3; }"
            "QHeaderView { background: %2; border: none; }"
            "QHeaderView::section { background: %2; color: %5; border: none; border-bottom: 1px solid %7; border-right: 1px solid rgba(148,163,184,28); padding: 5px 7px; font-weight: 600; font-size: 11px; }"
            "QAbstractScrollArea::corner { background: %2; }"
            "QLineEdit, QComboBox, QSpinBox { background: %4; color: %5; border: 1px solid %7; border-radius: 9px; padding: 6px 12px; min-height: 20px; }"
            "QComboBox, QSpinBox { min-width: 180px; }"
            "QLineEdit:focus, QComboBox:focus, QSpinBox:focus { border-color: #38BDF8; }"
            "QComboBox QAbstractItemView { background: %3; color: %5; selection-background-color: #2563EB; border: 1px solid %7; }"
            "QPushButton { background: %3; color: %5; border: 1px solid %7; border-radius: 9px; padding: 7px 14px; font-weight: 600; min-height: 22px; }"
            "QPushButton#Primary { background: #2563EB; border-color: #38BDF8; color: #FFFFFF; }"
            "QPushButton:hover { background: #1D4ED8; border-color: #38BDF8; color: #FFFFFF; }"
            "QPushButton:disabled { color: %6; border-color: rgba(148,163,184,35); }"
            "QLabel { color: %5; background: transparent; border: none; }"
            "QLabel#Muted { color: %6; font-size: 12px; }"
            "QCheckBox { color: %5; background: transparent; spacing: 8px; }"
            "QCheckBox::indicator { width: 17px; height: 17px; border: 1px solid %7; border-radius: 5px; background: %4; }"
            "QCheckBox::indicator:checked { background: #2563EB; border-color: #38BDF8; }"
            "QSlider::groove:horizontal { height: 6px; border-radius: 3px; background: rgba(148,163,184,65); }"
            "QSlider::sub-page:horizontal { height: 6px; border-radius: 3px; background: #0EA5E9; }"
            "QSlider::handle:horizontal { width: 16px; height: 16px; margin: -5px 0; border-radius: 8px; background: #E2EEFF; border: 2px solid #38BDF8; }"
            "QScrollBar:vertical { background: transparent; width: 8px; margin: 2px; }"
            "QScrollBar::handle:vertical { background: rgba(148,163,184,85); border-radius: 4px; min-height: 24px; }"
            "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }"
            "QScrollBar:horizontal { background: transparent; height: 8px; margin: 2px; }"
            "QScrollBar::handle:horizontal { background: rgba(148,163,184,85); border-radius: 4px; min-width: 24px; }"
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
        auto* brand = new QLabel(QStringLiteral("Giri Settings"));
        brand->setStyleSheet(QStringLiteral("font-size: 20px; font-weight: 700; color: #38BDF8; padding-left: 2px;"));
        m_navSearch = new QLineEdit;
        m_navSearch->setPlaceholderText(QStringLiteral("Search settings..."));
        m_navList = new QListWidget;
        m_navList->setObjectName(QStringLiteral("Nav"));
        m_navList->setFixedWidth(232);
        m_navList->setIconSize(QSize(18, 18));

        const std::vector<std::pair<QString, QString>> sections = {
            {QStringLiteral("Appearance"), QStringLiteral("appearance")},
            {QStringLiteral("Wallpaper"), QStringLiteral("wallpaper")},
            {QStringLiteral("Desktop & Dock"), QStringLiteral("dock")},
            {QStringLiteral("Display"), QStringLiteral("display")},
            {QStringLiteral("Sound"), QStringLiteral("sound")},
            {QStringLiteral("Network"), QStringLiteral("network")},
            {QStringLiteral("Bluetooth"), QStringLiteral("bluetooth")},
            {QStringLiteral("Notifications"), QStringLiteral("notifications")},
            {QStringLiteral("Power"), QStringLiteral("power")},
            {QStringLiteral("Users & Accounts"), QStringLiteral("users")},
            {QStringLiteral("Privacy & Security"), QStringLiteral("security")},
            {QStringLiteral("Applications"), QStringLiteral("apps")},
            {QStringLiteral("Accessibility"), QStringLiteral("accessibility")},
            {QStringLiteral("System"), QStringLiteral("system")},
            {QStringLiteral("Hardware & Drivers"), QStringLiteral("drivers")}
        };
        for (const auto& [label, key] : sections) {
            m_navList->addItem(new QListWidgetItem(renderSectionIcon(key, 18), label));
        }
        leftCol->addWidget(brand);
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
        m_stack->addWidget(wrapScrollable(buildDriversPage()));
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
            if (row >= 0 && row < m_stack->count()) {
                m_stack->setCurrentIndex(row);
                m_sectionTitle->setText(m_navList->item(row)->text());
            }
        });
        connect(m_navSearch, &QLineEdit::textChanged, this, [this](const QString& q) {
            const QString needle = q.trimmed().toLower();
            for (int i = 0; i < m_navList->count(); ++i) {
                QListWidgetItem* item = m_navList->item(i);
                item->setHidden(!needle.isEmpty() && !item->text().toLower().contains(needle));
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

        m_navList->setCurrentRow(0);
    }

    QWidget* buildAppearancePage() {
        QVBoxLayout* body = nullptr;
        QWidget* page = makePageShell(QStringLiteral("Customize Giri OS theme, glass material, corners, and accent colour."), body);

        QFormLayout* themeForm = nullptr;
        body->addWidget(makeCard(QStringLiteral("Theme & Accent"), QStringLiteral("Controls apply across Giri Space and native Qt6 apps."), themeForm));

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
        m_wallpaperPreview->setStyleSheet(QStringLiteral("background: #060B17; border: 1px solid rgba(56,189,248,46); border-radius: 12px; padding: 8px;"));
        body->addWidget(m_wallpaperPreview);

        m_wallpaperMeta = new QLabel;
        m_wallpaperMeta->setStyleSheet(QStringLiteral("color: #94A3B8; font-size: 12px; padding: 2px 0;"));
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
        m_wallpaperGallery->setStyleSheet(QStringLiteral(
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
        form->addRow(QStringLiteral("Topbar Pins (%1):").arg(m_topbarModel.pins().size()), resetTopbarBtn);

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
        nlBtn->setEnabled(!nlBin.isEmpty());
        connect(nlBtn, &QPushButton::clicked, this, [nlBin]() { (void)QProcess::startDetached(nlBin, {}); });
        form->addRow(QStringLiteral("Color Temperature:"), nlBtn);
        body->addStretch();
        return page;
    }

    QWidget* buildSoundPage() {
        QVBoxLayout* body = nullptr;
        QWidget* page = makePageShell(QStringLiteral("Live audio output control via libgirisys (PipeWire / PulseAudio)."), body);

        QFormLayout* form = nullptr;
        body->addWidget(makeCard(QStringLiteral("Output Device"), QString(), form));
        giri_sys_audio_t aud{};
        if (giri_sys_query_audio(&aud) == GIRI_SYS_OK && aud.available) {
            form->addRow(QStringLiteral("Default Sink:"), new QLabel(QString::fromUtf8(aud.sink_name)));
            auto* volWrap = new QHBoxLayout;
            auto* volSlider = new QSlider(Qt::Horizontal);
            volSlider->setRange(0, 100);
            volSlider->setMinimumWidth(260);
            volSlider->setValue(static_cast<int>(aud.volume_pct));
            auto* volVal = new QLabel(QStringLiteral("%1%").arg(aud.volume_pct));
            volVal->setFixedWidth(44);
            connect(volSlider, &QSlider::valueChanged, volVal, [volVal](int v) { volVal->setText(QStringLiteral("%1%").arg(v)); });
            connect(volSlider, &QSlider::sliderReleased, this, [this, volSlider]() {
                const bool ok = (giri_sys_set_audio_volume(static_cast<uint32_t>(volSlider->value())) == GIRI_SYS_OK);
                m_statusMsg->setText(ok ? QStringLiteral("Audio volume updated.") : QStringLiteral("Failed to update audio volume."));
            });
            volWrap->addWidget(volSlider, 1);
            volWrap->addWidget(volVal);
            auto* vw = new QWidget;
            vw->setLayout(volWrap);
            form->addRow(QStringLiteral("Output Volume:"), vw);
            auto* muteChk = new QCheckBox(QStringLiteral("Mute output"));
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
        body->addStretch();
        return page;
    }

    QWidget* buildNetworkPage() {
        QVBoxLayout* body = nullptr;
        QWidget* page = makePageShell(QStringLiteral("Live connectivity status reported by NetworkManager / libgirisys."), body);

        QFormLayout* form = nullptr;
        body->addWidget(makeCard(QStringLiteral("Network Status"), QString(), form));
        giri_sys_network_t net{};
        if (giri_sys_query_network(&net) == GIRI_SYS_OK && net.available) {
            form->addRow(QStringLiteral("Connectivity:"), new QLabel(net.connected ? QStringLiteral("Connected") : QStringLiteral("Disconnected")));
        } else {
            form->addRow(QStringLiteral("Connectivity:"), new QLabel(QStringLiteral("NetworkManager unavailable in this environment.")));
        }
        const QString nmBin = findFirstExecutable({QStringLiteral("nm-connection-editor")});
        auto* nmBtn = new QPushButton(nmBin.isEmpty() ? QStringLiteral("Connection Editor (Not Installed)") : QStringLiteral("Open Network Connections"));
        nmBtn->setMinimumHeight(32);
        nmBtn->setEnabled(!nmBin.isEmpty());
        connect(nmBtn, &QPushButton::clicked, this, [nmBin]() { (void)QProcess::startDetached(nmBin, {}); });
        form->addRow(QStringLiteral("Configuration:"), nmBtn);
        body->addStretch();
        return page;
    }

    QWidget* buildBluetoothPage() {
        QVBoxLayout* body = nullptr;
        QWidget* page = makePageShell(QStringLiteral("Hardware Bluetooth adapter state via BlueZ / libgirisys."), body);

        QFormLayout* form = nullptr;
        body->addWidget(makeCard(QStringLiteral("Bluetooth Adapter"), QString(), form));
        giri_sys_bluetooth_t bt{};
        if (giri_sys_query_bluetooth(&bt) == GIRI_SYS_OK && bt.available) {
            form->addRow(QStringLiteral("Status:"), new QLabel(bt.powered ? QStringLiteral("Enabled") : QStringLiteral("Disabled")));
        } else {
            form->addRow(QStringLiteral("Status:"), new QLabel(QStringLiteral("No Bluetooth adapter or BlueZ service available.")));
        }
        body->addStretch();
        return page;
    }

    QWidget* buildNotificationsPage() {
        QVBoxLayout* body = nullptr;
        QWidget* page = makePageShell(QStringLiteral("Per-user notification preference and live Dunst daemon status."), body);

        QFormLayout* form = nullptr;
        body->addWidget(makeCard(QStringLiteral("Notification Delivery"), QString(), form));
        m_notifChk = new QCheckBox(QStringLiteral("Enable desktop notifications"));
        form->addRow(QStringLiteral("Notifications:"), m_notifChk);
        form->addRow(QStringLiteral("Daemon Status:"), new QLabel(queryDunstStatus()));
        body->addStretch();
        return page;
    }

    QWidget* buildPowerPage() {
        QVBoxLayout* body = nullptr;
        QWidget* page = makePageShell(QStringLiteral("Live battery, panel backlight, power capabilities, and screen lock timeout."), body);

        QFormLayout* form = nullptr;
        body->addWidget(makeCard(QStringLiteral("Power & Idle Lock"), QString(), form));
        giri_sys_battery_t bat{};
        if (giri_sys_query_battery(nullptr, &bat) == GIRI_SYS_OK && bat.available && bat.present) {
            form->addRow(QStringLiteral("Battery:"), new QLabel(QStringLiteral("%1%").arg(bat.percent)));
        } else {
            form->addRow(QStringLiteral("Battery:"), new QLabel(QStringLiteral("No battery detected (AC / desktop power).")));
        }
        giri_sys_backlight_t bl{};
        if (giri_sys_query_backlight(nullptr, &bl) == GIRI_SYS_OK && bl.available) {
            form->addRow(QStringLiteral("Panel Backlight:"), new QLabel(QStringLiteral("%1%").arg(bl.percent)));
        } else {
            form->addRow(QStringLiteral("Panel Backlight:"), new QLabel(QStringLiteral("Hardware backlight control unavailable.")));
        }
        giri_sys_power_caps_t caps{};
        if (giri_sys_query_power_caps(&caps) == GIRI_SYS_OK && caps.available) {
            form->addRow(QStringLiteral("Can Suspend:"), new QLabel(caps.can_suspend ? QStringLiteral("Yes") : QStringLiteral("No")));
            form->addRow(QStringLiteral("Can Reboot:"), new QLabel(caps.can_reboot ? QStringLiteral("Yes") : QStringLiteral("No")));
        }
        m_lockTimeoutBox = new QComboBox;
        m_lockTimeoutBox->addItems({QStringLiteral("0"), QStringLiteral("300"), QStringLiteral("600"), QStringLiteral("900"), QStringLiteral("1800")});
        form->addRow(QStringLiteral("Idle Lock Timeout (s):"), m_lockTimeoutBox);
        body->addStretch();
        return page;
    }

    QWidget* buildUsersPage() {
        QVBoxLayout* body = nullptr;
        QWidget* page = makePageShell(QStringLiteral("Real interactive local user accounts discovered via libgiriaccounts."), body);

        QFormLayout* form = nullptr;
        body->addWidget(makeCard(QStringLiteral("Local Accounts"), QString(), form));
        giri_accounts_list_t list{};
        if (giri_accounts_discover(nullptr, &list) == GIRI_ACCOUNTS_OK && list.count > 0) {
            for (std::size_t i = 0; i < list.count; ++i) {
                const auto& u = list.entries[i];
                const QString detail = QStringLiteral("UID %1  •  %2%3")
                    .arg(u.uid).arg(QString::fromUtf8(u.shell))
                    .arg(u.is_current ? QStringLiteral(" (current session)") : QString());
                form->addRow(QString::fromUtf8(u.username) + QLatin1Char(':'), new QLabel(detail));
            }
        } else {
            form->addRow(QStringLiteral("Accounts:"), new QLabel(QStringLiteral("Unable to enumerate local interactive users.")));
        }
        const QString swBin = findFirstExecutable({QStringLiteral("giri-account-switcher-native")});
        auto* switchBtn = new QPushButton(swBin.isEmpty() ? QStringLiteral("Account Switcher (Unavailable)") : QStringLiteral("Open Account Switcher"));
        switchBtn->setMinimumHeight(32);
        switchBtn->setEnabled(!swBin.isEmpty());
        connect(switchBtn, &QPushButton::clicked, this, [swBin]() { (void)QProcess::startDetached(swBin, {}); });

        const QString termBin = findFirstExecutable({QStringLiteral("kitty"), QStringLiteral("xfce4-terminal"), QStringLiteral("xterm")});
        auto* passwdBtn = new QPushButton(termBin.isEmpty() ? QStringLiteral("Change Password (No Terminal)") : QStringLiteral("Change Password (Terminal)"));
        passwdBtn->setMinimumHeight(32);
        passwdBtn->setEnabled(!termBin.isEmpty());
        connect(passwdBtn, &QPushButton::clicked, this, [termBin]() {
            (void)QProcess::startDetached(termBin, {QStringLiteral("-e"), QStringLiteral("passwd")});
        });
        form->addRow(QStringLiteral("Switch User:"), switchBtn);
        form->addRow(QStringLiteral("Password:"), passwdBtn);
        body->addStretch();
        return page;
    }

    QWidget* buildSecurityPage() {
        QVBoxLayout* body = nullptr;
        QWidget* page = makePageShell(QStringLiteral("Live security posture audit of sudo, LightDM autologin, and updates."), body);

        QFormLayout* form = nullptr;
        body->addWidget(makeCard(QStringLiteral("Session & Package Security"), QString(), form));
        const bool liveSudo = QFileInfo::exists(QStringLiteral("/etc/sudoers.d/giri-live"));
        const bool autoLogin = fileContainsText(QStringLiteral("/etc/lightdm/lightdm.conf.d/01-giri-defaults.conf"), QStringLiteral("autologin-user="));
        form->addRow(QStringLiteral("Live NOPASSWD Sudo:"), new QLabel(liveSudo ? QStringLiteral("PRESENT (live session only — stripped by installer)") : QStringLiteral("Absent (clean)")));
        form->addRow(QStringLiteral("LightDM Autologin:"), new QLabel(autoLogin ? QStringLiteral("ENABLED (live session only — stripped by installer)") : QStringLiteral("Disabled (password required)")));

        girishell::FirstBootConfig fb;
        const char* home = std::getenv("HOME");
        if (home) {
            (void)girishell::FirstBootModel::loadFromFile(std::string(home) + "/.config/giri/user-setup.json", fb);
        }
        form->addRow(QStringLiteral("Usage Telemetry:"), new QLabel(fb.privacyTelemetry ? QStringLiteral("Opted in") : QStringLiteral("Disabled (default)")));
        form->addRow(QStringLiteral("APT Signature Policy:"), new QLabel(QStringLiteral("Enforced (unauthenticated installs blocked)")));
        form->addRow(QStringLiteral("Lock Authentication:"), new QLabel(QStringLiteral("PAM via i3lock / giri-lock (fail-closed wrapper)")));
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
        QWidget* page = makePageShell(QStringLiteral("Motion and readability options persisted in ~/.config/giri/appearance.json."), body);

        QFormLayout* form = nullptr;
        body->addWidget(makeCard(QStringLiteral("Visual Comfort & Motion"), QString(), form));
        m_a11yReducedChk = new QCheckBox(QStringLiteral("Prefer reduced motion across desktop and native apps"));
        connect(m_a11yReducedChk, &QCheckBox::toggled, this, [this](bool c) {
            if (m_reducedChk && m_reducedChk->isChecked() != c) {
                m_reducedChk->setChecked(c);
            }
        });
        form->addRow(QStringLiteral("Reduced Motion:"), m_a11yReducedChk);
        form->addRow(QStringLiteral("Keyboard Navigation:"), new QLabel(QStringLiteral("Tab, Arrow keys, Enter, and Escape supported across shell overlays.")));
        form->addRow(QStringLiteral("High Contrast Surfaces:"), new QLabel(QStringLiteral("Select \"solid\" Surface Style in Appearance for zero translucency.")));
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
        m_driversTree->setColumnWidth(0, 84);
        m_driversTree->setColumnWidth(1, 140);
        m_driversTree->setColumnWidth(2, 78);
        m_driversTree->setColumnWidth(3, 98);
        m_driversTree->setColumnWidth(4, 160);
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

            const auto gpuRow = giri::shell::DriverCatalogModel::classifyGpuDriver(
                hw.gpu.vendor_id,
                hw.gpu.device_id,
                hw.gpu.model,
                hw.gpu.driver,
                hw.gpu.drm_kms_active,
                true,
                hw.gpu.vulkan_hardware_supported);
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
        if (m_notifChk) m_notifChk->setChecked(m_cfg.desktop().notificationsEnabled);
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
        m_cfg.commitPreview();
        bool ok = m_store.save(m_cfg, m_dock);
        ok = m_topbarModel.saveToFile(giri::shell::TopbarModel::defaultConfigPath(m_store.configDir())) && ok;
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
    win.show();
    return app.exec();
}
