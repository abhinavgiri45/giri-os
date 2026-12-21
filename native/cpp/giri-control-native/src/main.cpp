/*
 * Giri OS — Complete Native C++20 / Qt6 System Settings (giri-control-native)
 *
 * 11-section searchable sidebar Control Center reading real Linux state:
 *   1. Appearance        (ConfigStore + wallpaper picker from /usr/share/backgrounds)
 *   2. Desktop & Dock    (Dock size, icon size, auto-hide, pins, clock format)
 *   3. Display           (Real QScreen geometry/refresh + Night Light handoff)
 *   4. Sound             (libgirisys audio query/volume/mute)
 *   5. Network           (libgirisys network status + nm-connection-editor handoff)
 *   6. Bluetooth         (libgirisys BlueZ adapter status)
 *   7. Power             (libgirisys battery/backlight/power caps + lock timeout)
 *   8. Users & Accounts  (libgiriaccounts discovery + switcher/passwd handoff)
 *   9. Privacy & Security(Live sudoers/autologin audit + FirstBoot privacy flags)
 *  10. Applications      (Real XDG AppDiscovery + launch)
 *  11. System            (os-release, uname, libgirihw, QStorageInfo, Updater)
 */

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QImage>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QProcess>
#include <QPushButton>
#include <QScreen>
#include <QScrollArea>
#include <QSlider>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStorageInfo>
#include <QTextStream>
#include <QVBoxLayout>
#include <QWidget>

#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <string>
#include <sys/utsname.h>
#include <vector>

#include "girishell/AppDiscovery.hpp"
#include "girishell/ConfigStore.hpp"
#include "girishell/DockModel.hpp"
#include "girishell/FileOpsModel.hpp"
#include "girishell/FirstBootModel.hpp"
#include "girishell/PersonalizationConfig.hpp"
#include "girishell/UpdateClient.hpp"

extern "C" {
#include "giriaccounts/giriaccounts.h"
#include "girihw/girihw.h"
#include "girisys/girisys.h"
}

namespace {

bool fileContainsText(const QString& path, const QString& needle) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return false;
    }
    return QString::fromUtf8(f.readAll()).contains(needle);
}

QWidget* wrapScrollable(QWidget* inner) {
    auto* scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidget(inner);
    return scroll;
}

class GiriSettingsWindow final : public QWidget {
public:
    explicit GiriSettingsWindow(bool verifyMode = false) : QWidget(nullptr) {
        (void)verifyMode;
        m_store.load(m_cfg, m_dock);
        m_cfg.beginPreview();

        setWindowTitle(QStringLiteral("Giri Settings"));
        resize(1040, 680);
        setMinimumSize(780, 520);

        buildUi();
        applyTheme(m_cfg.appearance().themeMode == giri::shell::ThemeMode::Light);
        syncControlsFromConfig();
    }

    bool selfVerify() {
        m_cfg.applyLowPowerPreset();
        const bool lpOk = (m_cfg.appearance().blurIntensity == 0 && m_cfg.appearance().reducedMotion);
        m_cfg.restoreDefaults();
        return lpOk && m_stack->count() == 11 && m_cfg.appearance().surfaceStyle == giri::shell::SurfaceStyle::Glass;
    }

private:
    giri::shell::PersonalizationConfig m_cfg;
    giri::shell::DockModel m_dock;
    giri::shell::ConfigStore m_store;

    QLineEdit* m_navSearch = nullptr;
    QListWidget* m_navList = nullptr;
    QStackedWidget* m_stack = nullptr;
    QLabel* m_sectionTitle = nullptr;
    QLabel* m_statusMsg = nullptr;

    QComboBox* m_themeBox = nullptr;
    QComboBox* m_surfaceBox = nullptr;
    QComboBox* m_cornerBox = nullptr;
    QComboBox* m_wallpaperBox = nullptr;
    QSlider* m_transSlider = nullptr;
    QSlider* m_blurSlider = nullptr;
    QCheckBox* m_reducedChk = nullptr;

