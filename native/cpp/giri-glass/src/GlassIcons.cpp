#include "giriglass/GlassIcons.hpp"

#include <QGuiApplication>
#include <QPainter>
#include <QSvgRenderer>

namespace giri::glass::icons {

namespace {

QString svgBody(SymbolicIconId id, const QString& strokeHex) {
    QString paths;
    switch (id) {
        case SymbolicIconId::GlassLayers:
            paths = QStringLiteral(
                "<path d='M12 3L3 8l9 5 9-5-9-5z'/><path d='M3 13l9 5 9-5'/><path d='M3 18l9 4 9-4'/>");
            break;
        case SymbolicIconId::HardwareCpu:
            paths = QStringLiteral(
                "<rect x='6' y='6' width='12' height='12' rx='2'/>"
                "<rect x='9' y='9' width='6' height='6'/>"
                "<path d='M9 2v4M15 2v4M9 18v4M15 18v4M2 9h4M2 15h4M18 9h4M18 15h4'/>");
            break;
        case SymbolicIconId::NetworkWifi:
            paths = QStringLiteral(
                "<path d='M5 12.5a10 10 0 0 1 14 0'/><path d='M8.5 16a5.5 5.5 0 0 1 7 0'/>"
                "<circle cx='12' cy='19' r='1.3' fill='%1'/>").arg(strokeHex);
            break;
        case SymbolicIconId::AudioVolume:
            paths = QStringLiteral(
                "<polygon points='4,9 8,9 13,5 13,19 8,15 4,15'/>"
                "<path d='M16.5 8.5a5 5 0 0 1 0 7'/><path d='M19 6a8.5 8.5 0 0 1 0 12'/>");
            break;
        case SymbolicIconId::BatteryPower:
            paths = QStringLiteral(
                "<rect x='2' y='7' width='18' height='10' rx='2'/><path d='M22 10v4'/>"
                "<rect x='5' y='9.5' width='10' height='5' rx='1' fill='%1'/>").arg(strokeHex);
            break;
        case SymbolicIconId::ThemeContrast:
            paths = QStringLiteral(
                "<circle cx='12' cy='12' r='8'/>"
                "<path d='M12 4v16'/><path d='M12 6a6 6 0 0 1 0 12' fill='%1'/>").arg(strokeHex);
            break;
        case SymbolicIconId::DisplayMonitor:
            paths = QStringLiteral(
                "<rect x='3' y='4' width='18' height='12' rx='2'/><path d='M8 20h8M12 16v4'/>");
            break;
    }

    return QStringLiteral(
               "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24' "
               "fill='none' stroke='%1' stroke-width='1.9' stroke-linecap='round' stroke-linejoin='round'>%2</svg>")
        .arg(strokeHex, paths);
}

}  // namespace

QPixmap renderSymbolic(SymbolicIconId id, const QColor& tintColor, int logicalSizePx) {
    const qreal dpr = qGuiApp ? qGuiApp->devicePixelRatio() : 1.0;
    const int px = static_cast<int>(logicalSizePx * dpr);

    QPixmap pm(px, px);
    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);

    const QString xml = svgBody(id, tintColor.name());
    QSvgRenderer renderer(xml.toUtf8());
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    renderer.render(&p, QRectF(0.0, 0.0, static_cast<qreal>(logicalSizePx), static_cast<qreal>(logicalSizePx)));
    return pm;
}

QIcon symbolicIcon(SymbolicIconId id, const QColor& tintColor, int logicalSizePx) {
    return QIcon(renderSymbolic(id, tintColor, logicalSizePx));
}

}  // namespace giri::glass::icons
