#include "girishell/FirstBootModel.hpp"

extern "C" {
#include "giriaccounts/giriaccounts.h"
}

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QStackedWidget>
#include <QVBoxLayout>
#include <QWidget>

#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

using girishell::FirstBootConfig;
using girishell::FirstBootModel;
using girishell::FirstBootStep;

namespace {

bool hasExistingNonLiveUser(std::string& outUser) {
    giri_accounts_list_t list {};
    if (giri_accounts_discover(nullptr, &list) != GIRI_ACCOUNTS_OK) {
        return false;
    }
    for (std::size_t i = 0; i < list.count; ++i) {
        std::string name(list.entries[i].username);
        if (name != "giri" && name != "user" && name != "live" && list.entries[i].uid >= 1000) {
            outUser = name;
            return true;
        }
    }
    return false;
}

std::string userConfigDir() {
    const char* xdg = std::getenv("XDG_CONFIG_HOME");
    if (xdg && *xdg != '\0') {
        return std::string(xdg) + "/giri";
    }
    const char* home = std::getenv("HOME");
    if (home && *home != '\0') {
        return std::string(home) + "/.config/giri";
    }
    return {};
}

class FirstBootWizard final : public QWidget {
public:
    explicit FirstBootWizard(bool forceReconfigure, QWidget* parent = nullptr)
        : QWidget(parent)
        , m_forceReconfigure(forceReconfigure)
        , m_liveSession(FirstBootModel::isLiveSession()) {
        const std::string cfgDir = userConfigDir();
        m_cfgPath = cfgDir.empty() ? std::string() : (cfgDir + "/user-setup.json");
        m_userFlag = cfgDir.empty() ? std::string() : (cfgDir + "/first-boot-done");
        m_sysFlag = "/var/lib/giri/first-boot-done";

        if (!m_cfgPath.empty()) {
            (void)FirstBootModel::loadFromFile(m_cfgPath, m_cfg);
        }

        std::string existingUser;
        if (!m_liveSession && hasExistingNonLiveUser(existingUser)) {
            m_cfg.accountAlreadyProvisioned = true;
            m_cfg.username = existingUser;
        }
        m_steps = FirstBootModel::activeSteps(m_cfg);

        setWindowTitle(QStringLiteral("Giri OS — First Boot Setup"));
        resize(900, 620);
        setMinimumSize(760, 520);
        applyGlassTheme(m_cfg.themeMode == "light");
        buildUi();
        showStep(0);
    }

private:
    bool m_forceReconfigure = false;
    bool m_liveSession = false;
    std::string m_cfgPath;
    std::string m_userFlag;
    std::string m_sysFlag;
    FirstBootConfig m_cfg;
    std::vector<FirstBootStep> m_steps;
    std::size_t m_cursor = 0;

    QLabel* m_titleLabel = nullptr;
    QLabel* m_subtitleLabel = nullptr;
    QProgressBar* m_progress = nullptr;
    QStackedWidget* m_stack = nullptr;
    QPushButton* m_backBtn = nullptr;
    QPushButton* m_nextBtn = nullptr;

    QComboBox* m_langBox = nullptr;
    QComboBox* m_regionBox = nullptr;
    QComboBox* m_kbBox = nullptr;
    QComboBox* m_tzBox = nullptr;
    QComboBox* m_themeBox = nullptr;
    QComboBox* m_profileBox = nullptr;
    QLineEdit* m_userEdit = nullptr;
    QLineEdit* m_fullNameEdit = nullptr;
    QCheckBox* m_telemetryChk = nullptr;
    QCheckBox* m_crashChk = nullptr;
    QCheckBox* m_motionChk = nullptr;
    QLabel* m_summaryLabel = nullptr;

