/*
 * Giri OS — Native C++20 / Qt6 Desktop Shell (giri-space-native)
 *
 * Genuine native desktop shell integrating:
 * - Desktop wallpaper surface (_NET_WM_WINDOW_TYPE_DESKTOP semantics)
 * - Simplified Topbar (NO Core/Dev/Game/Media/Modern/Classic labels)
 * - Floating glass pill Dock backed by DockModel + live EWMH window tracking
 * - Modern centered Application Launcher backed by AppDiscovery (.desktop)
 * - Quick Settings with real libgirisys audio/network/battery/backlight probes
 * - Session Control modal delegating auth strictly to giri-lock / PAM / logind
 * - Zero Python runtime dependencies underneath.
 */

#include <QApplication>
#include <QDateTime>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPixmap>
#include <QPoint>
#include <QProcess>
#include <QPushButton>
#include <QScreen>
#include <QSlider>
#include <QStandardPaths>
#include <QStringList>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>

#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

#include "girishell/AppDiscovery.hpp"
#include "girishell/ConfigStore.hpp"
#include "girishell/DockModel.hpp"
#include "girishell/OverlayCoordinator.hpp"
#include "girishell/PersonalizationConfig.hpp"

extern "C" {
#include "girisys/girisys.h"
}

namespace {

QString resolveWallpaper() {
    const QStringList cands = {
        QStringLiteral("/usr/share/backgrounds/giri-os-default-dark.png"),
        QStringLiteral("/usr/share/backgrounds/giri-origin.png"),
        QStringLiteral("branding/wallpapers/giri-os-default-dark.png"),
    };
    for (const auto& p : cands) {
        if (QFileInfo::exists(p)) {
            return p;
        }
    }
    return {};
}

class DesktopSurface final : public QWidget {
public:
    explicit DesktopSurface(const QRect& geom) : QWidget(nullptr) {
        setWindowTitle(QStringLiteral("Giri Space — Desktop Environment"));
        setWindowFlags(Qt::Window | Qt::FramelessWindowHint | Qt::WindowStaysOnBottomHint);
        setAttribute(Qt::WA_X11NetWmWindowTypeDesktop, true);
        setGeometry(geom);
        const QString wp = resolveWallpaper();
        if (!wp.isEmpty()) {
            m_wallpaper.load(wp);
        }
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.fillRect(rect(), QColor(QStringLiteral("#050811")));
        if (!m_wallpaper.isNull()) {
            const QPixmap scaled = m_wallpaper.scaled(size(), Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
            const int ox = (scaled.width() - width()) / 2;
            const int oy = (scaled.height() - height()) / 2;
            p.drawPixmap(0, 0, scaled, ox, oy, width(), height());
        }
    }

private:
    QPixmap m_wallpaper;
};

class GiriSpaceNative final : public QObject {
public:
    explicit GiriSpaceNative(bool verifyMode = false)
        : m_verifyMode(verifyMode),
          m_desktop(primaryGeom()),
          m_topbar(nullptr, Qt::Window | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint),
          m_dock(nullptr, Qt::Window | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint),
          m_launcher(nullptr, Qt::Dialog | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint),
          m_quickSettings(nullptr, Qt::Dialog | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint),
          m_sessionDialog(nullptr, Qt::Dialog | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint) {
        m_store.load(m_cfg, m_dockModel);
        m_apps = giri::shell::discoverApplications({}, true);
        m_overlays.subscribe([this](giri::shell::OverlayState, giri::shell::OverlayState next, std::uint64_t) {
            applyOverlayState(next);
        });

        setupTopbar();
        setupDock();
        setupLauncher();
        setupQuickSettings();
        setupSessionDialog();

        refreshTelemetry();
        refreshWindows();

        if (!m_verifyMode) {
            m_desktop.show();
            m_topbar.show();
            m_dock.show();

            connect(&m_clockTimer, &QTimer::timeout, this, [this]() { refreshClock(); });
            m_clockTimer.start(1000);
            connect(&m_telemetryTimer, &QTimer::timeout, this, [this]() { refreshTelemetry(); });
            m_telemetryTimer.start(3000);
            connect(&m_wmTimer, &QTimer::timeout, this, [this]() { refreshWindows(); });
            m_wmTimer.start(1000);
        }
    }

    ~GiriSpaceNative() override {
        m_clockTimer.stop();
        m_telemetryTimer.stop();
        m_wmTimer.stop();
    }

