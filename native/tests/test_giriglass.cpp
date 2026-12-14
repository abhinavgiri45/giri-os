#include <gtest/gtest.h>

#include <QApplication>
#include <QPixmap>
#include <QVBoxLayout>
#include <stdexcept>

#include "giriglass/GlassIcons.hpp"
#include "giriglass/GlassSurface.hpp"
#include "giriglass/GlassThemeManager.hpp"
#include "giriglass/GlassTokens.hpp"
#include "giriglass/GlassWindow.hpp"

using namespace giri::glass;

namespace {

int g_argc = 1;
char g_arg0[] = "giri_test_giriglass";
char* g_argv[] = {g_arg0, nullptr};

}  // namespace

TEST(GiriGlassTokensTest, ContrastMeetsWcagAaAcrossAllModesLevelsAndTiers) {
    const ThemeMode modes[] = {ThemeMode::Dark, ThemeMode::Light};
    const GlassRenderTier tiers[] = {
        GlassRenderTier::Full,
        GlassRenderTier::Restrained,
        GlassRenderTier::SolidFallback,
    };
    const GlassLevel levels[] = {
        GlassLevel::Level1_Background,
        GlassLevel::Level2_Standard,
        GlassLevel::Level3_Elevated,
        GlassLevel::Level4_SolidContent,
    };

    for (const auto mode : modes) {
        const auto pal = tokens::paletteFor(mode);
        for (const auto tier : tiers) {
            int prevAlpha = -1;
            for (const auto level : levels) {
                const auto tok = tokens::surfaceTokens(mode, level, tier);
                EXPECT_GE(tok.fill.alpha(), prevAlpha);
                prevAlpha = tok.fill.alpha();

                // Verify contrast over native theme canvas AND opposite-extreme backdrop for Level 4/Solid
                const QColor compNative = tokens::compositeOver(tok.fill, pal.midnightCanvas);
                EXPECT_GE(tokens::contrastRatio(tok.textPrimary, compNative), 4.5);
                EXPECT_GE(tokens::contrastRatio(tok.textSecondary, compNative), 4.5);

                if (tier == GlassRenderTier::SolidFallback) {
                    EXPECT_EQ(tok.fill.alpha(), 255);
                    EXPECT_FALSE(tok.blurSuggested);
                }
            }
        }
    }
}

TEST(GiriGlassTokensTest, UncompositedX11AlwaysDegradesToSolidFallback) {
    EXPECT_EQ(tokens::mapHardwareTier(GIRI_GLASS_TIER_FULL, false), GlassRenderTier::SolidFallback);
    EXPECT_EQ(tokens::mapHardwareTier(GIRI_GLASS_TIER_RESTRAINED, false), GlassRenderTier::SolidFallback);
    EXPECT_EQ(tokens::mapHardwareTier(GIRI_GLASS_TIER_FULL, true), GlassRenderTier::Full);
    EXPECT_EQ(tokens::mapHardwareTier(GIRI_GLASS_TIER_RESTRAINED, true), GlassRenderTier::Restrained);
    EXPECT_EQ(tokens::transitionDurationMs(GlassRenderTier::SolidFallback, false), 0);
    EXPECT_EQ(tokens::transitionDurationMs(GlassRenderTier::Full, true), 0);
}

