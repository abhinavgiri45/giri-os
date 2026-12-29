#include "girishell/DockModel.hpp"
#include "girishell/LockLayout.hpp"
#include "girishell/OverlayCoordinator.hpp"
#include "girishell/PersonalizationConfig.hpp"

#include <algorithm>
#include <cctype>
#include <utility>

namespace giri::shell {

namespace {

std::string toLowerAscii(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return s;
}

bool windowMatchesMatchers(const giri_sys_window_info_t& win, const std::vector<std::string>& matchers) {
    std::string hay = toLowerAscii(std::string(win.title) + " " + win.wm_class + " " + win.wm_instance);
    for (const auto& m : matchers) {
        if (!m.empty() && hay.find(toLowerAscii(m)) != std::string::npos) {
            return true;
        }
    }
    return false;
}

}  // namespace

// =============================================================================
// OverlayCoordinator
// =============================================================================
void OverlayCoordinator::subscribe(Listener listener) {
    if (listener) {
        m_listeners.push_back(std::move(listener));
    }
}

bool OverlayCoordinator::transition(OverlayState target) {
    if (target == m_state) {
        return false;
    }
    const OverlayState prev = m_state;
    m_state = target;
    ++m_generation;
    const std::uint64_t gen = m_generation;
    for (const auto& cb : m_listeners) {
        cb(prev, target, gen);
    }
    return true;
}

bool OverlayCoordinator::closeAll() {
    return transition(OverlayState::Idle);
}

const char* OverlayCoordinator::dockRimRole() const noexcept {
    switch (m_state) {
        case OverlayState::Launcher:
            return "accent_cyan";
        case OverlayState::QuickSettings:
            return "accent_blue";
        case OverlayState::Notifications:
            return "accent_cyan";
        case OverlayState::Network:
            return "accent_cyan";
        case OverlayState::Session:
            return "divider";
        case OverlayState::Idle:
        default:
            return "dock_border";
    }
}

// =============================================================================
// DockModel
// =============================================================================
DockModel::DockModel() {
    restoreDefaults();
}

std::vector<DockPinEntry> DockModel::defaultEntries() {
    return {
        {"giri-files", "Giri Files", "files.png", {"thunar", "pcmanfm", "nautilus", "files", "giri-files-native"}, true, true},
        {"brave-browser", "Brave Browser", "brave-browser", {"brave-browser", "brave"}, true, true},
        {"giri-terminal", "Terminal", "terminal.png", {"kitty", "xterm", "xfce4-terminal", "gnome-terminal", "terminal"}, true, true},
        {"giri-editor", "Text Editor", "editor.png", {"mousepad", "gedit", "featherpad"}, true, true},
        {"giri-images", "Images", "images.png", {"viewnior", "eog"}, true, true},
        {"giri-monitor", "Monitor", "monitor.png", {"htop", "xfce4-taskmanager", "gnome-system-monitor"}, true, true},
        {"giri-control", "Giri Settings", "settings.png", {"giri settings", "giri control", "control center", "giri-control-native"}, true, true},
    };
}

EwmhStrutSpec DockModel::computeStrutPartial(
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
) noexcept {
    EwmhStrutSpec out{};
    if (autoHidden || rootW <= 0 || rootH <= 0 || monW <= 0 || monH <= 0 || panelHeight <= 0) {
        return out;
    }
    const int safeMonX = std::clamp(monX, 0, rootW - 1);
    const int safeMonY = std::clamp(monY, 0, rootH - 1);
    const int safeEndX = std::clamp(monX + monW - 1, safeMonX, rootW - 1);
    const int safeMargin = std::max(0, edgeMargin);
    const int maxReserve = std::max(1, monH / 3);
    const int panelReserve = std::min(panelHeight + safeMargin, maxReserve);

    out.active = true;
    if (topEdge) {
        // Reserve from root top (y=0) through the bottom edge of the Topbar on this monitor.
        const auto topVal = static_cast<std::uint32_t>(std::clamp(safeMonY + panelReserve, 0, rootH - 1));
        out.strut = {0U, 0U, topVal, 0U};
        out.partial = {
            0U, 0U, topVal, 0U,
            0U, 0U, 0U, 0U,
            static_cast<std::uint32_t>(safeMonX), static_cast<std::uint32_t>(safeEndX),
            0U, 0U
        };
    } else {
        // Reserve from root bottom (y=rootH) upward through the top edge of the Dock on this monitor.
        const int monBottomOffset = std::max(0, rootH - (safeMonY + monH));
        const auto bottomVal = static_cast<std::uint32_t>(std::clamp(monBottomOffset + panelReserve, 0, rootH - 1));
        out.strut = {0U, 0U, 0U, bottomVal};
        out.partial = {
            0U, 0U, 0U, bottomVal,
            0U, 0U, 0U, 0U,
            0U, 0U,
            static_cast<std::uint32_t>(safeMonX), static_cast<std::uint32_t>(safeEndX)
        };
    }
    return out;
}

std::optional<DockPinEntry> DockModel::defaultEntryForId(const std::string& appId) {
    const std::string id = normalizeAppId(appId);
    for (const auto& entry : defaultEntries()) {
        if (entry.appId == id) {
            return entry;
        }
    }
    return std::nullopt;
}

void DockModel::restoreDefaults() {
    m_pins = defaultEntries();
}

std::string DockModel::normalizeAppId(const std::string& rawId) {
    std::string s = rawId;
    const auto slash = s.find_last_of("/\\");
    if (slash != std::string::npos) {
        s = s.substr(slash + 1);
    }
    std::string low = toLowerAscii(s);
    if (low.size() > 8 && low.substr(low.size() - 8) == ".desktop") {
        low.resize(low.size() - 8);
    }
    std::string out;
    out.reserve(low.size());
    for (unsigned char c : low) {
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
            c == '.' || c == '_' || c == ':' || c == '@' || c == '+' || c == '-') {
            out.push_back(static_cast<char>(c));
        } else if (!out.empty() && out.back() != '-') {
            out.push_back('-');
        }
    }
    while (!out.empty() && out.back() == '-') {
        out.pop_back();
    }
    return out;
}

