#include "giriglass/GlassIcons.hpp"
#include "giriglass/GlassSurface.hpp"
#include "giriglass/GlassThemeManager.hpp"
#include "giriglass/GlassTokens.hpp"
#include "giriglass/GlassWindow.hpp"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QFileInfo>
#include <QGridLayout>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
#include <QPixmap>
#include <QProgressBar>
#include <QPushButton>
#include <QScreen>
#include <QScrollArea>
#include <QSlider>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <cstdio>
#include <utility>

extern "C" {
#include "girihw/girihw.h"
#include "girisys/girisys.h"
}

using namespace giri::glass;

namespace {

QLabel* makeSectionHeading(const QString& text, QWidget* parent) {
    auto* lbl = new QLabel(text, parent);
    lbl->setFont(tokens::typography().sectionTitle);
    lbl->setWordWrap(true);
    return lbl;
}

QLabel* makeBodyLabel(const QString& text, QWidget* parent) {
    auto* lbl = new QLabel(text, parent);
    lbl->setFont(tokens::typography().body);
    lbl->setWordWrap(true);
    return lbl;
}

QLabel* makeCaptionLabel(const QString& text, QWidget* parent) {
    auto* lbl = new QLabel(text, parent);
    lbl->setFont(tokens::typography().caption);
    lbl->setWordWrap(true);
    return lbl;
}

}  // namespace

class GlassVerificationWindow final : public GlassWindow {
public:
    explicit GlassVerificationWindow(WindowChromeMode chromeMode)
        : GlassWindow(QStringLiteral("Giri OS — GiriGlassKit Phase 2 Verification"),
                      GlassLevel::Level2_Standard,
                      chromeMode) {
        buildUi();
        refreshTelemetry();

        connect(this, &GlassWindow::windowArgbStateChanged,
                this, &GlassVerificationWindow::refreshTelemetry);
        connect(&GlassThemeManager::instance(), &GlassThemeManager::themeChanged,
                this, &GlassVerificationWindow::refreshContrastAndIcons);
        refreshContrastAndIcons();
    }

private:
    void buildUi() {
        auto* scroll = new QScrollArea(contentContainer());
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);

        auto* canvas = new QWidget(scroll);
        auto* root = new QVBoxLayout(canvas);
        root->setContentsMargins(2, 2, 2, 2);
        root->setSpacing(12);

        // 1. Control & Policy Strip (Level 3 Elevated)
        auto* ctrlCard = new GlassSurface(GlassLevel::Level3_Elevated, canvas);
        auto* ctrlLayout = new QHBoxLayout(ctrlCard);
        ctrlLayout->setSpacing(10);

        m_themeBtn = new QPushButton(QStringLiteral("Switch to Light Glass"), ctrlCard);
        m_themeBtn->setProperty("giriPrimary", true);
        connect(m_themeBtn, &QPushButton::clicked, this, []() {
            auto& mgr = GlassThemeManager::instance();
            mgr.setThemeMode(mgr.themeMode() == ThemeMode::Dark ? ThemeMode::Light : ThemeMode::Dark);
            mgr.applyToApplication();
        });

        m_tierCombo = new QComboBox(ctrlCard);
        m_tierCombo->addItem(QStringLiteral("Auto (Hardware + Compositor)"), QStringLiteral("auto"));
        m_tierCombo->addItem(QStringLiteral("Force Full Glass"), QStringLiteral("full"));
        m_tierCombo->addItem(QStringLiteral("Force Restrained (HD 2000)"), QStringLiteral("restrained"));
        m_tierCombo->addItem(QStringLiteral("Force Solid Non-Blurred Fallback"), QStringLiteral("solid"));
        connect(m_tierCombo, &QComboBox::currentIndexChanged, this, [this](int idx) {
            const QString mode = m_tierCombo->itemData(idx).toString();
            auto& mgr = GlassThemeManager::instance();
            if (mode == QStringLiteral("auto")) {
                mgr.clearTierOverride();
            } else if (mode == QStringLiteral("full")) {
                mgr.setManualTierOverride(GlassRenderTier::Full);
            } else if (mode == QStringLiteral("restrained")) {
                mgr.setManualTierOverride(GlassRenderTier::Restrained);
            } else {
                mgr.setManualTierOverride(GlassRenderTier::SolidFallback);
            }
            mgr.applyToApplication();
        });

