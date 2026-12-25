#include "girishell/TopbarModel.hpp"

#include <algorithm>
#include <cctype>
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
    return low == "core" || low == "dev" || low == "game" || low == "media" || low == "modern" ||
           low == "1 core" || low == "2 dev" || low == "3 game" || low == "4 media";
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
