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
        case SymbolicIconId::LockPadlock:
            paths = QStringLiteral(
                "<rect x='5' y='11' width='14' height='10' rx='2'/>"
                "<path d='M8 11V8a4 4 0 0 1 8 0v3'/>"
                "<circle cx='12' cy='16' r='1.1' fill='%1' stroke='none'/>").arg(strokeHex);
            break;
        case SymbolicIconId::SwitchAccount:
            paths = QStringLiteral(
                "<circle cx='9' cy='8' r='3.2'/><path d='M3.5 18.5a5.5 5.5 0 0 1 11 0'/>"
                "<path d='M16 9l3 3-3 3M19 12h-5'/>");
            break;
        case SymbolicIconId::LogOutDoor:
            paths = QStringLiteral(
                "<path d='M9 21H5a2 2 0 0 1-2-2V5a2 2 0 0 1 2-2h4'/>"
                "<path d='M16 17l5-5-5-5M21 12H9'/>");
            break;
        case SymbolicIconId::RestartArrow:
            paths = QStringLiteral(
                "<path d='M3 12a9 9 0 1 0 3-6.7L3 8'/>"
                "<path d='M3 3v5h5'/>");
            break;
        case SymbolicIconId::PowerOff:
            paths = QStringLiteral(
                "<path d='M12 3v9'/>"
                "<path d='M6.3 6.3a8 8 0 1 0 11.4 0'/>");
            break;
        case SymbolicIconId::BellAlert:
            paths = QStringLiteral(
                "<path d='M6 8a6 6 0 0 1 12 0c0 7 3 9 3 9H3s3-2 3-9'/>"
                "<path d='M10.3 21a1.94 1.94 0 0 0 3.4 0'/>");
            break;
        case SymbolicIconId::BellUnread:
            paths = QStringLiteral(
                "<path d='M6 8a6 6 0 0 1 12 0c0 7 3 9 3 9H3s3-2 3-9'/>"
                "<path d='M10.3 21a1.94 1.94 0 0 0 3.4 0'/>"
                "<circle cx='18.5' cy='5.5' r='3.5' fill='#00D2FF' stroke='none'/>");
            break;
        case SymbolicIconId::NetworkWifiMid:
            paths = QStringLiteral(
                "<path d='M5 12.5a10 10 0 0 1 14 0' stroke-opacity='0.3'/>"
                "<path d='M8.5 16a5.5 5.5 0 0 1 7 0'/>"
                "<circle cx='12' cy='19' r='1.3' fill='%1'/>").arg(strokeHex);
            break;
        case SymbolicIconId::NetworkWifiLow:
            paths = QStringLiteral(
                "<path d='M5 12.5a10 10 0 0 1 14 0' stroke-opacity='0.28'/>"
                "<path d='M8.5 16a5.5 5.5 0 0 1 7 0' stroke-opacity='0.28'/>"
                "<circle cx='12' cy='19' r='1.5' fill='%1'/>").arg(strokeHex);
            break;
        case SymbolicIconId::NetworkEthernet:
            paths = QStringLiteral(
                "<rect x='4' y='5' width='16' height='12' rx='2'/>"
                "<path d='M8 9v3M12 9v3M16 9v3M9 17v3h6v-3'/>");
            break;
        case SymbolicIconId::NetworkOffline:
            paths = QStringLiteral(
                "<path d='M5 12.5a10 10 0 0 1 14 0' stroke-opacity='0.35'/>"
                "<path d='M8.5 16a5.5 5.5 0 0 1 7 0' stroke-opacity='0.35'/>"
                "<path d='M4 4l16 16' stroke='#F87171'/>");
            break;
        case SymbolicIconId::AudioMuted:
            paths = QStringLiteral(
                "<polygon points='4,9 8,9 13,5 13,19 8,15 4,15'/>"
                "<path d='M16.5 9.5l5 5M21.5 9.5l-5 5' stroke='#F87171'/>");
            break;
        case SymbolicIconId::ControlSliders:
            paths = QStringLiteral(
                "<path d='M4 7h10M18 7h2M4 12h4M12 12h8M4 17h12M20 17h0'/>"
                "<circle cx='16' cy='7' r='2' fill='#38BDF8' stroke='%1'/>"
                "<circle cx='10' cy='12' r='2' fill='#38BDF8' stroke='%1'/>"
                "<circle cx='18' cy='17' r='2' fill='#38BDF8' stroke='%1'/>").arg(strokeHex);
            break;
        case SymbolicIconId::SearchGlass:
            paths = QStringLiteral(
                "<circle cx='11' cy='11' r='6.5'/><path d='M20 20l-4.2-4.2'/>");
            break;
        case SymbolicIconId::LauncherGrid:
            paths = QStringLiteral(
                "<rect x='4' y='4' width='6.5' height='6.5' rx='1.6'/>"
                "<rect x='13.5' y='4' width='6.5' height='6.5' rx='1.6'/>"
                "<rect x='4' y='13.5' width='6.5' height='6.5' rx='1.6'/>"
                "<rect x='13.5' y='13.5' width='6.5' height='6.5' rx='1.6'/>");
            break;
        case SymbolicIconId::AirplaneMode:
            paths = QStringLiteral(
                "<path d='M21 16v-2l-8-5V3.5a1.5 1.5 0 0 0-3 0V9l-8 5v2l8-2.5V19l-2 1.5V22l3.5-1 3.5 1v-1.5L13 19v-5.5l8 2.5z'/>");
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
