/*
 * Giri OS — Original First-Boot Hello Experience (giri-hello-native)
 *
 * Uses the official Giri OS brand logo via GiriBranding (no improvised tiles),
 * displays calm multilingual greetings including Indian languages and RTL Urdu,
 * respects Reduced Motion, and hands off cleanly to giri-firstboot-native.
 */

#include "giriglass/GiriBranding.hpp"
#include "girishell/ConfigStore.hpp"
#include "girishell/DockModel.hpp"
#include "girishell/FirstBootModel.hpp"
#include "girishell/PersonalizationConfig.hpp"

#include <QApplication>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QKeyEvent>
#include <QLinearGradient>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QProcess>
#include <QPushButton>
#include <QRadialGradient>
#include <QScreen>
#include <QTimer>
#include <QWidget>

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <string>

using giri::glass::BrandAssetVariant;
using giri::glass::GiriBranding;
using girishell::FirstBootModel;

namespace {

struct HelloSlide {
    const char* headline;
    const char* caption;
    bool rtl;
};

constexpr HelloSlide kSlides[] = {
    {"Hello", "Giri OS 0.1.0-beta.1 — Giri Horizon", false},
    {"नमस्ते", "गिरि ओएस में आपका स्वागत है", false},
    {"নমস্কার", "গিরি ওএসে স্বাগতম", false},
    {"வணக்கம்", "கிரி ஓஎஸ்-க்கு வரவேற்கிறோம்", false},
    {"నమస్కారం", "గిరి ఓఎస్‌కు స్వాగతం", false},
    {"سلام", "گری او ایس میں خوش آمدید", true},
    {"Bonjour", "Bienvenue sur Giri OS", false},
    {"Welcome to Giri OS", "A new way to experience computing.", false}
};
constexpr std::size_t kSlideCount = sizeof(kSlides) / sizeof(kSlides[0]);

std::string userFlagPath() {
    const char* xdg = std::getenv("XDG_CONFIG_HOME");
    if (xdg && *xdg != '\0') {
        return std::string(xdg) + "/giri/first-boot-done";
    }
    const char* home = std::getenv("HOME");
    if (home && *home != '\0') {
        return std::string(home) + "/.config/giri/first-boot-done";
    }
    return {};
}

bool readReducedMotionPref() {
    giri::shell::PersonalizationConfig cfg;
    giri::shell::DockModel dock;
    giri::shell::ConfigStore store;
    if (store.load(cfg, dock)) {
        return cfg.appearance().reducedMotion;
    }
    return false;
}

class GiriHelloWindow final : public QWidget {
public:
    explicit GiriHelloWindow(bool reducedMotion, bool previewMode = false, QWidget* parent = nullptr)
        : QWidget(parent)
        , m_reducedMotion(reducedMotion)
        , m_previewMode(previewMode) {
        setWindowTitle(QStringLiteral("Giri OS — Hello"));
        setWindowIcon(GiriBranding::brandIcon());
        setAccessibleName(QStringLiteral("Giri OS Hello"));
        setAccessibleDescription(QStringLiteral("Welcome introduction for Giri OS 0.1.0-beta.1"));
        setFocusPolicy(Qt::StrongFocus);
        setAttribute(Qt::WA_OpaquePaintEvent, true);
        if (!m_previewMode) {
            setWindowFlags(Qt::Window | Qt::FramelessWindowHint);
        }

        m_logo = GiriBranding::loadLogoPixmap(BrandAssetVariant::LogoDarkBackground, 96, 1.0);
        if (m_logo.isNull()) {
            m_logo = GiriBranding::loadLogoPixmap(BrandAssetVariant::SquareMarkIcon, 88, 1.0);
        }

        m_skipBtn = new QPushButton(QStringLiteral("Skip Setup"), this);
        m_skipBtn->setAccessibleName(QStringLiteral("Skip first boot setup"));
        m_skipBtn->setCursor(Qt::PointingHandCursor);
        m_skipBtn->setStyleSheet(QStringLiteral(
            "QPushButton { background: rgba(15,25,48,160); color: #CBD5E1; border: 1px solid rgba(148,163,184,90); "
            "border-radius: 14px; padding: 6px 16px; font-size: 12px; font-weight: 600; }"
            "QPushButton:hover { background: rgba(30,48,88,210); color: #FFFFFF; border-color: #38BDF8; }"));
        connect(m_skipBtn, &QPushButton::clicked, this, [this]() { skipAndMarkDone(); });

        m_timer = new QTimer(this);
        connect(m_timer, &QTimer::timeout, this, [this]() { tick(); });
        if (!m_previewMode && !m_reducedMotion) {
            m_timer->start(16);
        } else if (!m_previewMode && m_reducedMotion) {
            m_slideIdx = kSlideCount - 1;
            m_phase = 0.5;
        }
    }

