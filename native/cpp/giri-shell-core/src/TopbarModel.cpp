#include "girishell/TopbarModel.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "girishell/ConfigStore.hpp"

namespace fs = std::filesystem;

namespace giri::shell {

namespace {

std::string jsonEsc(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 4);
    for (char c : s) {
        if (c == '\\') {
            out += "\\\\";
        } else if (c == '"') {
            out += "\\\"";
        } else if (c == '\n') {
            out += "\\n";
        } else if (c == '\r') {
            out += "\\r";
        } else if (c == '\t') {
            out += "\\t";
        } else {
            out.push_back(c);
        }
    }
    return out;
}

std::string toLowerAscii(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return s;
}

std::string extractString(const std::string& json, const std::string& key, const std::string& fallback) {
    const std::string needle = "\"" + key + "\"";
    auto pos = json.find(needle);
    if (pos == std::string::npos) {
        return fallback;
    }
    pos = json.find(':', pos + needle.size());
    if (pos == std::string::npos) {
        return fallback;
    }
    pos = json.find('"', pos + 1);
    if (pos == std::string::npos) {
        return fallback;
    }
    ++pos;
    std::string val;
    while (pos < json.size()) {
        const char c = json[pos++];
        if (c == '\\' && pos < json.size()) {
            const char esc = json[pos++];
            if (esc == 'n') {
                val.push_back('\n');
            } else if (esc == 'r') {
                val.push_back('\r');
            } else if (esc == 't') {
                val.push_back('\t');
            } else {
                val.push_back(esc);
            }
            continue;
        }
        if (c == '"') {
            return val;
        }
        val.push_back(c);
    }
    return fallback;
}

bool extractBool(const std::string& json, const std::string& key, bool fallback) {
    const std::string needle = "\"" + key + "\"";
    auto pos = json.find(needle);
    if (pos == std::string::npos) {
        return fallback;
    }
    pos = json.find(':', pos + needle.size());
    if (pos == std::string::npos) {
        return fallback;
    }
    ++pos;
    while (pos < json.size() && std::isspace(static_cast<unsigned char>(json[pos]))) {
        ++pos;
    }
    if (json.compare(pos, 4, "true") == 0) {
        return true;
    }
    if (json.compare(pos, 5, "false") == 0) {
        return false;
    }
    return fallback;
}

std::vector<TopbarPinEntry> defaultPins() {
    return {
        {"giri-files", "Files", "app", false, true},
        {"giri-terminal", "Terminal", "app", false, true},
    };
}

}  // namespace

TopbarModel::TopbarModel() : m_pins(defaultPins()) {}

TopbarZoneLayout TopbarModel::computeThreeZoneGeometry(
    int screenW,
    int leftReqW,
    int centerReqW,
    int rightReqW,
    int marginPx,
    int gapPx
) {
    TopbarZoneLayout out{};
    const int safeW = std::max(0, screenW);
    const int safeMargin = std::max(0, std::min(marginPx, safeW / 8));
    const int safeGap = std::max(0, gapPx);
    const int safeLeft = std::max(0, leftReqW);
    const int safeCenter = std::max(0, std::min(centerReqW, std::max(0, safeW - 2 * safeMargin)));
    const int safeRight = std::max(0, rightReqW);

    // Exact mathematical horizontal centering independent of left/right content width.
    const int centerX = (safeW - safeCenter) / 2;
    out.center.x = centerX;
    out.center.width = safeCenter;

    const int leftAvail = std::max(0, centerX - safeMargin - safeGap);
    const int rightStartMin = std::min(safeW - safeMargin, centerX + safeCenter + safeGap);
    const int rightAvail = std::max(0, (safeW - safeMargin) - rightStartMin);

    out.left.x = safeMargin;
    out.left.width = std::min(safeLeft, leftAvail);
    out.leftClipped = (safeLeft > leftAvail);

    const int actualRightW = std::min(safeRight, rightAvail);
    out.right.width = actualRightW;
    out.right.x = std::max(rightStartMin, (safeW - safeMargin) - actualRightW);
    out.rightClipped = (safeRight > rightAvail);
    return out;
}

