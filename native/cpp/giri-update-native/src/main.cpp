#include "girishell/UpdateClient.hpp"

#include <QApplication>
#include <QComboBox>
#include <QFile>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProcess>
#include <QProgressBar>
#include <QPushButton>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <QWidget>

#include <cstdlib>
#include <ctime>
#include <iostream>
#include <map>
#include <string>
#include <vector>

using girishell::UpdateClient;
using girishell::UpdateHistory;
using girishell::UpdateOperationLock;

namespace {

std::string utcNowIso() {
    std::time_t now = std::time(nullptr);
    struct tm tmbuf {};
    gmtime_r(&now, &tmbuf);
    char buf[32];
    std::strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%SZ", &tmbuf);
    return std::string(buf);
}

std::string defaultLockPath() {
    const char* xdg = std::getenv("XDG_RUNTIME_DIR");
    if (xdg && *xdg != '\0') {
        return std::string(xdg) + "/giri-update.lock";
    }
    const char* home = std::getenv("HOME");
    if (home && *home != '\0') {
        return std::string(home) + "/.cache/giri/giri-update.lock";
    }
    return {};
}

QString formatBytesHuman(std::uint64_t bytes) {
    if (bytes == 0) {
        return QStringLiteral("—");
    }
    if (bytes < 1024ULL) {
        return QStringLiteral("%1 B").arg(bytes);
    }
    if (bytes < 1024ULL * 1024ULL) {
        return QStringLiteral("%1 KiB").arg(static_cast<double>(bytes) / 1024.0, 0, 'f', 1);
    }
    return QStringLiteral("%1 MiB").arg(static_cast<double>(bytes) / (1024.0 * 1024.0), 0, 'f', 2);
}

struct ParsedPendingPkg {
    QString name;
    QString category;
    QString currentVer;
    QString candidateVer;
    QString sizeText;
};

QString queryPackageSizeText(const QString& pkgName, const QString& candidateVer) {
    if (pkgName.isEmpty() || candidateVer.isEmpty()) {
        return QStringLiteral("—");
    }
    QProcess p;
    p.start(QStringLiteral("apt-cache"), {QStringLiteral("show"), pkgName + QStringLiteral("=") + candidateVer});
    if (!p.waitForFinished(3000) || p.exitCode() != 0) {
        return QStringLiteral("—");
    }
    const QString out = QString::fromUtf8(p.readAllStandardOutput());
    const QRegularExpression sizeRe(QStringLiteral("(?m)^Size:\\s*([0-9]+)\\s*$"));
    const auto m = sizeRe.match(out);
    if (!m.hasMatch()) {
        return QStringLiteral("—");
    }
    bool ok = false;
    const std::uint64_t b = m.captured(1).toULongLong(&ok);
    return ok ? formatBytesHuman(b) : QStringLiteral("—");
}

std::vector<ParsedPendingPkg> parsePendingPackages(const QString& aptSimOut) {
    std::vector<ParsedPendingPkg> rows;
    // Example: Inst giri-test-lib [1.0.0] (1.1.0 GiriTest-Security:stable [amd64])
    const QRegularExpression instRe(
        QStringLiteral("^Inst\\s+([^\\s]+)\\s+(?:\\[([^\\]]+)\\]\\s+)?\\(([^\\s\\)]+)(?:\\s+([^\\)]+))?\\)"));
    const auto items = UpdateClient::parseCategorizedSimulation(aptSimOut.toStdString());
    std::map<std::string, girishell::UpdateCategory> catMap;
    for (const auto& it : items) {
        catMap[it.packageName] = it.category;
    }
    const QStringList lines = aptSimOut.split('\n', Qt::SkipEmptyParts);
    for (const QString& line : lines) {
        const auto m = instRe.match(line.trimmed());
        if (!m.hasMatch()) {
            continue;
        }
        const QString pkg = m.captured(1);
        const QString curVer = m.captured(2).isEmpty() ? QStringLiteral("(new)") : m.captured(2);
        const QString newVer = m.captured(3);
        const std::string origin = m.captured(4).toStdString();
        auto cat = girishell::UpdateCategory::System;
        const auto cit = catMap.find(pkg.toStdString());
        if (cit != catMap.end()) {
            cat = cit->second;
        } else {
            cat = UpdateClient::categorizePackageUpdate(pkg.toStdString(), origin);
        }
        rows.push_back({
            pkg,
            QString::fromUtf8(UpdateClient::categoryName(cat)),
            curVer,
            newVer,
            queryPackageSizeText(pkg, newVer)
        });
    }
    return rows;
}

class UpdateWindow final : public QWidget {
public:
    explicit UpdateWindow(QWidget* parent = nullptr)
        : QWidget(parent)
        , m_opLock(defaultLockPath()) {
        setWindowTitle(QStringLiteral("Giri Update — Debian 12 APT Manager"));
        resize(920, 620);
        setMinimumSize(760, 480);
        setObjectName(QStringLiteral("Root"));

        auto* lay = new QVBoxLayout(this);
        lay->setContentsMargins(22, 18, 22, 18);
        lay->setSpacing(10);

        auto* hdrRow = new QHBoxLayout;
        auto* title = new QLabel(QStringLiteral("Giri Update Manager"));
        title->setObjectName(QStringLiteral("Title"));
        m_themeBtn = new QPushButton(QStringLiteral("Light Theme"));
        m_themeBtn->setAccessibleName(QStringLiteral("Toggle Light or Dark theme"));
        connect(m_themeBtn, &QPushButton::clicked, this, [this]() {
            m_lightTheme = !m_lightTheme;
            m_themeBtn->setText(m_lightTheme ? QStringLiteral("Dark Theme") : QStringLiteral("Light Theme"));
            applyTheme();
        });
        hdrRow->addWidget(title);
        hdrRow->addStretch();
        hdrRow->addWidget(m_themeBtn);

        auto* modeNote = new QLabel(QStringLiteral(
            "Unprivileged GUI — dry-run checks need no password; privileged actions authenticate via Polkit. "
            "No automatic OS rollback snapshots are installed; /home data and modified /etc configs are preserved."));
        modeNote->setObjectName(QStringLiteral("Muted"));
        modeNote->setWordWrap(true);

        auto* chRow = new QHBoxLayout;
        auto* chLbl = new QLabel(QStringLiteral("Update Channel (local preference):"));
        m_channelBox = new QComboBox;
        m_channelBox->addItems({QStringLiteral("stable"), QStringLiteral("beta"), QStringLiteral("nightly")});
        m_channelBox->setCurrentText(QString::fromUtf8(UpdateClient::channelName(m_client.loadChannelConfig())));
        connect(m_channelBox, &QComboBox::currentTextChanged, this, [this](const QString& txt) {
            girishell::UpdateChannel ch = girishell::UpdateChannel::Stable;
            if (UpdateClient::parseChannel(txt.toStdString(), ch)) {
                (void)m_client.saveChannelConfigAtomic(ch);
            }
        });
        chRow->addWidget(chLbl);
        chRow->addWidget(m_channelBox);
        chRow->addStretch();

        m_status = new QLabel;
        m_status->setObjectName(QStringLiteral("Status"));
        m_status->setWordWrap(true);

        // Indeterminate activity bar (no fake percentages)
        m_progress = new QProgressBar;
        m_progress->setRange(0, 0);
        m_progress->setTextVisible(false);
        m_progress->setFixedHeight(6);
        m_progress->hide();

        m_pkgTree = new QTreeWidget;
        m_pkgTree->setHeaderLabels({
            QStringLiteral("Package"),
            QStringLiteral("Category"),
            QStringLiteral("Version Change"),
            QStringLiteral("Download Size")
        });
        m_pkgTree->setRootIsDecorated(false);
        m_pkgTree->setUniformRowHeights(true);
        m_pkgTree->setAlternatingRowColors(false);
        m_pkgTree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
        m_pkgTree->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
        m_pkgTree->header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
        m_pkgTree->header()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
        m_pkgTree->setMinimumHeight(130);

        m_log = new QPlainTextEdit;
        m_log->setReadOnly(true);

        auto* btns = new QHBoxLayout;
        btns->setSpacing(8);
        m_auditBtn = new QPushButton(QStringLiteral("Audit"));
        m_refreshBtn = new QPushButton(QStringLiteral("Refresh"));
        m_checkBtn = new QPushButton(QStringLiteral("Check Updates"));
        m_checkBtn->setObjectName(QStringLiteral("Primary"));
        m_cancelBtn = new QPushButton(QStringLiteral("Cancel"));
        m_cancelBtn->setEnabled(false);
        m_applyBtn = new QPushButton(QStringLiteral("Apply Updates"));
        m_applyBtn->setObjectName(QStringLiteral("Primary"));

        connect(m_auditBtn, &QPushButton::clicked, this, &UpdateWindow::showAudit);
        connect(m_refreshBtn, &QPushButton::clicked, this, [this]() { runPrivilegedAction(QStringLiteral("refresh")); });
        connect(m_checkBtn, &QPushButton::clicked, this, &UpdateWindow::runDryRunCheck);
        connect(m_cancelBtn, &QPushButton::clicked, this, &UpdateWindow::cancelActiveOperation);
        connect(m_applyBtn, &QPushButton::clicked, this, [this]() { runPrivilegedAction(QStringLiteral("apply-safe")); });

        btns->addWidget(m_auditBtn);
        btns->addWidget(m_refreshBtn);
        btns->addStretch();
        btns->addWidget(m_cancelBtn);
        btns->addWidget(m_checkBtn);
        btns->addWidget(m_applyBtn);

        lay->addLayout(hdrRow);
        lay->addWidget(modeNote);
        lay->addLayout(chRow);
        lay->addWidget(m_status);
        lay->addWidget(m_progress);
        lay->addWidget(m_pkgTree, 1);
        lay->addWidget(m_log, 2);
        lay->addLayout(btns);

        applyTheme();
        showAudit();
    }

private:
    UpdateClient m_client;
    UpdateOperationLock m_opLock;
    bool m_lightTheme = false;
    bool m_cancelledByUser = false;
    QString m_streamBuf;
    QString m_errBuf;
    QComboBox* m_channelBox = nullptr;
    QLabel* m_status = nullptr;
    QProgressBar* m_progress = nullptr;
    QTreeWidget* m_pkgTree = nullptr;
    QPlainTextEdit* m_log = nullptr;
    QPushButton* m_themeBtn = nullptr;
    QPushButton* m_auditBtn = nullptr;
    QPushButton* m_refreshBtn = nullptr;
    QPushButton* m_checkBtn = nullptr;
    QPushButton* m_cancelBtn = nullptr;
    QPushButton* m_applyBtn = nullptr;
    QProcess* m_proc = nullptr;