bool DockModel::pinApp(const DockPinEntry& entry) {
    const std::string id = normalizeAppId(entry.appId.empty() ? entry.name : entry.appId);
    if (id.empty() || isPinned(id)) {
        return false;
    }
    DockPinEntry copy = entry;
    copy.appId = id;
    copy.pinned = true;
    if (copy.matchers.empty()) {
        copy.matchers.push_back(toLowerAscii(copy.name.empty() ? id : copy.name));
    }
    m_pins.push_back(std::move(copy));
    return true;
}

bool DockModel::unpinApp(const std::string& appId) {
    const std::string id = normalizeAppId(appId);
    const auto before = m_pins.size();
    m_pins.erase(std::remove_if(m_pins.begin(), m_pins.end(), [&](const DockPinEntry& p) {
        return p.appId == id || toLowerAscii(p.name) == toLowerAscii(appId);
    }), m_pins.end());
    return m_pins.size() != before;
}

bool DockModel::movePinBy(const std::string& appId, int delta) {
    if (delta == 0 || m_pins.size() < 2U) {
        return false;
    }
    const std::string id = normalizeAppId(appId);
    auto it = std::find_if(m_pins.begin(), m_pins.end(), [&](const DockPinEntry& p) {
        return p.appId == id;
    });
    if (it == m_pins.end()) {
        return false;
    }
    const std::ptrdiff_t cur = std::distance(m_pins.begin(), it);
    const std::ptrdiff_t maxIdx = static_cast<std::ptrdiff_t>(m_pins.size() - 1U);
    const std::ptrdiff_t target = std::clamp<std::ptrdiff_t>(cur + delta, 0, maxIdx);
    if (target == cur) {
        return false;
    }
    DockPinEntry moved = std::move(m_pins[static_cast<std::size_t>(cur)]);
    m_pins.erase(m_pins.begin() + cur);
    m_pins.insert(m_pins.begin() + target, std::move(moved));
    return true;
}

