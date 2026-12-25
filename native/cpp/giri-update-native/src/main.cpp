#include "girishell/UpdateClient.hpp"

#include <QApplication>
#include <QComboBox>
#include <QFile>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
#include <QStandardPaths>
#include <QVBoxLayout>
#include <QWidget>

#include <cstdlib>
#include <ctime>
#include <iostream>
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
    return "/tmp/giri-update.lock";
}

class UpdateWindow final : public QWidget {
public:
    explicit UpdateWindow(QWidget* parent = nullptr)
        : QWidget(parent)
        , m_opLock(defaultLockPath()) {
        setWindowTitle(QStringLiteral("Giri Update — Debian 12 APT Manager"));
        resize(820, 560);
        setMinimumSize(640, 440);
        setStyleSheet(QStringLiteral(
            "QWidget#Root { background: #070C1A; color: #E2EEFF; }"
            "QLabel#Title { font-size: 18px; font-weight: 700; color: #38BDF8; }"
            "QPlainTextEdit { background: #050914; color: #CBD5E1; border: 1px solid rgba(56,189,248,80); border-radius: 10px; font-family: monospace; font-size: 12px; }"
            "QPushButton { background: rgba(24,38,68,220); color: #E2EEFF; border: 1px solid rgba(56,189,248,100); border-radius: 8px; padding: 8px 16px; font-weight: 600; }"
            "QPushButton#Primary { background: #2563EB; border-color: #38BDF8; color: #FFFFFF; }"
        ));
        setObjectName(QStringLiteral("Root"));

        auto* lay = new QVBoxLayout(this);
        lay->setContentsMargins(22, 18, 22, 18);
        lay->setSpacing(12);

        auto* title = new QLabel(QStringLiteral("Giri Update Manager"));
        title->setObjectName(QStringLiteral("Title"));
        auto* modeNote = new QLabel(QStringLiteral(
            "Mode: Unprivileged GUI (dry-run by default; administrative actions invoke pkexec /usr/bin/giri-update-helper). "
            "Remote R2 backend & automated major upgrades deferred — zero paid billing active."));
        modeNote->setWordWrap(true);
        modeNote->setStyleSheet(QStringLiteral("color: #94A3B8; font-size: 11px;"));
        m_status = new QLabel;
        m_log = new QPlainTextEdit;
        m_log->setReadOnly(true);

        auto* chRow = new QHBoxLayout;
        auto* chLbl = new QLabel(QStringLiteral("Update Channel (saved locally):"));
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

        auto* btns = new QHBoxLayout;
        m_checkBtn = new QPushButton(QStringLiteral("Check Updates (Dry-Run)"));
        m_checkBtn->setObjectName(QStringLiteral("Primary"));
        auto* auditBtn = new QPushButton(QStringLiteral("Audit Sources && Keyrings"));
        m_refreshBtn = new QPushButton(QStringLiteral("Refresh Metadata (Polkit)"));
        m_applyBtn = new QPushButton(QStringLiteral("Apply Verified Updates (Polkit)"));
        connect(m_checkBtn, &QPushButton::clicked, this, &UpdateWindow::runDryRunCheck);
        connect(auditBtn, &QPushButton::clicked, this, &UpdateWindow::showAudit);
        connect(m_refreshBtn, &QPushButton::clicked, this, [this]() { runPrivilegedAction(QStringLiteral("refresh")); });
        connect(m_applyBtn, &QPushButton::clicked, this, [this]() { runPrivilegedAction(QStringLiteral("apply-safe")); });
        btns->addWidget(auditBtn);
        btns->addWidget(m_refreshBtn);
        btns->addStretch();
        btns->addWidget(m_checkBtn);
        btns->addWidget(m_applyBtn);

        lay->addWidget(title);
        lay->addWidget(modeNote);
        lay->addLayout(chRow);
        lay->addWidget(m_status);
        lay->addWidget(m_log, 1);
        lay->addLayout(btns);

        showAudit();
    }

private:
    UpdateClient m_client;
    UpdateOperationLock m_opLock;
    QComboBox* m_channelBox = nullptr;
    QLabel* m_status = nullptr;
    QPlainTextEdit* m_log = nullptr;
    QPushButton* m_checkBtn = nullptr;
    QPushButton* m_refreshBtn = nullptr;
    QPushButton* m_applyBtn = nullptr;
    QProcess* m_proc = nullptr;

    static bool privilegedHelperAvailable() {
        return !QStandardPaths::findExecutable(QStringLiteral("pkexec")).isEmpty() &&
               QFile::exists(QStringLiteral("/usr/bin/giri-update-helper"));
    }

