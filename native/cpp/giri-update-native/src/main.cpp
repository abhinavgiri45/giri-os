/*
 * Giri OS — Native C++20 / Qt6 Giri Update Manager (Ordinary-User Redesign)
 *
 * Primary screen: simple, clear OS update experience ("You're up to date.",
 * "Updates are available.", "Download & install", "Restart required.").
 * Raw APT output, lock paths, channel switches (Beta/Nightly), upgrade planner,
 * and repository/R2 backend diagnostics live inside Advanced & Troubleshooting.
 *
 * Security: unprivileged UI only; privileged actions go through Polkit wrappers
 * (/usr/bin/giri-update-refresh, /usr/bin/giri-update-apply). Zero R2 write secrets.
 */

#include "giriglass/GiriBranding.hpp"
#include "girishell/ConfigStore.hpp"
#include "girishell/DualStorageBackend.hpp"
#include "girishell/OsRollbackManager.hpp"
#include "girishell/R2UpdateBackend.hpp"
#include "girishell/ReleaseMigrationEngine.hpp"
#include "girishell/ReleaseSecurity.hpp"
#include "girishell/StoreModel.hpp"
#include "girishell/UpdateClient.hpp"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QFile>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QPainter>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QProcess>
#include <QProgressBar>
#include <QPushButton>
#include <QRegularExpression>
#include <QScreen>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QSysInfo>
#include <QTabWidget>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <QWidget>

#include <algorithm>
#include <cstdlib>
#include <ctime>
#include <iostream>
#include <map>
#include <string>
#include <vector>

using giri::glass::BrandAssetVariant;
using giri::glass::GiriBranding;
using girishell::StoreModel;
using girishell::UpdateClient;
using girishell::UpdateHistory;
using girishell::UpdateOperationLock;

namespace {

enum class UiState {
    UpToDate,
    Checking,
    Available,
    Downloading,
    Installing,
    RestartRequired,
    Completed,
    Failed
};

std::string utcNowIso() {
    std::time_t now = std::time(nullptr);
    struct tm tmbuf {};
    gmtime_r(&now, &tmbuf);
    char buf[32];
    std::strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M UTC", &tmbuf);
    return std::string(buf);
}

QString formatBytesHuman(std::uint64_t bytes) {
    if (bytes == 0) return QStringLiteral("Size calculated during install");
    if (bytes < 1024ULL) return QStringLiteral("%1 B").arg(bytes);
    if (bytes < 1024ULL * 1024ULL) return QStringLiteral("%1 KiB").arg(static_cast<double>(bytes) / 1024.0, 0, 'f', 1);
    return QStringLiteral("%1 MiB").arg(static_cast<double>(bytes) / (1024.0 * 1024.0), 0, 'f', 1);
}

QPixmap renderStatusBadge(UiState st, int px = 56) {
    QPixmap pm(px, px);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);

    QColor bg(34, 197, 94);
    QString glyph = QStringLiteral("✓");
    switch (st) {
        case UiState::UpToDate:
        case UiState::Completed:
            bg = QColor(22, 163, 74);
            glyph = QStringLiteral("✓");
            break;
        case UiState::Checking:
            bg = QColor(37, 99, 235);
            glyph = QStringLiteral("↻");
            break;
        case UiState::Available:
        case UiState::Downloading:
        case UiState::Installing:
            bg = QColor(2, 132, 199);
            glyph = QStringLiteral("↓");
            break;
        case UiState::RestartRequired:
            bg = QColor(217, 119, 6);
            glyph = QStringLiteral("↻");
            break;
        case UiState::Failed:
            bg = QColor(220, 38, 38);
            glyph = QStringLiteral("!");
            break;
    }
    p.setPen(Qt::NoPen);
    p.setBrush(bg);
    p.drawEllipse(QRectF(2, 2, px - 4, px - 4));
    p.setPen(Qt::white);
    QFont f = p.font();
    f.setPixelSize(px / 2);
    f.setBold(true);
    p.setFont(f);
    p.drawText(QRectF(0, 0, px, px), Qt::AlignCenter, glyph);
    return pm;
}

QString detailedCategoryLabel(const QString& pkg, girishell::UpdateCategory base) {
    const QString low = pkg.toLower();
    if (low.startsWith(QStringLiteral("linux-image")) || low.startsWith(QStringLiteral("linux-headers"))) {
        return QStringLiteral("System & Kernel");
    }
    if (low.startsWith(QStringLiteral("firmware-")) || low.contains(QStringLiteral("mesa")) || low.contains(QStringLiteral("nvidia"))) {
        return QStringLiteral("Drivers & Hardware");
    }
    if (low.startsWith(QStringLiteral("giri-"))) {
        return QStringLiteral("Giri OS");
    }
    if (low.contains(QStringLiteral("openbox")) || low.contains(QStringLiteral("picom")) || low.contains(QStringLiteral("lightdm")) || low.contains(QStringLiteral("dunst"))) {
        return QStringLiteral("Desktop");
    }
    return QString::fromUtf8(UpdateClient::categoryName(base));
}

struct ParsedPendingPkg {
    QString name;
    QString category;
    QString currentVer;
    QString candidateVer;
    std::uint64_t sizeBytes = 0;
    QString sizeText;
    QString description;
};

struct PkgMetadataHint {
    std::uint64_t sizeBytes = 0;
    QString description;
};

PkgMetadataHint queryPackageMeta(const QString& pkgName, const QString& candidateVer) {
    PkgMetadataHint hint;
    if (pkgName.isEmpty() || candidateVer.isEmpty()) return hint;
    QProcess p;
    p.start(QStringLiteral("apt-cache"), {QStringLiteral("show"), pkgName + QStringLiteral("=") + candidateVer});
    if (!p.waitForFinished(2500) || p.exitCode() != 0) return hint;
    const QString out = QString::fromUtf8(p.readAllStandardOutput());
    const QRegularExpression sizeRe(QStringLiteral("(?m)^Size:\\s*([0-9]+)\\s*$"));
    const auto sm = sizeRe.match(out);
    if (sm.hasMatch()) {
        bool ok = false;
        const std::uint64_t b = sm.captured(1).toULongLong(&ok);
        if (ok) hint.sizeBytes = b;
    }
    const QRegularExpression descRe(QStringLiteral("(?m)^Description(?:-en)?:\\s*(.+)\\s*$"));
    const auto dm = descRe.match(out);
    if (dm.hasMatch()) {
        hint.description = dm.captured(1).trimmed();
    }
    return hint;
}

std::vector<ParsedPendingPkg> parsePendingPackages(const QString& aptSimOut) {
    std::vector<ParsedPendingPkg> rows;
    const QRegularExpression instRe(
        QStringLiteral("^Inst\\s+([^\\s]+)\\s+(?:\\[([^\\]]+)\\]\\s+)?\\(([^\\s\\)]+)(?:\\s+([^\\)]+))?\\)"));
    const auto items = UpdateClient::parseCategorizedSimulation(aptSimOut.toStdString());
    std::map<std::string, girishell::UpdateCategory> catMap;
    for (const auto& it : items) catMap[it.packageName] = it.category;
    const QStringList lines = aptSimOut.split('\n', Qt::SkipEmptyParts);
    for (const QString& line : lines) {
        const auto m = instRe.match(line.trimmed());
        if (!m.hasMatch()) continue;
        const QString pkg = m.captured(1);
        const QString curVer = m.captured(2).isEmpty() ? QStringLiteral("(new)") : m.captured(2);
        const QString newVer = m.captured(3);
        const std::string origin = m.captured(4).toStdString();
        auto cat = girishell::UpdateCategory::System;
        const auto cit = catMap.find(pkg.toStdString());
        if (cit != catMap.end()) cat = cit->second;
        else cat = UpdateClient::categorizePackageUpdate(pkg.toStdString(), origin);
        const PkgMetadataHint meta = queryPackageMeta(pkg, newVer);
        rows.push_back({pkg, detailedCategoryLabel(pkg, cat), curVer, newVer, meta.sizeBytes,
                        meta.sizeBytes > 0 ? formatBytesHuman(meta.sizeBytes) : QStringLiteral("—"),
                        meta.description});
    }
    return rows;
}