bool DockModel::reorderPin(const std::string& fromAppId, const std::string& toAppId) {
    const std::string fromId = normalizeAppId(fromAppId);
    const std::string toId = normalizeAppId(toAppId);
    if (fromId.empty() || toId.empty() || fromId == toId) {
        return false;
    }
    auto fromIt = std::find_if(m_pins.begin(), m_pins.end(), [&](const DockPinEntry& p) {
        return p.appId == fromId;
    });
    auto toIt = std::find_if(m_pins.begin(), m_pins.end(), [&](const DockPinEntry& p) {
        return p.appId == toId;
    });
    if (fromIt == m_pins.end() || toIt == m_pins.end()) {
        return false;
    }
    const std::ptrdiff_t fromIdx = std::distance(m_pins.begin(), fromIt);
    const std::ptrdiff_t toIdx = std::distance(m_pins.begin(), toIt);
    DockPinEntry moved = std::move(m_pins[static_cast<std::size_t>(fromIdx)]);
    m_pins.erase(m_pins.begin() + fromIdx);
    m_pins.insert(m_pins.begin() + toIdx, std::move(moved));
    return true;
}

bool DockModel::setPinAvailable(const std::string& appId, bool available) {
    const std::string id = normalizeAppId(appId);
    for (auto& p : m_pins) {
        if (p.appId == id) {
            if (p.available == available) {
                return false;
            }
            p.available = available;
            return true;
        }
    }
    return false;
}

bool DockModel::isPinned(const std::string& appId) const {
    const std::string id = normalizeAppId(appId);
    const std::string low = toLowerAscii(appId);
    return std::any_of(m_pins.begin(), m_pins.end(), [&](const DockPinEntry& p) {
        return p.appId == id || toLowerAscii(p.name) == low;
    });
}

std::vector<DockSlotSnapshot> DockModel::computeSlots(const std::vector<giri_sys_window_info_t>& windows) const {
    std::vector<DockSlotSnapshot> result;
    result.reserve(m_pins.size() + windows.size());
    std::vector<bool> matched(windows.size(), false);

    for (const auto& pin : m_pins) {
        std::vector<giri_sys_window_info_t> hits;
        for (std::size_t i = 0; i < windows.size(); ++i) {
            if (windowMatchesMatchers(windows[i], pin.matchers)) {
                hits.push_back(windows[i]);
                matched[i] = true;
            }
        }
        DockSlotSnapshot slot;
        slot.appId = pin.appId;
        slot.name = pin.name;
        slot.iconFile = pin.iconFile;
        slot.pinned = true;
        slot.available = pin.available;
        slot.state = hits.empty() ? GIRI_WIN_CLOSED : giri_sys_classify_app_state(hits.data(), hits.size());
        slot.windowCount = hits.size();
        slot.primaryWid = hits.empty() ? 0ULL : hits.front().wid;
        slot.wids.reserve(hits.size());
        for (const auto& h : hits) {
            slot.wids.push_back(h.wid);
        }
        result.push_back(std::move(slot));
    }

    // Dynamic unpinned running windows (disappear when closed)
    std::vector<std::string> seenUnpinned;
    for (std::size_t i = 0; i < windows.size(); ++i) {
        if (matched[i]) {
            continue;
        }
        const std::string cls = windows[i].wm_class[0] != '\0' ? windows[i].wm_class :
                                (windows[i].wm_instance[0] != '\0' ? windows[i].wm_instance : windows[i].title);
        const std::string aid = normalizeAppId(cls);
        if (aid.empty() || std::find(seenUnpinned.begin(), seenUnpinned.end(), aid) != seenUnpinned.end()) {
            continue;
        }
        seenUnpinned.push_back(aid);
        std::vector<giri_sys_window_info_t> hits;
        for (std::size_t j = 0; j < windows.size(); ++j) {
            if (!matched[j] && windowMatchesMatchers(windows[j], {cls})) {
                hits.push_back(windows[j]);
                matched[j] = true;
            }
        }
        DockSlotSnapshot slot;
        slot.appId = aid;
        slot.name = cls;
        slot.pinned = false;
        slot.available = true;
        slot.state = giri_sys_classify_app_state(hits.data(), hits.size());
        slot.windowCount = hits.size();
        slot.primaryWid = hits.empty() ? 0ULL : hits.front().wid;
        slot.wids.reserve(hits.size());
        for (const auto& h : hits) {
            slot.wids.push_back(h.wid);
        }
        result.push_back(std::move(slot));
    }

    return result;
}

