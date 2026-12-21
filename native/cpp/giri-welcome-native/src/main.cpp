#include "girishell/FirstBootModel.hpp"

#include <QApplication>
#include <QCoreApplication>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QProcess>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>

#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

using girishell::FirstBootModel;

namespace {

struct Greeting {
    const char* headline;
    const char* subline;
    const char* color;
};

constexpr Greeting kGreetings[] = {
    {"WELCOME", "GIRI OS • DEBIAN 12 BOOKWORM", "#FFFFFF"},
    {"नमस्ते", "GIRI OS MEIN AAPKA SWAGAT HAI", "#38BDF8"},
    {"BONJOUR", "UN SYSTÈME. POSSIBILITÉS INFINIES.", "#A78BFA"},
    {"HOLA", "UN SISTEMA. INFINITAS POSIBILIDADES.", "#38BDF8"},
    {"HALLO", "EIN SYSTEM. UNENDLICHE MÖGLICHKEITEN.", "#60A5FA"},
    {"வணக்கம்", "வரவேற்கிறோம் — கிரி ஓஎஸ்", "#38BDF8"},
    {"ONE SYSTEM. INFINITE POSSIBILITIES.", "GIRI OS — FOUNDED BY ABHINAV GIRI", "#00D2FF"}
};

std::string userFlagPath() {
    const char* home = std::getenv("HOME");
    return home ? std::string(home) + "/.config/giri/first-boot-done" : "/tmp/giri-first-boot-done";
}

class WelcomeWindow final : public QWidget {
public:
    explicit WelcomeWindow(bool skipAnim, QWidget* parent = nullptr)
        : QWidget(parent) {
        setWindowTitle(QStringLiteral("Welcome to Giri OS"));
        resize(960, 620);
        setMinimumSize(720, 480);
        setStyleSheet(QStringLiteral(
            "QWidget#Root { background: #050811; color: #E2EEFF; }"
            "QLabel#Brand { color: #38BDF8; font-size: 13px; font-weight: 700; letter-spacing: 2px; }"
            "QPushButton { background: rgba(20,34,62,220); color: #E2EEFF; border: 1px solid rgba(56,189,248,110); border-radius: 10px; padding: 10px 20px; font-weight: 600; }"
            "QPushButton#Primary { background: #2563EB; border: 1px solid #38BDF8; color: #FFFFFF; }"
            "QPushButton:hover { background: rgba(38,64,112,240); }"
        ));
        setObjectName(QStringLiteral("Root"));

        auto* lay = new QVBoxLayout(this);
        lay->setContentsMargins(42, 34, 42, 34);

        auto* top = new QHBoxLayout;
        auto* brand = new QLabel(QStringLiteral("GIRI OS"));
        brand->setObjectName(QStringLiteral("Brand"));
        auto* skipBtn = new QPushButton(QStringLiteral("Skip"));
        connect(skipBtn, &QPushButton::clicked, this, &WelcomeWindow::continueToSetupOrClose);
        top->addWidget(brand);
        top->addStretch();
        top->addWidget(skipBtn);
        lay->addLayout(top);

        lay->addStretch();
        m_headline = new QLabel;
        m_headline->setAlignment(Qt::AlignCenter);
        m_headline->setWordWrap(true);
        m_subline = new QLabel;
        m_subline->setAlignment(Qt::AlignCenter);
        m_subline->setStyleSheet(QStringLiteral("font-size: 15px; color: #94A3B8; letter-spacing: 1px;"));
        lay->addWidget(m_headline);
        lay->addWidget(m_subline);
        lay->addStretch();

        auto* links = new QHBoxLayout;
        auto* startBtn = new QPushButton(FirstBootModel::isCompleted(userFlagPath(), "/var/lib/giri/first-boot-done")
            ? QStringLiteral("Open Settings")
            : QStringLiteral("Start Setup Wizard"));
        startBtn->setObjectName(QStringLiteral("Primary"));
        auto* termBtn = new QPushButton(QStringLiteral("Open Terminal"));
        auto* filesBtn = new QPushButton(QStringLiteral("Open Files"));
        connect(startBtn, &QPushButton::clicked, this, &WelcomeWindow::continueToSetupOrClose);
        connect(termBtn, &QPushButton::clicked, this, [] {
            (void)QProcess::startDetached(QStringLiteral("kitty"), {});
        });
        connect(filesBtn, &QPushButton::clicked, this, [] {
            (void)QProcess::startDetached(QStringLiteral("thunar"), {});
        });
        links->addStretch();
        links->addWidget(filesBtn);
        links->addWidget(termBtn);
        links->addWidget(startBtn);
        links->addStretch();
        lay->addLayout(links);

        showGreeting(0);
        if (!skipAnim) {
            m_timer = new QTimer(this);
            connect(m_timer, &QTimer::timeout, this, [this] {
                constexpr std::size_t kCount = sizeof(kGreetings) / sizeof(kGreetings[0]);
                if (m_idx + 1 < kCount) {
                    ++m_idx;
                    showGreeting(m_idx);
                } else {
                    m_timer->stop();
                }
            });
            m_timer->start(1300);
        } else {
            showGreeting((sizeof(kGreetings) / sizeof(kGreetings[0])) - 1);
        }
    }

protected:
    void keyPressEvent(QKeyEvent* event) override {
        if (event->key() == Qt::Key_Escape || event->key() == Qt::Key_Return || event->key() == Qt::Key_Space) {
            continueToSetupOrClose();
            return;
        }
        QWidget::keyPressEvent(event);
    }

private:
    QLabel* m_headline = nullptr;
    QLabel* m_subline = nullptr;
    QTimer* m_timer = nullptr;
    std::size_t m_idx = 0;

    void showGreeting(std::size_t idx) {
        const auto& g = kGreetings[idx];
        m_headline->setText(QString::fromUtf8(g.headline));
        m_headline->setStyleSheet(QStringLiteral("font-size: 40px; font-weight: 800; color: %1;").arg(QString::fromLatin1(g.color)));
        m_subline->setText(QString::fromUtf8(g.subline));
    }

    void continueToSetupOrClose() {
        const bool completed = FirstBootModel::isCompleted(userFlagPath(), "/var/lib/giri/first-boot-done");
        if (!completed) {
            const QString sibling = QCoreApplication::applicationDirPath() + QStringLiteral("/giri-firstboot-native");
            const QString bin = QFileInfo::exists(sibling) ? sibling : QStringLiteral("/usr/bin/giri-firstboot-native");
            if (QFileInfo::exists(bin)) {
                (void)QProcess::startDetached(bin, {});
            } else {
                (void)QProcess::startDetached(QStringLiteral("/usr/bin/giri-firstboot"), {});
            }
        } else {
            (void)QProcess::startDetached(QStringLiteral("/usr/bin/giri-control-native"), {});
        }
        close();
    }
};

} // namespace

int main(int argc, char** argv) {
    bool verify = false;
    bool skipAnim = false;
    for (int i = 1; i < argc; ++i) {
        std::string arg(argv[i]);
        if (arg == "--verify") verify = true;
        else if (arg == "--skip-animation") skipAnim = true;
    }

    if (verify) {
        constexpr std::size_t kCount = sizeof(kGreetings) / sizeof(kGreetings[0]);
        if (kCount < 5) {
            std::cerr << "GIRI_WELCOME_NATIVE_VERIFY_FAIL\n";
            return 1;
        }
        std::cout << "GIRI_WELCOME_NATIVE_OK greetings=" << kCount << "\n";
        return 0;
    }

    QApplication app(argc, argv);
    WelcomeWindow win(skipAnim);
    win.show();
    return app.exec();
}