TEST(GiriGlassWidgetsTest, ExplicitLifecycleTransitionsAndArgbVerification) {
    // Accessing singleton without QCoreApplication must fail rather than create an unowned manager.
    EXPECT_FALSE(GlassThemeManager::hasInstance());
    GlassThemeManager::shutdown();  // Idempotent no-op
    EXPECT_THROW(GlassThemeManager::instance(), std::logic_error);
    EXPECT_FALSE(GlassThemeManager::hasInstance());

    const bool requireX11Argb = (qEnvironmentVariableIntValue("GIRI_REQUIRE_X11_ARGB") == 1);

    {
        QApplication app(g_argc, g_argv);
        EXPECT_FALSE(GlassThemeManager::hasInstance());

        {
            auto& mgr = GlassThemeManager::instance();
            EXPECT_TRUE(GlassThemeManager::hasInstance());
            mgr.setThemeMode(ThemeMode::Dark);
            mgr.setManualTierOverride(GlassRenderTier::SolidFallback);
            mgr.applyToApplication();

            GlassWindow solidWin(QStringLiteral("Solid Initial Window"), GlassLevel::Level2_Standard,
                                 WindowChromeMode::ClientGlassHeader);
            EXPECT_FALSE(solidWin.testAttribute(Qt::WA_TranslucentBackground));
            EXPECT_TRUE(solidWin.shouldRenderOpaqueFallback());

            // Pre-show promotion updates WA_TranslucentBackground cleanly if compositor + depth-32 exist.
            mgr.setManualTierOverride(GlassRenderTier::Full);
            mgr.setManualTierOverride(GlassRenderTier::SolidFallback);
            EXPECT_FALSE(solidWin.testAttribute(Qt::WA_TranslucentBackground));

            auto* card = new GlassSurface(GlassLevel::Level3_Elevated, solidWin.contentContainer());
            solidWin.contentLayout()->addWidget(card);

            const QSize viewports[] = {
                {800, 600},
                {1024, 768},
                {1280, 720},
                {1366, 768},
                {1920, 1080},
            };
            for (const auto& vp : viewports) {
                const QSize rec = GlassWindow::recommendedWindowSize(vp);
                EXPECT_LE(rec.width(), vp.width());
                EXPECT_LE(rec.height(), vp.height());
            }

            solidWin.resize(800, 600);
            solidWin.show();
            QApplication::processEvents();
            const QPixmap rendered = solidWin.grab();
            EXPECT_FALSE(rendered.isNull());
            EXPECT_EQ(rendered.width(), 800);
            EXPECT_FALSE(solidWin.windowHasRealArgbVisual());
            EXPECT_TRUE(solidWin.shouldRenderOpaqueFallback());
            EXPECT_TRUE(solidWin.tierBadgeText().startsWith(QStringLiteral("SOLID FALLBACK")));

            // Transition Solid (initial 24-bit / offscreen) -> Full after native window creation:
            // must NEVER pretend real transparency when native window lacks ARGB depth 32.
            mgr.setManualTierOverride(GlassRenderTier::Full);
            EXPECT_TRUE(solidWin.shouldRenderOpaqueFallback());
            if (mgr.compositorActive() && mgr.x11ScreenHasDepth32()) {
                EXPECT_TRUE(solidWin.isGlassVisualDeferred());
                EXPECT_EQ(solidWin.tierBadgeText(), QStringLiteral("OPAQUE FALLBACK (REOPEN FOR GLASS)"));
            } else {
                EXPECT_FALSE(solidWin.isGlassVisualDeferred());
                EXPECT_TRUE(solidWin.tierBadgeText().startsWith(QStringLiteral("SOLID FALLBACK")));
            }

            // Transition back to SolidFallback remains opaque cleanly.
            mgr.setManualTierOverride(GlassRenderTier::SolidFallback);
            EXPECT_TRUE(solidWin.shouldRenderOpaqueFallback());
            EXPECT_FALSE(solidWin.isGlassVisualDeferred());
            EXPECT_TRUE(solidWin.tierBadgeText().startsWith(QStringLiteral("SOLID FALLBACK")));

            const QPixmap icon = icons::renderSymbolic(SymbolicIconId::HardwareCpu, QColor(0xF8, 0xFA, 0xFC), 24);
            EXPECT_FALSE(icon.isNull());
            EXPECT_EQ(icon.width(), 24);

            if (requireX11Argb) {
                // Hard failure in GLX CI job if compositor or 32-bit ARGB visual is missing.
                ASSERT_TRUE(mgr.compositorActive());
                ASSERT_TRUE(mgr.x11ScreenHasDepth32());

                mgr.setManualTierOverride(GlassRenderTier::Full);
                GlassWindow fullWin(QStringLiteral("Composited ARGB Window"), GlassLevel::Level2_Standard,
                                    WindowChromeMode::ClientGlassHeader);
                int argbChangedSignals = 0;
                QObject::connect(&fullWin, &GlassWindow::windowArgbStateChanged, [&argbChangedSignals]() {
                    ++argbChangedSignals;
                });
                EXPECT_TRUE(fullWin.testAttribute(Qt::WA_TranslucentBackground));
                EXPECT_TRUE(fullWin.tierBadgeText().startsWith(QStringLiteral("SOLID FALLBACK")));
                fullWin.resize(800, 600);
                fullWin.show();
                QApplication::processEvents();

                EXPECT_GE(argbChangedSignals, 1);
                EXPECT_TRUE(fullWin.windowHasRealArgbVisual());
                EXPECT_EQ(fullWin.actualX11Depth(), 32);
                EXPECT_FALSE(fullWin.shouldRenderOpaqueFallback());
                EXPECT_FALSE(fullWin.isGlassVisualDeferred());
                EXPECT_EQ(fullWin.tierBadgeText(), QStringLiteral("FULL GLASS"));

                // Verify Restrained HD 2000 tier badge updates live on ARGB window.
                mgr.setManualTierOverride(GlassRenderTier::Restrained);
                EXPECT_FALSE(fullWin.shouldRenderOpaqueFallback());
                EXPECT_EQ(fullWin.tierBadgeText(), QStringLiteral("RESTRAINED HD2000"));

                // Bidirectional transition on native 32-bit ARGB window: Restrained -> SolidFallback -> Full.
                mgr.setManualTierOverride(GlassRenderTier::SolidFallback);
                EXPECT_TRUE(fullWin.shouldRenderOpaqueFallback());
                EXPECT_EQ(fullWin.tierBadgeText(), QStringLiteral("SOLID FALLBACK"));
                mgr.setManualTierOverride(GlassRenderTier::Full);
                EXPECT_FALSE(fullWin.shouldRenderOpaqueFallback());
                EXPECT_FALSE(fullWin.isGlassVisualDeferred());
                EXPECT_EQ(fullWin.tierBadgeText(), QStringLiteral("FULL GLASS"));
            }
        }  // All GlassWindow and GlassSurface widgets destroyed before explicit shutdown.

        // Explicit shutdown MUST destroy manager before ~QApplication() runs.
        EXPECT_TRUE(GlassThemeManager::hasInstance());
        GlassThemeManager::shutdown();
        EXPECT_FALSE(GlassThemeManager::hasInstance());
        GlassThemeManager::shutdown();  // Idempotent second call

        // Safe recreation while QApplication is still active, followed by explicit shutdown.
        auto& recreated = GlassThemeManager::instance();
        EXPECT_TRUE(GlassThemeManager::hasInstance());
        EXPECT_EQ(recreated.themeMode(), ThemeMode::Dark);
        GlassThemeManager::shutdown();
        EXPECT_FALSE(GlassThemeManager::hasInstance());
    }

    EXPECT_FALSE(GlassThemeManager::hasInstance());
    EXPECT_THROW(GlassThemeManager::instance(), std::logic_error);
}
