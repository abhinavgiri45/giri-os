#include "giriglass/GlassSurface.hpp"
#include "giriglass/GlassThemeManager.hpp"

#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>

namespace giri::glass {

GlassSurface::GlassSurface(GlassLevel level, QWidget* parent)
    : QFrame(parent), m_level(level) {
    setAttribute(Qt::WA_StyledBackground, false);
    setFrameShape(QFrame::NoFrame);
    const auto tok = GlassThemeManager::instance().tokensFor(m_level);
    setContentsMargins(tok.paddingPx, tok.paddingPx, tok.paddingPx, tok.paddingPx);

    connect(&GlassThemeManager::instance(), &GlassThemeManager::themeChanged,
            this, &GlassSurface::handleThemeChanged);
}

void GlassSurface::setGlassLevel(GlassLevel level) {
    if (m_level == level) {
        return;
    }
    m_level = level;
    const auto tok = GlassThemeManager::instance().tokensFor(m_level);
    setContentsMargins(tok.paddingPx, tok.paddingPx, tok.paddingPx, tok.paddingPx);
    update();
}

void GlassSurface::setAccentBorder(bool enabled) {
    if (m_accentBorder == enabled) {
        return;
    }
    m_accentBorder = enabled;
    update();
}

void GlassSurface::handleThemeChanged() {
    const auto tok = GlassThemeManager::instance().tokensFor(m_level);
    setContentsMargins(tok.paddingPx, tok.paddingPx, tok.paddingPx, tok.paddingPx);
    update();
}

void GlassSurface::enterEvent(QEnterEvent* event) {
    m_hovered = true;
    update();
    QFrame::enterEvent(event);
}

void GlassSurface::leaveEvent(QEvent* event) {
    m_hovered = false;
    update();
    QFrame::leaveEvent(event);
}

void GlassSurface::paintEvent(QPaintEvent* event) {
    Q_UNUSED(event);

    if (!GlassThemeManager::hasInstance()) {
        return;
    }
    const auto& mgr = GlassThemeManager::instance();
    const auto tok = mgr.tokensFor(m_level);
    const auto pal = mgr.currentPalette();

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);

    const QRectF bounds = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    const qreal radius = static_cast<qreal>(tok.cornerRadiusPx);

    QPainterPath surfacePath;
    surfacePath.addRoundedRect(bounds, radius, radius);

    // 1. Primary translucent or solid fallback surface fill
    painter.fillPath(surfacePath, tok.fill);

    // 2. Subtle vertical glass reflection sheen clipped strictly inside the rounded rect
    if (mgr.effectiveTier() != GlassRenderTier::SolidFallback && m_level != GlassLevel::Level4_SolidContent) {
        painter.save();
        painter.setClipPath(surfacePath);

        QLinearGradient sheen(bounds.topLeft(), bounds.bottomLeft());
        QColor topGlow = tok.specularTop;
        topGlow.setAlpha(std::max(10, topGlow.alpha() / 2));
        sheen.setColorAt(0.0, topGlow);
        sheen.setColorAt(0.28, tok.specularBottom);
        sheen.setColorAt(1.0, QColor(0, 0, 0, 0));
        painter.fillRect(bounds, sheen);

        // Crisp 1px top inner specular highlight arc
        const QRectF innerRect = bounds.adjusted(1.0, 1.0, -1.0, -1.0);
        painter.setPen(QPen(tok.specularTop, 1.0));
        painter.drawRoundedRect(innerRect, std::max(1.0, radius - 1.0), std::max(1.0, radius - 1.0));
        painter.restore();
    }

    // 3. Outer border (highlights cleanly on hover or active accent focus)
    QColor edgeColor = tok.border;
    if (m_accentBorder) {
        edgeColor = tok.focusBorder;
    } else if (m_hovered && m_level != GlassLevel::Level4_SolidContent) {
        edgeColor = pal.accentCyan;
        edgeColor.setAlpha(110);
    }

    painter.setPen(QPen(edgeColor, static_cast<qreal>(tok.borderWidthPx)));
    painter.drawPath(surfacePath);
}

}  // namespace giri::glass