        m_reducedMotionCheck = new QCheckBox(QStringLiteral("Reduced Motion"), ctrlCard);
        m_reducedMotionCheck->setChecked(GlassThemeManager::instance().reducedMotion());
        connect(m_reducedMotionCheck, &QCheckBox::toggled, this, [](bool on) {
            auto& mgr = GlassThemeManager::instance();
            mgr.setReducedMotion(on);
            mgr.applyToApplication();
        });

        ctrlLayout->addWidget(m_themeBtn);
        ctrlLayout->addWidget(m_tierCombo, 1);
        ctrlLayout->addWidget(m_reducedMotionCheck);
        root->addWidget(ctrlCard);

        // 2. 4-Level Glass Surface Hierarchy Gallery (responsive 2x2 grid)
        auto* gridWidget = new QWidget(canvas);
        auto* grid = new QGridLayout(gridWidget);
        grid->setContentsMargins(0, 0, 0, 0);
        grid->setSpacing(10);

        const std::pair<GlassLevel, QString> levels[4] = {
            {GlassLevel::Level1_Background, QStringLiteral("Desktop overlays & lightweight floating containers. Highest translucency.")},
            {GlassLevel::Level2_Standard, QStringLiteral("Panels, docks, quick menus & primary chrome surfaces.")},
            {GlassLevel::Level3_Elevated, QStringLiteral("Dialogs, Control Center & modal surfaces with crisp visual separation.")},
            {GlassLevel::Level4_SolidContent, QStringLiteral("Text-heavy logs, editors & dense controls. High contrast, zero blur.")},
        };

        for (int i = 0; i < 4; ++i) {
            auto* card = new GlassSurface(levels[i].first, gridWidget);
            card->setMinimumWidth(300);
            auto* cl = new QVBoxLayout(card);
            cl->setSpacing(6);

            auto* headRow = new QHBoxLayout();
            auto* iconLbl = new QLabel(card);
            m_cardIcons[i] = iconLbl;
            headRow->addWidget(iconLbl);
            headRow->addWidget(makeSectionHeading(tokens::levelDisplayName(levels[i].first), card), 1);
            cl->addLayout(headRow);

            cl->addWidget(makeBodyLabel(levels[i].second, card));
            m_contrastLabels[i] = makeCaptionLabel(QStringLiteral("WCAG Contrast: computing..."), card);
            cl->addWidget(m_contrastLabels[i]);

            grid->addWidget(card, i / 2, i % 2);
        }
        root->addWidget(gridWidget);

        // 3. Real Native System Telemetry & Interactive Controls Row
        auto* bottomRow = new QGridLayout();
        bottomRow->setSpacing(10);

        auto* hwCard = new GlassSurface(GlassLevel::Level4_SolidContent, canvas);
        auto* hwLay = new QVBoxLayout(hwCard);
        hwLay->setSpacing(6);
        hwLay->addWidget(makeSectionHeading(QStringLiteral("Real Native Telemetry (libgirihw + libgirisys)"), hwCard));
        m_hwSummary = makeBodyLabel(QString(), hwCard);
        m_hwSummary->setFont(tokens::typography().monospace);
        m_sysSummary = makeBodyLabel(QString(), hwCard);
        m_sysSummary->setFont(tokens::typography().monospace);
        hwLay->addWidget(m_hwSummary);
        hwLay->addWidget(m_sysSummary);

        auto* uiCard = new GlassSurface(GlassLevel::Level2_Standard, canvas);
        auto* uiLay = new QVBoxLayout(uiCard);
        uiLay->setSpacing(8);
        uiLay->addWidget(makeSectionHeading(QStringLiteral("Unified Controls & Responsive Scaling"), uiCard));

        auto* search = new QLineEdit(uiCard);
        search->setPlaceholderText(QStringLiteral("Filter native components or test focus ring..."));
        uiLay->addWidget(search);

        auto* slider = new QSlider(Qt::Horizontal, uiCard);
        slider->setRange(10, 100);
        slider->setValue(72);
        auto* pbar = new QProgressBar(uiCard);
        pbar->setRange(0, 100);
        pbar->setValue(72);
        connect(slider, &QSlider::valueChanged, pbar, &QProgressBar::setValue);
        uiLay->addWidget(slider);
        uiLay->addWidget(pbar);