    void applyTheme() {
        if (m_lightTheme) {
            setStyleSheet(QStringLiteral(
                "QWidget#Root { background: #F1F5F9; color: #0F172A; }"
                "QLabel { color: #0F172A; background: transparent; }"
                "QLabel#Title { font-size: 18px; font-weight: 700; color: #1D4ED8; }"
                "QLabel#Muted { color: #475569; font-size: 11px; }"
                "QLabel#Status { color: #0F172A; font-weight: 600; }"
                "QComboBox { background: #FFFFFF; color: #0F172A; border: 1px solid #CBD5E1; border-radius: 6px; padding: 4px 10px; min-width: 110px; }"
                "QComboBox QAbstractItemView { background: #FFFFFF; color: #0F172A; selection-background-color: #2563EB; selection-color: #FFFFFF; }"
                "QTreeWidget { background: #FFFFFF; color: #0F172A; border: 1px solid #CBD5E1; border-radius: 8px; }"
                "QHeaderView::section { background: #E2E8F0; color: #0F172A; border: none; padding: 6px; font-weight: 600; }"
                "QPlainTextEdit { background: #FFFFFF; color: #1E293B; border: 1px solid #CBD5E1; border-radius: 8px; font-family: monospace; font-size: 12px; }"
                "QProgressBar { background: #E2E8F0; border: none; border-radius: 3px; }"
                "QProgressBar::chunk { background: #2563EB; border-radius: 3px; }"
                "QPushButton { background: #E2E8F0; color: #0F172A; border: 1px solid #CBD5E1; border-radius: 8px; padding: 7px 14px; font-weight: 600; }"
                "QPushButton:hover { background: #CBD5E1; }"
                "QPushButton:disabled { color: #94A3B8; background: #F1F5F9; }"
                "QPushButton#Primary { background: #2563EB; border-color: #1D4ED8; color: #FFFFFF; }"
                "QPushButton#Primary:hover { background: #1D4ED8; }"
                "QMessageBox { background: #F8FAFC; color: #0F172A; }"
                "QMessageBox QLabel { color: #0F172A; }"
            ));
        } else {
            setStyleSheet(QStringLiteral(
                "QWidget#Root { background: #070C1A; color: #E2EEFF; }"
                "QLabel { color: #E2EEFF; background: transparent; }"
                "QLabel#Title { font-size: 18px; font-weight: 700; color: #38BDF8; }"
                "QLabel#Muted { color: #94A3B8; font-size: 11px; }"
                "QLabel#Status { color: #F1F5F9; font-weight: 600; }"
                "QComboBox { background: #0F1A30; color: #E2EEFF; border: 1px solid rgba(56,189,248,95); border-radius: 6px; padding: 4px 10px; min-width: 110px; }"
                "QComboBox QAbstractItemView { background: #0F1A30; color: #E2EEFF; selection-background-color: #2563EB; selection-color: #FFFFFF; }"
                "QTreeWidget { background: #081022; color: #E2EEFF; border: 1px solid rgba(56,189,248,80); border-radius: 8px; }"
                "QHeaderView::section { background: #111E38; color: #CBD5E1; border: none; padding: 6px; font-weight: 600; }"
                "QPlainTextEdit { background: #050914; color: #CBD5E1; border: 1px solid rgba(56,189,248,80); border-radius: 8px; font-family: monospace; font-size: 12px; }"
                "QProgressBar { background: #111E38; border: none; border-radius: 3px; }"
                "QProgressBar::chunk { background: #38BDF8; border-radius: 3px; }"
                "QPushButton { background: #182644; color: #E2EEFF; border: 1px solid rgba(56,189,248,100); border-radius: 8px; padding: 7px 14px; font-weight: 600; }"
                "QPushButton:hover { background: #223863; }"
                "QPushButton:disabled { color: #64748B; background: #0F182D; border-color: #1E293B; }"
                "QPushButton#Primary { background: #2563EB; border-color: #38BDF8; color: #FFFFFF; }"
                "QPushButton#Primary:hover { background: #1D4ED8; }"
                "QMessageBox { background: #0B1326; color: #E2EEFF; }"
                "QMessageBox QLabel { color: #E2EEFF; }"
            ));
        }
    }

