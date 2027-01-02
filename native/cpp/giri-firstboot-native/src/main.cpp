#include "giriglass/GiriBranding.hpp"
#include "girishell/AccessibilityConfig.hpp"
#include "girishell/ConfigStore.hpp"
#include "girishell/FirstBootModel.hpp"
#include "girishell/GiriLocale.hpp"

extern "C" {
#include "giriaccounts/giriaccounts.h"
#include "girisys/girisys.h"
}

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QProcess>
#include <QProgressBar>
#include <QPushButton>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QVBoxLayout>
#include <QWidget>

#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

using giri::glass::BrandAssetVariant;
using giri::glass::GiriBranding;
using girishell::FirstBootConfig;
using girishell::FirstBootModel;
using girishell::FirstBootStep;
using girishell::GiriLocale;

namespace {

bool hasExistingNonLiveUser(std::string& outUser, bool liveSession) {
    giri_accounts_list_t list {};
    if (giri_accounts_discover(nullptr, &list) != GIRI_ACCOUNTS_OK) {
        return false;
    }
    for (std::size_t i = 0; i < list.count; ++i) {
        std::string name(list.entries[i].username);
        if (list.entries[i].uid >= 1000 && (!liveSession || (name != "giri" && name != "user" && name != "live"))) {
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
        m_localePath = cfgDir.empty() ? std::string() : (cfgDir + "/locale.json");
        m_userFlag = cfgDir.empty() ? std::string() : (cfgDir + "/first-boot-done");
        m_sysFlag = "/var/lib/giri/first-boot-done";

        if (!m_cfgPath.empty()) {
            (void)FirstBootModel::loadFromFile(m_cfgPath, m_cfg);
        }
        if (!m_localePath.empty()) {
            m_bcp47 = GiriLocale::loadActiveLocale(m_localePath);
        }

        std::string existingUser;
        if (!m_liveSession && hasExistingNonLiveUser(existingUser, m_liveSession)) {
            m_cfg.accountAlreadyProvisioned = true;
            m_cfg.username = existingUser;
        }
        m_steps = FirstBootModel::activeSteps(m_cfg);

        setWindowTitle(QStringLiteral("Giri OS — Setup"));
        setWindowIcon(GiriBranding::brandIcon());
        setAccessibleName(QStringLiteral("Giri OS First Boot Setup"));
        resize(940, 650);
        setMinimumSize(780, 540);
        buildUi();
        applyGlassTheme(m_cfg.themeMode == "light");
        applyLocaleTexts(m_bcp47);

        // Resume cleanly from last saved step if incomplete and not forced to start at 0
        std::size_t startIdx = 0;
        if (!m_forceReconfigure && m_cfg.lastCompletedStep >= 0) {
            for (std::size_t i = 0; i < m_steps.size(); ++i) {
                if (static_cast<int>(m_steps[i]) > m_cfg.lastCompletedStep) {
                    startIdx = i;
                    break;
                }
            }
        }
        showStep(startIdx);
    }

    void jumpToStepForPreview(std::size_t idx) {
        if (idx < m_steps.size()) {
            showStep(idx);
        }
    }

    void selectLanguageForPreview(const QString& bcp47) {
        if (!m_langBox) return;
        const int idx = m_langBox->findData(bcp47);
        if (idx >= 0) {
            m_langBox->setCurrentIndex(idx);
        }
    }

private:
    bool m_forceReconfigure = false;
    bool m_liveSession = false;
    std::string m_cfgPath;
    std::string m_localePath;
    std::string m_userFlag;
    std::string m_sysFlag;
    std::string m_bcp47 = "en-US";
    FirstBootConfig m_cfg;
    std::vector<FirstBootStep> m_steps;
    std::size_t m_cursor = 0;

    QLabel* m_logoLabel = nullptr;
    QLabel* m_titleLabel = nullptr;
    QLabel* m_subtitleLabel = nullptr;
    QLabel* m_welcomeHead = nullptr;
    QLabel* m_welcomeTag = nullptr;
    QLabel* m_langHead = nullptr;
    QLabel* m_regionHead = nullptr;
    QLabel* m_kbHead = nullptr;
    QLabel* m_netHead = nullptr;
    QLabel* m_tzHead = nullptr;
    QLabel* m_userHead = nullptr;
    QLabel* m_appearHead = nullptr;
    QLabel* m_profileHead = nullptr;
    QLabel* m_a11yHead = nullptr;
    QLabel* m_privHead = nullptr;
    QLabel* m_sumHead = nullptr;
    QLabel* m_langMetaLabel = nullptr;
    QLabel* m_netStatusLabel = nullptr;
    QListWidget* m_wifiList = nullptr;
    QLineEdit* m_wifiPwEdit = nullptr;
    QLabel* m_wifiMsgLabel = nullptr;
    QPushButton* m_wifiConnectBtn = nullptr;
    QPushButton* m_wifiScanBtn = nullptr;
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
    QCheckBox* m_a11yHcChk = nullptr;
    QCheckBox* m_a11yOrcaChk = nullptr;
    QCheckBox* m_a11yOskChk = nullptr;
    QLabel* m_summaryLabel = nullptr;

    void applyGlassTheme(bool light) {
        const QString bg = light ? QStringLiteral("#EEF4FF") : QStringLiteral("#070C1A");
        const QString card = light ? QStringLiteral("#FFFFFF") : QStringLiteral("rgba(15,25,48,228)");
        const QString field = light ? QStringLiteral("#F8FAFC") : QStringLiteral("rgba(8,14,28,210)");
        const QString fg = light ? QStringLiteral("#0F172A") : QStringLiteral("#E2EEFF");
        const QString sub = light ? QStringLiteral("#475569") : QStringLiteral("#94A3B8");
        const QString border = light ? QStringLiteral("#CBD5E1") : QStringLiteral("rgba(56,189,248,95)");
        const QString btnBg = light ? QStringLiteral("#E2E8F0") : QStringLiteral("rgba(25,40,72,225)");
        const QString btnHover = light ? QStringLiteral("#CBD5E1") : QStringLiteral("rgba(38,64,112,245)");
        setStyleSheet(QStringLiteral(
            "QWidget#Root { background: %1; color: %2; }"
            "QWidget#Card { background: %3; border: 1px solid %5; border-radius: 16px; }"
            "QLabel { color: %2; background: transparent; }"
            "QLabel#Sub { color: %4; }"
            "QCheckBox { color: %2; background: transparent; spacing: 8px; }"
            "QCheckBox::indicator { width: 17px; height: 17px; border: 1px solid %5; border-radius: 4px; background: %6; }"
            "QCheckBox::indicator:checked { background: #2563EB; border-color: #38BDF8; }"
            "QComboBox, QLineEdit { background: %6; color: %2; border: 1px solid %5; border-radius: 8px; padding: 8px 10px; min-height: 22px; }"
            "QComboBox QAbstractItemView { background: %3; color: %2; selection-background-color: #2563EB; selection-color: #FFFFFF; border: 1px solid %5; }"
            "QListWidget { background: %6; color: %2; border: 1px solid %5; border-radius: 10px; padding: 6px; outline: 0; }"
            "QListWidget::item { color: %2; padding: 7px 10px; border-radius: 6px; }"
            "QListWidget::item:selected { background: #2563EB; color: #FFFFFF; }"
            "QPushButton { background: %7; color: %2; border: 1px solid %5; border-radius: 10px; padding: 9px 18px; font-weight: 600; }"
            "QPushButton:hover { background: %8; }"
            "QPushButton#Primary { background: #2563EB; border: 1px solid #38BDF8; color: #FFFFFF; }"
            "QPushButton#Primary:hover { background: #1D4ED8; }"
            "QProgressBar { background: %7; border: none; border-radius: 4px; max-height: 6px; }"
            "QProgressBar::chunk { background: qlineargradient(x1:0,y1:0,x2:1,y2:0, stop:0 #06B6D4, stop:1 #2563EB); border-radius: 4px; }"
        ).arg(bg, fg, card, sub, border, field, btnBg, btnHover));

        if (m_logoLabel) {
            const QPixmap logo = GiriBranding::loadLogoPixmap(
                light ? BrandAssetVariant::LogoLightBackground : BrandAssetVariant::LogoDarkBackground, 36, 1.0);
            if (!logo.isNull()) {
                m_logoLabel->setPixmap(logo);
            }
        }
    }

    void applyLocaleTexts(const std::string& bcp47) {
        m_bcp47 = bcp47;
        const auto& e = GiriLocale::findByBcp47(bcp47);
        setLayoutDirection(e.rtl ? Qt::RightToLeft : Qt::LeftToRight);
        QFont f = font();
        f.setFamilies({
            QStringLiteral("Inter"), QStringLiteral("Noto Sans"),
            QStringLiteral("Noto Sans Devanagari"), QStringLiteral("Noto Sans Bengali"),
            QStringLiteral("Noto Sans Gujarati"), QStringLiteral("Noto Sans Gurmukhi"),
            QStringLiteral("Noto Sans Kannada"), QStringLiteral("Noto Sans Malayalam"),
            QStringLiteral("Noto Sans Oriya"), QStringLiteral("Noto Sans Tamil"),
            QStringLiteral("Noto Sans Telugu"), QStringLiteral("Noto Sans Meetei Mayek"),
            QStringLiteral("Noto Sans Ol Chiki"), QStringLiteral("Noto Naskh Arabic"),
            QStringLiteral("Noto Nastaliq Urdu"), QStringLiteral("DejaVu Sans")
        });
        setFont(f);
        auto tr = [&](const char* key) {
            return QString::fromStdString(GiriLocale::translate(bcp47, key));
        };
        if (m_welcomeHead) m_welcomeHead->setText(tr("welcome_title"));
        if (m_welcomeTag) m_welcomeTag->setText(tr("welcome_tagline"));
        if (m_langHead) m_langHead->setText(tr("language_title"));
        if (m_regionHead) m_regionHead->setText(tr("region_title"));
        if (m_kbHead) m_kbHead->setText(tr("keyboard_title"));
        if (m_netHead) m_netHead->setText(tr("network_title"));
        if (m_tzHead) m_tzHead->setText(tr("timezone_title"));
        if (m_userHead) m_userHead->setText(tr("account_title"));
        if (m_appearHead) m_appearHead->setText(tr("appearance_title"));
        if (m_a11yHead) m_a11yHead->setText(tr("accessibility_title"));
        if (m_privHead) m_privHead->setText(tr("privacy_title"));
        if (m_sumHead) m_sumHead->setText(tr("summary_title"));
        if (m_langMetaLabel) {
            m_langMetaLabel->setText(QStringLiteral(
                "Script: %1  •  Direction: %2  •  Input: %3\nPreferred fonts: %4\nLocale: %5  •  Core UI keys: %6% (%7)")
                .arg(QString::fromUtf8(e.script),
                     e.rtl ? QStringLiteral("Right-to-Left (RTL)") : QStringLiteral("Left-to-Right (LTR)"),
                     QString::fromUtf8(e.inputMethod),
                     QString::fromUtf8(e.preferredFonts),
                     QString::fromUtf8(e.posixLocale))
                .arg(GiriLocale::coreCoveragePercent(e), 0, 'f', 0)
                .arg(QString::fromUtf8(e.reviewStatus)));
        }
        if (m_backBtn) m_backBtn->setText(tr("back"));
        if (m_nextBtn) {
            m_nextBtn->setText((m_cursor + 1 == m_steps.size()) ? tr("finish") : tr("next"));
        }
    }

    void refreshWifiList(bool triggerScan) {
        if (!m_wifiList || !m_wifiMsgLabel) return;
        if (m_netStatusLabel) m_netStatusLabel->setText(queryNetworkSummary());
        if (triggerScan) {
            char errBuf[256] = {};
            (void)giri_sys_wifi_scan(errBuf, sizeof(errBuf));
        }
        giri_sys_wifi_ap_t aps[24] = {};
        std::size_t count = 0;
        const auto st = giri_sys_list_wifi_aps(aps, 24, &count);
        m_wifiList->clear();
        if (st != GIRI_SYS_OK || count == 0) {
            auto* empty = new QListWidgetItem(QStringLiteral("No Wi-Fi networks detected. You can continue offline and connect later from the Topbar."));
            empty->setFlags(Qt::NoItemFlags);
            m_wifiList->addItem(empty);
            if (m_wifiConnectBtn) m_wifiConnectBtn->setEnabled(false);
            m_wifiMsgLabel->setText(QStringLiteral("Offline continuation is always supported."));
            return;
        }
        for (std::size_t i = 0; i < count; ++i) {
            const QString ssid = QString::fromUtf8(aps[i].ssid);
            if (ssid.isEmpty()) continue;
            const QString label = QStringLiteral("%1  (%2%%3%4)")
                .arg(ssid)
                .arg(aps[i].signal_pct)
                .arg(aps[i].secured ? QStringLiteral(", Secured") : QStringLiteral(", Open"))
                .arg(aps[i].active ? QStringLiteral(" — Connected") : QString());
            auto* it = new QListWidgetItem(label);
            it->setData(Qt::UserRole, ssid);
            it->setData(Qt::UserRole + 1, aps[i].secured);
            m_wifiList->addItem(it);
        }
        if (m_wifiList->count() > 0) {
            m_wifiList->setCurrentRow(0);
            if (m_wifiConnectBtn) m_wifiConnectBtn->setEnabled(true);
        }
        m_wifiMsgLabel->setText(QStringLiteral("Select a network above, enter password if secured, and click Connect — or press Next to continue offline."));
    }

    QString queryNetworkSummary() const {
        giri_sys_network_t net{};
        if (giri_sys_query_network(&net) == GIRI_SYS_OK && net.available) {
            if (net.connected) {
                return QStringLiteral("Connected (%1%2) — ready for updates.")
                    .arg(net.type == GIRI_NET_ETHERNET ? QStringLiteral("Ethernet") : QStringLiteral("Wi-Fi"),
                         net.ip_addr[0] ? QStringLiteral(", %1").arg(QString::fromUtf8(net.ip_addr)) : QString());
            }
            return QStringLiteral("Currently disconnected. Giri OS works fully offline; connect anytime from the Topbar.");
        }
        return QStringLiteral("No active network interface detected. Offline setup is supported cleanly.");
    }

    QWidget* makePage(const QString& heading, const QString& desc, QVBoxLayout*& outBody, QLabel** outHead = nullptr) {
        auto* page = new QWidget;
        auto* lay = new QVBoxLayout(page);
        lay->setContentsMargins(28, 24, 28, 24);
        lay->setSpacing(14);
        auto* h = new QLabel(heading);
        h->setStyleSheet(QStringLiteral("font-size: 21px; font-weight: 700;"));
        h->setWordWrap(true);
        if (outHead) *outHead = h;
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
        root->setSpacing(12);

        auto* hdr = new QHBoxLayout;
        m_logoLabel = new QLabel;
        hdr->addWidget(m_logoLabel);
        hdr->addSpacing(12);
        auto* hdrTxt = new QVBoxLayout;
        m_titleLabel = new QLabel(QStringLiteral("FIRST BOOT SETUP  •  GIRI OS 0.1.0-BETA.1"));
        m_titleLabel->setStyleSheet(QStringLiteral("font-size: 12px; font-weight: 700; color: #0EA5E9; letter-spacing: 1px;"));
        m_subtitleLabel = new QLabel(m_liveSession
            ? QStringLiteral("Live Session Mode — Preferences remain local and will not lock system-wide setup.")
            : QStringLiteral("A new way to experience computing."));
        m_subtitleLabel->setObjectName(QStringLiteral("Sub"));
        hdrTxt->addWidget(m_titleLabel);
        hdrTxt->addWidget(m_subtitleLabel);
        hdr->addLayout(hdrTxt);
        hdr->addStretch();
        root->addLayout(hdr);

        m_progress = new QProgressBar;
        m_progress->setTextVisible(false);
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
                                 QStringLiteral("Let's personalize your Debian 12 desktop in a few clear steps. Zero telemetry is enabled by default."),
                                 body, &m_welcomeHead);
                    m_welcomeTag = new QLabel(GiriBranding::officialTagline());
                    m_welcomeTag->setStyleSheet(QStringLiteral("font-size: 16px; font-weight: 600; color: #0EA5E9;"));
                    body->addWidget(m_welcomeTag);
                    body->addStretch();
                    break;
                case FirstBootStep::Language:
                    p = makePage(QStringLiteral("Choose Your Language"),
                                 QStringLiteral("English plus all 22 languages in the Eighth Schedule to the Constitution of India. RTL is supported for Kashmiri, Sindhi, and Urdu."),
                                 body, &m_langHead);
                    m_langBox = new QComboBox;
                    m_langBox->setAccessibleName(QStringLiteral("Display language selector"));
                    for (const auto& loc : GiriLocale::allLocales()) {
                        m_langBox->addItem(QString::fromStdString(GiriLocale::displayLabel(loc)), QString::fromUtf8(loc.bcp47));
                    }
                    {
                        const int li = m_langBox->findData(QString::fromStdString(m_bcp47));
                        if (li >= 0) m_langBox->setCurrentIndex(li);
                    }
                    m_langMetaLabel = new QLabel;
                    m_langMetaLabel->setObjectName(QStringLiteral("Sub"));
                    m_langMetaLabel->setWordWrap(true);
                    connect(m_langBox, &QComboBox::currentIndexChanged, this, [this](int) {
                        const QString code = m_langBox->currentData().toString();
                        applyLocaleTexts(code.toStdString());
                    });
                    body->addWidget(m_langBox);
                    body->addWidget(m_langMetaLabel);
                    body->addStretch();
                    break;
                case FirstBootStep::Region:
                    p = makePage(QStringLiteral("Region & Locale"),
                                 QStringLiteral("Choose your regional format for dates, numbers, and units."), body, &m_regionHead);
                    m_regionBox = new QComboBox;
                    m_regionBox->setAccessibleName(QStringLiteral("Region selector"));
                    m_regionBox->addItems({QStringLiteral("India (IN)"), QStringLiteral("Nepal (NP)"),
                                           QStringLiteral("Bangladesh (BD)"), QStringLiteral("Sri Lanka (LK)"),
                                           QStringLiteral("United States (US)"), QStringLiteral("United Kingdom (GB)"),
                                           QStringLiteral("Singapore (SG)"), QStringLiteral("Germany (DE)"),
                                           QStringLiteral("France (FR)"), QStringLiteral("Japan (JP)")});
                    m_regionBox->setCurrentText(QString::fromStdString(m_cfg.region));
                    body->addWidget(m_regionBox);
                    body->addStretch();
                    break;
                case FirstBootStep::Keyboard:
                    p = makePage(QStringLiteral("Keyboard Layout"),
                                 QStringLiteral("Select your physical keyboard layout. Indic & Urdu typing uses IBus (m17n) when installed."), body, &m_kbHead);
                    m_kbBox = new QComboBox;
                    m_kbBox->setAccessibleName(QStringLiteral("Keyboard layout selector"));
                    m_kbBox->addItems({QStringLiteral("US Standard (QWERTY)"), QStringLiteral("Indian (InScript)"),
                                       QStringLiteral("Hindi (KaGaPa / IBus)"), QStringLiteral("Bengali / Assamese (IBus)"),
                                       QStringLiteral("Tamil / Telugu / Malayalam / Kannada (IBus)"), QStringLiteral("Urdu / Kashmiri / Sindhi (IBus)"),
                                       QStringLiteral("UK Extended"), QStringLiteral("French (AZERTY)"), QStringLiteral("German (QWERTZ)")});
                    m_kbBox->setCurrentText(QString::fromStdString(m_cfg.keyboard));
                    body->addWidget(m_kbBox);
                    body->addStretch();
                    break;
                case FirstBootStep::Network: {
                    p = makePage(QStringLiteral("Network & Offline Setup"),
                                 QStringLiteral("Connect to Wi-Fi now or continue offline. Giri OS works fully offline."), body, &m_netHead);
                    m_netStatusLabel = new QLabel(queryNetworkSummary());
                    m_netStatusLabel->setWordWrap(true);
                    body->addWidget(m_netStatusLabel);
                    m_wifiList = new QListWidget;
                    m_wifiList->setMaximumHeight(160);
                    m_wifiList->setAccessibleName(QStringLiteral("Available Wi-Fi networks"));
                    body->addWidget(m_wifiList);
                    auto* pwRow = new QHBoxLayout;
                    m_wifiPwEdit = new QLineEdit;
                    m_wifiPwEdit->setEchoMode(QLineEdit::Password);
                    m_wifiPwEdit->setPlaceholderText(QStringLiteral("Wi-Fi password (masked, never logged)"));
                    m_wifiPwEdit->setAccessibleName(QStringLiteral("Wi-Fi password"));
                    m_wifiConnectBtn = new QPushButton(QStringLiteral("Connect"));
                    m_wifiConnectBtn->setObjectName(QStringLiteral("Primary"));
                    connect(m_wifiConnectBtn, &QPushButton::clicked, this, [this]() {
                        QListWidgetItem* cur = m_wifiList ? m_wifiList->currentItem() : nullptr;
                        if (!cur || !cur->data(Qt::UserRole).isValid()) return;
                        const QString ssid = cur->data(Qt::UserRole).toString();
                        const bool secured = cur->data(Qt::UserRole + 1).toBool();
                        QByteArray psk = secured ? m_wifiPwEdit->text().toUtf8() : QByteArray();
                        m_wifiMsgLabel->setText(QStringLiteral("Connecting to %1...").arg(ssid));
                        QApplication::processEvents();
                        char errBuf[256] = {};
                        const auto rc = giri_sys_wifi_connect(
                            ssid.toUtf8().constData(),
                            secured ? psk.constData() : nullptr,
                            errBuf, sizeof(errBuf));
                        psk.fill('\0');
                        m_wifiPwEdit->clear();
                        if (rc == GIRI_SYS_OK) {
                            m_wifiMsgLabel->setText(QStringLiteral("Connected to %1.").arg(ssid));
                        } else {
                            m_wifiMsgLabel->setText(QStringLiteral("Connection failed: %1. You may retry or continue offline.")
                                .arg(errBuf[0] ? QString::fromUtf8(errBuf) : QStringLiteral("check password/signal")));
                        }
                        if (m_netStatusLabel) m_netStatusLabel->setText(queryNetworkSummary());
                    });
                    pwRow->addWidget(m_wifiPwEdit, 1);
                    pwRow->addWidget(m_wifiConnectBtn);
                    body->addLayout(pwRow);
                    m_wifiMsgLabel = new QLabel;
                    m_wifiMsgLabel->setObjectName(QStringLiteral("Sub"));
                    m_wifiMsgLabel->setWordWrap(true);
                    body->addWidget(m_wifiMsgLabel);
                    auto* row = new QHBoxLayout;
                    m_wifiScanBtn = new QPushButton(QStringLiteral("Scan Wi-Fi"));
                    connect(m_wifiScanBtn, &QPushButton::clicked, this, [this]() { refreshWifiList(true); });
                    auto* netBtn = new QPushButton(QStringLiteral("Advanced Network..."));
                    const QString nmBin = QStandardPaths::findExecutable(QStringLiteral("nm-connection-editor"));
                    netBtn->setEnabled(!nmBin.isEmpty());
                    connect(netBtn, &QPushButton::clicked, this, [nmBin]() {
                        (void)QProcess::startDetached(nmBin, {});
                    });
                    row->addWidget(m_wifiScanBtn);
                    row->addWidget(netBtn);
                    row->addStretch();
                    body->addLayout(row);
                    refreshWifiList(false);
                    body->addStretch();
                    break;
                }
                case FirstBootStep::TimeZone:
                    p = makePage(QStringLiteral("Time Zone"),
                                 QStringLiteral("Choose your local time zone."), body, &m_tzHead);
                    m_tzBox = new QComboBox;
                    m_tzBox->setAccessibleName(QStringLiteral("Time zone selector"));
                    m_tzBox->addItems({QStringLiteral("Asia/Kolkata"), QStringLiteral("Asia/Kathmandu"),
                                       QStringLiteral("Asia/Dhaka"), QStringLiteral("Asia/Colombo"),
                                       QStringLiteral("Asia/Singapore"), QStringLiteral("Asia/Tokyo"),
                                       QStringLiteral("UTC"), QStringLiteral("Europe/London"),
                                       QStringLiteral("Europe/Berlin"), QStringLiteral("America/New_York"),
                                       QStringLiteral("America/Los_Angeles")});
                    m_tzBox->setCurrentText(QString::fromStdString(m_cfg.timezone));
                    body->addWidget(m_tzBox);
                    body->addStretch();
                    break;
                case FirstBootStep::UserSetup:
                    p = makePage(QStringLiteral("Confirm Profile Details"),
                                 QStringLiteral("Linux/PAM manages account passwords securely. Set your display profile name below."), body, &m_userHead);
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
                                 QStringLiteral("Choose Dark or Light Glass appearance. Preview updates immediately."), body, &m_appearHead);
                    m_themeBox = new QComboBox;
                    m_themeBox->setAccessibleName(QStringLiteral("Theme mode"));
                    m_themeBox->addItems({QStringLiteral("dark"), QStringLiteral("light")});
                    m_themeBox->setCurrentText(QString::fromStdString(m_cfg.themeMode));
                    connect(m_themeBox, &QComboBox::currentTextChanged, this, [this](const QString& mode) {
                        applyGlassTheme(mode == QStringLiteral("light"));
                    });
                    body->addWidget(m_themeBox);
                    body->addStretch();
                    break;
                case FirstBootStep::DesktopProfile:
                    p = makePage(QStringLiteral("Desktop Profile"),
                                 QStringLiteral("Modern enables GLX glass blur when supported. Classic optimizes performance for Intel HD 2000 and older GPUs."), body, &m_profileHead);
                    m_profileBox = new QComboBox;
                    m_profileBox->setAccessibleName(QStringLiteral("Desktop profile"));
                    m_profileBox->addItems({QStringLiteral("modern"), QStringLiteral("classic")});
                    m_profileBox->setCurrentText(QString::fromStdString(m_cfg.desktopProfile));
                    body->addWidget(m_profileBox);
                    body->addStretch();
                    break;
                case FirstBootStep::Accessibility:
                    p = makePage(QStringLiteral("Accessibility"),
                                 QStringLiteral("Enable assistive features anytime. On-screen keyboard never opens automatically unless you turn it on here."), body, &m_a11yHead);
                    m_motionChk = new QCheckBox(QStringLiteral("Reduce animations (accessibility / legacy GPUs)"));
                    m_motionChk->setChecked(m_cfg.reducedMotion);
                    m_a11yHcChk = new QCheckBox(QStringLiteral("High contrast surfaces and borders"));
                    m_a11yHcChk->setChecked(m_cfg.a11yHighContrast);
                    m_a11yOrcaChk = new QCheckBox(QStringLiteral("Enable Screen Reader (Orca, when installed)"));
                    m_a11yOrcaChk->setChecked(m_cfg.a11yScreenReader);
                    m_a11yOskChk = new QCheckBox(QStringLiteral("Launch On-Screen Keyboard on sign-in"));
                    m_a11yOskChk->setChecked(m_cfg.a11yOsk);
                    body->addWidget(m_motionChk);
                    body->addWidget(m_a11yHcChk);
                    body->addWidget(m_a11yOrcaChk);
                    body->addWidget(m_a11yOskChk);
                    body->addStretch();
                    break;
                case FirstBootStep::Privacy:
                    p = makePage(QStringLiteral("Privacy & Zero Telemetry"),
                                 QStringLiteral("Giri OS sends zero data by default. Both options stay off unless you explicitly opt in."), body, &m_privHead);
                    m_telemetryChk = new QCheckBox(QStringLiteral("Enable optional usage telemetry (OFF by default)"));
                    m_telemetryChk->setChecked(m_cfg.privacyTelemetry);
                    m_crashChk = new QCheckBox(QStringLiteral("Enable optional local crash diagnostics (OFF by default)"));
                    m_crashChk->setChecked(m_cfg.privacyCrashReports);
                    body->addWidget(m_telemetryChk);
                    body->addWidget(m_crashChk);
                    body->addStretch();
                    break;
                case FirstBootStep::Summary:
                    p = makePage(QStringLiteral("Ready to Launch Giri Horizon"),
                                 QStringLiteral("Review your selections below and click Finish to save."), body, &m_sumHead);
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
                if (!m_localePath.empty()) (void)GiriLocale::saveActiveLocale(m_localePath, m_bcp47);
                showStep(m_cursor + 1);
            } else {
                finishSetup();
            }
        });
    }

    void syncFromInputs() {
        if (m_langBox) {
            m_bcp47 = m_langBox->currentData().toString().toStdString();
            m_cfg.language = m_bcp47;
        }
        if (m_regionBox) m_cfg.region = m_regionBox->currentText().toStdString();
        if (m_kbBox) m_cfg.keyboard = m_kbBox->currentText().toStdString();
        if (m_tzBox) m_cfg.timezone = m_tzBox->currentText().toStdString();
        if (m_themeBox) {
            m_cfg.themeMode = m_themeBox->currentText().toStdString();
            if (m_cfg.wallpaperChoice.empty()) m_cfg.wallpaperChoice = "wallpaper_001.png";
        }
        if (m_profileBox) m_cfg.desktopProfile = m_profileBox->currentText().toStdString();
        if (m_userEdit) m_cfg.username = m_userEdit->text().trimmed().toStdString();
        if (m_fullNameEdit) m_cfg.fullname = m_fullNameEdit->text().trimmed().toStdString();
        if (m_telemetryChk) m_cfg.privacyTelemetry = m_telemetryChk->isChecked();
        if (m_crashChk) m_cfg.privacyCrashReports = m_crashChk->isChecked();
        if (m_motionChk) m_cfg.reducedMotion = m_motionChk->isChecked();
        if (m_a11yHcChk) m_cfg.a11yHighContrast = m_a11yHcChk->isChecked();
        if (m_a11yOrcaChk) m_cfg.a11yScreenReader = m_a11yOrcaChk->isChecked();
        if (m_a11yOskChk) m_cfg.a11yOsk = m_a11yOskChk->isChecked();
    }

    void showStep(std::size_t idx) {
        m_cursor = idx;
        m_stack->setCurrentIndex(static_cast<int>(idx));
        m_progress->setRange(0, static_cast<int>(m_steps.size()));
        m_progress->setValue(static_cast<int>(idx + 1));
        m_backBtn->setEnabled(idx > 0);
        const auto& loc = GiriLocale::findByBcp47(m_bcp47);
        m_nextBtn->setText((idx + 1 == m_steps.size()) ? QString::fromUtf8(loc.btnFinish) : QString::fromUtf8(loc.btnNext));
        if (m_steps[idx] == FirstBootStep::Summary && m_summaryLabel) {
            m_summaryLabel->setText(QStringLiteral(
                "Language: %1 (%2, %3)\nRegion: %4\nKeyboard: %5\nTime Zone: %6\nTheme: %7\nProfile: %8\n"
                "Accessibility: HC=%9, Orca=%10, OSK=%11, ReducedMotion=%12\nTelemetry: %13\nAccount Step: %14")
                .arg(QString::fromStdString(GiriLocale::displayLabel(loc)),
                     QString::fromUtf8(loc.bcp47),
                     loc.rtl ? QStringLiteral("RTL") : QStringLiteral("LTR"),
                     QString::fromStdString(m_cfg.region),
                     QString::fromStdString(m_cfg.keyboard),
                     QString::fromStdString(m_cfg.timezone),
                     QString::fromStdString(m_cfg.themeMode),
                     QString::fromStdString(m_cfg.desktopProfile),
                     m_cfg.a11yHighContrast ? QStringLiteral("On") : QStringLiteral("Off"),
                     m_cfg.a11yScreenReader ? QStringLiteral("On") : QStringLiteral("Off"),
                     m_cfg.a11yOsk ? QStringLiteral("On") : QStringLiteral("Off"),
                     m_cfg.reducedMotion ? QStringLiteral("On") : QStringLiteral("Off"),
                     m_cfg.privacyTelemetry ? QStringLiteral("Opted in") : QStringLiteral("Disabled (default)"),
                     m_cfg.accountAlreadyProvisioned ? QStringLiteral("Already configured by installer") : QStringLiteral("Profile details saved")));
        }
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
        if (!m_localePath.empty()) {
            (void)GiriLocale::saveActiveLocale(m_localePath, m_bcp47);
        }
        // Sync selected Accessibility & Appearance preferences cleanly into user ConfigStore
        giri::shell::ConfigStore store;
        giri::shell::PersonalizationConfig pCfg;
        giri::shell::DockModel dock;
        if (store.load(pCfg, dock)) {
            pCfg.appearance().themeMode = (m_cfg.themeMode == "light")
                ? giri::shell::ThemeMode::Light
                : giri::shell::ThemeMode::Dark;
            pCfg.appearance().reducedMotion = m_cfg.reducedMotion;
            (void)store.save(pCfg, dock);
        }
        giri::shell::AccessibilitySettings a11y;
        const std::string a11yPath = giri::shell::AccessibilityConfig::defaultPath(store.configDir());
        (void)giri::shell::AccessibilityConfig::load(a11yPath, a11y);
        a11y.highContrast = m_cfg.a11yHighContrast;
        a11y.screenReaderEnabled = m_cfg.a11yScreenReader;
        a11y.oskEnabled = m_cfg.a11yOsk;
        a11y.reducedMotion = m_cfg.reducedMotion;
        (void)giri::shell::AccessibilityConfig::save(a11yPath, a11y);

        // Apply session keyboard layout non-destructively when setxkbmap is available
        const QString xkb = QStandardPaths::findExecutable(QStringLiteral("setxkbmap"));
        if (!xkb.isEmpty()) {
            const auto& loc = GiriLocale::findByBcp47(m_bcp47);
            if (m_cfg.keyboard.find("InScript") != std::string::npos) {
                (void)QProcess::startDetached(xkb, {QStringLiteral("in")});
            } else if (loc.xkbLayout && *loc.xkbLayout != '\0' && std::string(loc.xkbLayout) != "us") {
                QStringList args{QString::fromLatin1(loc.xkbLayout)};
                if (loc.xkbVariant && *loc.xkbVariant != '\0') args << QStringLiteral("-variant") << QString::fromLatin1(loc.xkbVariant);
                (void)QProcess::startDetached(xkb, args);
            }
        }

        (void)FirstBootModel::writeCompletionFlag(m_userFlag, m_sysFlag, m_liveSession);
        if (!m_liveSession) {
            const QString home = QString::fromLocal8Bit(std::getenv("HOME"));
            if (!home.isEmpty()) {
                QFile::remove(home + QStringLiteral("/.config/autostart/giri-welcome.desktop"));
                QFile::remove(home + QStringLiteral("/Desktop/giri-welcome.desktop"));
                QFile::remove(home + QStringLiteral("/.config/giri/logs/welcome.log"));
                const QString appsDir = home + QStringLiteral("/.local/share/applications");
                QDir().mkpath(appsDir);
                QFile hideDesk(appsDir + QStringLiteral("/giri-welcome.desktop"));
                if (hideDesk.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
                    hideDesk.write("[Desktop Entry]\nType=Application\nName=Giri Welcome\nHidden=true\nNoDisplay=true\n");
                    hideDesk.close();
                }
            }
        }
        close();
    }
};

} // namespace

