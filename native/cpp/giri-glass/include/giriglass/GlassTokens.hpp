#pragma once

#include <QColor>
#include <QFont>
#include <QString>

extern "C" {
#include "girihw/girihw.h"
}

namespace giri::glass {

enum class ThemeMode {
    Dark = 0,
    Light = 1
};

enum class GlassLevel {
    Level1_Background = 1,
    Level2_Standard = 2,
    Level3_Elevated = 3,
    Level4_SolidContent = 4
};

enum class GlassRenderTier {
    Full = 0,          // Compositor active + Dual-Kawase blur + motion
    Restrained = 1,    // Sandy Bridge / <6GiB: clamped blur, mild opacity boost, brief motion
    SolidFallback = 2  // No compositor or software GPU: high-contrast opaque/non-blurred fallback
};

struct GlassColorPalette {
    QColor midnightCanvas;
    QColor deepSurface;
    QColor secondarySurface;
    QColor accentBlue;
    QColor accentCyan;
    QColor accentViolet;
    QColor statusSuccess;
    QColor statusWarning;
    QColor statusDanger;
    QColor textPrimary;
    QColor textSecondary;
    QColor textMuted;
};

struct GlassSurfaceTokens {
    GlassLevel level{GlassLevel::Level2_Standard};
    QColor fill;
    QColor border;
    QColor focusBorder;
    QColor specularTop;
    QColor specularBottom;
    QColor textPrimary;
    QColor textSecondary;
    int cornerRadiusPx{12};
    int paddingPx{14};
    int borderWidthPx{1};
    bool blurSuggested{true};
};

struct GlassTypography {
    QFont titleLarge;
    QFont sectionTitle;
    QFont body;
    QFont caption;
    QFont monospace;
};

namespace tokens {

GlassColorPalette paletteFor(ThemeMode mode);

GlassSurfaceTokens surfaceTokens(ThemeMode mode, GlassLevel level, GlassRenderTier tier);

GlassTypography typography();

// Duration in milliseconds (`0` when SolidFallback or reducedMotion == true).
int transitionDurationMs(GlassRenderTier tier, bool reducedMotion);

// WCAG 2.1 relative luminance and contrast ratio calculation for readability verification.
double relativeLuminance(const QColor& c);
double contrastRatio(const QColor& foreground, const QColor& background);

// Composites foreground RGBA over opaque canvas background before computing contrast.
QColor compositeOver(const QColor& fg, const QColor& bg);

GlassRenderTier mapHardwareTier(giri_hw_glass_tier_t hwTier, bool compositorActive);

QString tierDisplayName(GlassRenderTier tier);
QString levelDisplayName(GlassLevel level);

}  // namespace tokens

}  // namespace giri::glass
