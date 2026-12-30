#include "giriglass/GiriBranding.hpp"
#include <QApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
#include <QVBoxLayout>
#include <QWidget>

#include <cstdlib>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace {

std::vector<std::string> tailLines(const std::string& path, std::size_t maxLines) {
    constexpr std::streamoff kMaxTailBytes = 256 * 1024;
    std::ifstream ifs(path, std::ios::binary | std::ios::ate);
    if (!ifs.is_open()) {
        return {"(No previous session log found at " + path + ")"};
    }
    const std::streampos endPos = ifs.tellg();
    bool truncated = false;
    if (endPos > kMaxTailBytes) {
        ifs.seekg(endPos - kMaxTailBytes);
        truncated = true;
    } else {
        ifs.seekg(0);
    }
    std::vector<std::string> all;
    std::string line;
    if (truncated) {
        std::getline(ifs, line); // discard partial leading line
    }
    while (std::getline(ifs, line)) {
        all.push_back(line);
        if (all.size() > maxLines * 4) {
            all.erase(all.begin(), all.begin() + static_cast<std::ptrdiff_t>(all.size() - maxLines));
        }
    }
    if (all.size() <= maxLines) {
        return all;
    }
    return std::vector<std::string>(all.end() - static_cast<std::ptrdiff_t>(maxLines), all.end());
}

std::string defaultLogPath() {
    const char* home = std::getenv("HOME");
    if (home && *home != '\0') {
        return std::string(home) + "/.local/share/giri/logs/session.log";
    }
    return {};
}

class RecoveryDialog final : public QWidget {
public:
    explicit RecoveryDialog(const std::string& logPath, QWidget* parent = nullptr)
        : QWidget(parent) {
        setWindowTitle(QStringLiteral("Giri Horizon — Session Recovery"));
        setWindowIcon(giri::glass::GiriBranding::brandIcon());
        resize(720, 480);
        setMinimumSize(560, 380);
        setStyleSheet(QStringLiteral(
        "QWidget#Root { background: #080D1C; color: #E2EEFF; }"
        "QLabel { color: #CBD5E1; background: transparent; }"
        "QLabel#Title { font-size: 18px; font-weight: 700; color: #38BDF8; }"
        "QLabel#Badge { color: #F87171; font-weight: 700; font-size: 11px; }"
        "QPlainTextEdit { background: #050914; color: #67E8F9; border: 1px solid #1E293B; border-radius: 8px; font-family: monospace; font-size: 11px; }"
        "QScrollBar:vertical { background: #050914; width: 10px; margin: 2px; border-radius: 5px; }"
        "QScrollBar::handle:vertical { background: #334155; min-height: 24px; border-radius: 4px; }"
        "QScrollBar::handle:vertical:hover { background: #475569; }"
        "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical, QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background: transparent; height: 0px; }"
        "QScrollBar:horizontal { background: #050914; height: 10px; margin: 2px; border-radius: 5px; }"
        "QScrollBar::handle:horizontal { background: #334155; min-width: 24px; border-radius: 4px; }"
        "QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal, QScrollBar::add-page:horizontal, QScrollBar::sub-page:horizontal { background: transparent; width: 0px; }"
        "QPushButton { background: #1B2A47; color: #E2EEFF; border: 1px solid #334155; border-radius: 8px; padding: 8px 16px; font-weight: 600; }"
        "QPushButton:hover { background: #263B63; }"
        "QPushButton#Safe { background: #14532D; border-color: #22C55E; color: #ECFDF5; }"
        "QPushButton#Safe:hover { background: #166534; }"
        ));
        setObjectName(QStringLiteral("Root"));

        auto* lay = new QVBoxLayout(this);
        lay->setContentsMargins(22, 18, 22, 18);
        lay->setSpacing(12);

        auto* hdr = new QHBoxLayout;
        auto* title = new QLabel(QStringLiteral("Giri Horizon — Session Recovery"));
        title->setObjectName(QStringLiteral("Title"));
        auto* badge = new QLabel(QStringLiteral("DIAGNOSTIC RESCUE MODE"));
        badge->setObjectName(QStringLiteral("Badge"));
        hdr->addWidget(title);
        hdr->addStretch();
        hdr->addWidget(badge);
        lay->addLayout(hdr);

        auto* desc = new QLabel(QStringLiteral(
            "The Giri Horizon graphical shell stopped unexpectedly. "
            "This recovery session prevents a black screen and lets you retry safely or inspect logs."));
        desc->setWordWrap(true);
        lay->addWidget(desc);

        auto* logView = new QPlainTextEdit;
        logView->setReadOnly(true);
        QString combined;
        for (const auto& l : tailLines(logPath, 40)) {
            combined += QString::fromStdString(l) + QLatin1Char('\n');
        }
        logView->setPlainText(combined);
        lay->addWidget(logView, 1);

        auto* btns = new QHBoxLayout;
        auto* termBtn = new QPushButton(QStringLiteral("Open Terminal"));
        auto* safeBtn = new QPushButton(QStringLiteral("Retry (Safe Graphics)"));
        safeBtn->setObjectName(QStringLiteral("Safe"));
        auto* logoutBtn = new QPushButton(QStringLiteral("Log Out"));
        connect(termBtn, &QPushButton::clicked, this, [] {
            (void)QProcess::startDetached(QStringLiteral("kitty"), {});
        });
        connect(safeBtn, &QPushButton::clicked, this, [] {
            // Exit code 42 signals giri-session's crash-recovery loop to retry cleanly in safe graphics mode.
            QCoreApplication::exit(42);
        });
        connect(logoutBtn, &QPushButton::clicked, this, [this] { close(); });
        btns->addWidget(termBtn);
        btns->addWidget(safeBtn);
        btns->addStretch();
        btns->addWidget(logoutBtn);
        lay->addLayout(btns);
    }
};

} // namespace

int main(int argc, char** argv) {
    bool verify = false;
    std::string logPath = defaultLogPath();
    for (int i = 1; i < argc; ++i) {
        std::string arg(argv[i]);
        if (arg == "--verify") {
            verify = true;
        } else if (arg == "--log" && i + 1 < argc) {
            logPath = argv[++i];
        } else if (!arg.empty() && arg[0] != '-') {
            logPath = arg;
        }
    }

    if (verify) {
        auto lines = tailLines(logPath, 5);
        std::cout << "GIRI_RECOVERY_NATIVE_OK lines=" << lines.size() << "\n";
        return 0;
    }

    QApplication app(argc, argv);
    RecoveryDialog dlg(logPath);
    dlg.show();
    return app.exec();
}