DockClickDecision DockModel::decideClick(
    const std::string& appId,
    const std::vector<giri_sys_window_info_t>& windows
) const {
    const std::string id = normalizeAppId(appId);
    const DockPinEntry* pinPtr = nullptr;
    for (const auto& p : m_pins) {
        if (p.appId == id || toLowerAscii(p.name) == toLowerAscii(appId)) {
            pinPtr = &p;
            break;
        }
    }

    std::vector<giri_sys_window_info_t> hits;
    const std::vector<std::string> fallbackMatchers = {toLowerAscii(appId)};
    const auto& matchers = pinPtr ? pinPtr->matchers : fallbackMatchers;
    for (const auto& w : windows) {
        if (windowMatchesMatchers(w, matchers)) {
            hits.push_back(w);
        }
    }

    if (hits.empty()) {
        if (pinPtr && !pinPtr->available) {
            return {DockClickAction::Unavailable, 0ULL};
        }
        return {DockClickAction::Launch, 0ULL};
    }

    const giri_sys_window_state_t st = giri_sys_classify_app_state(hits.data(), hits.size());
    if (st == GIRI_WIN_MINIMIZED) {
        return {DockClickAction::Restore, hits.front().wid};
    }
    if (st == GIRI_WIN_RUNNING) {
        for (const auto& h : hits) {
            if (!h.minimized) {
                return {DockClickAction::Activate, h.wid};
            }
        }
        return {DockClickAction::Activate, hits.front().wid};
    }
    // GIRI_WIN_ACTIVE
    std::size_t activeIdx = 0;
    for (std::size_t i = 0; i < hits.size(); ++i) {
        if (!hits[i].minimized && hits[i].active) {
            activeIdx = i;
            break;
        }
    }
    if (hits.size() == 1) {
        return {DockClickAction::Minimize, hits[activeIdx].wid};
    }
    const std::size_t nextIdx = (activeIdx + 1) % hits.size();
    return {DockClickAction::CycleNext, hits[nextIdx].wid};
}

// =============================================================================
// PersonalizationConfig
// =============================================================================
bool PersonalizationConfig::isValidHexColor(const std::string& hex) {
    if (hex.size() != 7 || hex[0] != '#') {
        return false;
    }
    for (std::size_t i = 1; i < 7; ++i) {
        if (!std::isxdigit(static_cast<unsigned char>(hex[i]))) {
            return false;
        }
    }
    return true;
}

void PersonalizationConfig::validate() {
    if (!isValidHexColor(m_appearance.accentHex)) {
        m_appearance.accentHex = "#00d2ff";
    } else {
        m_appearance.accentHex = toLowerAscii(m_appearance.accentHex);
    }
    m_appearance.transparencyIntensity = std::clamp(m_appearance.transparencyIntensity, 0, 100);
    m_appearance.blurIntensity = std::clamp(m_appearance.blurIntensity, 0, 100);
    if (m_appearance.surfaceStyle == SurfaceStyle::Solid) {
        m_appearance.transparencyIntensity = 0;
        m_appearance.blurIntensity = 0;
    }
    m_desktop.dockIconSize = std::clamp(m_desktop.dockIconSize, 22, 34);
    m_desktop.workspaceCount = std::clamp(m_desktop.workspaceCount, 1, 4);
    if (m_desktop.lockTimeoutSeconds != 0) {
        m_desktop.lockTimeoutSeconds = std::clamp(m_desktop.lockTimeoutSeconds, 30, 7200);
    }
}