    void setPreviewFrame(std::size_t slideIdx, double phase, double glowTime) {
        m_slideIdx = std::min(slideIdx, kSlideCount - 1);
        m_phase = std::clamp(phase, 0.0, 1.0);
        m_time = glowTime;
        positionOverlayButtons();
        update();
    }

protected:
    void resizeEvent(QResizeEvent* ev) override {
        QWidget::resizeEvent(ev);
        positionOverlayButtons();
    }

    void keyPressEvent(QKeyEvent* event) override {
        if (event->key() == Qt::Key_Return ||
            event->key() == Qt::Key_Enter ||
            event->key() == Qt::Key_Space) {
            continueToSetup();
            return;
        }
        if (event->key() == Qt::Key_Escape) {
            skipAndMarkDone();
            return;
        }
        if (event->key() == Qt::Key_Right && m_slideIdx + 1 < kSlideCount) {
            ++m_slideIdx;
            m_phase = 0.5;
            update();
            return;
        }
        if (event->key() == Qt::Key_Left && m_slideIdx > 0) {
            --m_slideIdx;
            m_phase = 0.5;
            update();
            return;
        }
        QWidget::keyPressEvent(event);
    }

    void mouseReleaseEvent(QMouseEvent*) override {
        if (m_slideIdx + 1 >= kSlideCount || m_reducedMotion) {
            continueToSetup();
        } else {
            ++m_slideIdx;
            m_phase = 0.25;
            update();
        }
    }

    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setRenderHint(QPainter::SmoothPixmapTransform, true);
        p.setRenderHint(QPainter::TextAntialiasing, true);

        const qreal w = static_cast<qreal>(width());
        const qreal h = static_cast<qreal>(height());
        const qreal cx = w * 0.5;
        const qreal cy = h * 0.5;
        const qreal unit = std::min(w, h);

        QLinearGradient bg(0.0, 0.0, w, h);
        bg.setColorAt(0.0, QColor(5, 8, 17));
        bg.setColorAt(0.52, QColor(9, 17, 36));
        bg.setColorAt(1.0, QColor(4, 10, 22));
        p.fillRect(rect(), bg);

        const qreal driftX = std::sin(m_time * 0.45) * w * 0.08;
        const qreal driftY = std::cos(m_time * 0.35) * h * 0.06;

        QRadialGradient glow1(cx - unit * 0.22 + driftX, cy - unit * 0.14 + driftY, unit * 0.55);
        glow1.setColorAt(0.0, QColor(14, 165, 233, 62));
        glow1.setColorAt(0.55, QColor(37, 99, 235, 24));
        glow1.setColorAt(1.0, QColor(5, 8, 17, 0));
        p.fillRect(rect(), glow1);

        QRadialGradient glow2(cx + unit * 0.25 - driftX, cy + unit * 0.18 - driftY, unit * 0.50);
        glow2.setColorAt(0.0, QColor(56, 189, 248, 44));
        glow2.setColorAt(0.6, QColor(15, 23, 42, 18));
        glow2.setColorAt(1.0, QColor(5, 8, 17, 0));
        p.fillRect(rect(), glow2);

        // Official Giri OS Logo (aspect ratio preserved, zero improvised tile)
        if (!m_logo.isNull()) {
            const qreal targetH = std::clamp(unit * 0.16, 68.0, 128.0);
            const QSize drawSz = m_logo.size().scaled(static_cast<int>(targetH * 2.2), static_cast<int>(targetH), Qt::KeepAspectRatio);
            const QRectF logoRect(cx - drawSz.width() * 0.5, cy - unit * 0.28 - drawSz.height() * 0.5, drawSz.width(), drawSz.height());
            p.drawPixmap(logoRect.toRect(), m_logo);
        }

        double alpha = 1.0;
        double yLift = 0.0;
        if (!m_reducedMotion) {
            if (m_phase < 0.22) {
                const double t = m_phase / 0.22;
                const double eased = 1.0 - std::pow(1.0 - t, 3.0);
                alpha = eased;
                yLift = (1.0 - eased) * 24.0;
            } else if (m_phase > 0.80 && m_slideIdx + 1 < kSlideCount) {
                const double t = (m_phase - 0.80) / 0.20;
                alpha = 1.0 - t * t;
                yLift = -t * 14.0;
            }
        }
        const int aByte = static_cast<int>(std::clamp(alpha, 0.0, 1.0) * 255.0);

        const auto& slide = kSlides[m_slideIdx];
        QString headline = QString::fromUtf8(slide.headline);
        QString caption = QString::fromUtf8(slide.caption);

