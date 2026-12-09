#pragma once

#include <QColor>
#include <QIcon>
#include <QPixmap>

namespace giri::glass {

enum class SymbolicIconId {
    GlassLayers = 0,
    HardwareCpu = 1,
    NetworkWifi = 2,
    AudioVolume = 3,
    BatteryPower = 4,
    ThemeContrast = 5,
    DisplayMonitor = 6
};

namespace icons {

QPixmap renderSymbolic(SymbolicIconId id, const QColor& tintColor, int logicalSizePx = 20);
QIcon symbolicIcon(SymbolicIconId id, const QColor& tintColor, int logicalSizePx = 20);

}  // namespace icons

}  // namespace giri::glass
