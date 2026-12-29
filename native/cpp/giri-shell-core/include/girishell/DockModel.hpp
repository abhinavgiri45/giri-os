#ifndef GIRISHELL_DOCK_MODEL_HPP
#define GIRISHELL_DOCK_MODEL_HPP

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

extern "C" {
#include "girisys/girisys.h"
}

namespace giri::shell {

enum class DockClickAction {
    Launch = 0,
    Activate = 1,
    Restore = 2,
    Minimize = 3,
    CycleNext = 4,
    Unavailable = 5
};

struct DockPinEntry {
    std::string appId;
    std::string name;
    std::string iconFile;
    std::vector<std::string> matchers;
    bool pinned{true};
    bool available{true};
};

struct DockSlotSnapshot {
    std::string appId;
    std::string name;
    std::string iconFile;
    bool pinned{true};
    bool available{true};
    giri_sys_window_state_t state{GIRI_WIN_CLOSED};
    std::size_t windowCount{0};
    std::uint64_t primaryWid{0};
    std::vector<std::uint64_t> wids;
};

struct DockClickDecision {
    DockClickAction action{DockClickAction::Launch};
    std::uint64_t targetWid{0};
};

// Pure EWMH _NET_WM_STRUT (4 cardinals) and _NET_WM_STRUT_PARTIAL (12 cardinals)
// reservation descriptor so maximized windows never overlap Topbar or Dock.
struct EwmhStrutSpec {
    std::array<std::uint32_t, 4> strut{};
    std::array<std::uint32_t, 12> partial{};
    bool active{false};
};

class DockModel {
public:
    DockModel();

    void restoreDefaults();
    bool pinApp(const DockPinEntry& entry);
    bool unpinApp(const std::string& appId);
    bool movePinBy(const std::string& appId, int delta);
    bool reorderPin(const std::string& fromAppId, const std::string& toAppId);
    bool setPinAvailable(const std::string& appId, bool available);
    void clearPins() noexcept { m_pins.clear(); }
    bool isPinned(const std::string& appId) const;
    const std::vector<DockPinEntry>& pins() const noexcept { return m_pins; }

    std::vector<DockSlotSnapshot> computeSlots(const std::vector<giri_sys_window_info_t>& windows) const;
    DockClickDecision decideClick(
        const std::string& appId,
        const std::vector<giri_sys_window_info_t>& windows
    ) const;

    static std::string normalizeAppId(const std::string& rawId);
    static std::vector<DockPinEntry> defaultEntries();
    static std::optional<DockPinEntry> defaultEntryForId(const std::string& appId);
    static EwmhStrutSpec computeStrutPartial(
        int rootW,
        int rootH,
        int monX,
        int monY,
        int monW,
        int monH,
        int panelHeight,
        int edgeMargin,
        bool topEdge,
        bool autoHidden
    ) noexcept;

private:
    std::vector<DockPinEntry> m_pins;
};

}  // namespace giri::shell

#endif  // GIRISHELL_DOCK_MODEL_HPP