bool TopbarModel::isValidPinId(const std::string& id) {
    if (id.empty() || id.size() > 64U) {
        return false;
    }
    for (unsigned char c : id) {
        if (!(std::isalnum(c) || c == '.' || c == '_' || c == '-')) {
            return false;
        }
    }
    return true;
}

bool TopbarModel::isValidTimezoneId(const std::string& tz) {
    if (tz.empty()) {
        return true;  // Empty means system local timezone.
    }
    if (tz.size() > 64U || tz.find("..") != std::string::npos || tz.front() == '/') {
        return false;
    }
    for (unsigned char c : tz) {
        if (!(std::isalnum(c) || c == '/' || c == '_' || c == '-' || c == '+' || c == ':')) {
            return false;
        }
    }
    return true;
}

std::vector<std::string> TopbarModel::supportedDateFormats() {
    return {
        "ddd MMM d",
        "ddd, d MMM",
        "yyyy-MM-dd",
        "MM/dd/yyyy",
        "dd/MM/yyyy",
        "MMMM d",
    };
}

std::string TopbarModel::sanitizeDateFormat(const std::string& fmt) {
    const auto allowed = supportedDateFormats();
    for (const auto& candidate : allowed) {
        if (candidate == fmt) {
            return candidate;
        }
    }
    return "ddd MMM d";
}

bool TopbarModel::isForbiddenModeLabel(const std::string& label) {
    const std::string low = toLowerAscii(label);
    return low == "core" || low == "dev" || low == "game" || low == "media" ||
           low == "modern" || low == "standard" ||
           low == "1 core" || low == "2 dev" || low == "3 game" || low == "4 media";
}

bool TopbarModel::isLeapYear(int year) noexcept {
    return (year % 4 == 0 && year % 100 != 0) || (year % 400 == 0);
}