    void applyGlassTheme(bool light) {
        const QString bg = light ? QStringLiteral("#EEF4FF") : QStringLiteral("#070C1A");
        const QString card = light ? QStringLiteral("rgba(255,255,255,220)") : QStringLiteral("rgba(15,25,48,220)");
        const QString fg = light ? QStringLiteral("#0F172A") : QStringLiteral("#E2EEFF");
        const QString sub = light ? QStringLiteral("#475569") : QStringLiteral("#8EA8CC");
        setStyleSheet(QStringLiteral(
            "QWidget#Root { background: %1; color: %2; }"
            "QWidget#Card { background: %3; border: 1px solid rgba(56,189,248,90); border-radius: 16px; }"
            "QLabel { color: %2; background: transparent; }"
            "QCheckBox { color: %2; background: transparent; spacing: 8px; }"
            "QCheckBox::indicator { width: 16px; height: 16px; border: 1px solid rgba(56,189,248,100); border-radius: 4px; background: rgba(8,14,28,180); }"
            "QCheckBox::indicator:checked { background: #2563EB; border-color: #38BDF8; }"
            "QLabel#Sub { color: %4; }"
            "QComboBox, QLineEdit { background: rgba(8,14,28,180); color: #E2EEFF; border: 1px solid rgba(56,189,248,95); border-radius: 8px; padding: 8px; }"
            "QPushButton { background: rgba(25,40,72,220); color: #E2EEFF; border: 1px solid rgba(56,189,248,100); border-radius: 10px; padding: 9px 18px; font-weight: 600; }"
            "QPushButton:hover { background: rgba(38,64,112,240); }"
            "QPushButton#Primary { background: #2563EB; border: 1px solid #38BDF8; color: #FFFFFF; }"
            "QProgressBar { background: rgba(15,23,42,180); border: none; border-radius: 4px; max-height: 6px; }"
            "QProgressBar::chunk { background: qlineargradient(x1:0,y1:0,x2:1,y2:0, stop:0 #06B6D4, stop:1 #2563EB); border-radius: 4px; }"
        ).arg(bg, fg, card, sub));
    }

    QWidget* makePage(const QString& heading, const QString& desc, QVBoxLayout*& outBody) {
        auto* page = new QWidget;
        auto* lay = new QVBoxLayout(page);
        lay->setContentsMargins(28, 24, 28, 24);
        lay->setSpacing(14);
        auto* h = new QLabel(heading);
        h->setStyleSheet(QStringLiteral("font-size: 20px; font-weight: 700;"));
        auto* d = new QLabel(desc);
        d->setObjectName(QStringLiteral("Sub"));
        d->setWordWrap(true);
        lay->addWidget(h);
        lay->addWidget(d);
        outBody = lay;
        return page;
    }