    void runPrivilegedAction(const QString& action) {
        if (m_proc && m_proc->state() != QProcess::NotRunning) {
            return;
        }
        if (action != QStringLiteral("refresh") && action != QStringLiteral("apply-safe")) {
            return;
        }
        if (!privilegedHelperAvailable()) {
            m_status->setText(QStringLiteral("Privileged updater unavailable (requires pkexec and /usr/bin/giri-update-helper)."));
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
                QStringLiteral("This will request administrator authorization via Polkit to install signed Debian/Brave updates.\n\nModified /etc configs and /home data are preserved. Proceed?"),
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
        m_checkBtn->setEnabled(false);
        if (m_refreshBtn) m_refreshBtn->setEnabled(false);
        if (m_applyBtn) m_applyBtn->setEnabled(false);
        m_status->setText(action == QStringLiteral("refresh")
            ? QStringLiteral("Requesting Polkit authorization to refresh APT metadata...")
            : QStringLiteral("Requesting Polkit authorization to apply verified updates..."));
        m_proc = new QProcess(this);
        connect(m_proc, &QProcess::finished, this, [this, action](int exitCode, QProcess::ExitStatus exitStatus) {
            const QString out = QString::fromUtf8(m_proc->readAllStandardOutput());
            const QString err = QString::fromUtf8(m_proc->readAllStandardError());
            const bool ok = (exitStatus == QProcess::NormalExit && exitCode == 0);
            m_log->setPlainText(out + (err.isEmpty() ? QString() : (QStringLiteral("\n--- stderr ---\n") + err)));
            m_status->setText(ok
                ? (action == QStringLiteral("refresh")
                    ? QStringLiteral("Metadata refreshed successfully via authenticated APT.")
                    : QStringLiteral("Verified updates applied. Reboot if prompted."))
                : QStringLiteral("Action '%1' failed or was cancelled (exit %2). No simulated success reported.").arg(action).arg(exitCode));
            UpdateHistory hist = m_client.loadHistory();
            hist.lastCheckedUtc = utcNowIso();
            hist.lastResult = ok ? (action == QStringLiteral("refresh") ? "refresh_ok" : "apply_ok")
                                 : (action == QStringLiteral("refresh") ? "refresh_failed" : "apply_failed");
            (void)m_client.saveHistoryAtomic(hist);
            m_opLock.release();
            m_checkBtn->setEnabled(true);
            if (m_refreshBtn) m_refreshBtn->setEnabled(privilegedHelperAvailable());
            if (m_applyBtn) m_applyBtn->setEnabled(privilegedHelperAvailable());
            m_proc->deleteLater();
            m_proc = nullptr;
        });
        connect(m_proc, &QProcess::errorOccurred, this, [this](QProcess::ProcessError) {
            m_status->setText(QStringLiteral("Failed to launch pkexec /usr/bin/giri-update-helper."));
            m_opLock.release();
            m_checkBtn->setEnabled(true);
            if (m_refreshBtn) m_refreshBtn->setEnabled(privilegedHelperAvailable());
            if (m_applyBtn) m_applyBtn->setEnabled(privilegedHelperAvailable());
            m_proc->deleteLater();
            m_proc = nullptr;
        });
        m_proc->start(QStringLiteral("pkexec"), {QStringLiteral("/usr/bin/giri-update-helper"), action});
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
                    .arg(polkitOk ? QStringLiteral("Installed") : QStringLiteral("Not installed (deferred/packaging pending)"));
        const bool helperReady = privilegedHelperAvailable();
        if (m_refreshBtn) m_refreshBtn->setEnabled(helperReady);
        if (m_applyBtn) m_applyBtn->setEnabled(helperReady);
        text += QStringLiteral("Privileged helper (pkexec + /usr/bin/giri-update-helper): %1\n")
                    .arg(helperReady ? QStringLiteral("Available") : QStringLiteral("Unavailable (dry-run only)"));
        text += QStringLiteral("Cloud billing required: %1\n")
                    .arg((backend && backend->isCloudBillingRequired()) ? QStringLiteral("Yes") : QStringLiteral("No"));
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

        m_checkBtn->setEnabled(false);
        m_status->setText(QStringLiteral("Running non-destructive apt-get -s upgrade (signature checks intact)..."));
        m_proc = new QProcess(this);
        connect(m_proc, &QProcess::finished, this, [this](int exitCode, QProcess::ExitStatus exitStatus) {
            const QString out = QString::fromUtf8(m_proc->readAllStandardOutput());
            const QString err = QString::fromUtf8(m_proc->readAllStandardError());
            const int count = UpdateClient::countUpgradableLines(out.toStdString());
            const auto catItems = UpdateClient::parseCategorizedSimulation(out.toStdString());
            int nSec = 0, nSys = 0, nApp = 0;
            for (const auto& it : catItems) {
                if (it.category == girishell::UpdateCategory::Security) ++nSec;
                else if (it.category == girishell::UpdateCategory::Application) ++nApp;
                else ++nSys;
            }
            const QString catHdr = QStringLiteral("Categorized preview — Security: %1 | System: %2 | Application: %3\n\n")
                                       .arg(nSec).arg(nSys).arg(nApp);
            m_log->setPlainText(catHdr + out + (err.isEmpty() ? QString() : (QStringLiteral("\n--- stderr ---\n") + err)));
            const bool ok = (exitStatus == QProcess::NormalExit && exitCode == 0);
            m_status->setText(ok
                ? QStringLiteral("Check complete: %1 package(s) upgradable (dry-run).").arg(count)
                : QStringLiteral("apt-get simulation failed (exit %1).").arg(exitCode));

            UpdateHistory hist = m_client.loadHistory();
            hist.lastCheckedUtc = utcNowIso();
            hist.lastResult = ok ? "dry_run_ok" : "dry_run_failed";
            hist.upgradableCount = ok ? count : 0;
            (void)m_client.saveHistoryAtomic(hist);

            m_opLock.release();
            m_checkBtn->setEnabled(true);
            m_proc->deleteLater();
            m_proc = nullptr;
        });
        connect(m_proc, &QProcess::errorOccurred, this, [this](QProcess::ProcessError) {
            m_status->setText(QStringLiteral("apt-get is unavailable in this environment."));
            m_opLock.release();
            m_checkBtn->setEnabled(true);
            m_proc->deleteLater();
            m_proc = nullptr;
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