int TopbarModel::daysInMonth(int year, int month) noexcept {
    static constexpr int kDays[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (month < 1 || month > 12) {
        return 30;
    }
    if (month == 2 && isLeapYear(year)) {
        return 29;
    }
    return kDays[month - 1];
}

int TopbarModel::dayOfWeek(int year, int month, int day) noexcept {
    // Sakamoto's algorithm: returns 0=Sunday .. 6=Saturday.
    static constexpr int kOffset[12] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
    int y = year;
    if (month < 3) {
        --y;
    }
    const int w = (y + y / 4 - y / 100 + y / 400 + kOffset[std::clamp(month, 1, 12) - 1] + day) % 7;
    return w < 0 ? w + 7 : w;
}

ClockSnapshot TopbarModel::advanceClockSeconds(const ClockSnapshot& snap, std::int64_t deltaSeconds) noexcept {
    ClockSnapshot out = snap;
    out.month = std::clamp(out.month, 1, 12);
    out.day = std::clamp(out.day, 1, daysInMonth(out.year, out.month));
    out.hour = std::clamp(out.hour, 0, 23);
    out.minute = std::clamp(out.minute, 0, 59);
    out.second = std::clamp(out.second, 0, 59);

    std::int64_t secOfDay = static_cast<std::int64_t>(out.hour) * 3600 +
                            static_cast<std::int64_t>(out.minute) * 60 +
                            static_cast<std::int64_t>(out.second) + deltaSeconds;
    std::int64_t dayDelta = 0;
    while (secOfDay >= 86400) {
        secOfDay -= 86400;
        ++dayDelta;
    }
    while (secOfDay < 0) {
        secOfDay += 86400;
        --dayDelta;
    }
    out.hour = static_cast<int>(secOfDay / 3600);
    out.minute = static_cast<int>((secOfDay % 3600) / 60);
    out.second = static_cast<int>(secOfDay % 60);

    while (dayDelta > 0) {
        ++out.day;
        if (out.day > daysInMonth(out.year, out.month)) {
            out.day = 1;
            ++out.month;
            if (out.month > 12) {
                out.month = 1;
                ++out.year;
            }
        }
        --dayDelta;
    }
    while (dayDelta < 0) {
        --out.day;
        if (out.day < 1) {
            --out.month;
            if (out.month < 1) {
                out.month = 12;
                --out.year;
            }
            out.day = daysInMonth(out.year, out.month);
        }
        ++dayDelta;
    }
    return out;
}

std::string TopbarModel::formatDate(const ClockSnapshot& snap, const std::string& dateFormat) {
    static constexpr const char* kShortDay[7] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
    static constexpr const char* kShortMon[12] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                                  "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    static constexpr const char* kLongMon[12] = {"January", "February", "March", "April", "May", "June",
                                                 "July", "August", "September", "October", "November", "December"};
    const int mon = std::clamp(snap.month, 1, 12);
    const int day = std::clamp(snap.day, 1, daysInMonth(snap.year, mon));
    const int dow = dayOfWeek(snap.year, mon, day);
    const std::string fmt = sanitizeDateFormat(dateFormat);

    auto pad2 = [](int v) -> std::string {
        char buf[16];
        std::snprintf(buf, sizeof(buf), "%02d", std::clamp(v, 0, 99));
        return std::string(buf);
    };
    auto pad4 = [](int v) -> std::string {
        char buf[16];
        std::snprintf(buf, sizeof(buf), "%04d", std::clamp(v, 0, 9999));
        return std::string(buf);
    };

    if (fmt == "ddd, d MMM") {
        return std::string(kShortDay[dow]) + ", " + std::to_string(day) + " " + kShortMon[mon - 1];
    }
    if (fmt == "yyyy-MM-dd") {
        return pad4(snap.year) + "-" + pad2(mon) + "-" + pad2(day);
    }
    if (fmt == "MM/dd/yyyy") {
        return pad2(mon) + "/" + pad2(day) + "/" + pad4(snap.year);
    }
    if (fmt == "dd/MM/yyyy") {
        return pad2(day) + "/" + pad2(mon) + "/" + pad4(snap.year);
    }
    if (fmt == "MMMM d") {
        return std::string(kLongMon[mon - 1]) + " " + std::to_string(day);
    }
    // Default: "ddd MMM d"
    return std::string(kShortDay[dow]) + " " + kShortMon[mon - 1] + " " + std::to_string(day);
}

std::string TopbarModel::formatTime(const ClockSnapshot& snap, bool clock24h, bool showSeconds) {
    const int h = std::clamp(snap.hour, 0, 23);
    const int m = std::clamp(snap.minute, 0, 59);
    const int s = std::clamp(snap.second, 0, 59);
    auto pad2 = [](int v) -> std::string {
        char buf[16];
        std::snprintf(buf, sizeof(buf), "%02d", std::clamp(v, 0, 99));
        return std::string(buf);
    };
    if (clock24h) {
        return showSeconds ? (pad2(h) + ":" + pad2(m) + ":" + pad2(s))
                           : (pad2(h) + ":" + pad2(m));
    }
    const bool pm = (h >= 12);
    const int h12 = (h % 12 == 0) ? 12 : (h % 12);
    return (showSeconds ? (pad2(h12) + ":" + pad2(m) + ":" + pad2(s))
                        : (pad2(h12) + ":" + pad2(m))) +
           (pm ? " PM" : " AM");
}

std::string TopbarModel::formatClockDisplay(const ClockSnapshot& snap, const TopbarConfig& cfg) {
    return formatDate(snap, cfg.dateFormat) + "  \xE2\x80\xA2  " + formatTime(snap, cfg.clock24h, cfg.showSeconds);
}

std::string TopbarModel::defaultConfigPath(const std::string& configDir) {
    if (!configDir.empty()) {
        return configDir + "/topbar-pins.json";
    }
    if (const char* xdg = std::getenv("XDG_CONFIG_HOME"); xdg && xdg[0] != '\0') {
        return std::string(xdg) + "/giri/topbar-pins.json";
    }
    if (const char* home = std::getenv("HOME"); home && home[0] != '\0') {
        return std::string(home) + "/.config/giri/topbar-pins.json";
    }
    return ".config/giri/topbar-pins.json";
}