        auto* btnRow = new QHBoxLayout();
        auto* recheckBtn = new QPushButton(QStringLiteral("Refresh Hardware Telemetry"), uiCard);
        connect(recheckBtn, &QPushButton::clicked, this, [this]() {
            GlassThemeManager::instance().refreshEnvironment(nullptr, false);
            refreshTelemetry();
        });
        btnRow->addWidget(recheckBtn);
        btnRow->addStretch(1);
        uiLay->addLayout(btnRow);

        bottomRow->addWidget(hwCard, 0, 0);
        bottomRow->addWidget(uiCard, 0, 1);
        bottomRow->setColumnStretch(0, 1);
        bottomRow->setColumnStretch(1, 1);
        root->addLayout(bottomRow);
        root->addStretch(1);

        scroll->setWidget(canvas);
        contentLayout()->addWidget(scroll, 1);
    }

    void refreshTelemetry() {
        const auto& mgr = GlassThemeManager::instance();
        const auto& hw = mgr.hardwareProfile();

        m_hwSummary->setText(
            QStringLiteral("CPU: %1 (%2T)\nRAM: %3 GiB total | GPU: %4 (%5)\nProfile: %6 | Recommended Tier: %7")
                .arg(QString::fromUtf8(hw.cpu.model))
                .arg(hw.cpu.cores_logical)
                .arg(hw.ram.total_gib, 0, 'f', 2)
                .arg(QString::fromUtf8(hw.gpu.vendor_name), QString::fromUtf8(hw.gpu.driver))
                .arg(QString::fromUtf8(hw.profile_code),
                     QString::fromUtf8(giri_hw_glass_tier_name(hw.glass_tier))));

        giri_sys_cpu_sample_t sample{};
        giri_sys_resources_t res{};
        giri_sys_query_resources(nullptr, &sample, &res);

        giri_sys_display_state_t disp{};
        giri_sys_query_display_state(&disp);

        giri_sys_network_t net{};
        const auto netRc = giri_sys_query_network(&net);

        giri_sys_audio_t aud{};
        const auto audRc = giri_sys_query_audio(&aud);

        m_sysSummary->setText(
            QStringLiteral("X11: %1 | Compositor (_NET_WM_CM_S0): %2 [%3] | Screen: %4x%5 | Screen Depth32: %6 | Window ARGB: %7 (d=%8)\n"
                           "RAM Used: %9/%10 MiB | Network: %11 | Audio: %12")
                .arg(disp.x11_available ? QStringLiteral("yes") : QStringLiteral("no"))
                .arg(disp.compositor_active ? QStringLiteral("ACTIVE") : QStringLiteral("INACTIVE (fallback)"))
                .arg(mgr.compositorBackendName())
                .arg(disp.primary_width)
                .arg(disp.primary_height)
                .arg(mgr.x11ScreenHasDepth32() ? QStringLiteral("yes") : QStringLiteral("no"))
                .arg(windowHasRealArgbVisual() ? QStringLiteral("yes") : QStringLiteral("no"))
                .arg(actualX11Depth())
                .arg(res.ram_available ? QString::number(res.ram_used_mib) : QStringLiteral("N/A"))
                .arg(res.ram_available ? QString::number(res.ram_total_mib) : QStringLiteral("N/A"))
                .arg(netRc == GIRI_SYS_OK && net.available ? (net.connected ? QStringLiteral("connected") : QStringLiteral("disconnected")) : QStringLiteral("unavailable"))
                .arg(audRc == GIRI_SYS_OK && aud.available ? QStringLiteral("%1%").arg(aud.volume_pct) : QStringLiteral("unavailable")));
    }

    void refreshContrastAndIcons() {
        const auto& mgr = GlassThemeManager::instance();
        const auto pal = mgr.currentPalette();
        if (m_themeBtn) {
            m_themeBtn->setText(mgr.themeMode() == ThemeMode::Dark
                                    ? QStringLiteral("Switch to Light Glass")
                                    : QStringLiteral("Switch to Dark Glass"));
        }

        const GlassLevel levels[4] = {
            GlassLevel::Level1_Background,
            GlassLevel::Level2_Standard,
            GlassLevel::Level3_Elevated,
            GlassLevel::Level4_SolidContent,
        };
        const SymbolicIconId iconIds[4] = {
            SymbolicIconId::GlassLayers,
            SymbolicIconId::DisplayMonitor,
            SymbolicIconId::ThemeContrast,
            SymbolicIconId::HardwareCpu,
        };

        for (int i = 0; i < 4; ++i) {
            const auto tok = mgr.tokensFor(levels[i]);
            const QColor composited = tokens::compositeOver(tok.fill, pal.midnightCanvas);
            const double ratio = tokens::contrastRatio(tok.textPrimary, composited);
            if (m_contrastLabels[i]) {
                m_contrastLabels[i]->setText(
                    QStringLiteral("Alpha: %1/255 | Radius: %2px | WCAG Contrast: %3:1 (%4)")
                        .arg(tok.fill.alpha())
                        .arg(tok.cornerRadiusPx)
                        .arg(ratio, 0, 'f', 2)
                        .arg(ratio >= 4.5 ? QStringLiteral("AA Pass") : QStringLiteral("Low")));
            }
            if (m_cardIcons[i]) {
                m_cardIcons[i]->setPixmap(icons::renderSymbolic(iconIds[i], pal.textPrimary, 20));
            }
        }
    }

    QPushButton* m_themeBtn{nullptr};
    QComboBox* m_tierCombo{nullptr};
    QCheckBox* m_reducedMotionCheck{nullptr};
    QLabel* m_contrastLabels[4]{nullptr, nullptr, nullptr, nullptr};
    QLabel* m_cardIcons[4]{nullptr, nullptr, nullptr, nullptr};
    QLabel* m_hwSummary{nullptr};
    QLabel* m_sysSummary{nullptr};
};

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("giri-glass-demo"));
    QApplication::setApplicationVersion(QStringLiteral("0.2.0"));

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Giri OS Phase 2 Native GiriGlassKit Verification Harness"));
    parser.addHelpOption();

    QCommandLineOption widthOpt(QStringLiteral("width"), QStringLiteral("Initial window width"), QStringLiteral("px"));
    QCommandLineOption heightOpt(QStringLiteral("height"), QStringLiteral("Initial window height"), QStringLiteral("px"));
    QCommandLineOption themeOpt(QStringLiteral("theme"), QStringLiteral("dark or light"), QStringLiteral("mode"), QStringLiteral("dark"));
    QCommandLineOption tierOpt(QStringLiteral("tier"), QStringLiteral("auto, full, restrained, or solid"), QStringLiteral("tier"), QStringLiteral("auto"));
    QCommandLineOption decoratedOpt(QStringLiteral("decorated"), QStringLiteral("Use WM-native Openbox titlebar instead of client header"));
    QCommandLineOption snapshotOpt(QStringLiteral("snapshot"), QStringLiteral("Render window to PNG path and exit cleanly"), QStringLiteral("path"));
    QCommandLineOption delayOpt(QStringLiteral("snapshot-delay-ms"), QStringLiteral("Delay before grabbing window"), QStringLiteral("ms"), QStringLiteral("250"));
    QCommandLineOption inspectOpt(QStringLiteral("inspect-x11"), QStringLiteral("Print runtime X11/compositor/WCAG state to stdout"));

    parser.addOptions({widthOpt, heightOpt, themeOpt, tierOpt, decoratedOpt, snapshotOpt, delayOpt, inspectOpt});
    parser.process(app);

    int exitCode = 0;
    {
        auto& mgr = GlassThemeManager::instance();
        mgr.refreshEnvironment(nullptr, true);

        if (parser.value(themeOpt).compare(QStringLiteral("light"), Qt::CaseInsensitive) == 0) {
            mgr.setThemeMode(ThemeMode::Light);
        } else {
            mgr.setThemeMode(ThemeMode::Dark);
        }

        const QString tierArg = parser.value(tierOpt).toLower();
        if (tierArg == QStringLiteral("full")) {
            mgr.setManualTierOverride(GlassRenderTier::Full);
        } else if (tierArg == QStringLiteral("restrained")) {
            mgr.setManualTierOverride(GlassRenderTier::Restrained);
        } else if (tierArg == QStringLiteral("solid")) {
            mgr.setManualTierOverride(GlassRenderTier::SolidFallback);
        } else {
            mgr.clearTierOverride();
        }

        mgr.applyToApplication();

        const WindowChromeMode chrome = parser.isSet(decoratedOpt)
                                            ? WindowChromeMode::WMDecorated
                                            : WindowChromeMode::ClientGlassHeader;
        GlassVerificationWindow win(chrome);
        for (const QString& iconPath : {
                 QStringLiteral("/usr/share/giri-space/shell/icons/giri-mark.png"),
                 QStringLiteral("desktop/giri-space/shell/icons/giri-mark.png"),
                 QStringLiteral("/usr/share/pixmaps/giri-os-icon.png"),
                 QStringLiteral("branding/logo/giri-os-icon.png")}) {
            if (QFileInfo::exists(iconPath)) {
                win.setWindowIcon(QIcon(iconPath));
                break;
            }
        }

        QSize targetSize = GlassWindow::recommendedWindowSize(
            app.primaryScreen() ? app.primaryScreen()->availableSize() : QSize(1280, 720));
        if (parser.isSet(widthOpt) && parser.isSet(heightOpt)) {
            const int w = std::max(640, parser.value(widthOpt).toInt());
            const int h = std::max(480, parser.value(heightOpt).toInt());
            targetSize = QSize(w, h);
            win.setMinimumSize(std::min(720, w), std::min(520, h));
        }
        win.resize(targetSize);
        win.show();
        QApplication::processEvents();

        if (parser.isSet(inspectOpt)) {
            // Wait until post-show Expose/paint and initial 140ms fade-in complete before reporting ready.
            QTimer::singleShot(250, &win, [&win, &mgr]() {
                win.update();
                QApplication::processEvents();
                std::printf("GIRI_GLASS_WIN_ID=0x%llx\n", static_cast<unsigned long long>(win.winId()));
                std::printf("GIRI_GLASS_SIZE=%dx%d\n", win.width(), win.height());
                std::printf("GIRI_GLASS_COMPOSITOR=%s\n", mgr.compositorActive() ? "true" : "false");
                std::printf("GIRI_GLASS_COMPOSITOR_BACKEND=%s\n", qPrintable(mgr.compositorBackendName()));
                std::printf("GIRI_GLASS_SCREEN_DEPTH32=%s\n", mgr.x11ScreenHasDepth32() ? "true" : "false");
                std::printf("GIRI_GLASS_WINDOW_DEPTH=%d\n", win.actualX11Depth());
                std::printf("GIRI_GLASS_WINDOW_ALPHA_BITS=%d\n", win.actualAlphaBits());
                std::printf("GIRI_GLASS_WINDOW_ARGB=%s\n", win.windowHasRealArgbVisual() ? "true" : "false");
                std::printf("GIRI_GLASS_OPAQUE_FALLBACK=%s\n", win.shouldRenderOpaqueFallback() ? "true" : "false");
                std::printf("GIRI_GLASS_VISUAL_DEFERRED=%s\n", win.isGlassVisualDeferred() ? "true" : "false");
                std::printf("GIRI_GLASS_BADGE=%s\n", qPrintable(win.tierBadgeText()));
                std::printf("GIRI_GLASS_EFFECTIVE_TIER=%s\n", qPrintable(tokens::tierDisplayName(mgr.effectiveTier())));
                std::printf("GIRI_GLASS_READY=true\n");
                std::fflush(stdout);
            });
        }

        const QString snapshotPath = parser.value(snapshotOpt);
        if (!snapshotPath.isEmpty()) {
            const int delayMs = std::clamp(parser.value(delayOpt).toInt(), 50, 5000);
            QTimer::singleShot(delayMs, &win, [&win, &app, snapshotPath]() {
                const QPixmap pm = win.grab();
                const bool saved = pm.save(snapshotPath, "PNG");
                std::fprintf(stderr, "giri-glass-demo: snapshot %s (%s)\n",
                             qPrintable(snapshotPath), saved ? "saved" : "FAILED");
                app.exit(saved ? 0 : 1);
            });
        }

        exitCode = app.exec();
    }  // Destroy win and all GlassSurface widgets cleanly before GlassThemeManager shutdown.

    GlassThemeManager::shutdown();
    return exitCode;
}