        const qreal headSize = (m_slideIdx == kSlideCount - 1)
            ? std::clamp(unit * 0.068, 28.0, 62.0)
            : std::clamp(unit * 0.105, 38.0, 96.0);
        QFont headFont = p.font();
        const QStringList famList = {
            QStringLiteral("Inter"), QStringLiteral("Noto Sans"),
            QStringLiteral("Noto Sans Devanagari"), QStringLiteral("Noto Sans Bengali"),
            QStringLiteral("Noto Sans Tamil"), QStringLiteral("Noto Sans Telugu"),
            QStringLiteral("Noto Sans Kannada"), QStringLiteral("Noto Sans Malayalam"),
            QStringLiteral("Noto Sans Gujarati"), QStringLiteral("Noto Sans Gurmukhi"),
            QStringLiteral("Noto Sans Oriya"), QStringLiteral("Noto Sans Meetei Mayek"),
            QStringLiteral("Noto Sans Ol Chiki"), QStringLiteral("Noto Naskh Arabic"),
            QStringLiteral("Noto Nastaliq Urdu"), QStringLiteral("DejaVu Sans")
        };
        headFont.setFamilies(famList);
        headFont.setPixelSize(static_cast<int>(headSize));
        headFont.setWeight(QFont::Light);
        p.setFont(headFont);

        const QRectF headRect(w * 0.08, cy - headSize * 0.45 + yLift, w * 0.84, headSize * 1.65);
        p.save();
        if (!m_reducedMotion && m_phase < 0.28) {
            const double sweep = std::clamp(m_phase / 0.28, 0.0, 1.0);
            const double eased = 1.0 - std::pow(1.0 - sweep, 2.5);
            p.setClipRect(QRectF(headRect.left(), headRect.top(), headRect.width() * eased, headRect.height()));
        }
        p.setPen(QColor(241, 245, 249, aByte));
        QTextOption opt(Qt::AlignCenter);
        opt.setTextDirection(slide.rtl ? Qt::RightToLeft : Qt::LeftToRight);
        p.drawText(headRect, headline, opt);
        p.restore();

        QFont capFont = p.font();
        capFont.setFamilies({
            QStringLiteral("Inter"), QStringLiteral("Noto Sans"),
            QStringLiteral("Noto Sans Devanagari"), QStringLiteral("Noto Sans Bengali"),
            QStringLiteral("Noto Sans Tamil"), QStringLiteral("Noto Sans Telugu"),
            QStringLiteral("Noto Naskh Arabic"), QStringLiteral("DejaVu Sans")
        });
        capFont.setPixelSize(static_cast<int>(std::clamp(unit * 0.025, 14.0, 22.0)));
        capFont.setWeight(QFont::Normal);
        p.setFont(capFont);
        p.setPen(QColor(148, 197, 255, static_cast<int>(aByte * 0.88)));
        const QRectF capRect(w * 0.10, cy + headSize * 1.02 + yLift * 0.6, w * 0.80, 44.0);
        QTextOption capOpt(Qt::AlignCenter);
        capOpt.setTextDirection(slide.rtl ? Qt::RightToLeft : Qt::LeftToRight);
        p.drawText(capRect, caption, capOpt);

        const qreal dotGap = 14.0;
        const qreal dotsW = static_cast<qreal>(kSlideCount - 1) * dotGap;
        const qreal dotY = h - 76.0;
        for (std::size_t i = 0; i < kSlideCount; ++i) {
            const bool active = (i == m_slideIdx);
            const qreal r = active ? 4.5 : 2.8;
            p.setPen(Qt::NoPen);
            p.setBrush(active ? QColor(56, 189, 248, 235) : QColor(148, 163, 184, 95));
            p.drawEllipse(QPointF(cx - dotsW * 0.5 + static_cast<qreal>(i) * dotGap, dotY), r, r);
        }

        const QRectF hintRect(cx - 190.0, h - 54.0, 380.0, 30.0);
        QPainterPath hintPill;
        hintPill.addRoundedRect(hintRect, 15.0, 15.0);
        p.fillPath(hintPill, QColor(15, 25, 48, 155));
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(QColor(56, 189, 248, 85), 1.0));
        p.drawPath(hintPill);

        QFont hintFont = p.font();
        hintFont.setPixelSize(12);
        hintFont.setWeight(QFont::Medium);
        p.setFont(hintFont);
        p.setPen(QColor(203, 213, 225, 228));
        p.drawText(hintRect, Qt::AlignCenter, QStringLiteral("Press Enter or Click to continue to Setup"));
    }