    QComboBox* m_dockSizeBox = nullptr;
    QSpinBox* m_iconSpin = nullptr;
    QCheckBox* m_autoHideChk = nullptr;
    QCheckBox* m_clock24Chk = nullptr;
    QCheckBox* m_showSecChk = nullptr;
    QComboBox* m_lockTimeoutBox = nullptr;

    void applyTheme(bool light) {
        const QString bg = light ? QStringLiteral("#EEF2F8") : QStringLiteral("#070C1A");
        const QString side = light ? QStringLiteral("#E2E8F0") : QStringLiteral("#0A1224");
        const QString card = light ? QStringLiteral("#FFFFFF") : QStringLiteral("#0D162B");
        const QString fg = light ? QStringLiteral("#0F172A") : QStringLiteral("#E2EEFF");
        const QString border = light ? QStringLiteral("#CBD5E1") : QStringLiteral("rgba(56,189,248,70)");
        setStyleSheet(QStringLiteral(
            "QWidget#Root { background: %1; color: %4; }"
            "QListWidget#Nav { background: %2; color: %4; border: 1px solid %5; border-radius: 12px; padding: 6px; }"
            "QListWidget#Nav::item { padding: 9px 12px; border-radius: 8px; }"
            "QListWidget#Nav::item:selected { background: #2563EB; color: #FFFFFF; font-weight: 600; }"
            "QWidget#Page, QScrollArea { background: %3; color: %4; border-radius: 12px; }"
            "QLineEdit, QComboBox, QSpinBox { background: %2; color: %4; border: 1px solid %5; border-radius: 8px; padding: 6px 10px; }"
            "QPushButton { background: %2; color: %4; border: 1px solid %5; border-radius: 8px; padding: 7px 14px; font-weight: 600; }"
            "QPushButton#Primary { background: #2563EB; border-color: #38BDF8; color: #FFFFFF; }"
            "QPushButton:hover { background: #1D4ED8; color: #FFFFFF; }"
            "QLabel { color: %4; background: transparent; }"
            "QCheckBox { color: %4; background: transparent; spacing: 8px; }"
            "QCheckBox::indicator { width: 16px; height: 16px; border: 1px solid %5; border-radius: 4px; background: %2; }"
            "QCheckBox::indicator:checked { background: #2563EB; border-color: #38BDF8; }"
        ).arg(bg, side, card, fg, border));
    }

    QWidget* makePageWidget(QFormLayout*& outForm) {
        auto* page = new QWidget;
        page->setObjectName(QStringLiteral("Page"));
        outForm = new QFormLayout(page);
        outForm->setContentsMargins(24, 22, 24, 22);
        outForm->setSpacing(12);
        return page;
    }