class UpdateWindow final : public QWidget {
public:
    explicit UpdateWindow(QWidget* parent = nullptr)
        : QWidget(parent)
        , m_opLock(StoreModel::sharedUserLockPath()) {
        giri::shell::ConfigStore store;
        giri::shell::PersonalizationConfig cfg;
        giri::shell::DockModel dock;
        m_lightTheme = store.load(cfg, dock) && cfg.appearance().themeMode == giri::shell::ThemeMode::Light;

        setWindowTitle(QStringLiteral("Giri Update"));
        setWindowIcon(GiriBranding::brandIcon());
        setAccessibleName(QStringLiteral("Giri Update"));
        if (const QScreen* scr = QGuiApplication::primaryScreen()) {
            const QRect avail = scr->availableGeometry();
            resize(std::min(920, std::max(720, avail.width() - 60)),
                   std::min(580, std::max(460, avail.height() - 40)));
        } else {
            resize(900, 560);
        }
        setMinimumSize(720, 460);
        setObjectName(QStringLiteral("Root"));

        auto* outer = new QVBoxLayout(this);
        outer->setContentsMargins(24, 18, 24, 16);
        outer->setSpacing(14);

        // Clean top header
        auto* hdr = new QHBoxLayout;
        m_logoLabel = new QLabel;
        hdr->addWidget(m_logoLabel);
        hdr->addSpacing(10);
        auto* titleWrap = new QVBoxLayout;
        titleWrap->setSpacing(1);
        auto* title = new QLabel(QStringLiteral("Giri Update"));
        title->setObjectName(QStringLiteral("Title"));
        auto* sub = new QLabel(QStringLiteral("Giri OS 0.1.0-beta.1  •  Debian %1 base  •  Keep Giri OS secure and up to date")
            .arg(QString::fromStdString(m_client.readOsRelease().debianCodename)));
        sub->setObjectName(QStringLiteral("Muted"));
        titleWrap->addWidget(title);
        titleWrap->addWidget(sub);
        hdr->addLayout(titleWrap, 1);

        m_themeBtn = new QPushButton(m_lightTheme ? QStringLiteral("Dark") : QStringLiteral("Light"));
        m_themeBtn->setAccessibleName(QStringLiteral("Toggle light or dark theme"));
        connect(m_themeBtn, &QPushButton::clicked, this, [this]() {
            m_lightTheme = !m_lightTheme;
            m_themeBtn->setText(m_lightTheme ? QStringLiteral("Dark") : QStringLiteral("Light"));
            applyTheme();
        });
        m_advToggleBtn = new QPushButton(QStringLiteral("Advanced && Troubleshooting"));
        m_advToggleBtn->setAccessibleName(QStringLiteral("Open advanced update diagnostics and settings"));
        connect(m_advToggleBtn, &QPushButton::clicked, this, [this]() {
            const bool toAdv = (m_pages->currentIndex() == 0);
            m_pages->setCurrentIndex(toAdv ? 1 : 0);
            m_advToggleBtn->setText(toAdv ? QStringLiteral("← Back to Updates") : QStringLiteral("Advanced && Troubleshooting"));
            if (toAdv) {
                showAudit();
                evaluateInPlaceUpgrade();
                runRecoveryDiagnostics();
            }
        });
        hdr->addWidget(m_themeBtn);
        hdr->addWidget(m_advToggleBtn);
        outer->addLayout(hdr);

        m_pages = new QStackedWidget;
        m_pages->addWidget(buildSimplePage());
        m_pages->addWidget(buildAdvancedPage());
        outer->addWidget(m_pages, 1);

        // Subtle footer separating Store and Updater
        auto* foot = new QHBoxLayout;
        auto* footNote = new QLabel(QStringLiteral("Looking for apps like LibreOffice or VLC? Open Giri Store."));
        footNote->setObjectName(QStringLiteral("Muted"));
        auto* storeBtn = new QPushButton(QStringLiteral("Open Giri Store"));
        storeBtn->setObjectName(QStringLiteral("LinkBtn"));
        connect(storeBtn, &QPushButton::clicked, this, []() {
            (void)QProcess::startDetached(QStringLiteral("/usr/bin/giri-store-native"), {});
        });
        foot->addWidget(footNote);
        foot->addStretch(1);
        foot->addWidget(storeBtn);
        outer->addLayout(foot);

        applyTheme();
        const UpdateHistory h = m_client.loadHistory();
        if (!h.lastCheckedUtc.empty()) {
            m_lastCheckedStr = QString::fromStdString(h.lastCheckedUtc);
        }
        if (m_client.isRebootRequired()) {
            setUiState(UiState::RestartRequired, QStringLiteral("Restart required"),
                       QStringLiteral("Updates have been installed. Restart your computer to finish applying them."));
        } else {
            setUiState(UiState::UpToDate, QStringLiteral("You're up to date"),
                       QStringLiteral("Last checked: %1").arg(m_lastCheckedStr));
        }
    }

    void showAdvancedViewForTest() {
        m_pages->setCurrentIndex(1);
        m_advToggleBtn->setText(QStringLiteral("← Back to Updates"));
        showAudit();
        evaluateInPlaceUpgrade();
        runRecoveryDiagnostics();
    }

private:
    UpdateClient m_client;
    UpdateOperationLock m_opLock;
    bool m_lightTheme = false;
    bool m_cancelledByUser = false;
    QString m_lastCheckedStr{QStringLiteral("Never checked")};
    std::uint64_t m_totalDownloadBytes = 0;
    std::vector<ParsedPendingPkg> m_pending;
    QString m_streamBuf;

    QStackedWidget* m_pages = nullptr;
    QLabel* m_logoLabel = nullptr;
    QPushButton* m_themeBtn = nullptr;
    QPushButton* m_advToggleBtn = nullptr;

    // Simple primary view controls
    QLabel* m_stateIcon = nullptr;
    QLabel* m_stateHeadline = nullptr;
    QLabel* m_stateSub = nullptr;
    QProgressBar* m_progress = nullptr;
    QPushButton* m_checkBtn = nullptr;
    QPushButton* m_installBtn = nullptr;
    QPushButton* m_cancelBtn = nullptr;
    QPushButton* m_restartNowBtn = nullptr;
    QPushButton* m_restartLaterBtn = nullptr;
    QListWidget* m_friendlyList = nullptr;

    // Advanced & Troubleshooting controls
    QComboBox* m_channelBox = nullptr;
    QComboBox* m_targetBox = nullptr;
    QCheckBox* m_backupChk = nullptr;
    QTreeWidget* m_pkgTree = nullptr;
    QPlainTextEdit* m_log = nullptr;
    QPlainTextEdit* m_upgradeReport = nullptr;
    QPlainTextEdit* m_recoveryText = nullptr;
    QPushButton* m_refreshBtn = nullptr;
    QPushButton* m_startMigrateBtn = nullptr;
    QPushButton* m_rollbackBtn = nullptr;
    girishell::ReleaseMigrationEngine m_migrationEngine;
    QProcess* m_proc = nullptr;