int main(int argc, char** argv) {
    bool verify = false;
    bool nonInteractive = false;
    bool forceReconfigure = false;
    std::string previewOut;
    int previewStep = 0;
    QString previewLang;
    for (int i = 1; i < argc; ++i) {
        std::string arg(argv[i]);
        if (arg == "--verify") verify = true;
        else if (arg == "--non-interactive") nonInteractive = true;
        else if (arg == "--force-reconfigure") forceReconfigure = true;
        else if (arg == "--preview-frame" && i + 1 < argc) previewOut = argv[++i];
        else if (arg == "--step" && i + 1 < argc) previewStep = std::atoi(argv[++i]);
        else if (arg == "--lang" && i + 1 < argc) previewLang = QString::fromUtf8(argv[++i]);
    }

    if (verify) {
        FirstBootConfig cfg;
        auto steps = FirstBootModel::activeSteps(cfg);
        auto res = FirstBootModel::validate(cfg);
        if (!res.ok || steps.size() != FirstBootModel::stepCount() || GiriLocale::allLocales().size() != 23U) {
            std::cerr << "GIRI_FIRSTBOOT_NATIVE_VERIFY_FAIL\n";
            return 1;
        }
        std::cout << "GIRI_FIRSTBOOT_NATIVE_OK steps=" << steps.size() << " locales=" << GiriLocale::allLocales().size() << "\n";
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
        return FirstBootModel::saveToFileAtomic(cfgDir + "/user-setup.json", cfg) ? 0 : 1;
    }

    QApplication app(argc, argv);
    FirstBootWizard wizard(forceReconfigure);
    if (!previewOut.empty()) {
        if (!previewLang.isEmpty()) wizard.selectLanguageForPreview(previewLang);
        wizard.jumpToStepForPreview(static_cast<std::size_t>(std::max(0, previewStep)));
        wizard.show();
        QApplication::processEvents();
        QImage img(wizard.size(), QImage::Format_ARGB32_Premultiplied);
        wizard.render(&img);
        if (!img.save(QString::fromStdString(previewOut))) return 1;
        std::cout << "GIRI_FIRSTBOOT_NATIVE_PREVIEW_OK " << previewOut << "\n";
        return 0;
    }
    wizard.show();
    return app.exec();
}
