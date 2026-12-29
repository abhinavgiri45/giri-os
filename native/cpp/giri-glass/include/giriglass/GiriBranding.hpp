#pragma once

#include <QIcon>
#include <QPixmap>
#include <QString>

namespace giri::glass {

enum class BrandAssetVariant {
    LogoDarkBackground = 0,   // Official full logo with light wordmark (for dark surfaces)
    LogoLightBackground = 1,  // Official full logo with dark slate wordmark (for light surfaces)
    SquareMarkIcon = 2        // Official standalone geometric blue/cyan "G" mark
};

// Centralized official Giri OS brand loader.
// Always resolves approved repository/installed PNG assets, preserves original
// aspect ratio and brand colors, and never substitutes improvised letter tiles.
class GiriBranding {
public:
    static QString productName();
    static QString productVersion();
    static QString officialTagline();
    static QString websiteUrl();

    static QString resolveAssetPath(BrandAssetVariant variant);
    static QPixmap loadLogoPixmap(BrandAssetVariant variant, int targetHeightPx, qreal devicePixelRatio = 1.0);
    static QIcon brandIcon();
    static bool hasApprovedAssets();
};

}  // namespace giri::glass