    QWidget* buildSimplePage() {
        auto* page = new QWidget;
        auto* v = new QVBoxLayout(page);
        v->setContentsMargins(0, 0, 0, 0);
        v->setSpacing(14);

        auto* hero = new QWidget;
        hero->setObjectName(QStringLiteral("Card"));
        auto* hLay = new QHBoxLayout(hero);
        hLay->setContentsMargins(24, 22, 24, 22);
        hLay->setSpacing(18);

        m_stateIcon = new QLabel;
        m_stateIcon->setFixedSize(56, 56);
        hLay->addWidget(m_stateIcon, 0, Qt::AlignTop);

        auto* textCol = new QVBoxLayout;
        textCol->setSpacing(5);
        m_stateHeadline = new QLabel(QStringLiteral("You're up to date"));
        m_stateHeadline->setObjectName(QStringLiteral("Headline"));
        m_stateSub = new QLabel(QStringLiteral("Last checked: Never checked"));
        m_stateSub->setObjectName(QStringLiteral("Muted"));
        m_stateSub->setWordWrap(true);
        textCol->addWidget(m_stateHeadline);
        textCol->addWidget(m_stateSub);

        m_progress = new QProgressBar;
        m_progress->setRange(0, 0);
        m_progress->setTextVisible(false);
        m_progress->setFixedHeight(6);
        m_progress->hide();
        textCol->addWidget(m_progress);

        auto* btnRow = new QHBoxLayout;
        btnRow->setSpacing(10);
        m_checkBtn = new QPushButton(QStringLiteral("Check for updates"));
        m_checkBtn->setObjectName(QStringLiteral("Primary"));
        m_installBtn = new QPushButton(QStringLiteral("Download && install"));
        m_installBtn->setObjectName(QStringLiteral("Primary"));
        m_installBtn->hide();
        m_cancelBtn = new QPushButton(QStringLiteral("Cancel"));
        m_cancelBtn->hide();
        m_restartNowBtn = new QPushButton(QStringLiteral("Restart now"));
        m_restartNowBtn->setObjectName(QStringLiteral("Primary"));
        m_restartNowBtn->hide();
        m_restartLaterBtn = new QPushButton(QStringLiteral("Restart later"));
        m_restartLaterBtn->hide();
        btnRow->addWidget(m_checkBtn);
        btnRow->addWidget(m_installBtn);
        btnRow->addWidget(m_restartNowBtn);
        btnRow->addWidget(m_restartLaterBtn);
        btnRow->addWidget(m_cancelBtn);
        btnRow->addStretch(1);
        textCol->addSpacing(6);
        textCol->addLayout(btnRow);
        hLay->addLayout(textCol, 1);
        v->addWidget(hero);

        auto* listTitle = new QLabel(QStringLiteral("Available updates"));
        listTitle->setObjectName(QStringLiteral("SectionLabel"));
        v->addWidget(listTitle);

        m_friendlyList = new QListWidget;
        m_friendlyList->setObjectName(QStringLiteral("FriendlyList"));
        m_friendlyList->setAccessibleName(QStringLiteral("Available operating system updates"));
        m_friendlyList->setSelectionMode(QAbstractItemView::NoSelection);
        auto* emptyItem = new QListWidgetItem(QStringLiteral("No pending updates right now. Click \"Check for updates\" to look for security fixes and improvements."));
        emptyItem->setFlags(Qt::NoItemFlags);
        m_friendlyList->addItem(emptyItem);
        v->addWidget(m_friendlyList, 1);

        connect(m_checkBtn, &QPushButton::clicked, this, &UpdateWindow::runCheckForUpdates);
        connect(m_installBtn, &QPushButton::clicked, this, [this]() { runPrivilegedAction(QStringLiteral("apply-safe")); });
        connect(m_cancelBtn, &QPushButton::clicked, this, &UpdateWindow::cancelActiveOperation);
        connect(m_restartLaterBtn, &QPushButton::clicked, this, [this]() {
            m_restartNowBtn->hide();
            m_restartLaterBtn->hide();
            m_stateSub->setText(QStringLiteral("Restart postponed. Your updates will finish applying the next time you restart."));
        });
        connect(m_restartNowBtn, &QPushButton::clicked, this, [this]() {
            if (QMessageBox::question(this, QStringLiteral("Restart now?"),
                    QStringLiteral("Save your work before restarting. Restart Giri OS now?"),
                    QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes) {
                (void)QProcess::startDetached(QStringLiteral("systemctl"), {QStringLiteral("reboot")});
            }
        });
        return page;
    }

    QWidget* buildAdvancedPage() {
        auto* tabs = new QTabWidget;
        tabs->setAccessibleName(QStringLiteral("Advanced update diagnostics"));

        // Tab 1: History, Channels & Technical Details
        auto* histPage = new QWidget;
        auto* hLay = new QVBoxLayout(histPage);
        hLay->setSpacing(10);

        auto* chRow = new QHBoxLayout;
        chRow->addWidget(new QLabel(QStringLiteral("Release Channel (Stable recommended):")));
        m_channelBox = new QComboBox;
        m_channelBox->addItems({QStringLiteral("stable"), QStringLiteral("beta"), QStringLiteral("nightly")});
        m_channelBox->setCurrentText(QString::fromUtf8(UpdateClient::channelName(m_client.loadChannelConfig())));
        connect(m_channelBox, &QComboBox::currentTextChanged, this, [this](const QString& txt) {
            girishell::UpdateChannel ch = girishell::UpdateChannel::Stable;
            if (UpdateClient::parseChannel(txt.toStdString(), ch)) (void)m_client.saveChannelConfigAtomic(ch);
        });
        chRow->addWidget(m_channelBox);
        m_refreshBtn = new QPushButton(QStringLiteral("Refresh Metadata"));
        connect(m_refreshBtn, &QPushButton::clicked, this, [this]() { runPrivilegedAction(QStringLiteral("refresh")); });
        chRow->addStretch(1);
        chRow->addWidget(m_refreshBtn);
        hLay->addLayout(chRow);

        m_pkgTree = new QTreeWidget;
        m_pkgTree->setHeaderLabels({QStringLiteral("Package"), QStringLiteral("Category"), QStringLiteral("Version Change"), QStringLiteral("Download Size")});
        m_pkgTree->setRootIsDecorated(false);
        m_pkgTree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
        m_pkgTree->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
        m_pkgTree->header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
        m_pkgTree->header()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
        hLay->addWidget(m_pkgTree, 1);

        m_log = new QPlainTextEdit;
        m_log->setReadOnly(true);
        m_log->setAccessibleName(QStringLiteral("Repository info and troubleshooting logs"));
        hLay->addWidget(m_log, 1);
        tabs->addTab(histPage, QStringLiteral("History && Details"));

        // Tab 2: Universal Debian Release Migration & Rollback
        auto* upgPage = new QWidget;
        auto* gLay = new QVBoxLayout(upgPage);
        gLay->setSpacing(10);
        auto* upgIntro = new QLabel(QStringLiteral(
            "Universal Release Migration Engine (adapter-based; rollback required before major upgrade)\n"
            "• Current release metadata and future Debian onboarding are registry-driven. Unvalidated future releases are never exposed as installable.\n"
            "• Replaceable storage backend: IUpdateStorageBackend (Cloudflare R2 S3 adapter disabled by default; zero client write secrets; free-tier-only)."));
        upgIntro->setWordWrap(true);
        upgIntro->setObjectName(QStringLiteral("Muted"));
        gLay->addWidget(upgIntro);

        auto* targetRow = new QHBoxLayout;
        targetRow->addWidget(new QLabel(QStringLiteral("Target Release:")));
        m_targetBox = new QComboBox;
        m_targetBox->addItems({QStringLiteral("trixie"), QStringLiteral("bookworm"), QStringLiteral("forky (unreleased — blocked)")});
        connect(m_targetBox, &QComboBox::currentTextChanged, this, [this]() { evaluateInPlaceUpgrade(); });
        targetRow->addWidget(m_targetBox);
        m_backupChk = new QCheckBox(QStringLiteral("I confirm /home, accounts, and settings are backed up"));
        connect(m_backupChk, &QCheckBox::toggled, this, [this]() { evaluateInPlaceUpgrade(); });
        targetRow->addWidget(m_backupChk);
        targetRow->addStretch(1);
        gLay->addLayout(targetRow);

        auto* upgBtns = new QHBoxLayout;
        auto* evalBtn = new QPushButton(QStringLiteral("Review Major Upgrade"));
        evalBtn->setObjectName(QStringLiteral("Primary"));
        connect(evalBtn, &QPushButton::clicked, this, [this]() { evaluateInPlaceUpgrade(); });
        m_startMigrateBtn = new QPushButton(QStringLiteral("Start Approved Major Upgrade"));
        m_startMigrateBtn->setEnabled(false);
        connect(m_startMigrateBtn, &QPushButton::clicked, this, [this]() { runMigrationAction(QStringLiteral("migrate")); });
        m_rollbackBtn = new QPushButton(QStringLiteral("Roll Back Last Upgrade"));
        m_rollbackBtn->setEnabled(false);
        connect(m_rollbackBtn, &QPushButton::clicked, this, [this]() { runMigrationAction(QStringLiteral("rollback")); });
        upgBtns->addWidget(evalBtn);
        upgBtns->addWidget(m_startMigrateBtn);
        upgBtns->addWidget(m_rollbackBtn);
        upgBtns->addStretch(1);
        gLay->addLayout(upgBtns);

        m_upgradeReport = new QPlainTextEdit;
        m_upgradeReport->setReadOnly(true);
        m_upgradeReport->setAccessibleName(QStringLiteral("Major upgrade migration plan and compatibility report"));
        gLay->addWidget(m_upgradeReport, 1);
        tabs->addTab(upgPage, QStringLiteral("System Upgrade"));

        // Tab 3: Recovery & Diagnostics
        auto* recPage = new QWidget;
        auto* rLay = new QVBoxLayout(recPage);
        rLay->setSpacing(8);
        auto* rNote = new QLabel(QStringLiteral("Read-only package-manager lock and interrupted-update check. Never modifies packages automatically."));
        rNote->setWordWrap(true);
        rNote->setObjectName(QStringLiteral("Muted"));
        rLay->addWidget(rNote);
        auto* diagBtn = new QPushButton(QStringLiteral("Inspect dpkg && Lock State"));
        connect(diagBtn, &QPushButton::clicked, this, [this]() { runRecoveryDiagnostics(); });
        rLay->addWidget(diagBtn, 0, Qt::AlignLeft);
        m_recoveryText = new QPlainTextEdit;
        m_recoveryText->setReadOnly(true);
        rLay->addWidget(m_recoveryText, 1);
        tabs->addTab(recPage, QStringLiteral("Recovery && Diagnostics"));

        return tabs;
    }

    void setUiState(UiState st, const QString& headline, const QString& subtitle) {
        m_stateIcon->setPixmap(renderStatusBadge(st, 56));
        m_stateHeadline->setText(headline);
        m_stateSub->setText(subtitle);
        const bool busy = (st == UiState::Checking || st == UiState::Downloading || st == UiState::Installing);
        m_progress->setVisible(busy);
        m_checkBtn->setEnabled(!busy);
        m_cancelBtn->setVisible(busy);
        m_installBtn->setVisible(st == UiState::Available);
        m_installBtn->setEnabled(st == UiState::Available && privilegedHelperAvailable());
        m_restartNowBtn->setVisible(st == UiState::RestartRequired);
        m_restartLaterBtn->setVisible(st == UiState::RestartRequired);
        if (m_refreshBtn) m_refreshBtn->setEnabled(!busy && privilegedHelperAvailable());
    }

    void applyTheme() {
        if (m_lightTheme) {
            setStyleSheet(QStringLiteral(
                "QWidget#Root { background: #F4F7FB; color: #0F172A; font-family: Inter, 'Noto Sans', sans-serif; font-size: 13px; }"
                "QWidget#Card { background: #FFFFFF; border: 1px solid #D8E1EC; border-radius: 16px; }"
                "QLabel { color: #0F172A; background: transparent; }"
                "QLabel#Title { font-size: 20px; font-weight: 700; color: #0369A1; }"
                "QLabel#Headline { font-size: 22px; font-weight: 700; color: #0F172A; }"
                "QLabel#SectionLabel { font-size: 13px; font-weight: 700; color: #334155; }"
                "QLabel#Muted { color: #52647D; font-size: 12px; }"
                "QListWidget#FriendlyList { background: #FFFFFF; color: #0F172A; border: 1px solid #D8E1EC; border-radius: 14px; padding: 8px; }"
                "QListWidget#FriendlyList::item { padding: 10px 12px; border-bottom: 1px solid #E2E8F0; }"
                "QTabWidget::pane { border: 1px solid #D8E1EC; border-radius: 12px; background: #FFFFFF; padding: 8px; }"
                "QTabBar::tab { background: #E2E8F0; color: #0F172A; padding: 7px 14px; border-top-left-radius: 8px; border-top-right-radius: 8px; margin-right: 4px; font-weight: 600; }"
                "QTabBar::tab:selected { background: #FFFFFF; color: #0369A1; }"
                "QComboBox { background: #FFFFFF; color: #0F172A; border: 1px solid #CBD5E1; border-radius: 8px; padding: 5px 10px; min-width: 110px; }"
                "QComboBox QAbstractItemView { background: #FFFFFF; color: #0F172A; selection-background-color: #2563EB; selection-color: #FFFFFF; }"
                "QTreeWidget, QPlainTextEdit { background: #F8FAFC; color: #0F172A; border: 1px solid #CBD5E1; border-radius: 10px; }"
                "QHeaderView::section { background: #EBF0F7; color: #0F172A; border: none; padding: 6px; font-weight: 600; }"
                "QCheckBox { color: #0F172A; background: transparent; spacing: 8px; }"
                "QCheckBox::indicator { width: 16px; height: 16px; border: 1px solid #94A3B8; border-radius: 4px; background: #FFFFFF; }"
                "QCheckBox::indicator:checked { background: #2563EB; border-color: #1D4ED8; }"
                "QProgressBar { background: #E2E8F0; border: none; border-radius: 3px; }"
                "QProgressBar::chunk { background: #2563EB; border-radius: 3px; }"
                "QPushButton { background: #E2E8F0; color: #0F172A; border: 1px solid #CBD5E1; border-radius: 9px; padding: 8px 16px; font-weight: 600; }"
                "QPushButton:hover { background: #CBD5E1; }"
                "QPushButton#Primary { background: #2563EB; border-color: #2563EB; color: #FFFFFF; }"
                "QPushButton#Primary:hover { background: #1D4ED8; }"
                "QPushButton#LinkBtn { background: transparent; border: none; color: #0369A1; padding: 4px 6px; }"
                "QPushButton#LinkBtn:hover { text-decoration: underline; }"));
        } else {
            setStyleSheet(QStringLiteral(
                "QWidget#Root { background: #070C18; color: #E6EFFC; font-family: Inter, 'Noto Sans', sans-serif; font-size: 13px; }"
                "QWidget#Card { background: #0E182D; border: 1px solid rgba(148,163,184,38); border-radius: 16px; }"
                "QLabel { color: #E6EFFC; background: transparent; }"
                "QLabel#Title { font-size: 20px; font-weight: 700; color: #38BDF8; }"
                "QLabel#Headline { font-size: 22px; font-weight: 700; color: #F1F5F9; }"
                "QLabel#SectionLabel { font-size: 13px; font-weight: 700; color: #CBD5E1; }"
                "QLabel#Muted { color: #94A3B8; font-size: 12px; }"
                "QListWidget#FriendlyList { background: #0E182D; color: #E6EFFC; border: 1px solid rgba(148,163,184,38); border-radius: 14px; padding: 8px; }"
                "QListWidget#FriendlyList::item { padding: 10px 12px; border-bottom: 1px solid rgba(148,163,184,22); }"
                "QTabWidget::pane { border: 1px solid rgba(148,163,184,38); border-radius: 12px; background: #0A1222; padding: 8px; }"
                "QTabBar::tab { background: #101E3A; color: #CBD5E1; padding: 7px 14px; border-top-left-radius: 8px; border-top-right-radius: 8px; margin-right: 4px; font-weight: 600; }"
                "QTabBar::tab:selected { background: #2563EB; color: #FFFFFF; }"
                "QComboBox { background: #091122; color: #E6EFFC; border: 1px solid rgba(148,163,184,60); border-radius: 8px; padding: 5px 10px; min-width: 110px; }"
                "QComboBox QAbstractItemView { background: #0E182D; color: #E6EFFC; selection-background-color: #2563EB; selection-color: #FFFFFF; }"
                "QTreeWidget, QPlainTextEdit { background: #050914; color: #CBD5E1; border: 1px solid rgba(148,163,184,38); border-radius: 10px; }"
                "QHeaderView::section { background: #111E38; color: #CBD5E1; border: none; padding: 6px; font-weight: 600; }"
                "QCheckBox { color: #E6EFFC; background: transparent; spacing: 8px; }"
                "QCheckBox::indicator { width: 16px; height: 16px; border: 1px solid rgba(56,189,248,120); border-radius: 4px; background: #091122; }"
                "QCheckBox::indicator:checked { background: #2563EB; border-color: #38BDF8; }"
                "QProgressBar { background: #111E38; border: none; border-radius: 3px; }"
                "QProgressBar::chunk { background: #38BDF8; border-radius: 3px; }"
                "QPushButton { background: #172540; color: #E6EFFC; border: 1px solid rgba(148,163,184,55); border-radius: 9px; padding: 8px 16px; font-weight: 600; }"
                "QPushButton:hover { background: #223863; border-color: #38BDF8; }"
                "QPushButton#Primary { background: #2563EB; border-color: #38BDF8; color: #FFFFFF; }"
                "QPushButton#Primary:hover { background: #1D4ED8; }"
                "QPushButton#LinkBtn { background: transparent; border: none; color: #38BDF8; padding: 4px 6px; }"
                "QPushButton#LinkBtn:hover { text-decoration: underline; }"));
        }
        if (m_logoLabel) {
            const QPixmap pm = GiriBranding::loadLogoPixmap(
                m_lightTheme ? BrandAssetVariant::LogoLightBackground : BrandAssetVariant::LogoDarkBackground, 32, 1.0);
            if (!pm.isNull()) m_logoLabel->setPixmap(pm);
        }
    }

    static QString resolveHelperWrapper(const QString& action) {
        if (action == QStringLiteral("refresh") && QFile::exists(QStringLiteral("/usr/bin/giri-update-refresh"))) {
            return QStringLiteral("/usr/bin/giri-update-refresh");
        }
        if (action == QStringLiteral("apply-safe") && QFile::exists(QStringLiteral("/usr/bin/giri-update-apply"))) {
            return QStringLiteral("/usr/bin/giri-update-apply");
        }
        return {};
    }

    static bool privilegedHelperAvailable() {
        return QFile::exists(QStringLiteral("/usr/bin/pkexec")) &&
               (!resolveHelperWrapper(QStringLiteral("refresh")).isEmpty() ||
                !resolveHelperWrapper(QStringLiteral("apply-safe")).isEmpty());
    }

    void cancelActiveOperation() {
        if (!m_proc || m_proc->state() == QProcess::NotRunning) return;
        m_cancelledByUser = true;
        m_stateSub->setText(QStringLiteral("Cancelling safely…"));
        m_proc->terminate();
    }

    void runCheckForUpdates() {
        if (m_proc && m_proc->state() != QProcess::NotRunning) return;
        const bool skipRefresh = qEnvironmentVariableIsSet("GIRI_UPDATE_SKIP_REFRESH");
        if (!skipRefresh && privilegedHelperAvailable()) {
            const QString wrapper = resolveHelperWrapper(QStringLiteral("refresh"));
            if (!wrapper.isEmpty()) {
                if (!m_opLock.acquire()) {
                    setUiState(UiState::Failed, QStringLiteral("Another update is in progress"),
                               QStringLiteral("Please wait for Giri Store or another update task to finish, then try again."));
                    return;
                }
                m_cancelledByUser = false;
                m_log->clear();
                setUiState(UiState::Checking, QStringLiteral("Checking for updates…"),
                           QStringLiteral("Refreshing signed repository metadata and checking for security fixes."));
                m_proc = new QProcess(this);
                connect(m_proc, &QProcess::readyReadStandardOutput, this, [this]() {
                    if (m_proc) m_log->appendPlainText(QString::fromUtf8(m_proc->readAllStandardOutput()).trimmed());
                });
                connect(m_proc, &QProcess::readyReadStandardError, this, [this]() {
                    if (m_proc) m_log->appendPlainText(QString::fromUtf8(m_proc->readAllStandardError()).trimmed());
                });
                connect(m_proc, &QProcess::finished, this, [this](int exitCode, QProcess::ExitStatus exitStatus) {
                    const bool ok = (!m_cancelledByUser && exitStatus == QProcess::NormalExit && exitCode == 0);
                    m_opLock.release();
                    if (m_proc) { m_proc->deleteLater(); m_proc = nullptr; }
                    if (m_cancelledByUser) {
                        m_lastCheckedStr = QString::fromStdString(utcNowIso());
                        setUiState(UiState::UpToDate, QStringLiteral("Check cancelled"),
                                   QStringLiteral("Last checked: %1").arg(m_lastCheckedStr));
                        return;
                    }
                    if (!ok) {
                        m_lastCheckedStr = QString::fromStdString(utcNowIso());
                        setUiState(UiState::Failed, QStringLiteral("Update check could not verify metadata"),
                                   QStringLiteral("Signature, repository, or network verification failed. Open Advanced & Troubleshooting for details."));
                        UpdateHistory hist = m_client.loadHistory();
                        hist.lastCheckedUtc = m_lastCheckedStr.toStdString();
                        hist.lastResult = "refresh_failed";
                        (void)m_client.saveHistoryAtomic(hist);
                        return;
                    }
                    runSimulateUpgradeCheck();
                });
                m_proc->start(QStringLiteral("/usr/bin/pkexec"), {wrapper});
                return;
            }
        }
        runSimulateUpgradeCheck();
    }

    void runSimulateUpgradeCheck() {
        if (m_proc && m_proc->state() != QProcess::NotRunning) return;
        if (!m_opLock.acquire()) {
            setUiState(UiState::Failed, QStringLiteral("Another update is in progress"),
                       QStringLiteral("Please wait for Giri Store or another update task to finish, then try again."));
            return;
        }
        const std::vector<std::string> aptArgs = {"-s", "upgrade"};
        if (!UpdateClient::areAptArgsSafe(aptArgs)) {
            m_opLock.release();
            return;
        }
        m_cancelledByUser = false;
        m_streamBuf.clear();
        m_pending.clear();
        m_totalDownloadBytes = 0;
        m_pkgTree->clear();
        setUiState(UiState::Checking, QStringLiteral("Checking for updates…"),
                   QStringLiteral("Looking for signed security fixes, drivers, and system improvements."));

        m_proc = new QProcess(this);
        connect(m_proc, &QProcess::readyReadStandardOutput, this, [this]() {
            if (m_proc) m_streamBuf += QString::fromUtf8(m_proc->readAllStandardOutput());
        });
        connect(m_proc, &QProcess::readyReadStandardError, this, [this]() {
            if (m_proc) m_log->appendPlainText(QString::fromUtf8(m_proc->readAllStandardError()).trimmed());
        });
        connect(m_proc, &QProcess::finished, this, [this](int exitCode, QProcess::ExitStatus exitStatus) {
            const bool ok = (!m_cancelledByUser && exitStatus == QProcess::NormalExit && exitCode == 0);
            m_lastCheckedStr = QString::fromStdString(utcNowIso());
            m_pending = parsePendingPackages(m_streamBuf);
            m_totalDownloadBytes = 0;
            m_friendlyList->clear();
            for (const auto& r : m_pending) {
                m_totalDownloadBytes += r.sizeBytes;
                QString itemTxt = QStringLiteral("%1  (%2 → %3)  •  %4%5")
                    .arg(r.name, r.currentVer, r.candidateVer, r.category,
                         r.sizeBytes > 0 ? QStringLiteral("  •  %1").arg(r.sizeText) : QString());
                if (!r.description.isEmpty()) {
                    itemTxt += QStringLiteral("\n%1").arg(r.description);
                }
                auto* fi = new QListWidgetItem(itemTxt);
                m_friendlyList->addItem(fi);
                auto* ti = new QTreeWidgetItem(m_pkgTree);
                ti->setText(0, r.name);
                ti->setText(1, r.category);
                ti->setText(2, QStringLiteral("%1 → %2").arg(r.currentVer, r.candidateVer));
                ti->setText(3, r.sizeText);
            }
            if (m_cancelledByUser) {
                setUiState(UiState::UpToDate, QStringLiteral("Check cancelled"),
                           QStringLiteral("Last checked: %1").arg(m_lastCheckedStr));
            } else if (!ok) {
                setUiState(UiState::Failed, QStringLiteral("Update check could not complete"),
                           QStringLiteral("Check your connection or open Advanced & Troubleshooting for details."));
            } else if (m_pending.empty()) {
                auto* emptyItem = new QListWidgetItem(QStringLiteral("All system components are up to date."));
                emptyItem->setFlags(Qt::NoItemFlags);
                m_friendlyList->addItem(emptyItem);
                setUiState(UiState::UpToDate, QStringLiteral("You're up to date"),
                           QStringLiteral("Last checked: %1").arg(m_lastCheckedStr));
            } else {
                const QString dlTxt = m_totalDownloadBytes > 0
                    ? QStringLiteral(" • Approximate download: %1").arg(formatBytesHuman(m_totalDownloadBytes))
                    : QString();
                setUiState(UiState::Available, QStringLiteral("Updates are available"),
                           QStringLiteral("%1 update(s) ready to install%2  •  Last checked: %3")
                               .arg(m_pending.size()).arg(dlTxt, m_lastCheckedStr));
            }
            UpdateHistory hist = m_client.loadHistory();
            hist.lastCheckedUtc = m_lastCheckedStr.toStdString();
            hist.lastResult = ok ? "check_ok" : (m_cancelledByUser ? "cancelled" : "check_failed");
            hist.upgradableCount = ok ? static_cast<int>(m_pending.size()) : 0;
            (void)m_client.saveHistoryAtomic(hist);
            m_log->appendPlainText(m_streamBuf.trimmed());
            m_opLock.release();
            if (m_proc) { m_proc->deleteLater(); m_proc = nullptr; }
        });
        m_proc->start(QStringLiteral("apt-get"), {QStringLiteral("-s"), QStringLiteral("upgrade")});
    }

    void runPrivilegedAction(const QString& action) {
        if (m_proc && m_proc->state() != QProcess::NotRunning) return;
        if (action != QStringLiteral("refresh") && action != QStringLiteral("apply-safe")) return;
        if (!privilegedHelperAvailable()) {
            setUiState(UiState::Failed, QStringLiteral("Update could not be installed"),
                       QStringLiteral("System authorization helper is unavailable in this environment."));
            return;
        }
        if (action == QStringLiteral("apply-safe")) {
            const auto disk = m_client.checkDiskSpace("/");
            if (!disk.sufficient) {
                setUiState(UiState::Failed, QStringLiteral("Not enough free space"),
                           QStringLiteral("Free up disk space before installing updates (minimum 2 GB required)."));
                return;
            }
            if (QMessageBox::question(this, QStringLiteral("Install updates"),
                    QStringLiteral("Giri OS will ask for your administrator password to install verified updates.\n\n"
                                   "Your personal files and accounts remain untouched. Continue?"),
                    QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) {
                return;
            }
        }
        if (!m_opLock.acquire()) {
            setUiState(UiState::Failed, QStringLiteral("Another update is in progress"),
                       QStringLiteral("Please wait for the active task to finish."));
            return;
        }
        const QString wrapper = resolveHelperWrapper(action);
        if (wrapper.isEmpty()) {
            m_opLock.release();
            setUiState(UiState::Failed, QStringLiteral("Update could not be installed"),
                       QStringLiteral("Authorized updater helper is missing."));
            return;
        }
        m_cancelledByUser = false;
        m_log->clear();
        setUiState(action == QStringLiteral("refresh") ? UiState::Checking : UiState::Installing,
                   action == QStringLiteral("refresh") ? QStringLiteral("Checking for updates…") : QStringLiteral("Installing updates…"),
                   QStringLiteral("Waiting for administrator approval and applying signed updates."));
        // Never kill an active root dpkg/apt apply transaction mid-flight (GIRI-SEC-015).
        if (action == QStringLiteral("apply-safe")) {
            m_cancelBtn->setVisible(false);
        }

        m_proc = new QProcess(this);
        connect(m_proc, &QProcess::readyReadStandardOutput, this, [this]() {
            if (m_proc) m_log->appendPlainText(QString::fromUtf8(m_proc->readAllStandardOutput()).trimmed());
        });
        connect(m_proc, &QProcess::readyReadStandardError, this, [this]() {
            if (m_proc) m_log->appendPlainText(QString::fromUtf8(m_proc->readAllStandardError()).trimmed());
        });
        connect(m_proc, &QProcess::finished, this, [this, action](int exitCode, QProcess::ExitStatus exitStatus) {
            const bool ok = (!m_cancelledByUser && exitStatus == QProcess::NormalExit && exitCode == 0);
            m_lastCheckedStr = QString::fromStdString(utcNowIso());
            if (m_cancelledByUser) {
                setUiState(UiState::Failed, QStringLiteral("Update cancelled"),
                           QStringLiteral("Open Advanced & Troubleshooting → Recovery & Diagnostics if interrupted."));
            } else if (!ok) {
                setUiState(UiState::Failed, QStringLiteral("Update could not be installed"),
                           QStringLiteral("No changes were forced. Open Advanced & Troubleshooting for logs."));
            } else if (m_client.isRebootRequired()) {
                setUiState(UiState::RestartRequired, QStringLiteral("Restart required"),
                           QStringLiteral("Updates finished installing. Restart now to complete setup."));
            } else {
                setUiState(UiState::Completed, QStringLiteral("Update completed"),
                           QStringLiteral("Your system is now up to date • %1").arg(m_lastCheckedStr));
            }
            UpdateHistory hist = m_client.loadHistory();
            hist.lastCheckedUtc = m_lastCheckedStr.toStdString();
            hist.lastResult = ok ? (action == QStringLiteral("refresh") ? "refresh_ok" : "apply_ok")
                                 : (m_cancelledByUser ? "cancelled" : "failed");
            (void)m_client.saveHistoryAtomic(hist);
            m_opLock.release();
            if (m_proc) { m_proc->deleteLater(); m_proc = nullptr; }
            runRecoveryDiagnostics();
        });
        m_proc->start(QStringLiteral("/usr/bin/pkexec"), {wrapper});
    }

    void showAudit() {
        auto os = m_client.readOsRelease();
        auto src = m_client.inspectAptSources();
        auto keys = m_client.inspectKeyrings();
        auto disk = m_client.checkDiskSpace("/");
        auto backend = UpdateClient::createDefaultBackend();
        const bool polkitOk = m_client.isPolkitPolicyInstalled();

        QString text;
        text += QStringLiteral("OS: %1 %2 • Free Disk: %3 MiB\n")
            .arg(QString::fromStdString(os.name), QString::fromStdString(os.version)).arg(disk.freeMiB);
        text += QStringLiteral("Active Local Backend: %1\n").arg(QString::fromStdString(backend ? backend->backendId() : "none"));
        text += QStringLiteral("Remote Storage Backends: Backblaze B2 PRIVATE PRIMARY (giri-os-releases, us-west-004) • Private GitHub EMERGENCY FALLBACK (abhinavgiri45/giri-os-private-releases, < 2 GiB/asset) • Cloudflare R2 (inactive legacy adapter; zero client write secrets)\n");
        text += QStringLiteral("Polkit Policy: %1 • Trusted Keyrings: %2\n\n")
            .arg(polkitOk ? QStringLiteral("Installed") : QStringLiteral("Missing")).arg(keys.size());
        text += QString::fromStdString(src.summary) + QStringLiteral("\n");
        for (const auto& s : src.sources) {
            text += QStringLiteral("  [%1:%2] %3\n").arg(QString::fromStdString(s.file)).arg(s.line).arg(QString::fromStdString(s.entry));
        }
        const UpdateHistory h = m_client.loadHistory();
        text += QStringLiteral("\nLast Recorded Check: %1 (result=%2, pending=%3)\n")
            .arg(QString::fromStdString(h.lastCheckedUtc.empty() ? "never" : h.lastCheckedUtc),
                 QString::fromStdString(h.lastResult.empty() ? "none" : h.lastResult))
            .arg(h.upgradableCount);
        m_log->setPlainText(text);
    }

    void runMigrationAction(const QString& action) {
        if (m_proc && m_proc->state() != QProcess::NotRunning) return;
        const QString wrapper = (action == QStringLiteral("rollback"))
            ? QStringLiteral("/usr/bin/giri-update-rollback")
            : QStringLiteral("/usr/bin/giri-update-migrate");
        if (!QFile::exists(QStringLiteral("/usr/bin/pkexec")) || !QFile::exists(wrapper)) {
            setUiState(UiState::Failed, QStringLiteral("Migration helper unavailable"),
                       QStringLiteral("Install giri-migrate-helper and Polkit policies before running a major upgrade or rollback."));
            return;
        }
        const QString promptMsg = (action == QStringLiteral("rollback"))
            ? QStringLiteral("Roll back OS files to the last verified pre-upgrade snapshot?\n\n/home, user accounts, and personal files are preserved.")
            : QStringLiteral("Start the approved Debian 12 -> 13 migration?\n\nA SHA-256 verified OS-only recovery snapshot will be created first. "
                             "Your /home files and accounts remain untouched. Continue?");
        if (QMessageBox::question(this, QStringLiteral("Confirm System Action"), promptMsg,
                QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) {
            return;
        }
        if (!m_opLock.acquire()) {
            setUiState(UiState::Failed, QStringLiteral("Another update is in progress"),
                       QStringLiteral("Wait for active package operations to finish."));
            return;
        }
        m_log->clear();
        setUiState(UiState::Installing,
                   action == QStringLiteral("rollback") ? QStringLiteral("Rolling back OS…") : QStringLiteral("Running major upgrade…"),
                   QStringLiteral("Do not power off your computer."));
        m_cancelBtn->setVisible(false);
        m_proc = new QProcess(this);
        connect(m_proc, &QProcess::readyReadStandardOutput, this, [this]() {
            if (m_proc) m_log->appendPlainText(QString::fromUtf8(m_proc->readAllStandardOutput()).trimmed());
        });
        connect(m_proc, &QProcess::readyReadStandardError, this, [this]() {
            if (m_proc) m_log->appendPlainText(QString::fromUtf8(m_proc->readAllStandardError()).trimmed());
        });
        connect(m_proc, &QProcess::finished, this, [this, action](int exitCode, QProcess::ExitStatus exitStatus) {
            const bool ok = (exitStatus == QProcess::NormalExit && exitCode == 0);
            if (ok) {
                setUiState(UiState::RestartRequired,
                           action == QStringLiteral("rollback") ? QStringLiteral("Rollback complete — restart required") : QStringLiteral("Migration staged — restart required"),
                           QStringLiteral("Restart to verify the operating system state automatically."));
            } else {
                setUiState(UiState::Failed, QStringLiteral("System action failed"),
                           QStringLiteral("Review Recovery & Diagnostics for recovery state and logs."));
            }
            m_opLock.release();
            if (m_proc) { m_proc->deleteLater(); m_proc = nullptr; }
            evaluateInPlaceUpgrade();
            runRecoveryDiagnostics();
        });
        m_proc->start(QStringLiteral("/usr/bin/pkexec"), {wrapper});
    }

    void evaluateInPlaceUpgrade() {
        if (!m_upgradeReport) return;
        const auto det = girishell::ReleaseMigrationEngine::detectInstalledRelease();
        const auto disk = m_client.checkDiskSpace("/");
        const auto src = m_client.inspectAptSources();
        const auto keys = m_client.inspectKeyrings();
        QString rawTarget = m_targetBox ? m_targetBox->currentText() : QStringLiteral("trixie");
        const int sp = rawTarget.indexOf(QLatin1Char(' '));
        if (sp > 0) rawTarget = rawTarget.left(sp);

        girishell::PreflightSnapshot snap;
        snap.cpuArch = QSysInfo::currentCpuArchitecture().toStdString();
        if (snap.cpuArch == "x86_64") {
            snap.cpuArch = "amd64";
        }
        snap.freeMiB = disk.freeMiB;
        {
            QProcess dpkgAudit;
            dpkgAudit.start(QStringLiteral("dpkg"), {QStringLiteral("--audit")});
            if (dpkgAudit.waitForFinished(2500)) {
                snap.dpkgClean = (dpkgAudit.exitCode() == 0 &&
                                  dpkgAudit.readAllStandardOutput().trimmed().isEmpty());
            } else {
                dpkgAudit.kill();
                (void)dpkgAudit.waitForFinished(200);
                snap.dpkgClean = false;
            }
        }
        UpdateOperationLock probeLock(StoreModel::sharedUserLockPath());
        snap.aptLockClear = probeLock.acquire();
        if (snap.aptLockClear) probeLock.release();
        snap.snapshotBackendReady = QFile::exists(QStringLiteral("/usr/bin/giri-migrate-helper"));
        snap.keyringsPresent = !keys.empty();
        snap.bootPartitionHealthy = QFile::exists(QStringLiteral("/boot/grub/grub.cfg"));
        snap.userBackupConfirmed = m_backupChk && m_backupChk->isChecked();
        for (const auto& s : src.sources) snap.configuredAptLines.push_back(s.entry);

        const auto plan = m_migrationEngine.buildMigrationPlan(det, rawTarget.toStdString(), snap);
        bool corrupt = false;
        const auto recMeta = girishell::OsRollbackManager::loadMetadata(
            girishell::OsRollbackManager::kDefaultStateRelPath, corrupt);

        QString txt;
        txt += QStringLiteral("Current OS: %1 %2 (Debian base: %3)\n")
            .arg(QString::fromStdString(det.name), QString::fromStdString(det.version),
                 QString::fromStdString(det.debianCodename));
        txt += QStringLiteral("Target Release: %1  •  Adapter: %2\n")
            .arg(QString::fromStdString(plan.targetCodename),
                 QString::fromStdString(plan.adapterId.empty() ? "none" : plan.adapterId));
        txt += QStringLiteral("Lifecycle State: %1\n")
            .arg(QString::fromUtf8(girishell::ReleaseMigrationEngine::lifecycleName(plan.lifecycle)));
        txt += QStringLiteral("Free Disk Space: %1 MiB / Required: %2 MiB (incl. snapshot headroom)\n")
            .arg(plan.actualFreeMiB).arg(plan.requiredFreeMiB);
        txt += QStringLiteral("Estimated Download: %1 MiB\n")
            .arg(plan.estimatedDownloadMiB);
        txt += QStringLiteral("Recovery State: %1  •  Backup/Rollback Helper: %2\n")
            .arg(QString::fromUtf8(girishell::OsRollbackManager::stateName(recMeta.state)),
                 snap.snapshotBackendReady ? QStringLiteral("Installed") : QStringLiteral("Missing"));
        txt += QStringLiteral("Summary: %1\n\n").arg(QString::fromStdString(plan.summary));

        if (!plan.blockers.empty()) {
            txt += QStringLiteral("Blockers:\n");
            for (const auto& b : plan.blockers) txt += QStringLiteral("  [BLOCK] %1\n").arg(QString::fromStdString(b));
            txt += QLatin1Char('\n');
        }
        if (!plan.warnings.empty()) {
            txt += QStringLiteral("Compatibility Warnings:\n");
            for (const auto& w : plan.warnings) txt += QStringLiteral("  [WARN] %1\n").arg(QString::fromStdString(w));
            txt += QLatin1Char('\n');
        }
        if (!plan.releaseNotes.empty()) {
            txt += QStringLiteral("Release Notes:\n  %1\n\n").arg(QString::fromStdString(plan.releaseNotes));
        }
        txt += QStringLiteral("User-Data Preservation:\n"
                              "  [x] /home, user accounts, and /etc/{passwd,shadow,group,gshadow} excluded from rollback\n"
                              "  [x] Modified /etc conffiles preserve local changes (--force-confold)\n"
                              "  [x] Rollback has zero network dependency\n");
        m_upgradeReport->setPlainText(txt);

        if (m_startMigrateBtn) {
            m_startMigrateBtn->setEnabled(plan.ok && plan.installable &&
                QFile::exists(QStringLiteral("/usr/bin/giri-update-migrate")) &&
                QFile::exists(QStringLiteral("/usr/bin/pkexec")));
        }
        if (m_rollbackBtn) {
            m_rollbackBtn->setEnabled(recMeta.metadataValid && !recMeta.snapshotPath.empty() &&
                QFile::exists(QStringLiteral("/usr/bin/giri-update-rollback")) &&
                QFile::exists(QStringLiteral("/usr/bin/pkexec")));
        }
    }

    void runRecoveryDiagnostics() {
        if (!m_recoveryText) return;
        QString out;
        bool corrupt = false;
        const auto recMeta = girishell::OsRollbackManager::loadMetadata(
            girishell::OsRollbackManager::kDefaultStateRelPath, corrupt);
        out += QStringLiteral("Recovery State Machine: %1%2\n")
            .arg(QString::fromUtf8(girishell::OsRollbackManager::stateName(recMeta.state)),
                 corrupt ? QStringLiteral(" (CORRUPT METADATA DETECTED!)") : QString());
        if (!recMeta.snapshotId.empty()) {
            out += QStringLiteral("Active Snapshot: %1 (%2) • Boot Attempts: %3/%4\n")
                .arg(QString::fromStdString(recMeta.snapshotId),
                     QString::fromUtf8(girishell::OsRollbackManager::backendName(recMeta.backend)))
                .arg(recMeta.bootAttempts).arg(recMeta.maxBootAttempts);
        }
        out += QStringLiteral("Update Storage Backends: Backblaze B2 PRIVATE PRIMARY (unconfigured locally; zero embedded client keys) + Private GitHub EMERGENCY FALLBACK (abhinavgiri45/giri-os-private-releases; zero App keys/tokens) + Cloudflare R2 (legacy/inactive; Store apps remain separate via Flathub/APT)\n");
        out += QStringLiteral("User transaction lock (%1): %2\n")
            .arg(QString::fromStdString(StoreModel::sharedUserLockPath()),
                 QFile::exists(QString::fromStdString(StoreModel::sharedUserLockPath())) ? QStringLiteral("exists") : QStringLiteral("clear"));
        out += QStringLiteral("Privileged lock file (/run/lock/giri-update.lock): %1\n")
            .arg(QFile::exists(QStringLiteral("/run/lock/giri-update.lock"))
                ? QStringLiteral("present (exclusive flock verified at runtime by helper)")
                : QStringLiteral("absent"));
        const QString dpkg = QStandardPaths::findExecutable(QStringLiteral("dpkg"));
        if (!dpkg.isEmpty()) {
            QProcess p;
            p.start(dpkg, {QStringLiteral("--audit")});
            if (p.waitForFinished(2500)) {
                const QString auditOut = QString::fromUtf8(p.readAllStandardOutput()).trimmed();
                const QString auditErr = QString::fromUtf8(p.readAllStandardError()).trimmed();
                out += QStringLiteral("\n--- dpkg --audit ---\n%1\n").arg(
                    auditOut.isEmpty() && auditErr.isEmpty()
                        ? QStringLiteral("CLEAN — no interrupted or half-configured packages detected.")
                        : (auditOut + QLatin1Char('\n') + auditErr).trimmed());
            } else {
                p.kill(); (void)p.waitForFinished(100);
                out += QStringLiteral("\ndpkg --audit timed out.\n");
            }
        }
        out += QStringLiteral("\nIf an update was ever interrupted, boot recovery invokes `giri-migrate-helper recover` automatically "
                              "when a verified snapshot exists, or enters RECOVERY_REQUIRED with manual `sudo dpkg --configure -a` instructions.");
        m_recoveryText->setPlainText(out);
    }
};

}  // namespace

int main(int argc, char** argv) {
    bool verify = false;
    bool checkOnly = false;
    for (int i = 1; i < argc; ++i) {
        std::string arg(argv[i]);
        if (arg == "--verify") verify = true;
        else if (arg == "--check-only") checkOnly = true;
    }
    if (verify) {
        UpdateClient client;
        auto os = client.readOsRelease();
        const bool safeOk = UpdateClient::areAptArgsSafe({"-s", "upgrade"});
        const bool unsafeBlocked = !UpdateClient::areAptArgsSafe({"--allow-unauthenticated", "upgrade"});
        const bool r2KeyOk = girishell::R2UpdateSupport::isSafeObjectKey("giri-os/v1/stable/amd64/manifest.json") &&
                             !girishell::R2UpdateSupport::isSafeObjectKey("../evil");
        girishell::CloudflareR2StorageBackend r2Disabled({});
        const bool r2DisabledOk = !r2Disabled.isConfigured() &&
                                  !r2Disabled.fetchText("giri-os/v1/stable/amd64/manifest.json").ok;
        girishell::BackblazeB2StorageBackend b2Disabled({});
        const bool b2DisabledOk = !b2Disabled.isConfigured() &&
                                  !b2Disabled.fetchText("iso/giri-os.iso").ok;
        girishell::GitHubReleasesConfig ghCfg;
        ghCfg.owner = "abhinavgiri45";
        ghCfg.repo = "giri-os-private-releases";
        girishell::GitHubReleasesStorageBackend ghFallback(ghCfg);
        std::string selCode, selErr, normCh, repoErr;
        const bool defaultFailsClosed =
            girishell::UpdateStorageSelector::parseBackendKind("") ==
                girishell::UpdateStorageBackendKind::BackblazeB2 &&
            girishell::UpdateStorageSelector::selectBackendForArtifact(
                girishell::UpdateStorageBackendKind::BackblazeB2,
                1024, &ghFallback, &b2Disabled, selCode, selErr) == nullptr &&
            selCode == "B2_NOT_CONFIGURED";
        const bool dualSelOk = defaultFailsClosed &&
                               ghFallback.isConfigured() &&
                               girishell::UpdateStorageSelector::selectBackendForArtifact(
                                   girishell::UpdateStorageBackendKind::GitHubReleases,
                                   1024, &ghFallback, &b2Disabled, selCode, selErr) == &ghFallback &&
                               !girishell::GitHubAppAuth::validatePrivateFallbackRepo(
                                   "abhinavgiri45/giri-os", repoErr) &&
                               girishell::ReleaseSecurity::normalizeChannel("nightly", normCh) &&
                               normCh == "preview";
        girishell::ReleaseMigrationEngine engine;
        const bool adapterOk = (engine.findAdapter("bookworm", "trixie") != nullptr) &&
                               (engine.findAdapter("bookworm", "forky") == nullptr);
        const bool rollbackGuardOk = girishell::OsRollbackManager::isProtectedUserDataPath("home/alice/file.txt") &&
                                     girishell::OsRollbackManager::isProtectedUserDataPath("etc/shadow");
        if (!safeOk || !unsafeBlocked || !r2KeyOk || !r2DisabledOk || !b2DisabledOk || !dualSelOk || !adapterOk || !rollbackGuardOk) {
            std::cerr << "GIRI_UPDATE_NATIVE_VERIFY_FAIL\n";
            return 1;
        }
        std::cout << "GIRI_UPDATE_NATIVE_OK id=" << os.id
                  << " debian=" << os.debianCodename
                  << " default_storage=" << b2Disabled.backendId()
                  << " secondary_fallback=" << ghFallback.backendId()
                  << " adapters=" << engine.registeredAdapterIds().size()
                  << " reboot_required=" << (client.isRebootRequired() ? "true" : "false") << "\n";
        return 0;
    }
    if (checkOnly) {
        UpdateClient client;
        auto src = client.inspectAptSources();
        auto disk = client.checkDiskSpace("/");
        std::cout << src.summary << " free_mib=" << disk.freeMiB << "\n";
        return 0;
    }
    QApplication app(argc, argv);
    UpdateWindow win;
    win.show();
    return app.exec();
}