void PersonalizationConfig::beginPreview() {
    if (!m_snapshot.has_value()) {
        m_snapshot = std::make_pair(m_appearance, m_desktop);
    }
}

bool PersonalizationConfig::revertPreview() {
    if (!m_snapshot.has_value()) {
        return false;
    }
    m_appearance = m_snapshot->first;
    m_desktop = m_snapshot->second;
    m_snapshot.reset();
    return true;
}

void PersonalizationConfig::commitPreview() {
    validate();
    m_snapshot.reset();
}

void PersonalizationConfig::restoreDefaults() {
    m_appearance = AppearanceConfig{};
    m_desktop = DesktopConfig{};
    m_snapshot.reset();
}

void PersonalizationConfig::applyLowPowerPreset() {
    m_appearance.surfaceStyle = SurfaceStyle::Balanced;
    m_appearance.transparencyIntensity = 20;
    m_appearance.blurIntensity = 0;
    m_appearance.reducedMotion = true;
    m_desktop.dockSize = DockSize::Compact;
    m_desktop.dockIconSize = 24;
    m_desktop.dockAutoHide = false;
    validate();
    m_snapshot.reset();
}

// =============================================================================
// LockLayout
// =============================================================================
LockScreenGeometry computeLockLayout(int width, int height) noexcept {
    LockScreenGeometry g{};
    g.width = std::max(640, width);
    g.height = std::max(480, height);
    g.cx = g.width / 2;
    g.cy = g.height / 2;
    g.compact = g.height < 700;

    const int cardW = g.compact ? std::min(344, g.width - 64) : std::min(408, std::max(316, static_cast<int>(g.width * 0.28)));
    const int cardH = g.compact ? 212 : 256;
    g.cardX0 = g.cx - cardW / 2;
    g.cardX1 = g.cx + cardW / 2;
    g.cardY0 = std::max(g.compact ? 142 : 168, g.cy - cardH / 2 + (g.compact ? 28 : 36));
    g.cardY1 = std::min(g.height - 46, g.cardY0 + cardH);
    g.cardRadius = g.compact ? 18 : 22;

    g.clockSize = g.height >= 900 ? 78 : (g.height >= 700 ? 58 : 44);
    g.dateSize = g.height >= 900 ? 18 : (g.height >= 700 ? 15 : 12);
    const int clockGap = g.height >= 900 ? 138 : (g.height >= 700 ? 108 : 86);
    g.clockY = std::max(g.compact ? 32 : 36, g.cardY0 - clockGap);
    g.dateY = g.clockY + g.clockSize + (g.compact ? 8 : 12);

    g.badgeSize = g.compact ? 44 : 56;
    g.badgeY0 = g.cardY0 + (g.compact ? 24 : 32);
    g.badgeRadius = g.compact ? 12 : 14;
    g.nameY = g.badgeY0 + g.badgeSize + (g.compact ? 12 : 16);
    g.handleY = g.nameY + (g.compact ? 19 : 24);

    const int promptH = g.compact ? 34 : 40;
    const int promptPadX = g.compact ? 24 : 32;
    g.promptX0 = g.cardX0 + promptPadX;
    g.promptX1 = g.cardX1 - promptPadX;
    g.promptY0 = g.handleY + (g.compact ? 28 : 34);
    g.promptY1 = g.promptY0 + promptH;
    g.securityCaptionY = g.cardY1 - (g.compact ? 20 : 26);
    return g;
}

double easeOutCubic(double t) noexcept {
    const double clamped = std::clamp(t, 0.0, 1.0);
    const double inv = 1.0 - clamped;
    return 1.0 - inv * inv * inv;
}

double computeSlideOffset(int frameIndex, int totalFrames, double startVal, double endVal, bool reducedMotion) noexcept {
    if (reducedMotion || totalFrames <= 1 || frameIndex >= totalFrames) {
        return endVal;
    }
    const double p = easeOutCubic(static_cast<double>(frameIndex) / static_cast<double>(totalFrames));
    return startVal + (endVal - startVal) * p;
}

}  // namespace giri::shell