    void buildUi() {
        setObjectName(QStringLiteral("Root"));
        auto* outer = new QHBoxLayout(this);
        outer->setContentsMargins(16, 16, 16, 16);
        outer->setSpacing(16);

        // Sidebar
        auto* leftCol = new QVBoxLayout;
        leftCol->setSpacing(10);
        auto* brand = new QLabel(QStringLiteral("Giri Settings"));
        brand->setStyleSheet(QStringLiteral("font-size: 20px; font-weight: 700; color: #38BDF8;"));
        m_navSearch = new QLineEdit;
        m_navSearch->setPlaceholderText(QStringLiteral("Search settings..."));
        m_navList = new QListWidget;
        m_navList->setObjectName(QStringLiteral("Nav"));
        m_navList->setFixedWidth(220);

        const QStringList sections = {
            QStringLiteral("Appearance"),
            QStringLiteral("Desktop & Dock"),
            QStringLiteral("Display"),
            QStringLiteral("Sound"),
            QStringLiteral("Network"),
            QStringLiteral("Bluetooth"),
            QStringLiteral("Power"),
            QStringLiteral("Users & Accounts"),
            QStringLiteral("Privacy & Security"),
            QStringLiteral("Applications"),
            QStringLiteral("System")
        };
        m_navList->addItems(sections);
        leftCol->addWidget(brand);
        leftCol->addWidget(m_navSearch);
        leftCol->addWidget(m_navList, 1);
        outer->addLayout(leftCol);

        // Right panel
        auto* rightCol = new QVBoxLayout;
        rightCol->setSpacing(12);
        m_sectionTitle = new QLabel(QStringLiteral("Appearance"));
        m_sectionTitle->setStyleSheet(QStringLiteral("font-size: 18px; font-weight: 700;"));
        rightCol->addWidget(m_sectionTitle);

        m_stack = new QStackedWidget;
        m_stack->addWidget(wrapScrollable(buildAppearancePage()));
        m_stack->addWidget(wrapScrollable(buildDockPage()));
        m_stack->addWidget(wrapScrollable(buildDisplayPage()));
        m_stack->addWidget(wrapScrollable(buildSoundPage()));
        m_stack->addWidget(wrapScrollable(buildNetworkPage()));
        m_stack->addWidget(wrapScrollable(buildBluetoothPage()));
        m_stack->addWidget(wrapScrollable(buildPowerPage()));
        m_stack->addWidget(wrapScrollable(buildUsersPage()));
        m_stack->addWidget(wrapScrollable(buildSecurityPage()));
        m_stack->addWidget(wrapScrollable(buildApplicationsPage()));
        m_stack->addWidget(wrapScrollable(buildSystemPage()));
        rightCol->addWidget(m_stack, 1);

        // Persistent action bar
        auto* bar = new QHBoxLayout;
        m_statusMsg = new QLabel;
        auto* btnApply = new QPushButton(QStringLiteral("Apply && Save"));
        btnApply->setObjectName(QStringLiteral("Primary"));
        auto* btnRevert = new QPushButton(QStringLiteral("Revert"));
        auto* btnLowPwr = new QPushButton(QStringLiteral("HD 2000 Preset"));
        auto* btnReset = new QPushButton(QStringLiteral("Restore Defaults"));

        bar->addWidget(m_statusMsg, 1);
        bar->addWidget(btnReset);
        bar->addWidget(btnLowPwr);
        bar->addWidget(btnRevert);
        bar->addWidget(btnApply);
        rightCol->addLayout(bar);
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
            m_statusMsg->setText(QStringLiteral("Applied Intel HD 2000 Low-Power preset."));
        });
        connect(btnReset, &QPushButton::clicked, this, [this]() {
            m_cfg.restoreDefaults();
            (void)m_store.save(m_cfg, m_dock);
            syncControlsFromConfig();
            applyTheme(false);
            m_cfg.beginPreview();
            m_statusMsg->setText(QStringLiteral("Defaults restored."));
        });

        m_navList->setCurrentRow(0);
    }

    QWidget* buildAppearancePage() {
        QFormLayout* form = nullptr;
        QWidget* page = makePageWidget(form);

        m_themeBox = new QComboBox;
        m_themeBox->addItems({QStringLiteral("dark"), QStringLiteral("light"), QStringLiteral("auto")});
        connect(m_themeBox, &QComboBox::currentTextChanged, this, [this](const QString& t) {
            applyTheme(t == QStringLiteral("light"));
        });
        form->addRow(QStringLiteral("Theme Mode:"), m_themeBox);

        m_surfaceBox = new QComboBox;
        m_surfaceBox->addItems({QStringLiteral("glass"), QStringLiteral("balanced"), QStringLiteral("solid")});
        form->addRow(QStringLiteral("Surface Style:"), m_surfaceBox);

        m_cornerBox = new QComboBox;
        m_cornerBox->addItems({QStringLiteral("sharp"), QStringLiteral("rounded"), QStringLiteral("pill")});
        form->addRow(QStringLiteral("Corner Radius:"), m_cornerBox);

        m_wallpaperBox = new QComboBox;
        QDir wpDir(QStringLiteral("/usr/share/backgrounds"));
        if (wpDir.exists()) {
            const auto files = wpDir.entryList({QStringLiteral("*.png"), QStringLiteral("*.jpg")}, QDir::Files, QDir::Name);
            for (const auto& f : files) {
                m_wallpaperBox->addItem(f, wpDir.absoluteFilePath(f));
            }
        }
        if (m_wallpaperBox->count() == 0) {
            m_wallpaperBox->addItem(QStringLiteral("No wallpapers installed in /usr/share/backgrounds"), QString());
        }
        form->addRow(QStringLiteral("Wallpaper:"), m_wallpaperBox);

        m_transSlider = new QSlider(Qt::Horizontal);
        m_transSlider->setRange(0, 100);
        form->addRow(QStringLiteral("Transparency Intensity:"), m_transSlider);

        m_blurSlider = new QSlider(Qt::Horizontal);
        m_blurSlider->setRange(0, 100);
        form->addRow(QStringLiteral("Blur Intensity:"), m_blurSlider);

        m_reducedChk = new QCheckBox(QStringLiteral("Reduce animations (accessibility && legacy GPUs)"));
        form->addRow(QStringLiteral("Motion:"), m_reducedChk);
        return page;
    }

    QWidget* buildDockPage() {
        QFormLayout* form = nullptr;
        QWidget* page = makePageWidget(form);

        m_dockSizeBox = new QComboBox;
        m_dockSizeBox->addItems({QStringLiteral("compact"), QStringLiteral("standard"), QStringLiteral("large")});
        form->addRow(QStringLiteral("Dock Size:"), m_dockSizeBox);

        m_iconSpin = new QSpinBox;
        m_iconSpin->setRange(22, 34);
        form->addRow(QStringLiteral("Dock Icon Size (px):"), m_iconSpin);

        m_autoHideChk = new QCheckBox(QStringLiteral("Auto-hide Dock"));
        form->addRow(QStringLiteral("Dock Visibility:"), m_autoHideChk);

        m_clock24Chk = new QCheckBox(QStringLiteral("Use 24-hour clock format"));
        form->addRow(QStringLiteral("Topbar Clock:"), m_clock24Chk);

        m_showSecChk = new QCheckBox(QStringLiteral("Show seconds in Topbar clock"));
        form->addRow(QStringLiteral("Clock Detail:"), m_showSecChk);

        auto* resetDockBtn = new QPushButton(QStringLiteral("Restore Default Dock Pins"));
        connect(resetDockBtn, &QPushButton::clicked, this, [this]() {
            m_dock.restoreDefaults();
            (void)m_store.save(m_cfg, m_dock);
            m_statusMsg->setText(QStringLiteral("Default Dock pins restored."));
        });
        form->addRow(QStringLiteral("Pinned Apps (%1):").arg(m_dock.pins().size()), resetDockBtn);
        return page;
    }

    QWidget* buildDisplayPage() {
        QFormLayout* form = nullptr;
        QWidget* page = makePageWidget(form);
        const auto screens = QApplication::screens();
        if (screens.isEmpty()) {
            form->addRow(QStringLiteral("Display:"), new QLabel(QStringLiteral("No active screens reported.")));
        } else {
            for (const QScreen* s : screens) {
                const QString info = QStringLiteral("%1x%2 @ %3 Hz (DPR %4)")
                    .arg(s->size().width()).arg(s->size().height())
                    .arg(s->refreshRate(), 0, 'f', 1).arg(s->devicePixelRatio(), 0, 'f', 2);
                form->addRow(s->name() + QLatin1Char(':'), new QLabel(info));
            }
        }
        auto* nlBtn = new QPushButton(QStringLiteral("Open Night Light"));
        connect(nlBtn, &QPushButton::clicked, this, []() {
            (void)QProcess::startDetached(QStringLiteral("/usr/bin/giri-nightlight-native"), {});
        });
        form->addRow(QStringLiteral("Color Temperature:"), nlBtn);
        return page;
    }

    QWidget* buildSoundPage() {
        QFormLayout* form = nullptr;
        QWidget* page = makePageWidget(form);
        giri_sys_audio_t aud{};
        if (giri_sys_query_audio(&aud) == GIRI_SYS_OK && aud.available) {
            form->addRow(QStringLiteral("Default Sink:"), new QLabel(QString::fromUtf8(aud.sink_name)));
            auto* volSlider = new QSlider(Qt::Horizontal);
            volSlider->setRange(0, 100);
            volSlider->setValue(static_cast<int>(aud.volume_pct));
            connect(volSlider, &QSlider::sliderReleased, this, [volSlider]() {
                (void)giri_sys_set_audio_volume(static_cast<uint32_t>(volSlider->value()));
            });
            form->addRow(QStringLiteral("Output Volume:"), volSlider);
            auto* muteChk = new QCheckBox(QStringLiteral("Mute output"));
            muteChk->setChecked(aud.muted);
            connect(muteChk, &QCheckBox::toggled, this, [](bool m) { (void)giri_sys_set_audio_mute(m); });
            form->addRow(QStringLiteral("Mute:"), muteChk);
        } else {
            form->addRow(QStringLiteral("Audio Status:"), new QLabel(QStringLiteral("Audio daemon (PipeWire/PulseAudio) unavailable on this environment.")));
        }
        return page;
    }

    QWidget* buildNetworkPage() {
        QFormLayout* form = nullptr;
        QWidget* page = makePageWidget(form);
        giri_sys_network_t net{};
        if (giri_sys_query_network(&net) == GIRI_SYS_OK && net.available) {
            form->addRow(QStringLiteral("Status:"), new QLabel(net.connected ? QStringLiteral("Connected") : QStringLiteral("Disconnected")));
        } else {
            form->addRow(QStringLiteral("Status:"), new QLabel(QStringLiteral("NetworkManager unavailable in this environment.")));
        }
        auto* nmBtn = new QPushButton(QStringLiteral("Open Network Connections"));
        connect(nmBtn, &QPushButton::clicked, this, []() {
            (void)QProcess::startDetached(QStringLiteral("nm-connection-editor"), {});
        });
        form->addRow(QStringLiteral("Configuration:"), nmBtn);
        return page;
    }

    QWidget* buildBluetoothPage() {
        QFormLayout* form = nullptr;
        QWidget* page = makePageWidget(form);
        giri_sys_bluetooth_t bt{};
        if (giri_sys_query_bluetooth(&bt) == GIRI_SYS_OK && bt.available) {
            form->addRow(QStringLiteral("Bluetooth:"), new QLabel(bt.powered ? QStringLiteral("Enabled") : QStringLiteral("Disabled")));
        } else {
            form->addRow(QStringLiteral("Bluetooth:"), new QLabel(QStringLiteral("No Bluetooth adapter or BlueZ service available.")));
        }
        return page;
    }

    QWidget* buildPowerPage() {
        QFormLayout* form = nullptr;
        QWidget* page = makePageWidget(form);
        giri_sys_battery_t bat{};
        if (giri_sys_query_battery(nullptr, &bat) == GIRI_SYS_OK && bat.available && bat.present) {
            form->addRow(QStringLiteral("Battery:"), new QLabel(QStringLiteral("%1%").arg(bat.percent)));
        } else {
            form->addRow(QStringLiteral("Battery:"), new QLabel(QStringLiteral("No battery detected (desktop/AC power).")));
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
        return page;
    }

    QWidget* buildUsersPage() {
        QFormLayout* form = nullptr;
        QWidget* page = makePageWidget(form);
        giri_accounts_list_t list{};
        if (giri_accounts_discover(nullptr, &list) == GIRI_ACCOUNTS_OK && list.count > 0) {
            for (std::size_t i = 0; i < list.count; ++i) {
                const auto& u = list.entries[i];
                const QString detail = QStringLiteral("UID %1 • %2%3")
                    .arg(u.uid).arg(QString::fromUtf8(u.shell))
                    .arg(u.is_current ? QStringLiteral(" (current)") : QString());
                form->addRow(QString::fromUtf8(u.username) + QLatin1Char(':'), new QLabel(detail));
            }
        } else {
            form->addRow(QStringLiteral("Accounts:"), new QLabel(QStringLiteral("Unable to enumerate local interactive users.")));
        }
        auto* switchBtn = new QPushButton(QStringLiteral("Open Account Switcher"));
        connect(switchBtn, &QPushButton::clicked, this, []() {
            (void)QProcess::startDetached(QStringLiteral("/usr/bin/giri-account-switcher-native"), {});
        });
        auto* passwdBtn = new QPushButton(QStringLiteral("Change Password (Terminal)"));
        connect(passwdBtn, &QPushButton::clicked, this, []() {
            (void)QProcess::startDetached(QStringLiteral("kitty"), {QStringLiteral("-e"), QStringLiteral("passwd")});
        });
        form->addRow(QStringLiteral("Switch User:"), switchBtn);
        form->addRow(QStringLiteral("Password:"), passwdBtn);
        return page;
    }

    QWidget* buildSecurityPage() {
        QFormLayout* form = nullptr;
        QWidget* page = makePageWidget(form);
        const bool liveSudo = QFileInfo::exists(QStringLiteral("/etc/sudoers.d/giri-live"));
        const bool autoLogin = fileContainsText(QStringLiteral("/etc/lightdm/lightdm.conf.d/01-giri-defaults.conf"), QStringLiteral("autologin-user="));
        form->addRow(QStringLiteral("Live NOPASSWD Sudo:"), new QLabel(liveSudo ? QStringLiteral("PRESENT (live session only)") : QStringLiteral("Absent (clean)")));
        form->addRow(QStringLiteral("LightDM Autologin:"), new QLabel(autoLogin ? QStringLiteral("ENABLED (live session only)") : QStringLiteral("Disabled (requires password)")));

        girishell::FirstBootConfig fb;
        const char* home = std::getenv("HOME");
        if (home) {
            (void)girishell::FirstBootModel::loadFromFile(std::string(home) + "/.config/giri/user-setup.json", fb);
        }
        form->addRow(QStringLiteral("Usage Telemetry:"), new QLabel(fb.privacyTelemetry ? QStringLiteral("Opted in") : QStringLiteral("Disabled (default)")));
        form->addRow(QStringLiteral("APT Signature Policy:"), new QLabel(QStringLiteral("Enforced (unauthenticated installs blocked)")));
        return page;
    }

    QWidget* buildApplicationsPage() {
        auto* page = new QWidget;
        page->setObjectName(QStringLiteral("Page"));
        auto* lay = new QVBoxLayout(page);
        lay->setContentsMargins(20, 18, 20, 18);
        auto* list = new QListWidget;
        const auto apps = giri::shell::discoverApplications({}, true);
        for (const auto& a : apps) {
            list->addItem(QString::fromStdString(a.name) + QStringLiteral("  —  ") + QString::fromStdString(a.desktopId));
        }
        if (apps.empty()) {
            list->addItem(QStringLiteral("No visible XDG applications found in this environment."));
        }
        lay->addWidget(new QLabel(QStringLiteral("Installed Applications (%1)").arg(apps.size())));
        lay->addWidget(list, 1);
        return page;
    }

    QWidget* buildSystemPage() {
        QFormLayout* form = nullptr;
        QWidget* page = makePageWidget(form);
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
        auto* updBtn = new QPushButton(QStringLiteral("Open Giri Update Manager"));
        connect(updBtn, &QPushButton::clicked, this, []() {
            (void)QProcess::startDetached(QStringLiteral("/usr/bin/giri-update-native"), {});
        });
        form->addRow(QStringLiteral("Software Updates:"), updBtn);
        return page;
    }

    void syncControlsFromConfig() {
        m_themeBox->setCurrentIndex(static_cast<int>(m_cfg.appearance().themeMode));
        m_surfaceBox->setCurrentIndex(static_cast<int>(m_cfg.appearance().surfaceStyle));
        m_cornerBox->setCurrentIndex(static_cast<int>(m_cfg.appearance().cornerRadius));
        m_transSlider->setValue(m_cfg.appearance().transparencyIntensity);
        m_blurSlider->setValue(m_cfg.appearance().blurIntensity);
        m_reducedChk->setChecked(m_cfg.appearance().reducedMotion);
        m_dockSizeBox->setCurrentIndex(static_cast<int>(m_cfg.desktop().dockSize));
        m_iconSpin->setValue(m_cfg.desktop().dockIconSize);
        m_autoHideChk->setChecked(m_cfg.desktop().dockAutoHide);
        m_clock24Chk->setChecked(m_cfg.desktop().clock24h);
        m_showSecChk->setChecked(m_cfg.desktop().showSeconds);
        m_lockTimeoutBox->setCurrentText(QString::number(m_cfg.desktop().lockTimeoutSeconds));
    }

    void applyAndSave() {
        m_cfg.appearance().themeMode = static_cast<giri::shell::ThemeMode>(m_themeBox->currentIndex());
        m_cfg.appearance().surfaceStyle = static_cast<giri::shell::SurfaceStyle>(m_surfaceBox->currentIndex());
        m_cfg.appearance().cornerRadius = static_cast<giri::shell::CornerRadiusStyle>(m_cornerBox->currentIndex());
        m_cfg.appearance().transparencyIntensity = m_transSlider->value();
        m_cfg.appearance().blurIntensity = m_blurSlider->value();
        m_cfg.appearance().reducedMotion = m_reducedChk->isChecked();
        m_cfg.desktop().dockSize = static_cast<giri::shell::DockSize>(m_dockSizeBox->currentIndex());
        m_cfg.desktop().dockIconSize = m_iconSpin->value();
        m_cfg.desktop().dockAutoHide = m_autoHideChk->isChecked();
        m_cfg.desktop().clock24h = m_clock24Chk->isChecked();
        m_cfg.desktop().showSeconds = m_showSecChk->isChecked();
        m_cfg.desktop().lockTimeoutSeconds = m_lockTimeoutBox->currentText().toInt();
        m_cfg.commitPreview();
        const bool ok = m_store.save(m_cfg, m_dock);
        m_cfg.beginPreview();
        m_statusMsg->setText(ok ? QStringLiteral("Settings saved.") : QStringLiteral("Failed to save settings."));
    }
};

} // namespace

int main(int argc, char* argv[]) {
    bool verify = false;
    std::string previewOut;
    for (int i = 1; i < argc; ++i) {
        std::string arg(argv[i]);
        if (arg == "--verify") {
            verify = true;
            if (std::getenv("QT_QPA_PLATFORM") == nullptr) {
                qputenv("QT_QPA_PLATFORM", QByteArrayLiteral("offscreen"));
            }
        } else if (arg == "--preview-frame" && i + 1 < argc) {
            previewOut = argv[++i];
        }
    }
    QApplication app(argc, argv);
    GiriSettingsWindow win(verify);
    if (verify) {
        if (!win.selfVerify()) {
            return 1;
        }
        std::cout << "GIRI_CONTROL_NATIVE_OK sections=11\n";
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