    static QString resolveHelperWrapper(const QString& action) {
        if (action == QStringLiteral("refresh") && QFile::exists(QStringLiteral("/usr/bin/giri-update-refresh"))) {
            return QStringLiteral("/usr/bin/giri-update-refresh");
        }
        if (action == QStringLiteral("apply-safe") && QFile::exists(QStringLiteral("/usr/bin/giri-update-apply"))) {
            return QStringLiteral("/usr/bin/giri-update-apply");
        }
        if (QFile::exists(QStringLiteral("/usr/bin/giri-update-helper"))) {
            return QStringLiteral("/usr/bin/giri-update-helper");
        }
        return {};
    }

    static bool privilegedHelperAvailable() {
        return !QStandardPaths::findExecutable(QStringLiteral("pkexec")).isEmpty() &&
               (!resolveHelperWrapper(QStringLiteral("refresh")).isEmpty() ||
                !resolveHelperWrapper(QStringLiteral("apply-safe")).isEmpty());
    }

    void setBusy(bool busy) {
        m_auditBtn->setEnabled(!busy);
        m_checkBtn->setEnabled(!busy);
        m_refreshBtn->setEnabled(!busy && privilegedHelperAvailable());
        m_applyBtn->setEnabled(!busy && privilegedHelperAvailable());
        m_cancelBtn->setEnabled(busy);
        m_progress->setVisible(busy);
    }

