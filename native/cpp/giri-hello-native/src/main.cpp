/*
 * Giri OS — Original First-Boot Hello Experience (giri-hello-native)
 *
 * Calm, full-screen animated native C++20 / Qt6 welcome sequence inspired
 * by modern flagship first-boot craft — 100% original Giri OS visual
 * identity, geometric emblem, midnight-navy/cyan aurora lighting, and
 * kinetic multilingual typography. Zero Apple assets, sounds, or branding.
 *
 * Hands off seamlessly to giri-firstboot-native when setup is incomplete,
 * persists nothing permanent on live sessions, respects Reduced Motion,
 * and supports keyboard navigation (Space/Return/Escape).
 */

#include "girishell/ConfigStore.hpp"
#include "girishell/DockModel.hpp"
#include "girishell/FirstBootModel.hpp"
#include "girishell/PersonalizationConfig.hpp"

#include <QApplication>
#include <QCoreApplication>
#include <QFileInfo>
#include <QImage>
#include <QKeyEvent>
#include <QLinearGradient>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QProcess>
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

using girishell::FirstBootModel;

namespace {

struct HelloSlide {
    const char* headline;
    const char* caption;
};

constexpr HelloSlide kSlides[] = {
    {"Hello", "Giri OS 0.1 Genesis"},
    {"नमस्ते", "आपका स्वागत है"},
    {"Bonjour", "Bienvenue sur Giri OS"},
    {"Hola", "Bienvenido a Giri OS"},
    {"Hallo", "Willkommen bei Giri OS"},
    {"வணக்கம்", "கிரி ஓஎஸ் வரவேற்கிறது"},
    {"Welcome to Giri OS", "Giri OS 0.1 Genesis"}
};
constexpr std::size_t kSlideCount = sizeof(kSlides) / sizeof(kSlides[0]);

std::string userFlagPath() {
    const char* home = std::getenv("HOME");
    if (home && *home != '\0') {
        return std::string(home) + "/.config/giri/first-boot-done";
    }
    return "/tmp/giri-first-boot-done";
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
        setFocusPolicy(Qt::StrongFocus);
        setAttribute(Qt::WA_OpaquePaintEvent, true);
        if (!m_previewMode) {
            setWindowFlags(Qt::Window | Qt::FramelessWindowHint);
        }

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
        update();
    }

protected:
    void keyPressEvent(QKeyEvent* event) override {
        if (event->key() == Qt::Key_Return ||
            event->key() == Qt::Key_Enter ||
            event->key() == Qt::Key_Space ||
            event->key() == Qt::Key_Escape) {
            continueToSetup();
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
        p.setRenderHint(QPainter::TextAntialiasing, true);

        const qreal w = static_cast<qreal>(width());
        const qreal h = static_cast<qreal>(height());
        const qreal cx = w * 0.5;
        const qreal cy = h * 0.5;
        const qreal unit = std::min(w, h);

        // Deep space midnight navy gradient
        QLinearGradient bg(0.0, 0.0, w, h);
        bg.setColorAt(0.0, QColor(5, 8, 17));
        bg.setColorAt(0.52, QColor(9, 17, 36));
        bg.setColorAt(1.0, QColor(4, 10, 22));
        p.fillRect(rect(), bg);

        // Subtle breathing aurora ambient lights (electric blue & cyan)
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

        // Original Giri OS rounded-tile geometric "G" emblem above the headline
        const qreal emblemSize = std::clamp(unit * 0.11, 52.0, 104.0);
        const QRectF emblemRect(cx - emblemSize * 0.5, cy - unit * 0.22 - emblemSize * 0.5, emblemSize, emblemSize);
        QPainterPath emblemBg;
        emblemBg.addRoundedRect(emblemRect, emblemSize * 0.28, emblemSize * 0.28);
        QLinearGradient emblemGrad(emblemRect.topLeft(), emblemRect.bottomRight());
        emblemGrad.setColorAt(0.0, QColor(0, 210, 255, 240));
        emblemGrad.setColorAt(1.0, QColor(37, 99, 235, 240));
        p.fillPath(emblemBg, emblemGrad);

        QFont markFont = p.font();
        markFont.setFamily(QStringLiteral("Inter"));
        markFont.setPixelSize(static_cast<int>(emblemSize * 0.58));
        markFont.setWeight(QFont::Black);
        p.setFont(markFont);
        p.setPen(QColor(255, 255, 255, 245));
        p.drawText(emblemRect, Qt::AlignCenter, QStringLiteral("G"));

        // Smooth fade-in, hold, and fade-out curve for the active greeting
        double alpha = 1.0;
        double yLift = 0.0;
        if (!m_reducedMotion) {
            if (m_phase < 0.22) {
                const double t = m_phase / 0.22;
                const double eased = 1.0 - std::pow(1.0 - t, 3.0);
                alpha = eased;
                yLift = (1.0 - eased) * 26.0;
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

        // Kinetic word reveal via horizontal clip sweep on fade-in
        const qreal headSize = (m_slideIdx == kSlideCount - 1)
            ? std::clamp(unit * 0.072, 28.0, 68.0)
            : std::clamp(unit * 0.115, 42.0, 112.0);
        QFont headFont = p.font();
        headFont.setFamily(QStringLiteral("Inter"));
        headFont.setPixelSize(static_cast<int>(headSize));
        headFont.setWeight(QFont::Light);
        headFont.setLetterSpacing(QFont::AbsoluteSpacing, m_slideIdx == 0 ? 2.5 : 1.0);
        p.setFont(headFont);

        const QRectF headRect(w * 0.08, cy - headSize * 0.72 + yLift, w * 0.84, headSize * 1.65);
        p.save();
        if (!m_reducedMotion && m_phase < 0.28) {
            const double sweep = std::clamp(m_phase / 0.28, 0.0, 1.0);
            const double eased = 1.0 - std::pow(1.0 - sweep, 2.5);
            p.setClipRect(QRectF(headRect.left(), headRect.top(), headRect.width() * eased, headRect.height()));
        }
        p.setPen(QColor(241, 245, 249, aByte));
        p.drawText(headRect, Qt::AlignCenter, headline);
        p.restore();

        // Calm cyan/slate caption beneath headline
        QFont capFont = p.font();
        capFont.setFamily(QStringLiteral("Inter"));
        capFont.setPixelSize(static_cast<int>(std::clamp(unit * 0.024, 13.0, 22.0)));
        capFont.setWeight(QFont::Normal);
        capFont.setLetterSpacing(QFont::AbsoluteSpacing, 0.8);
        p.setFont(capFont);
        p.setPen(QColor(148, 197, 255, static_cast<int>(aByte * 0.82)));
        const QRectF capRect(w * 0.10, cy + headSize * 0.82 + yLift * 0.6, w * 0.80, 42.0);
        p.drawText(capRect, Qt::AlignCenter, caption);

        // Minimal progress dots + subtle keyboard prompt pill at bottom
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

        const QRectF hintRect(cx - 170.0, h - 54.0, 340.0, 30.0);
        QPainterPath hintPill;
        hintPill.addRoundedRect(hintRect, 15.0, 15.0);
        p.fillPath(hintPill, QColor(15, 25, 48, 145));
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(QColor(56, 189, 248, 75), 1.0));
        p.drawPath(hintPill);

        QFont hintFont = p.font();
        hintFont.setPixelSize(12);
        hintFont.setWeight(QFont::Medium);
        p.setFont(hintFont);
        p.setPen(QColor(203, 213, 225, 220));
        p.drawText(hintRect, Qt::AlignCenter, QStringLiteral("Press Enter or Click to continue"));
    }

private:
    bool m_reducedMotion = false;
    bool m_previewMode = false;
    QTimer* m_timer = nullptr;
    std::size_t m_slideIdx = 0;
    double m_phase = 0.0;
    double m_time = 0.0;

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

    void continueToSetup() {
        if (m_timer) {
            m_timer->stop();
        }
        const bool completed = FirstBootModel::isCompleted(userFlagPath(), "/var/lib/giri/first-boot-done");
        if (!completed) {
            const QString sibling = QCoreApplication::applicationDirPath() + QStringLiteral("/giri-firstboot-native");
            const QString bin = QFileInfo::exists(sibling) ? sibling : QStringLiteral("/usr/bin/giri-firstboot-native");
            if (QFileInfo::exists(bin)) {
                (void)QProcess::startDetached(bin, {});
            } else {
                (void)QProcess::startDetached(QStringLiteral("/usr/bin/giri-firstboot"), {});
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
    int previewW = 1920;
    int previewH = 1080;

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
        if (kSlideCount < 6) {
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