    void buildUi() {
        setObjectName(QStringLiteral("Root"));
        auto* root = new QVBoxLayout(this);
        root->setContentsMargins(24, 20, 24, 20);
        root->setSpacing(14);

        m_titleLabel = new QLabel(QStringLiteral("GIRI OS • FIRST BOOT SETUP"));
        m_titleLabel->setStyleSheet(QStringLiteral("font-size: 13px; font-weight: 700; color: #38BDF8; letter-spacing: 1px;"));
        m_subtitleLabel = new QLabel(m_liveSession
            ? QStringLiteral("Live Session Mode — Preferences remain local and will not lock system-wide setup.")
            : QStringLiteral("Giri OS 0.1 Genesis — System Setup"));
        m_subtitleLabel->setObjectName(QStringLiteral("Sub"));
        m_progress = new QProgressBar;
        m_progress->setTextVisible(false);

        root->addWidget(m_titleLabel);
        root->addWidget(m_subtitleLabel);
        root->addWidget(m_progress);

        auto* card = new QWidget;
        card->setObjectName(QStringLiteral("Card"));
        auto* cardLay = new QVBoxLayout(card);
        cardLay->setContentsMargins(0, 0, 0, 0);
        m_stack = new QStackedWidget;
        cardLay->addWidget(m_stack);
        root->addWidget(card, 1);

        for (FirstBootStep step : m_steps) {
            QVBoxLayout* body = nullptr;
            QWidget* p = nullptr;
            switch (step) {
                case FirstBootStep::Welcome:
                    p = makePage(QStringLiteral("Welcome to Giri OS"),
                                 QStringLiteral("Let's personalize your Debian 12 desktop in a few fast steps. Zero telemetry is enabled by default."), body);
                    body->addStretch();
                    break;
                case FirstBootStep::Language:
                    p = makePage(QStringLiteral("Choose Your Language"),
                                 QStringLiteral("Select the preferred display language for Giri Space."), body);
                    m_langBox = new QComboBox;
                    m_langBox->addItems({QStringLiteral("English (United States)"), QStringLiteral("Hindi (हिन्दी)"), QStringLiteral("French (Français)"), QStringLiteral("Spanish (Español)"), QStringLiteral("German (Deutsch)")});
                    m_langBox->setCurrentText(QString::fromStdString(m_cfg.language));
                    body->addWidget(m_langBox);
                    body->addStretch();
                    break;
                case FirstBootStep::Region:
                    p = makePage(QStringLiteral("Region & Locale"),
                                 QStringLiteral("Choose your regional format for dates, numbers, and units."), body);
                    m_regionBox = new QComboBox;
                    m_regionBox->addItems({QStringLiteral("India (IN)"), QStringLiteral("United States (US)"), QStringLiteral("United Kingdom (GB)"), QStringLiteral("Germany (DE)"), QStringLiteral("France (FR)")});
                    m_regionBox->setCurrentText(QString::fromStdString(m_cfg.region));
                    body->addWidget(m_regionBox);
                    body->addStretch();
                    break;
                case FirstBootStep::Keyboard:
                    p = makePage(QStringLiteral("Keyboard Layout"),
                                 QStringLiteral("Select your physical keyboard layout."), body);
                    m_kbBox = new QComboBox;
                    m_kbBox->addItems({QStringLiteral("US Standard (QWERTY)"), QStringLiteral("UK Extended"), QStringLiteral("Indian (InScript)"), QStringLiteral("French (AZERTY)"), QStringLiteral("German (QWERTZ)")});
                    m_kbBox->setCurrentText(QString::fromStdString(m_cfg.keyboard));
                    body->addWidget(m_kbBox);
                    body->addStretch();
                    break;
                case FirstBootStep::Network:
                    p = makePage(QStringLiteral("Network & Offline Setup"),
                                 QStringLiteral("Giri OS works fully offline. You can configure Wi-Fi or Ethernet anytime from Quick Settings."), body);
                    body->addStretch();
                    break;
                case FirstBootStep::TimeZone:
                    p = makePage(QStringLiteral("Time Zone"),
                                 QStringLiteral("Choose your local time zone."), body);
                    m_tzBox = new QComboBox;
                    m_tzBox->addItems({QStringLiteral("Asia/Kolkata"), QStringLiteral("UTC"), QStringLiteral("Europe/London"), QStringLiteral("Europe/Berlin"), QStringLiteral("America/New_York"), QStringLiteral("America/Los_Angeles")});
                    m_tzBox->setCurrentText(QString::fromStdString(m_cfg.timezone));
                    body->addWidget(m_tzBox);
                    body->addStretch();
                    break;
                case FirstBootStep::UserSetup:
                    p = makePage(QStringLiteral("Confirm Profile Details"),
                                 QStringLiteral("Account authentication is managed by Linux/PAM. Set your display profile name below."), body);
                    m_userEdit = new QLineEdit(QString::fromStdString(m_cfg.username));
                    m_userEdit->setPlaceholderText(QStringLiteral("username (lowercase, e.g. abhinav)"));
                    m_fullNameEdit = new QLineEdit(QString::fromStdString(m_cfg.fullname));
                    m_fullNameEdit->setPlaceholderText(QStringLiteral("Full display name"));
                    body->addWidget(new QLabel(QStringLiteral("Username")));
                    body->addWidget(m_userEdit);
                    body->addWidget(new QLabel(QStringLiteral("Full Name")));
                    body->addWidget(m_fullNameEdit);
                    body->addStretch();
                    break;
                case FirstBootStep::Appearance:
                    p = makePage(QStringLiteral("Appearance"),
                                 QStringLiteral("Select Dark or Light Glass appearance. Changes apply immediately."), body);
                    m_themeBox = new QComboBox;
                    m_themeBox->addItems({QStringLiteral("dark"), QStringLiteral("light")});
                    m_themeBox->setCurrentText(QString::fromStdString(m_cfg.themeMode));
                    m_motionChk = new QCheckBox(QStringLiteral("Reduce animations (accessibility / low-power GPUs)"));
                    m_motionChk->setChecked(m_cfg.reducedMotion);
                    connect(m_themeBox, &QComboBox::currentTextChanged, this, [this](const QString& mode) {
                        applyGlassTheme(mode == QStringLiteral("light"));
                    });
                    body->addWidget(m_themeBox);
                    body->addWidget(m_motionChk);
                    body->addStretch();
                    break;
                case FirstBootStep::DesktopProfile:
                    p = makePage(QStringLiteral("Desktop Profile"),
                                 QStringLiteral("Modern enables GLX dual-kawase glass blur. Classic is optimized for Intel HD 2000 and legacy GPUs."), body);
                    m_profileBox = new QComboBox;
                    m_profileBox->addItems({QStringLiteral("modern"), QStringLiteral("classic")});
                    m_profileBox->setCurrentText(QString::fromStdString(m_cfg.desktopProfile));
                    body->addWidget(m_profileBox);
                    body->addStretch();
                    break;
                case FirstBootStep::Privacy:
                    p = makePage(QStringLiteral("Privacy & Zero Telemetry"),
                                 QStringLiteral("Giri OS sends zero data by default. Both options stay off unless you explicitly opt in."), body);
                    m_telemetryChk = new QCheckBox(QStringLiteral("Enable optional usage telemetry (OFF by default)"));
                    m_telemetryChk->setChecked(m_cfg.privacyTelemetry);
                    m_crashChk = new QCheckBox(QStringLiteral("Enable optional local crash diagnostics (OFF by default)"));
                    m_crashChk->setChecked(m_cfg.privacyCrashReports);
                    body->addWidget(m_telemetryChk);
                    body->addWidget(m_crashChk);
                    body->addStretch();
                    break;
                case FirstBootStep::Summary:
                    p = makePage(QStringLiteral("Ready to Launch Giri Space"),
                                 QStringLiteral("Review your selections below and click Finish to save your configuration."), body);
                    m_summaryLabel = new QLabel;
                    m_summaryLabel->setWordWrap(true);
                    body->addWidget(m_summaryLabel);
                    body->addStretch();
                    break;
                case FirstBootStep::Count:
                    break;
            }
            if (p) {
                m_stack->addWidget(p);
            }
        }

        auto* nav = new QHBoxLayout;
        m_backBtn = new QPushButton(QStringLiteral("Back"));
        m_nextBtn = new QPushButton(QStringLiteral("Next"));
        m_nextBtn->setObjectName(QStringLiteral("Primary"));
        nav->addWidget(m_backBtn);
        nav->addStretch();
        nav->addWidget(m_nextBtn);
        root->addLayout(nav);

        connect(m_backBtn, &QPushButton::clicked, this, [this] {
            if (m_cursor > 0) {
                syncFromInputs();
                showStep(m_cursor - 1);
            }
        });
        connect(m_nextBtn, &QPushButton::clicked, this, [this] {
            syncFromInputs();
            if (m_cursor + 1 < m_steps.size()) {
                m_cfg.lastCompletedStep = static_cast<int>(m_steps[m_cursor]);
                (void)FirstBootModel::saveToFileAtomic(m_cfgPath, m_cfg);
                showStep(m_cursor + 1);
            } else {
                finishSetup();
            }
        });
    }