    void cancelActiveOperation() {
        if (!m_proc || m_proc->state() == QProcess::NotRunning) {
            return;
        }
        m_cancelledByUser = true;
        m_status->setText(QStringLiteral("Cancelling operation safely..."));
        m_proc->terminate();
    }

    void runPrivilegedAction(const QString& action) {
        if (m_proc && m_proc->state() != QProcess::NotRunning) {
            return;
        }
        if (action != QStringLiteral("refresh") && action != QStringLiteral("apply-safe")) {
            return;
        }
        if (!privilegedHelperAvailable()) {
            m_status->setText(QStringLiteral("Privileged updater unavailable (requires pkexec and helper)."));
            return;
        }
        if (action == QStringLiteral("apply-safe")) {
            const auto disk = m_client.checkDiskSpace("/");
            if (!disk.sufficient) {
                m_status->setText(QString::fromStdString(disk.message));
                return;
            }
            const auto resp = QMessageBox::question(
                this,
                QStringLiteral("Authorize Verified Updates"),
                QStringLiteral("Administrator authorization via Polkit is required to install signed Debian/Brave updates.\n\n"
                               "Modified /etc configs and /home data are preserved. Automatic OS rollback snapshots are not enabled. Proceed?"),
                QMessageBox::Yes | QMessageBox::No,
                QMessageBox::No);
            if (resp != QMessageBox::Yes) {
                m_status->setText(QStringLiteral("Update cancelled by user (no packages modified)."));
                return;
            }
        }
        if (!m_opLock.acquire()) {
            m_status->setText(QStringLiteral("Another update operation is already in progress."));
            return;
        }

        const QString wrapper = resolveHelperWrapper(action);
        QStringList args;
        args << wrapper;
        if (wrapper == QStringLiteral("/usr/bin/giri-update-helper")) {
            args << action;
        }

        m_cancelledByUser = false;
        m_streamBuf.clear();
        m_errBuf.clear();
        m_log->clear();
        setBusy(true);
        m_status->setText(action == QStringLiteral("refresh")
            ? QStringLiteral("Requesting Polkit authorization to refresh APT metadata...")
            : QStringLiteral("Requesting Polkit authorization to apply verified updates..."));

        m_proc = new QProcess(this);
        connect(m_proc, &QProcess::readyReadStandardOutput, this, [this]() {
            if (!m_proc) return;
            const QString chunk = QString::fromUtf8(m_proc->readAllStandardOutput());
            m_streamBuf += chunk;
            m_log->appendPlainText(chunk.trimmed());
        });
        connect(m_proc, &QProcess::readyReadStandardError, this, [this]() {
            if (!m_proc) return;
            const QString chunk = QString::fromUtf8(m_proc->readAllStandardError());
            m_errBuf += chunk;
            m_log->appendPlainText(chunk.trimmed());
        });
        connect(m_proc, &QProcess::finished, this, [this, action](int exitCode, QProcess::ExitStatus exitStatus) {
            if (m_proc) {
                const QString tailOut = QString::fromUtf8(m_proc->readAllStandardOutput());
                const QString tailErr = QString::fromUtf8(m_proc->readAllStandardError());
                if (!tailOut.isEmpty()) {
                    m_streamBuf += tailOut;
                    m_log->appendPlainText(tailOut.trimmed());
                }
                if (!tailErr.isEmpty()) {
                    m_errBuf += tailErr;
                    m_log->appendPlainText(tailErr.trimmed());
                }
            }
            const bool ok = (!m_cancelledByUser && exitStatus == QProcess::NormalExit && exitCode == 0);
            if (m_cancelledByUser) {
                m_status->setText(QStringLiteral("Operation '%1' cancelled by user. Verify dpkg state if interrupted mid-install.").arg(action));
            } else if (ok) {
                m_status->setText(action == QStringLiteral("refresh")
                    ? QStringLiteral("Metadata refreshed successfully via authenticated APT.")
                    : QStringLiteral("Verified updates applied cleanly. Reboot if prompted."));
            } else if (exitCode == 126 || exitCode == 127) {
                m_status->setText(QStringLiteral("Authorization dismissed or unavailable (exit %1). No packages modified.").arg(exitCode));
            } else {
                m_status->setText(QStringLiteral("Action '%1' failed (exit %2). Review log output above.").arg(action).arg(exitCode));
            }
            UpdateHistory hist = m_client.loadHistory();
            hist.lastCheckedUtc = utcNowIso();
            hist.lastResult = ok ? (action == QStringLiteral("refresh") ? "refresh_ok" : "apply_ok")
                                 : (m_cancelledByUser ? "cancelled"
                                   : (action == QStringLiteral("refresh") ? "refresh_failed" : "apply_failed"));
            (void)m_client.saveHistoryAtomic(hist);
            m_opLock.release();
            setBusy(false);
            if (m_proc) {
                m_proc->deleteLater();
                m_proc = nullptr;
            }
        });
        connect(m_proc, &QProcess::errorOccurred, this, [this](QProcess::ProcessError) {
            m_status->setText(QStringLiteral("Failed to launch pkexec helper."));
            m_opLock.release();
            setBusy(false);
            if (m_proc) {
                m_proc->deleteLater();
                m_proc = nullptr;
            }
        });
        m_proc->start(QStringLiteral("pkexec"), args);
    }

