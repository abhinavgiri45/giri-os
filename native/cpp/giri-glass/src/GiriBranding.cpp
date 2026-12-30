#include "giriglass/GiriBranding.hpp"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImageReader>
#include <QStringList>

#include <algorithm>

namespace giri::glass {

namespace {

QStringList candidatePaths(BrandAssetVariant variant) {
    QStringList names;
    switch (variant) {
        case BrandAssetVariant::LogoDarkBackground:
            names = {
                QStringLiteral("/usr/share/giri/branding/giri-os-logo.png"),
                QStringLiteral("/usr/share/giri-space/branding/giri-os-logo.png"),
                QStringLiteral("/usr/share/pixmaps/giri-os-logo.png"),
                QStringLiteral("branding/logo/giri-os-logo.png")
            };
            break;
        case BrandAssetVariant::LogoLightBackground:
            names = {
                QStringLiteral("/usr/share/giri/branding/giri-os-logo-light.png"),
                QStringLiteral("/usr/share/giri-space/branding/giri-os-logo-light.png"),
                QStringLiteral("/usr/share/pixmaps/giri-os-logo-light.png"),
                QStringLiteral("branding/logo/giri-os-logo-light.png")
            };
            break;
        case BrandAssetVariant::SquareMarkIcon:
            names = {
                QStringLiteral("/usr/share/giri/branding/giri-os-icon.png"),
                QStringLiteral("/usr/share/giri-space/shell/icons/giri-mark.png"),
                QStringLiteral("/usr/share/icons/hicolor/128x128/apps/giri-os-icon.png"),
                QStringLiteral("/usr/share/pixmaps/giri-os-icon.png"),
                QStringLiteral("branding/logo/giri-os-icon.png"),
                QStringLiteral("desktop/giri-space/shell/icons/giri-mark.png")
            };
            break;
    }

    QStringList out;
    const QString appDir = QCoreApplication::applicationDirPath();
    for (const QString& p : names) {
        out.append(p);
        if (!QDir::isAbsolutePath(p) && !appDir.isEmpty()) {
            out.append(QDir::cleanPath(appDir + QStringLiteral("/../") + p));
            out.append(QDir::cleanPath(appDir + QStringLiteral("/../../") + p));
            out.append(QDir::cleanPath(appDir + QStringLiteral("/../../../") + p));
        }
    }
    return out;
}

}  // namespace

QString GiriBranding::productName() {
    return QStringLiteral("Giri OS");
}

QString GiriBranding::productVersion() {
    return QStringLiteral("Giri OS 0.1.0-beta.1");
}

QString GiriBranding::officialTagline() {
    return QStringLiteral("A new way to experience computing.");
}

QString GiriBranding::websiteUrl() {
    return QStringLiteral("https://giri-os.pages.dev");
}

QString GiriBranding::resolveAssetPath(BrandAssetVariant variant) {
    for (const QString& path : candidatePaths(variant)) {
        const QFileInfo fi(path);
        if (fi.exists() && fi.isFile() && fi.size() > 64) {
            return fi.absoluteFilePath();
        }
    }
    // Never fall back from light-logo to dark-logo silently; fall back only to square mark if full logo missing.
    if (variant != BrandAssetVariant::SquareMarkIcon) {
        for (const QString& path : candidatePaths(BrandAssetVariant::SquareMarkIcon)) {
            const QFileInfo fi(path);
            if (fi.exists() && fi.isFile() && fi.size() > 64) {
                return fi.absoluteFilePath();
            }
        }
    }
    return {};
}

QPixmap GiriBranding::loadLogoPixmap(BrandAssetVariant variant, int targetHeightPx, qreal devicePixelRatio) {
    const QString path = resolveAssetPath(variant);
    if (path.isEmpty()) {
        return {};
    }
    QImageReader reader(path);
    reader.setAutoTransform(true);
    const QImage img = reader.read();
    if (img.isNull()) {
        return {};
    }
    const qreal dpr = devicePixelRatio > 0.0
        ? devicePixelRatio
        : (qGuiApp ? qGuiApp->devicePixelRatio() : 1.0);
    const int safeH = std::clamp(targetHeightPx, 12, 512);
    const int physH = std::max(12, static_cast<int>(safeH * dpr + 0.5));
    const QImage scaled = img.scaledToHeight(physH, Qt::SmoothTransformation);
    QPixmap pm = QPixmap::fromImage(scaled);
    pm.setDevicePixelRatio(dpr);
    return pm;
}

QIcon GiriBranding::brandIcon() {
    const QString path = resolveAssetPath(BrandAssetVariant::SquareMarkIcon);
    if (path.isEmpty()) {
        return {};
    }
    QIcon ic;
    const QImage base(path);
    if (base.isNull()) {
        return ic;
    }
    for (int sz : {16, 24, 32, 48, 64, 128}) {
        ic.addPixmap(QPixmap::fromImage(base.scaled(sz, sz, Qt::KeepAspectRatio, Qt::SmoothTransformation)));
    }
    return ic;
}

bool GiriBranding::hasApprovedAssets() {
    return !resolveAssetPath(BrandAssetVariant::LogoDarkBackground).isEmpty() &&
           !resolveAssetPath(BrandAssetVariant::LogoLightBackground).isEmpty() &&
           !resolveAssetPath(BrandAssetVariant::SquareMarkIcon).isEmpty();
}

}  // namespace giri::glass