    void syncFromInputs() {
        if (m_langBox) m_cfg.language = m_langBox->currentText().toStdString();
        if (m_regionBox) m_cfg.region = m_regionBox->currentText().toStdString();
        if (m_kbBox) m_cfg.keyboard = m_kbBox->currentText().toStdString();
        if (m_tzBox) m_cfg.timezone = m_tzBox->currentText().toStdString();
        if (m_themeBox) {
            m_cfg.themeMode = m_themeBox->currentText().toStdString();
            if (m_cfg.wallpaperChoice.empty()) {
                m_cfg.wallpaperChoice = "wallpaper_001.png";
            }
        }
        if (m_profileBox) m_cfg.desktopProfile = m_profileBox->currentText().toStdString();
        if (m_userEdit) m_cfg.username = m_userEdit->text().trimmed().toStdString();
        if (m_fullNameEdit) m_cfg.fullname = m_fullNameEdit->text().trimmed().toStdString();
        if (m_telemetryChk) m_cfg.privacyTelemetry = m_telemetryChk->isChecked();
        if (m_crashChk) m_cfg.privacyCrashReports = m_crashChk->isChecked();
        if (m_motionChk) m_cfg.reducedMotion = m_motionChk->isChecked();
    }

    void showStep(std::size_t idx) {
        m_cursor = idx;
        m_stack->setCurrentIndex(static_cast<int>(idx));
        m_progress->setRange(0, static_cast<int>(m_steps.size()));
        m_progress->setValue(static_cast<int>(idx + 1));
        m_backBtn->setEnabled(idx > 0);
        m_nextBtn->setText((idx + 1 == m_steps.size()) ? QStringLiteral("Finish") : QStringLiteral("Next"));
        if (m_steps[idx] == FirstBootStep::Summary && m_summaryLabel) {
            m_summaryLabel->setText(QStringLiteral(
                "Language: %1\nRegion: %2\nKeyboard: %3\nTime Zone: %4\nTheme: %5\nProfile: %6\nTelemetry: %7\nAccount Step: %8")
                .arg(QString::fromStdString(m_cfg.language),
                     QString::fromStdString(m_cfg.region),
                     QString::fromStdString(m_cfg.keyboard),
                     QString::fromStdString(m_cfg.timezone),
                     QString::fromStdString(m_cfg.themeMode),
                     QString::fromStdString(m_cfg.desktopProfile),
                     m_cfg.privacyTelemetry ? QStringLiteral("Opted in") : QStringLiteral("Disabled (default)"),
                     m_cfg.accountAlreadyProvisioned ? QStringLiteral("Already configured by installer") : QStringLiteral("Profile details saved")));
        }
        (void)m_forceReconfigure;
    }

