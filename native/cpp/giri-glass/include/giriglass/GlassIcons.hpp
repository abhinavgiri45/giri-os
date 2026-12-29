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
    DisplayMonitor = 6,
    LockPadlock = 7,
    SwitchAccount = 8,
    LogOutDoor = 9,
    RestartArrow = 10,
    PowerOff = 11,
    BellAlert = 12,
    BellUnread = 13,
    NetworkWifiMid = 14,
    NetworkWifiLow = 15,
    NetworkEthernet = 16,
    NetworkOffline = 17,
    AudioMuted = 18,
    ControlSliders = 19,
    SearchGlass = 20,
    LauncherGrid = 21,
    AirplaneMode = 22
};

namespace icons {

QPixmap renderSymbolic(SymbolicIconId id, const QColor& tintColor, int logicalSizePx = 20);
QIcon symbolicIcon(SymbolicIconId id, const QColor& tintColor, int logicalSizePx = 20);

}  // namespace icons

}  // namespace giri::glass