    void showAudit() {
        auto os = m_client.readOsRelease();
        auto src = m_client.inspectAptSources();
        auto keys = m_client.inspectKeyrings();
        auto disk = m_client.checkDiskSpace("/");
        auto backend = UpdateClient::createDefaultBackend();
        const bool rebootReq = m_client.isRebootRequired();
        const bool polkitOk = m_client.isPolkitPolicyInstalled();

        m_status->setText(QStringLiteral("%1 %2 • Free Space: %3 MiB • Backend: %4%5")
            .arg(QString::fromStdString(os.name),
                 QString::fromStdString(os.version))
            .arg(disk.freeMiB)
            .arg(QString::fromStdString(backend ? backend->backendId() : std::string("none")))
            .arg(rebootReq ? QStringLiteral(" • REBOOT REQUIRED") : QString()));

        QString text;
        text += QString::fromStdString(src.summary) + QStringLiteral("\n");
        text += QStringLiteral("Polkit policy (com.girios.updater.policy): %1\n")
                    .arg(polkitOk ? QStringLiteral("Installed") : QStringLiteral("Not installed"));
        const bool helperReady = privilegedHelperAvailable();
        m_refreshBtn->setEnabled(helperReady);
        m_applyBtn->setEnabled(helperReady);
        text += QStringLiteral("Privileged helper (pkexec + separate refresh/apply wrappers): %1\n")
                    .arg(helperReady ? QStringLiteral("Available") : QStringLiteral("Unavailable (dry-run only)"));
        text += QStringLiteral("Trusted GPG keyrings found: %1\n").arg(keys.size());
        for (const auto& k : keys) {
            text += QStringLiteral("  - %1 (%2 bytes)\n").arg(QString::fromStdString(k.name)).arg(k.sizeBytes);
        }
        text += QStringLiteral("\nActive APT sources (%1):\n").arg(src.sources.size());
        for (const auto& s : src.sources) {
            text += QStringLiteral("  [%1:%2] %3\n")
                .arg(QString::fromStdString(s.file)).arg(s.line).arg(QString::fromStdString(s.entry));
        }
        m_log->setPlainText(text);
    }