bool TopbarModel::isPinned(const std::string& id) const {
    return std::any_of(m_pins.begin(), m_pins.end(), [&id](const TopbarPinEntry& p) {
        return p.id == id;
    });
}

bool TopbarModel::pinApp(const TopbarPinEntry& entry) {
    if (!isValidPinId(entry.id) || entry.label.empty() || isForbiddenModeLabel(entry.label)) {
        return false;
    }
    if (isPinned(entry.id)) {
        return false;
    }
    if (m_pins.size() >= 12U) {
        return false;
    }
    TopbarPinEntry clean = entry;
    clean.label = clean.label.substr(0, 32U);
    if (clean.category.empty()) {
        clean.category = clean.isSystemShortcut ? "system" : "app";
    }
    m_pins.push_back(std::move(clean));
    return true;
}

bool TopbarModel::unpinApp(const std::string& id) {
    const auto it = std::find_if(m_pins.begin(), m_pins.end(), [&id](const TopbarPinEntry& p) {
        return p.id == id;
    });
    if (it == m_pins.end()) {
        return false;
    }
    m_pins.erase(it);
    return true;
}

bool TopbarModel::movePin(std::size_t fromIndex, std::size_t toIndex) {
    if (fromIndex >= m_pins.size() || toIndex >= m_pins.size() || fromIndex == toIndex) {
        return false;
    }
    TopbarPinEntry item = std::move(m_pins[fromIndex]);
    m_pins.erase(m_pins.begin() + static_cast<std::ptrdiff_t>(fromIndex));
    m_pins.insert(m_pins.begin() + static_cast<std::ptrdiff_t>(toIndex), std::move(item));
    return true;
}

bool TopbarModel::setPinAvailable(const std::string& id, bool available) {
    for (auto& p : m_pins) {
        if (p.id == id) {
            p.available = available;
            return true;
        }
    }
    return false;
}

void TopbarModel::clearPins() {
    m_pins.clear();
}

void TopbarModel::restoreDefaults() {
    m_pins = defaultPins();
    m_config = TopbarConfig{};
}

std::string TopbarModel::toJson() const {
    std::ostringstream oss;
    oss << "{\n";
    oss << "  \"version\": 1,\n";
    oss << "  \"clock_24h\": " << (m_config.clock24h ? "true" : "false") << ",\n";
    oss << "  \"show_seconds\": " << (m_config.showSeconds ? "true" : "false") << ",\n";
    oss << "  \"date_format\": \"" << jsonEsc(sanitizeDateFormat(m_config.dateFormat)) << "\",\n";
    oss << "  \"timezone\": \"" << jsonEsc(m_config.timezone) << "\",\n";
    oss << "  \"show_search_shortcut\": " << (m_config.showSearchShortcut ? "true" : "false") << ",\n";
    oss << "  \"show_notifications_shortcut\": " << (m_config.showNotificationsShortcut ? "true" : "false") << ",\n";
    oss << "  \"show_mic_indicator\": " << (m_config.showMicIndicator ? "true" : "false") << ",\n";
    oss << "  \"show_recording_indicator\": " << (m_config.showRecordingIndicator ? "true" : "false") << ",\n";
    oss << "  \"show_bluetooth_indicator\": " << (m_config.showBluetoothIndicator ? "true" : "false") << ",\n";
    oss << "  \"show_brightness_indicator\": " << (m_config.showBrightnessIndicator ? "true" : "false") << ",\n";
    oss << "  \"pins\": [\n";
    for (std::size_t i = 0; i < m_pins.size(); ++i) {
        const auto& p = m_pins[i];
        oss << "    {\"id\": \"" << jsonEsc(p.id)
            << "\", \"label\": \"" << jsonEsc(p.label)
            << "\", \"category\": \"" << jsonEsc(p.category)
            << "\", \"system\": " << (p.isSystemShortcut ? "true" : "false") << "}"
            << (i + 1U < m_pins.size() ? "," : "") << "\n";
    }
    oss << "  ]\n";
    oss << "}\n";
    return oss.str();
}