private:
    bool m_reducedMotion = false;
    bool m_previewMode = false;
    QPixmap m_logo;
    QPushButton* m_skipBtn = nullptr;
    QTimer* m_timer = nullptr;
    std::size_t m_slideIdx = 0;
    double m_phase = 0.0;
    double m_time = 0.0;

    void positionOverlayButtons() {
        if (m_skipBtn) {
            m_skipBtn->adjustSize();
            m_skipBtn->move(width() - m_skipBtn->width() - 28, 22);
        }
    }

    void tick() {
        m_time += 0.016;
        m_phase += (m_slideIdx == kSlideCount - 1) ? 0.005 : 0.0095;
        if (m_phase >= 1.0) {
            if (m_slideIdx + 1 < kSlideCount) {
                ++m_slideIdx;
                m_phase = 0.0;
            } else {
                m_phase = 0.55;
                m_timer->stop();
            }
        }
        update();
    }

    void skipAndMarkDone() {
        if (m_timer) {
            m_timer->stop();
        }
        performUserWelcomeCleanup();
        close();
    }

    void performUserWelcomeCleanup() {
        const std::string uFlag = userFlagPath();
        if (!uFlag.empty()) {
            (void)FirstBootModel::writeCompletionFlag(uFlag, "/var/lib/giri/first-boot-done", FirstBootModel::isLiveSession());
        }
        if (FirstBootModel::isLiveSession()) {
            return;
        }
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

    void continueToSetup() {
        if (m_timer) {
            m_timer->stop();
        }
        const std::string uFlag = userFlagPath();
        const bool completed = FirstBootModel::isCompleted(uFlag, "/var/lib/giri/first-boot-done");
        if (!completed && !m_previewMode && !qEnvironmentVariableIsSet("GIRI_SESSION_FIRSTBOOT")) {
            const QString sibling = QCoreApplication::applicationDirPath() + QStringLiteral("/giri-firstboot-native");
            const QString bin = QFileInfo::exists(sibling) ? sibling : QStringLiteral("/usr/bin/giri-firstboot-native");
            if (QFileInfo::exists(bin) && QProcess::startDetached(bin, {})) {
                close();
                return;
            }
            if (!uFlag.empty()) {
                performUserWelcomeCleanup();
            }
        }
        close();
    }
};

} // namespace

int main(int argc, char** argv) {
    bool verify = false;
    bool reducedMotion = false;
    bool force = false;
    std::string previewOut;
    std::size_t previewSlide = 0;
    int previewW = 1280;
    int previewH = 720;

    auto parseIntArg = [](const char* s, int lo, int hi, int fallback) -> int {
        if (!s || *s == '\0') return fallback;
        errno = 0;
        char* endp = nullptr;
        const long v = std::strtol(s, &endp, 10);
        if (errno != 0 || endp == s || *endp != '\0' || v < lo || v > hi) return fallback;
        return static_cast<int>(v);
    };

    for (int i = 1; i < argc; ++i) {
        std::string arg(argv[i]);
        if (arg == "--verify") verify = true;
        else if (arg == "--reduced-motion") reducedMotion = true;
        else if (arg == "--force") force = true;
        else if (arg == "--preview-frame" && i + 1 < argc) previewOut = argv[++i];
        else if (arg == "--slide" && i + 1 < argc) previewSlide = static_cast<std::size_t>(parseIntArg(argv[++i], 0, static_cast<int>(kSlideCount - 1), 0));
        else if (arg == "--width" && i + 1 < argc) previewW = parseIntArg(argv[++i], 640, 7680, previewW);
        else if (arg == "--height" && i + 1 < argc) previewH = parseIntArg(argv[++i], 480, 4320, previewH);
    }

    if (verify) {
        if (kSlideCount < 7) {
            std::cerr << "GIRI_HELLO_NATIVE_VERIFY_FAIL\n";
            return 1;
        }
        std::cout << "GIRI_HELLO_NATIVE_OK slides=" << kSlideCount << "\n";
        return 0;
    }

    if (!force && previewOut.empty() && FirstBootModel::isCompleted(userFlagPath(), "/var/lib/giri/first-boot-done")) {
        return 0;
    }

    QApplication app(argc, argv);
    const bool rm = reducedMotion || readReducedMotionPref();

    if (!previewOut.empty()) {
        GiriHelloWindow win(rm, true);
        win.resize(previewW, previewH);
        win.setPreviewFrame(previewSlide, 0.50, 1.2);
        QImage img(previewW, previewH, QImage::Format_ARGB32_Premultiplied);
        win.render(&img);
        if (!img.save(QString::fromStdString(previewOut))) {
            std::cerr << "GIRI_HELLO_NATIVE_PREVIEW_SAVE_FAIL\n";
            return 1;
        }
        std::cout << "GIRI_HELLO_NATIVE_PREVIEW_OK " << previewOut << "\n";
        return 0;
    }

    GiriHelloWindow win(rm, false);
    if (const QScreen* scr = QApplication::primaryScreen()) {
        win.setGeometry(scr->geometry());
    }
    win.showFullScreen();
    win.raise();
    win.activateWindow();
    QTimer::singleShot(300, &win, [&win]() {
        win.raise();
        win.activateWindow();
        win.update();
    });
    return app.exec();
}
