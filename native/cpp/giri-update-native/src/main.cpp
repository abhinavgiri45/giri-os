#include "girishell/UpdateClient.hpp"

#include <QApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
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
        m_status = new QLabel;
        m_log = new QPlainTextEdit;
        m_log->setReadOnly(true);

        auto* btns = new QHBoxLayout;
        m_checkBtn = new QPushButton(QStringLiteral("Check Updates (Dry-Run)"));
        m_checkBtn->setObjectName(QStringLiteral("Primary"));
        auto* auditBtn = new QPushButton(QStringLiteral("Audit Sources && Keyrings"));
        connect(m_checkBtn, &QPushButton::clicked, this, &UpdateWindow::runDryRunCheck);
        connect(auditBtn, &QPushButton::clicked, this, &UpdateWindow::showAudit);
        btns->addWidget(auditBtn);
        btns->addStretch();
        btns->addWidget(m_checkBtn);

        lay->addWidget(title);
        lay->addWidget(m_status);
        lay->addWidget(m_log, 1);
        lay->addLayout(btns);

        showAudit();
    }

private:
    UpdateClient m_client;
    UpdateOperationLock m_opLock;
    QLabel* m_status = nullptr;
    QPlainTextEdit* m_log = nullptr;
    QPushButton* m_checkBtn = nullptr;
    QProcess* m_proc = nullptr;

    void showAudit() {
        auto os = m_client.readOsRelease();
        auto src = m_client.inspectAptSources();
        auto keys = m_client.inspectKeyrings();
        auto disk = m_client.checkDiskSpace("/");
        const bool rebootReq = m_client.isRebootRequired();

        m_status->setText(QStringLiteral("%1 %2 • Free Space: %3 MiB%4")
            .arg(QString::fromStdString(os.name),
                 QString::fromStdString(os.version))
            .arg(disk.freeMiB)
            .arg(rebootReq ? QStringLiteral(" • REBOOT REQUIRED") : QString()));

        QString text;
        text += QString::fromStdString(src.summary) + QStringLiteral("\n");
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
            m_log->setPlainText(out + (err.isEmpty() ? QString() : (QStringLiteral("\n--- stderr ---\n") + err)));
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
