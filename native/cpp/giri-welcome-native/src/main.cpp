#include "giriglass/GiriBranding.hpp"
#include "girishell/ConfigStore.hpp"
#include "girishell/DockModel.hpp"
#include "girishell/FirstBootModel.hpp"
#include "girishell/PersonalizationConfig.hpp"

#include <QApplication>
#include <QCoreApplication>
#include <QFileInfo>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QProcess>
#include <QPushButton>
#include <QScreen>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>

#include <cstdlib>
#include <iostream>
#include <string>

using giri::glass::BrandAssetVariant;
using giri::glass::GiriBranding;
using girishell::FirstBootModel;

namespace {

struct Greeting {
    const char* headline;
    const char* subline;
    const char* colorDark;
    const char* colorLight;
};

constexpr Greeting kGreetings[] = {
    {"WELCOME", "GIRI OS • DEBIAN 12 BOOKWORM", "#FFFFFF", "#0F172A"},
    {"नमस्ते", "गिरि ओएस में आपका स्वागत है", "#38BDF8", "#0284C7"},
    {"BONJOUR", "BIENVENUE SUR GIRI OS", "#A78BFA", "#6D28D9"},
    {"HOLA", "BIENVENIDO A GIRI OS", "#38BDF8", "#0284C7"},
    {"வணக்கம்", "கிரி ஓஎஸ்-க்கு வரவேற்கிறோம்", "#38BDF8", "#0284C7"},
    {"سلام", "گری او ایس میں خوش آمدید", "#60A5FA", "#1D4ED8"},
    {"Giri OS 0.1.0-beta.1", "A new way to experience computing.", "#00D2FF", "#0284C7"}
};

std::string userFlagPath() {
    const char* home = std::getenv("HOME");
    return (home && *home != '\0') ? std::string(home) + "/.config/giri/first-boot-done" : std::string();
}

class WelcomeWindow final : public QWidget {
public:
    explicit WelcomeWindow(bool skipAnim, QWidget* parent = nullptr)
        : QWidget(parent) {
        giri::shell::PersonalizationConfig cfg;
        giri::shell::DockModel dock;
        giri::shell::ConfigStore store;
        m_light = store.load(cfg, dock) && cfg.appearance().themeMode == giri::shell::ThemeMode::Light;

        setWindowTitle(QStringLiteral("Welcome to Giri OS"));
        setWindowIcon(GiriBranding::brandIcon());
        setAccessibleName(QStringLiteral("Welcome to Giri OS"));
        if (const QScreen* scr = QGuiApplication::primaryScreen()) {
            const QRect avail = scr->availableGeometry();
            resize(std::min(960, std::max(720, avail.width() - 40)),
                   std::min(560, std::max(440, avail.height() - 36)));
        } else {
            resize(920, 540);
        }
        setMinimumSize(720, 440);
        setObjectName(QStringLiteral("Root"));
        if (m_light) {
            setStyleSheet(QStringLiteral(
                "QWidget#Root { background: #EEF4FF; color: #0F172A; }"
                "QPushButton { background: #FFFFFF; color: #0F172A; border: 1px solid #CBD5E1; border-radius: 10px; padding: 10px 20px; font-weight: 600; }"
                "QPushButton#Primary { background: #2563EB; border: 1px solid #1D4ED8; color: #FFFFFF; }"
                "QPushButton:hover { background: #DBEAFE; border-color: #2563EB; }"));
        } else {
            setStyleSheet(QStringLiteral(
                "QWidget#Root { background: #050811; color: #E2EEFF; }"
                "QPushButton { background: rgba(20,34,62,220); color: #E2EEFF; border: 1px solid rgba(56,189,248,110); border-radius: 10px; padding: 10px 20px; font-weight: 600; }"
                "QPushButton#Primary { background: #2563EB; border: 1px solid #38BDF8; color: #FFFFFF; }"
                "QPushButton:hover { background: rgba(38,64,112,240); }"));
        }

        auto* lay = new QVBoxLayout(this);
        lay->setContentsMargins(42, 34, 42, 34);

        auto* top = new QHBoxLayout;
        auto* logoLbl = new QLabel;
        const QPixmap logo = GiriBranding::loadLogoPixmap(
            m_light ? BrandAssetVariant::LogoLightBackground : BrandAssetVariant::LogoDarkBackground, 42, 1.0);
        if (!logo.isNull()) {
            logoLbl->setPixmap(logo);
        } else {
            logoLbl->setText(QStringLiteral("Giri OS"));
            logoLbl->setStyleSheet(QStringLiteral("color: #38BDF8; font-size: 16px; font-weight: 700;"));
        }
        auto* skipBtn = new QPushButton(QStringLiteral("Skip"));
        connect(skipBtn, &QPushButton::clicked, this, &WelcomeWindow::continueToSetupOrClose);
        top->addWidget(logoLbl);
        top->addStretch();
        top->addWidget(skipBtn);
        lay->addLayout(top);

        lay->addStretch();
        m_headline = new QLabel;
        m_headline->setAlignment(Qt::AlignCenter);
        m_headline->setWordWrap(true);
        m_subline = new QLabel;
        m_subline->setAlignment(Qt::AlignCenter);
        m_subline->setStyleSheet(m_light
            ? QStringLiteral("font-size: 15px; color: #475569;")
            : QStringLiteral("font-size: 15px; color: #94A3B8;"));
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
        auto* storeBtn = new QPushButton(QStringLiteral("Open Store"));
        connect(startBtn, &QPushButton::clicked, this, &WelcomeWindow::continueToSetupOrClose);
        connect(termBtn, &QPushButton::clicked, this, [] {
            (void)QProcess::startDetached(QStringLiteral("kitty"), {});
        });
        connect(filesBtn, &QPushButton::clicked, this, [] {
            if (!QProcess::startDetached(QStringLiteral("/usr/bin/giri-files-native"), {})) {
                (void)QProcess::startDetached(QStringLiteral("thunar"), {});
            }
        });
        connect(storeBtn, &QPushButton::clicked, this, [] {
            (void)QProcess::startDetached(QStringLiteral("/usr/bin/giri-store-native"), {});
        });
        links->addStretch();
        links->addWidget(filesBtn);
        links->addWidget(storeBtn);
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
    bool m_light = false;
    QLabel* m_headline = nullptr;
    QLabel* m_subline = nullptr;
    QTimer* m_timer = nullptr;
    std::size_t m_idx = 0;

    void showGreeting(std::size_t idx) {
        const auto& g = kGreetings[idx];
        m_headline->setText(QString::fromUtf8(g.headline));
        m_headline->setStyleSheet(QStringLiteral("font-size: 40px; font-weight: 800; color: %1;")
            .arg(QString::fromLatin1(m_light ? g.colorLight : g.colorDark)));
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
