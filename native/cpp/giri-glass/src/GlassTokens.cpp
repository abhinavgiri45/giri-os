#include "giriglass/GlassTokens.hpp"

#include <algorithm>
#include <cmath>

namespace giri::glass::tokens {

namespace {

double linearizeChannel(double c) {
    return (c <= 0.03928) ? (c / 12.92) : std::pow((c + 0.055) / 1.055, 2.4);
}

QColor makeRgba(int r, int g, int b, int a) {
    return QColor(r, g, b, std::clamp(a, 0, 255));
}

}  // namespace

GlassColorPalette paletteFor(ThemeMode mode) {
    if (mode == ThemeMode::Light) {
        return GlassColorPalette{
            .midnightCanvas = QColor(0xE9, 0xEE, 0xF7),
            .deepSurface = QColor(0xF8, 0xFA, 0xFC),
            .secondarySurface = QColor(0xE2, 0xE8, 0xF0),
            .accentBlue = QColor(0x1D, 0x4E, 0xD8),
            .accentCyan = QColor(0x08, 0x91, 0xB2),
            .accentViolet = QColor(0x6D, 0x28, 0xD9),
            .statusSuccess = QColor(0x05, 0x96, 0x69),
            .statusWarning = QColor(0xD9, 0x77, 0x06),
            .statusDanger = QColor(0xDC, 0x26, 0x26),
            .textPrimary = QColor(0x0F, 0x17, 0x2A),
            .textSecondary = QColor(0x1E, 0x29, 0x3B),
            .textMuted = QColor(0x33, 0x41, 0x55),
        };
    }

    return GlassColorPalette{
        .midnightCanvas = QColor(0x06, 0x09, 0x13),
        .deepSurface = QColor(0x0B, 0x0F, 0x19),
        .secondarySurface = QColor(0x11, 0x18, 0x27),
        .accentBlue = QColor(0x25, 0x63, 0xEB),
        .accentCyan = QColor(0x06, 0xB6, 0xD4),
        .accentViolet = QColor(0x8B, 0x5C, 0xF6),
        .statusSuccess = QColor(0x10, 0xB9, 0x81),
        .statusWarning = QColor(0xF5, 0x9E, 0x0B),
        .statusDanger = QColor(0xEF, 0x44, 0x44),
        .textPrimary = QColor(0xF8, 0xFA, 0xFC),
        .textSecondary = QColor(0xCB, 0xD5, 0xE1),
        .textMuted = QColor(0x94, 0xA3, 0xB8),
    };
}

GlassSurfaceTokens surfaceTokens(ThemeMode mode, GlassLevel level, GlassRenderTier tier) {
    const auto pal = paletteFor(mode);
    const bool isSolid = (tier == GlassRenderTier::SolidFallback);
    const bool isRestrained = (tier == GlassRenderTier::Restrained);

    GlassSurfaceTokens t{};
    t.level = level;
    t.focusBorder = pal.accentBlue;
    t.textPrimary = pal.textPrimary;
    t.textSecondary = pal.textSecondary;
    t.borderWidthPx = 1;
    t.blurSuggested = !isSolid && (level != GlassLevel::Level4_SolidContent);

    if (mode == ThemeMode::Dark) {
        switch (level) {
            case GlassLevel::Level1_Background: {
                const int alpha = isSolid ? 255 : (isRestrained ? 156 : 124);
                t.fill = isSolid ? QColor(0x09, 0x0E, 0x1B) : makeRgba(11, 15, 25, alpha);
                t.border = isSolid ? QColor(0x1E, 0x29, 0x3B) : makeRgba(148, 163, 184, 46);
                t.specularTop = isSolid ? QColor(0x33, 0x41, 0x55) : makeRgba(248, 250, 252, 34);
                t.specularBottom = makeRgba(255, 255, 255, 0);
                t.cornerRadiusPx = 14;
                t.paddingPx = 12;
                break;
            }
            case GlassLevel::Level2_Standard: {
                const int alpha = isSolid ? 255 : (isRestrained ? 204 : 176);
                t.fill = isSolid ? QColor(0x0E, 0x14, 0x24) : makeRgba(14, 20, 36, alpha);
                t.border = isSolid ? QColor(0x28, 0x35, 0x48) : makeRgba(148, 163, 184, 64);
                t.specularTop = isSolid ? QColor(0x47, 0x55, 0x69) : makeRgba(248, 250, 252, 46);
                t.specularBottom = makeRgba(6, 182, 212, isSolid ? 0 : 14);
                t.cornerRadiusPx = 14;
                t.paddingPx = 14;
                break;
            }
            case GlassLevel::Level3_Elevated: {
                const int alpha = isSolid ? 255 : (isRestrained ? 232 : 212);
                t.fill = isSolid ? QColor(0x13, 0x1B, 0x2E) : makeRgba(17, 24, 39, alpha);
                t.border = isSolid ? QColor(0x33, 0x41, 0x55) : makeRgba(148, 163, 184, 82);
                t.specularTop = isSolid ? QColor(0x47, 0x55, 0x69) : makeRgba(248, 250, 252, 58);
                t.specularBottom = makeRgba(37, 99, 235, isSolid ? 0 : 20);
                t.cornerRadiusPx = 16;
                t.paddingPx = 16;
                break;
            }
            case GlassLevel::Level4_SolidContent: {
                t.fill = QColor(0x11, 0x18, 0x27);
                t.border = QColor(0x26, 0x33, 0x49);
                t.specularTop = QColor(0x33, 0x41, 0x55);
                t.specularBottom = makeRgba(0, 0, 0, 0);
                t.cornerRadiusPx = 12;
                t.paddingPx = 16;
                t.blurSuggested = false;
                break;
            }
        }
    } else {
        switch (level) {
            case GlassLevel::Level1_Background: {
                const int alpha = isSolid ? 255 : (isRestrained ? 196 : 168);
                t.fill = isSolid ? QColor(0xE2, 0xE8, 0xF0) : makeRgba(241, 245, 249, alpha);
                t.border = isSolid ? QColor(0xCB, 0xD5, 0xE1) : makeRgba(15, 23, 42, 34);
                t.specularTop = isSolid ? QColor(0xFF, 0xFF, 0xFF) : makeRgba(255, 255, 255, 170);
                t.specularBottom = makeRgba(255, 255, 255, 0);
                t.cornerRadiusPx = 14;
                t.paddingPx = 12;
                break;
            }
            case GlassLevel::Level2_Standard: {
                const int alpha = isSolid ? 255 : (isRestrained ? 226 : 204);
                t.fill = isSolid ? QColor(0xF1, 0xF5, 0xF9) : makeRgba(248, 250, 252, alpha);
                t.border = isSolid ? QColor(0xBD, 0xCA, 0xDA) : makeRgba(15, 23, 42, 46);
                t.specularTop = isSolid ? QColor(0xFF, 0xFF, 0xFF) : makeRgba(255, 255, 255, 200);
                t.specularBottom = makeRgba(37, 99, 235, isSolid ? 0 : 12);
                t.cornerRadiusPx = 14;
                t.paddingPx = 14;
                break;
            }
            case GlassLevel::Level3_Elevated: {
                const int alpha = isSolid ? 255 : (isRestrained ? 242 : 228);
                t.fill = isSolid ? QColor(0xF8, 0xFA, 0xFC) : makeRgba(255, 255, 255, alpha);
                t.border = isSolid ? QColor(0x94, 0xA3, 0xB8) : makeRgba(15, 23, 42, 58);
                t.specularTop = QColor(0xFF, 0xFF, 0xFF);
                t.specularBottom = makeRgba(37, 99, 235, isSolid ? 0 : 16);
                t.cornerRadiusPx = 16;
                t.paddingPx = 16;
                break;
            }
            case GlassLevel::Level4_SolidContent: {
                t.fill = QColor(0xFF, 0xFF, 0xFF);
                t.border = QColor(0xCB, 0xD5, 0xE1);
                t.specularTop = QColor(0xFF, 0xFF, 0xFF);
                t.specularBottom = makeRgba(0, 0, 0, 0);
                t.cornerRadiusPx = 12;
                t.paddingPx = 16;
                t.blurSuggested = false;
                break;
            }
        }
    }

    return t;
}

GlassTypography typography() {
    const QString sansFamily = QStringLiteral("Inter");
    const QString monoFamily = QStringLiteral("JetBrains Mono");

    GlassTypography g{};
    g.titleLarge = QFont(sansFamily, 18, QFont::DemiBold);
    g.titleLarge.setStyleHint(QFont::SansSerif);

    g.sectionTitle = QFont(sansFamily, 12, QFont::DemiBold);
    g.sectionTitle.setStyleHint(QFont::SansSerif);

    g.body = QFont(sansFamily, 10, QFont::Normal);
    g.body.setStyleHint(QFont::SansSerif);

    g.caption = QFont(sansFamily, 9, QFont::Medium);
    g.caption.setStyleHint(QFont::SansSerif);

    g.monospace = QFont(monoFamily, 9, QFont::Normal);
    g.monospace.setStyleHint(QFont::Monospace);

    return g;
}

int transitionDurationMs(GlassRenderTier tier, bool reducedMotion) {
    if (reducedMotion || tier == GlassRenderTier::SolidFallback) {
        return 0;
    }
    return (tier == GlassRenderTier::Restrained) ? 60 : 140;
}

double relativeLuminance(const QColor& c) {
    const double r = linearizeChannel(c.redF());
    const double g = linearizeChannel(c.greenF());
    const double b = linearizeChannel(c.blueF());
    return 0.2126 * r + 0.7152 * g + 0.0722 * b;
}

QColor compositeOver(const QColor& fg, const QColor& bg) {
    const double a = fg.alphaF();
    const double r = fg.redF() * a + bg.redF() * (1.0 - a);
    const double g = fg.greenF() * a + bg.greenF() * (1.0 - a);
    const double b = fg.blueF() * a + bg.blueF() * (1.0 - a);
    return QColor::fromRgbF(
        static_cast<float>(std::clamp(r, 0.0, 1.0)),
        static_cast<float>(std::clamp(g, 0.0, 1.0)),
        static_cast<float>(std::clamp(b, 0.0, 1.0)),
        1.0f
    );
}

double contrastRatio(const QColor& foreground, const QColor& background) {
    const QColor opaqueBg = compositeOver(background, QColor(0, 0, 0));
    const QColor opaqueFg = compositeOver(foreground, opaqueBg);
    const double l1 = relativeLuminance(opaqueFg);
    const double l2 = relativeLuminance(opaqueBg);
    const double lighter = std::max(l1, l2);
    const double darker = std::min(l1, l2);
    return (lighter + 0.05) / (darker + 0.05);
}

GlassRenderTier mapHardwareTier(giri_hw_glass_tier_t hwTier, bool compositorActive) {
    if (!compositorActive) {
        return GlassRenderTier::SolidFallback;
    }
    switch (hwTier) {
        case GIRI_GLASS_TIER_FULL:
            return GlassRenderTier::Full;
        case GIRI_GLASS_TIER_RESTRAINED:
            return GlassRenderTier::Restrained;
        case GIRI_GLASS_TIER_SOLID_FALLBACK:
        default:
            return GlassRenderTier::SolidFallback;
    }
}

QString tierDisplayName(GlassRenderTier tier) {
    switch (tier) {
        case GlassRenderTier::Full:
            return QStringLiteral("Full Glass (GLX Blur + Smooth Motion)");
        case GlassRenderTier::Restrained:
            return QStringLiteral("Restrained Glass (HD 2000 Clamped Blur + Brief Motion)");
        case GlassRenderTier::SolidFallback:
            return QStringLiteral("Solid High-Contrast Fallback (No Blur / Reduced Motion)");
    }
    return QStringLiteral("Unknown");
}

QString levelDisplayName(GlassLevel level) {
    switch (level) {
        case GlassLevel::Level1_Background:
            return QStringLiteral("Level 1 — Background Glass");
        case GlassLevel::Level2_Standard:
            return QStringLiteral("Level 2 — Standard Glass");
        case GlassLevel::Level3_Elevated:
            return QStringLiteral("Level 3 — Elevated Glass");
        case GlassLevel::Level4_SolidContent:
            return QStringLiteral("Level 4 — Solid Content Surface");
    }
    return QStringLiteral("Unknown");
}

}  // namespace giri::glass::tokens