    void runDryRunCheck() {
        if (m_proc && m_proc->state() != QProcess::NotRunning) {
            return;
        }
        if (!m_opLock.acquire()) {
            m_status->setText(QStringLiteral("Another update operation is already in progress."));
            return;
        }

        const std::vector<std::string> aptArgs = {"-s", "upgrade"};
        if (!UpdateClient::areAptArgsSafe(aptArgs)) {
            m_opLock.release();
            m_status->setText(QStringLiteral("Blocked unsafe APT arguments."));
            return;
        }

        m_cancelledByUser = false;
        m_streamBuf.clear();
        m_errBuf.clear();
        m_pkgTree->clear();
        m_log->clear();
        setBusy(true);
        m_status->setText(QStringLiteral("Checking available updates (non-destructive apt-get -s upgrade)..."));

        m_proc = new QProcess(this);
        connect(m_proc, &QProcess::readyReadStandardOutput, this, [this]() {
            if (!m_proc) return;
            const QString chunk = QString::fromUtf8(m_proc->readAllStandardOutput());
            m_streamBuf += chunk;
            m_log->appendPlainText(chunk.trimmed());
        });
        connect(m_proc, &QProcess::readyReadStandardError, this, [this]() {
            if (!m_proc) return;
            const QString chunk = QString::fromUtf8(m_proc->readAllStandardError());
            m_errBuf += chunk;
            m_log->appendPlainText(chunk.trimmed());
        });
        connect(m_proc, &QProcess::finished, this, [this](int exitCode, QProcess::ExitStatus exitStatus) {
            if (m_proc) {
                m_streamBuf += QString::fromUtf8(m_proc->readAllStandardOutput());
                m_errBuf += QString::fromUtf8(m_proc->readAllStandardError());
            }
            const bool ok = (!m_cancelledByUser && exitStatus == QProcess::NormalExit && exitCode == 0);
            const auto rows = parsePendingPackages(m_streamBuf);
            int nSec = 0, nSys = 0, nApp = 0;
            for (const auto& r : rows) {
                auto* item = new QTreeWidgetItem(m_pkgTree);
                item->setText(0, r.name);
                item->setText(1, r.category);
                item->setText(2, QStringLiteral("%1 → %2").arg(r.currentVer, r.candidateVer));
                item->setText(3, r.sizeText);
                if (r.category == QStringLiteral("Security")) ++nSec;
                else if (r.category == QStringLiteral("Application")) ++nApp;
                else ++nSys;
            }
            if (m_cancelledByUser) {
                m_status->setText(QStringLiteral("Update check cancelled by user."));
            } else if (ok) {
                m_status->setText(rows.empty()
                    ? QStringLiteral("System is up to date (0 packages upgradable).")
                    : QStringLiteral("%1 package(s) upgradable — Security: %2 • System: %3 • Application: %4")
                          .arg(rows.size()).arg(nSec).arg(nSys).arg(nApp));
            } else {
                m_status->setText(QStringLiteral("apt-get simulation failed (exit %1).").arg(exitCode));
            }

            UpdateHistory hist = m_client.loadHistory();
            hist.lastCheckedUtc = utcNowIso();
            hist.lastResult = ok ? "dry_run_ok" : (m_cancelledByUser ? "cancelled" : "dry_run_failed");
            hist.upgradableCount = ok ? static_cast<int>(rows.size()) : 0;
            (void)m_client.saveHistoryAtomic(hist);

            m_opLock.release();
            setBusy(false);
            if (m_proc) {
                m_proc->deleteLater();
                m_proc = nullptr;
            }
        });
        connect(m_proc, &QProcess::errorOccurred, this, [this](QProcess::ProcessError) {
            m_status->setText(QStringLiteral("apt-get is unavailable in this environment."));
            m_opLock.release();
            setBusy(false);
            if (m_proc) {
                m_proc->deleteLater();
                m_proc = nullptr;
            }
        });

        QStringList qargs;
        for (const auto& a : aptArgs) {
            qargs.push_back(QString::fromStdString(a));
        }
        m_proc->start(QStringLiteral("apt-get"), qargs);
    }
};

} // namespace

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
        if (!safeOk || !unsafeBlocked) {
            std::cerr << "GIRI_UPDATE_NATIVE_VERIFY_FAIL\n";
            return 1;
        }
        std::cout << "GIRI_UPDATE_NATIVE_OK id=" << os.id << " reboot_required=" << (client.isRebootRequired() ? "true" : "false") << "\n";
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