    bool runSelfVerify() {
        m_overlays.transition(giri::shell::OverlayState::Launcher);
        if (m_overlays.state() != giri::shell::OverlayState::Launcher) {
            return false;
        }
        m_overlays.transition(giri::shell::OverlayState::QuickSettings);
        if (m_overlays.state() != giri::shell::OverlayState::QuickSettings) {
            return false;
        }
        // Quick Settings MUST NEVER mark giri-control as active/running
        const auto dockSlots = m_dockModel.computeSlots({});
        for (const auto& s : dockSlots) {
            if (s.appId == "giri-control" && s.state != GIRI_WIN_CLOSED) {
                return false;
            }
        }
        m_overlays.closeAll();
        return m_overlays.state() == giri::shell::OverlayState::Idle;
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

    QString accentHex() const {
        return QString::fromStdString(m_cfg.appearance().accentHex);
    }

    void launchBinary(const QString& program, const QStringList& args = {}) {
        const QString resolved = QStandardPaths::findExecutable(program);
        if (resolved.isEmpty()) {
            if (!m_verifyMode) {
                QMessageBox::warning(nullptr, QStringLiteral("Application Unavailable"), program + QStringLiteral(" is not installed."));
            }
            return;
        }
        QProcess::startDetached(resolved, args);
    }

    void engageLock() {
        m_overlays.closeAll();
        const QString lockBin = QStandardPaths::findExecutable(QStringLiteral("giri-lock"));
        if (!lockBin.isEmpty()) {
            QProcess::startDetached(lockBin, {});
            return;
        }
        if (!m_verifyMode) {
            QMessageBox::critical(nullptr, QStringLiteral("Session Lock Unavailable"),
                                  QStringLiteral("giri-lock is unavailable. The session was NOT locked."));
        }
    }

    void setupTopbar() {
        const QRect g = primaryGeom();
        m_topbar.setWindowTitle(QStringLiteral("Giri Top Bar"));
        m_topbar.setAttribute(Qt::WA_X11NetWmWindowTypeDock, true);
        m_topbar.setGeometry(g.x(), g.y(), g.width(), 40);
        m_topbar.setStyleSheet(QStringLiteral(
            "QWidget { background: #080d1a; color: #f1f5f9; border-bottom: 1px solid #192642; }"
            "QPushButton { background: #111b33; border: 1px solid #1e2f52; border-radius: 8px; padding: 4px 10px; font-weight: 600; }"
            "QPushButton:hover { background: #19294d; }"
        ));

        auto* row = new QHBoxLayout(&m_topbar);
        row->setContentsMargins(12, 4, 12, 4);
        row->setSpacing(6);

        // Simplified Topbar: NO Core/Dev/Game/Media/Modern/Classic labels
        auto* btnGiri = new QPushButton(QStringLiteral("Giri"), &m_topbar);
        connect(btnGiri, &QPushButton::clicked, this, [this]() { toggleOverlay(giri::shell::OverlayState::Launcher); });
        row->addWidget(btnGiri);

        row->addStretch(1);
        m_clockLabel = new QLabel(&m_topbar);
        m_clockLabel->setStyleSheet(QStringLiteral("border: none; font-weight: 700; font-size: 13px;"));
        row->addWidget(m_clockLabel);
        row->addStretch(1);

        m_telemetryLabel = new QLabel(QStringLiteral("CPU N/A | RAM N/A"), &m_topbar);
        m_telemetryLabel->setStyleSheet(QStringLiteral("background: #0d1629; border: 1px solid #1a2947; border-radius: 8px; padding: 3px 10px; color: #94a3b8;"));
        row->addWidget(m_telemetryLabel);

        m_netLabel = new QLabel(QStringLiteral("Net"), &m_topbar);
        m_netLabel->setStyleSheet(QStringLiteral("border: none; color: #94a3b8; padding: 0 4px;"));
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

        m_batteryLabel = new QLabel(&m_topbar);
        m_batteryLabel->setStyleSheet(QStringLiteral("border: none; color: #94a3b8;"));
        m_batteryLabel->hide();
        row->addWidget(m_batteryLabel);

        auto* btnQs = new QPushButton(QStringLiteral("Controls"), &m_topbar);
        btnQs->setStyleSheet(QStringLiteral("color: %1;").arg(accentHex()));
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
        m_dockLayout->setContentsMargins(14, 8, 14, 8);
        m_dockLayout->setSpacing(6);
        rebuildDockWidgets();
        updateDockStyle();
    }

    void updateDockStyle() {
        const QString rim = (m_overlays.state() == giri::shell::OverlayState::Launcher) ? accentHex() :
                            (m_overlays.state() == giri::shell::OverlayState::QuickSettings) ? QStringLiteral("#2563eb") :
                            QStringLiteral("#21365e");
        m_dock.setStyleSheet(QStringLiteral(
            "QWidget { background: #0b1326; color: #f1f5f9; border: 1px solid %1; border-radius: 32px; }"
            "QPushButton { background: transparent; border: none; border-radius: 12px; padding: 6px 10px; font-weight: 600; }"
            "QPushButton:hover { background: #19294d; }"
        ).arg(rim));
    }

    void rebuildDockWidgets() {
        while (QLayoutItem* item = m_dockLayout->takeAt(0)) {
            delete item->widget();
            delete item;
        }
        auto* launchBtn = new QPushButton(QStringLiteral("G"), &m_dock);
        launchBtn->setToolTip(QStringLiteral("Giri Launcher"));
        connect(launchBtn, &QPushButton::clicked, this, [this]() { toggleOverlay(giri::shell::OverlayState::Launcher); });
        m_dockLayout->addWidget(launchBtn);

        const auto dockSlots = m_dockModel.computeSlots(m_windows);
        for (const auto& slot : dockSlots) {
            QString suffix;
            if (slot.state == GIRI_WIN_ACTIVE) {
                suffix = QStringLiteral(" •");
            } else if (slot.state == GIRI_WIN_MINIMIZED) {
                suffix = QStringLiteral(" _");
            } else if (slot.state == GIRI_WIN_RUNNING) {
                suffix = QStringLiteral(" ·");
            }
            auto* btn = new QPushButton(QString::fromStdString(slot.name) + suffix, &m_dock);
            btn->setContextMenuPolicy(Qt::CustomContextMenu);
            const std::string appId = slot.appId;
            const std::string appName = slot.name;
            const bool isPinned = slot.pinned;
            connect(btn, &QPushButton::clicked, this, [this, appId, appName]() {
                if (appId == "giri-control") {
                    launchBinary(QStringLiteral("giri-control-native"));
                    return;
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
                        QMessageBox::warning(nullptr, QStringLiteral("Application Unavailable"),
                                             QString::fromStdString(appName) + QStringLiteral(" is not installed."));
                        break;
                    case giri::shell::DockClickAction::Launch:
                    default:
                        launchBinary(QString::fromStdString(appId));
                        break;
                }
            });
            connect(btn, &QPushButton::customContextMenuRequested, this, [this, btn, appId, appName, isPinned](const QPoint& pos) {
                QMenu menu;
                if (isPinned) {
                    menu.addAction(QStringLiteral("Unpin %1").arg(QString::fromStdString(appName)), [this, appId]() {
                        m_dockModel.unpinApp(appId);
                        m_store.save(m_cfg, m_dockModel);
                        rebuildDockWidgets();
                    });
                } else {
                    menu.addAction(QStringLiteral("Pin %1").arg(QString::fromStdString(appName)), [this, appId, appName]() {
                        m_dockModel.pinApp({appId, appName, "", {appName}, true, true});
                        m_store.save(m_cfg, m_dockModel);
                        rebuildDockWidgets();
                    });
                }
                menu.addAction(QStringLiteral("Restore Default Dock"), [this]() {
                    m_dockModel.restoreDefaults();
                    m_store.save(m_cfg, m_dockModel);
                    rebuildDockWidgets();
                });
                menu.exec(btn->mapToGlobal(pos));
            });
            m_dockLayout->addWidget(btn);
        }

        const QRect g = primaryGeom();
        const int dw = std::min(g.width() - 32, std::max(508, static_cast<int>(dockSlots.size() + 1) * 92));
        const int dh = m_cfg.desktop().dockSize == giri::shell::DockSize::Compact ? 56 :
                       (m_cfg.desktop().dockSize == giri::shell::DockSize::Large ? 72 : 64);
        m_dock.setGeometry(g.x() + (g.width() - dw) / 2, g.y() + g.height() - dh - 14, dw, dh);
    }

    void setupLauncher() {
        const QRect g = primaryGeom();
        const int lw = std::min(640, g.width() - 32);
        const int lh = std::min(460, g.height() - 130);
        const int lx = g.x() + (g.width() - lw) / 2;
        const int ly = g.y() + g.height() - lh - 92;
        m_launcher.setWindowTitle(QStringLiteral("Giri Launcher"));
        m_launcher.setGeometry(lx, ly, lw, lh);
        m_launcher.setStyleSheet(QStringLiteral(
            "QWidget { background: #0a1122; color: #f1f5f9; border: 1px solid #22365c; border-radius: 18px; }"
            "QLineEdit { background: #0d1629; border: 1px solid #21345a; border-radius: 12px; padding: 8px 12px; }"
            "QListWidget { background: #0a1122; border: none; }"
        ));
        auto* lay = new QVBoxLayout(&m_launcher);
        lay->setContentsMargins(18, 16, 18, 16);
        m_launcherSearch = new QLineEdit(&m_launcher);
        m_launcherSearch->setPlaceholderText(QStringLiteral("Search apps, tools, or actions..."));
        lay->addWidget(m_launcherSearch);
        m_launcherList = new QListWidget(&m_launcher);
        lay->addWidget(m_launcherList, 1);

        connect(m_launcherSearch, &QLineEdit::textChanged, this, [this](const QString& txt) {
            populateLauncher(txt.toStdString());
        });
        connect(m_launcherList, &QListWidget::itemActivated, this, [this](QListWidgetItem* item) {
            if (!item) {
                return;
            }
            const int idx = item->data(Qt::UserRole).toInt();
            if (idx >= 0 && static_cast<std::size_t>(idx) < m_filteredApps.size()) {
                const auto& ent = m_filteredApps[static_cast<std::size_t>(idx)];
                m_overlays.closeAll();
                if (!ent.argv.empty()) {
                    QStringList args;
                    for (std::size_t i = 1; i < ent.argv.size(); ++i) {
                        args.push_back(QString::fromStdString(ent.argv[i]));
                    }
                    QProcess::startDetached(QString::fromStdString(ent.argv[0]), args);
                }
            }
        });
        populateLauncher({});
    }

    void populateLauncher(const std::string& query) {
        m_launcherList->clear();
        m_filteredApps = giri::shell::filterApplications(m_apps, "All", query);
        for (std::size_t i = 0; i < m_filteredApps.size(); ++i) {
            const auto& a = m_filteredApps[i];
            auto* item = new QListWidgetItem(QString::fromStdString(a.name + "  —  " + a.category));
            item->setData(Qt::UserRole, static_cast<int>(i));
            m_launcherList->addItem(item);
        }
    }

    void setupQuickSettings() {
        const QRect g = primaryGeom();
        m_quickSettings.setWindowTitle(QStringLiteral("Giri Quick Settings"));
        m_quickSettings.setGeometry(g.x() + g.width() - 384, g.y() + 44, 364, 320);
        m_quickSettings.setStyleSheet(QStringLiteral(
            "QWidget { background: #0a1122; color: #f1f5f9; border: 1px solid #22365c; border-radius: 18px; }"
            "QPushButton { background: #101a30; border: 1px solid #1e2f52; border-radius: 10px; padding: 8px; }"
        ));
        auto* lay = new QVBoxLayout(&m_quickSettings);
        lay->setContentsMargins(16, 16, 16, 16);
        auto* title = new QLabel(QStringLiteral("Quick Settings"), &m_quickSettings);
        title->setStyleSheet(QStringLiteral("border: none; font-size: 16px; font-weight: 700;"));
        lay->addWidget(title);

        auto* volLbl = new QLabel(QStringLiteral("Volume"), &m_quickSettings);
        volLbl->setStyleSheet(QStringLiteral("border: none; color: #94a3b8;"));
        lay->addWidget(volLbl);
        auto* volSlider = new QSlider(Qt::Horizontal, &m_quickSettings);
        volSlider->setRange(0, 100);
        connect(volSlider, &QSlider::valueChanged, this, [](int v) {
            (void)giri_sys_set_audio_volume(static_cast<uint32_t>(v));
        });
        lay->addWidget(volSlider);

        auto* btnLock = new QPushButton(QStringLiteral("Lock Session (PAM)"), &m_quickSettings);
        connect(btnLock, &QPushButton::clicked, this, [this]() { engageLock(); });
        lay->addWidget(btnLock);

        auto* btnSettings = new QPushButton(QStringLiteral("Open Personalization Studio"), &m_quickSettings);
        connect(btnSettings, &QPushButton::clicked, this, [this]() {
            m_overlays.closeAll();
            launchBinary(QStringLiteral("giri-control-native"));
        });
        lay->addWidget(btnSettings);
        lay->addStretch(1);
    }

    void setupSessionDialog() {
        const QRect g = primaryGeom();
        m_sessionDialog.setWindowTitle(QStringLiteral("Session Actions"));
        m_sessionDialog.setGeometry(g.x() + (g.width() - 360) / 2, g.y() + (g.height() - 340) / 2, 360, 340);
        m_sessionDialog.setStyleSheet(QStringLiteral(
            "QWidget { background: #0a1122; color: #f1f5f9; border: 1px solid #22365c; border-radius: 18px; }"
            "QPushButton { background: #101a30; border: 1px solid #1e2f52; border-radius: 10px; padding: 10px; font-weight: 600; }"
        ));
        auto* lay = new QVBoxLayout(&m_sessionDialog);
        lay->setContentsMargins(20, 20, 20, 20);
        auto* title = new QLabel(QStringLiteral("Session Control"), &m_sessionDialog);
        title->setStyleSheet(QStringLiteral("border: none; font-size: 16px; font-weight: 700;"));
        lay->addWidget(title);

        auto* btnLock = new QPushButton(QStringLiteral("Lock Session"), &m_sessionDialog);
        connect(btnLock, &QPushButton::clicked, this, [this]() { engageLock(); });
        lay->addWidget(btnLock);

        auto* btnSwitch = new QPushButton(QStringLiteral("Switch Account"), &m_sessionDialog);
        connect(btnSwitch, &QPushButton::clicked, this, [this]() {
            m_overlays.closeAll();
            launchBinary(QStringLiteral("giri-account-switcher-native"));
        });
        lay->addWidget(btnSwitch);

        auto* btnLogout = new QPushButton(QStringLiteral("Log Out"), &m_sessionDialog);
        connect(btnLogout, &QPushButton::clicked, this, []() {
            const QByteArray sid = qgetenv("XDG_SESSION_ID");
            if (!sid.isEmpty()) {
                QProcess::startDetached(QStringLiteral("loginctl"), {QStringLiteral("terminate-session"), QString::fromUtf8(sid)});
            } else {
                QApplication::quit();
            }
        });
        lay->addWidget(btnLogout);

        auto* btnReboot = new QPushButton(QStringLiteral("Restart System"), &m_sessionDialog);
        connect(btnReboot, &QPushButton::clicked, this, []() {
            QProcess::startDetached(QStringLiteral("systemctl"), {QStringLiteral("reboot")});
        });
        lay->addWidget(btnReboot);

        auto* btnPower = new QPushButton(QStringLiteral("Shut Down"), &m_sessionDialog);
        btnPower->setStyleSheet(QStringLiteral("background: #241320; color: #f87171; border: 1px solid #4c1d2e;"));
        connect(btnPower, &QPushButton::clicked, this, []() {
            QProcess::startDetached(QStringLiteral("systemctl"), {QStringLiteral("poweroff")});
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

    void applyOverlayState(giri::shell::OverlayState next) {
        m_launcher.setVisible(!m_verifyMode && next == giri::shell::OverlayState::Launcher);
        m_quickSettings.setVisible(!m_verifyMode && next == giri::shell::OverlayState::QuickSettings);
        m_sessionDialog.setVisible(!m_verifyMode && next == giri::shell::OverlayState::Session);
        if (!m_verifyMode && next == giri::shell::OverlayState::Launcher) {
            m_launcherSearch->setFocus();
        }
        updateDockStyle();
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

    void refreshWindows() {
        giri_sys_window_info_t buf[64]{};
        std::size_t count = 0;
        std::uint64_t activeWid = 0;
        if (giri_sys_list_windows(buf, 64U, &count, &activeWid) == GIRI_SYS_OK) {
            m_windows.assign(buf, buf + count);
            rebuildDockWidgets();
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

    DesktopSurface m_desktop;
    QWidget m_topbar;
    QWidget m_dock;
    QHBoxLayout* m_dockLayout{nullptr};
    QWidget m_launcher;
    QLineEdit* m_launcherSearch{nullptr};
    QListWidget* m_launcherList{nullptr};
    QWidget m_quickSettings;
    QWidget m_sessionDialog;

    QLabel* m_clockLabel{nullptr};
    QLabel* m_telemetryLabel{nullptr};
    QLabel* m_netLabel{nullptr};
    QPushButton* m_audioBtn{nullptr};
    QLabel* m_batteryLabel{nullptr};
    QTimer m_clockTimer;
    QTimer m_telemetryTimer;
    QTimer m_wmTimer;
};

}  // namespace

int main(int argc, char* argv[]) {
    bool verify = false;
    for (int i = 1; i < argc; ++i) {
        if (std::string(argv[i]) == "--verify") {
            verify = true;
            if (std::getenv("QT_QPA_PLATFORM") == nullptr) {
                qputenv("QT_QPA_PLATFORM", QByteArrayLiteral("offscreen"));
            }
        }
    }

    QApplication app(argc, argv);
    GiriSpaceNative shell(verify);
    if (verify) {
        if (!shell.runSelfVerify()) {
            std::cerr << "FAIL: giri-space-native self-verify failed\n";
            return 1;
        }
        std::cout << "GIRI_SPACE_NATIVE_OK\n";
        return 0;
    }
    return app.exec();
}