    void finishSetup() {
        auto val = FirstBootModel::validate(m_cfg);
        if (!val.ok) {
            QMessageBox::warning(this, QStringLiteral("Invalid Input"), QString::fromStdString(val.error));
            return;
        }
        m_cfg.lastCompletedStep = static_cast<int>(FirstBootStep::Summary);
        if (!FirstBootModel::saveToFileAtomic(m_cfgPath, m_cfg)) {
            QMessageBox::critical(this, QStringLiteral("Save Failed"), QStringLiteral("Unable to persist first-boot configuration."));
            return;
        }
        (void)FirstBootModel::writeCompletionFlag(m_userFlag, m_sysFlag, m_liveSession);
        close();
    }
};

} // namespace

int main(int argc, char** argv) {
    bool verify = false;
    bool nonInteractive = false;
    bool forceReconfigure = false;
    for (int i = 1; i < argc; ++i) {
        std::string arg(argv[i]);
        if (arg == "--verify") verify = true;
        else if (arg == "--non-interactive") nonInteractive = true;
        else if (arg == "--force-reconfigure") forceReconfigure = true;
    }

    if (verify) {
        FirstBootConfig cfg;
        auto steps = FirstBootModel::activeSteps(cfg);
        auto res = FirstBootModel::validate(cfg);
        if (!res.ok || steps.size() != FirstBootModel::stepCount()) {
            std::cerr << "GIRI_FIRSTBOOT_NATIVE_VERIFY_FAIL\n";
            return 1;
        }
        std::cout << "GIRI_FIRSTBOOT_NATIVE_OK steps=" << steps.size() << "\n";
        return 0;
    }

    if (nonInteractive) {
        FirstBootConfig cfg;
        if (!FirstBootModel::validate(cfg).ok) {
            return 1;
        }
        const std::string cfgDir = userConfigDir();
        if (cfgDir.empty()) {
            return 1;
        }
        std::string path = cfgDir + "/user-setup.json";
        return FirstBootModel::saveToFileAtomic(path, cfg) ? 0 : 1;
    }

    QApplication app(argc, argv);
    FirstBootWizard wizard(forceReconfigure);
    wizard.show();
    return app.exec();
}