bool TopbarModel::fromJson(const std::string& json) {
    if (json.empty() || json.find('{') == std::string::npos) {
        return false;
    }
    TopbarConfig nextCfg;
    nextCfg.clock24h = extractBool(json, "clock_24h", m_config.clock24h);
    nextCfg.showSeconds = extractBool(json, "show_seconds", m_config.showSeconds);
    nextCfg.dateFormat = sanitizeDateFormat(extractString(json, "date_format", m_config.dateFormat));
    {
        const std::string tzRaw = extractString(json, "timezone", m_config.timezone);
        nextCfg.timezone = isValidTimezoneId(tzRaw) ? tzRaw : std::string{};
    }
    nextCfg.showSearchShortcut = extractBool(json, "show_search_shortcut", m_config.showSearchShortcut);
    nextCfg.showNotificationsShortcut = extractBool(json, "show_notifications_shortcut", m_config.showNotificationsShortcut);
    nextCfg.showMicIndicator = extractBool(json, "show_mic_indicator", m_config.showMicIndicator);
    nextCfg.showRecordingIndicator = extractBool(json, "show_recording_indicator", m_config.showRecordingIndicator);
    nextCfg.showBluetoothIndicator = extractBool(json, "show_bluetooth_indicator", m_config.showBluetoothIndicator);
    nextCfg.showBrightnessIndicator = extractBool(json, "show_brightness_indicator", m_config.showBrightnessIndicator);

    const auto pinsKey = json.find("\"pins\"");
    if (pinsKey != std::string::npos) {
        const auto arrStart = json.find('[', pinsKey);
        const auto arrEnd = (arrStart != std::string::npos) ? json.find(']', arrStart + 1) : std::string::npos;
        if (arrStart != std::string::npos && arrEnd != std::string::npos) {
            std::vector<TopbarPinEntry> parsed;
            std::size_t cursor = arrStart + 1;
            while (cursor < arrEnd && parsed.size() < 12U) {
                const auto objStart = json.find('{', cursor);
                if (objStart == std::string::npos || objStart >= arrEnd) {
                    break;
                }
                const auto objEnd = json.find('}', objStart + 1);
                if (objEnd == std::string::npos || objEnd > arrEnd) {
                    break;
                }
                const std::string obj = json.substr(objStart, objEnd - objStart + 1);
                TopbarPinEntry entry;
                entry.id = extractString(obj, "id", "");
                entry.label = extractString(obj, "label", "");
                entry.category = extractString(obj, "category", "app");
                entry.isSystemShortcut = extractBool(obj, "system", false);
                entry.available = true;
                const bool duplicate = std::any_of(parsed.begin(), parsed.end(), [&entry](const TopbarPinEntry& p) {
                    return p.id == entry.id;
                });
                if (isValidPinId(entry.id) && !entry.label.empty() && !isForbiddenModeLabel(entry.label) && !duplicate) {
                    entry.label = entry.label.substr(0, 32U);
                    parsed.push_back(std::move(entry));
                }
                cursor = objEnd + 1;
            }
            m_pins = std::move(parsed);
        }
    }
    m_config = std::move(nextCfg);
    return true;
}

bool TopbarModel::loadFromFile(const std::string& path) {
    std::error_code ec;
    if (fs::is_symlink(path, ec) || !fs::is_regular_file(path, ec)) {
        return false;
    }
    std::ifstream ifs(path);
    if (!ifs.is_open()) {
        return false;
    }
    std::ostringstream oss;
    oss << ifs.rdbuf();
    return fromJson(oss.str());
}

bool TopbarModel::saveToFile(const std::string& path) const {
    return ConfigStore::atomicWriteFile(path, toJson());
}

}  // namespace giri::shell
