#include "girishell/ConfigStore.hpp"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

#if defined(__linux__) || defined(__unix__)
#  include <fcntl.h>
#  include <sys/stat.h>
#  include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace giri::shell {

namespace {

std::string defaultConfigDir() {
    if (const char* xdg = std::getenv("XDG_CONFIG_HOME"); xdg && xdg[0] != '\0') {
        return std::string(xdg) + "/giri";
    }
    if (const char* home = std::getenv("HOME"); home && home[0] != '\0') {
        return std::string(home) + "/.config/giri";
    }
    return ".config/giri";
}

std::string jsonEscape(const std::string& s) {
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

std::string readWholeFile(const std::string& path) {
    std::error_code ec;
    if (fs::is_symlink(path, ec) || !fs::is_regular_file(path, ec)) {
        return {};
    }
    std::ifstream ifs(path);
    if (!ifs.is_open()) {
        return {};
    }
    std::ostringstream oss;
    oss << ifs.rdbuf();
    return oss.str();
}

std::string extractJsonString(const std::string& json, const std::string& key, const std::string& fallback) {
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
            val.push_back(json[pos++]);
            continue;
        }
        if (c == '"') {
            return val;
        }
        val.push_back(c);
    }
    return fallback;
}

int extractJsonInt(const std::string& json, const std::string& key, int fallback) {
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
    char* endp = nullptr;
    const long v = std::strtol(json.c_str() + pos, &endp, 10);
    if (endp == json.c_str() + pos) {
        return fallback;
    }
    return static_cast<int>(v);
}

bool extractJsonBool(const std::string& json, const std::string& key, bool fallback) {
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

std::vector<std::string> extractJsonStringArray(const std::string& json, const std::string& key) {
    std::vector<std::string> out;
    const std::string needle = "\"" + key + "\"";
    auto pos = json.find(needle);
    if (pos == std::string::npos) {
        return out;
    }
    pos = json.find(':', pos + needle.size());
    if (pos == std::string::npos) {
        return out;
    }
    const auto arrStart = json.find('[', pos + 1);
    if (arrStart == std::string::npos) {
        return out;
    }
    const auto arrEnd = json.find(']', arrStart + 1);
    if (arrEnd == std::string::npos) {
        return out;
    }
    std::size_t cur = arrStart + 1;
    while (cur < arrEnd) {
        const auto q1 = json.find('"', cur);
        if (q1 == std::string::npos || q1 >= arrEnd) {
            break;
        }
        std::string val;
        std::size_t p = q1 + 1;
        bool closed = false;
        while (p < arrEnd) {
            const char c = json[p++];
            if (c == '\\' && p < arrEnd) {
                val.push_back(json[p++]);
                continue;
            }
            if (c == '"') {
                closed = true;
                break;
            }
            val.push_back(c);
        }
        if (!closed) {
            break;
        }
        if (!val.empty()) {
            out.push_back(std::move(val));
        }
        cur = p;
    }
    return out;
}

const char* themeModeToString(ThemeMode m) noexcept {
    switch (m) {
        case ThemeMode::Light: return "light";
        case ThemeMode::Auto: return "auto";
        case ThemeMode::Dark:
        default: return "dark";
    }
}

const char* surfaceStyleToString(SurfaceStyle s) noexcept {
    switch (s) {
        case SurfaceStyle::Balanced: return "balanced";
        case SurfaceStyle::Solid: return "solid";
        case SurfaceStyle::Glass:
        default: return "glass";
    }
}

const char* cornerToString(CornerRadiusStyle c) noexcept {
    switch (c) {
        case CornerRadiusStyle::Sharp: return "sharp";
        case CornerRadiusStyle::Pill: return "pill";
        case CornerRadiusStyle::Rounded:
        default: return "rounded";
    }
}

const char* dockSizeToString(DockSize d) noexcept {
    switch (d) {
        case DockSize::Compact: return "compact";
        case DockSize::Large: return "large";
        case DockSize::Standard:
        default: return "standard";
    }
}

}  // namespace

ConfigStore::ConfigStore(std::string configDir)
    : m_configDir(configDir.empty() ? defaultConfigDir() : std::move(configDir)) {}

std::string ConfigStore::appearancePath() const {
    return (fs::path(m_configDir) / "appearance.json").string();
}

std::string ConfigStore::desktopPath() const {
    return (fs::path(m_configDir) / "desktop.json").string();
}

std::string ConfigStore::dockPinsPath() const {
    return (fs::path(m_configDir) / "dock-pins.json").string();
}

bool ConfigStore::atomicWriteFile(const std::string& path, const std::string& content) {
    std::error_code ec;
    const fs::path target(path);
    if (fs::is_symlink(target, ec)) {
        return false;
    }
    fs::create_directories(target.parent_path(), ec);

#if defined(__linux__) || defined(__unix__)
    const std::string tmpl = (target.parent_path() / ".giri-cfg-XXXXXX").string();
    std::string buf = tmpl;
    const int fd = ::mkstemp(buf.data());
    if (fd < 0) {
        return false;
    }
    if (::fchmod(fd, S_IRUSR | S_IWUSR) != 0) {
        ::close(fd);
        ::unlink(buf.c_str());
        return false;
    }
    const char* ptr = content.data();
    std::size_t rem = content.size();
    while (rem > 0) {
        const ssize_t wr = ::write(fd, ptr, rem);
        if (wr < 0) {
            if (errno == EINTR) continue;
            ::close(fd);
            ::unlink(buf.c_str());
            return false;
        }
        if (wr == 0) {
            ::close(fd);
            ::unlink(buf.c_str());
            return false;
        }
        ptr += wr;
        rem -= static_cast<std::size_t>(wr);
    }
    if (::fsync(fd) != 0 || ::close(fd) != 0) {
        ::unlink(buf.c_str());
        return false;
    }
    if (::rename(buf.c_str(), path.c_str()) != 0) {
        ::unlink(buf.c_str());
        return false;
    }
    return true;
#else
    const fs::path tmp = target.parent_path() / (target.filename().string() + ".tmp");
    {
        std::ofstream ofs(tmp, std::ios::binary | std::ios::trunc);
        if (!ofs.is_open()) {
            return false;
        }
        ofs.write(content.data(), static_cast<std::streamsize>(content.size()));
    }
    fs::rename(tmp, target, ec);
    return !ec;
#endif
}

bool ConfigStore::load(PersonalizationConfig& cfg, DockModel& dock) const {
    const std::string appJson = readWholeFile(appearancePath());
    if (!appJson.empty()) {
        const std::string tm = extractJsonString(appJson, "theme_mode", "dark");
        cfg.appearance().themeMode = (tm == "light") ? ThemeMode::Light :
                                     (tm == "auto") ? ThemeMode::Auto : ThemeMode::Dark;
        cfg.appearance().accentHex = extractJsonString(appJson, "accent_color", "#00d2ff");
        cfg.appearance().transparencyIntensity = extractJsonInt(appJson, "transparency_intensity", 72);
        cfg.appearance().blurIntensity = extractJsonInt(appJson, "blur_intensity", 55);
        const std::string ss = extractJsonString(appJson, "surface_style", "glass");
        cfg.appearance().surfaceStyle = (ss == "balanced") ? SurfaceStyle::Balanced :
                                        (ss == "solid") ? SurfaceStyle::Solid : SurfaceStyle::Glass;
        const std::string cr = extractJsonString(appJson, "corner_radius", "rounded");
        cfg.appearance().cornerRadius = (cr == "sharp") ? CornerRadiusStyle::Sharp :
                                        (cr == "pill") ? CornerRadiusStyle::Pill : CornerRadiusStyle::Rounded;
        cfg.appearance().reducedMotion = extractJsonBool(appJson, "reduced_motion", false);
    }

    const std::string deskJson = readWholeFile(desktopPath());
    if (!deskJson.empty()) {
        const std::string ds = extractJsonString(deskJson, "dock_size", "standard");
        cfg.desktop().dockSize = (ds == "compact") ? DockSize::Compact :
                                 (ds == "large") ? DockSize::Large : DockSize::Standard;
        cfg.desktop().dockIconSize = extractJsonInt(deskJson, "dock_icon_size", 26);
        cfg.desktop().dockAutoHide = extractJsonBool(deskJson, "dock_autohide", false);
        cfg.desktop().topbarCompact = extractJsonBool(deskJson, "topbar_compact", false);
        cfg.desktop().clock24h = (extractJsonString(deskJson, "clock_format", "24h") != "12h");
        cfg.desktop().showSeconds = extractJsonBool(deskJson, "show_seconds", true);
        cfg.desktop().notificationsEnabled = extractJsonBool(deskJson, "notifications_enabled", true);
        cfg.desktop().workspaceCount = extractJsonInt(deskJson, "workspace_count", 4);
        cfg.desktop().lockTimeoutSeconds = extractJsonInt(deskJson, "lock_timeout_seconds", 600);
    }

    cfg.validate();

    const std::string pinsJson = readWholeFile(dockPinsPath());
    const auto pinsKeyPos = pinsJson.find("\"pins\"");
    if (!pinsJson.empty() && pinsKeyPos != std::string::npos) {
        const auto arrOpen = pinsJson.find('[', pinsKeyPos);
        const auto arrClose = (arrOpen != std::string::npos) ? pinsJson.rfind(']') : std::string::npos;
        if (arrOpen != std::string::npos && arrClose != std::string::npos && arrClose > arrOpen) {
            const std::string arrSlice = pinsJson.substr(arrOpen + 1, arrClose - arrOpen - 1);
            std::vector<DockPinEntry> parsed;
            std::size_t pos = 0;
            while ((pos = arrSlice.find('{', pos)) != std::string::npos) {
                const std::size_t end = arrSlice.find('}', pos + 1);
                if (end == std::string::npos) {
                    break;
                }
                const std::string obj = arrSlice.substr(pos, end - pos + 1);
                const std::string aid = extractJsonString(obj, "app_id", "");
                if (!aid.empty()) {
                    DockPinEntry ent;
                    ent.appId = DockModel::normalizeAppId(aid);
                    ent.name = extractJsonString(obj, "name", aid);
                    ent.iconFile = extractJsonString(obj, "icon_file", "");
                    ent.matchers = extractJsonStringArray(obj, "matchers");
                    // Hydrate canonical default matchers/icon when missing so restarted shells
                    // never spawn duplicate unpinned icons for thunar/xterm/mousepad/etc.
                    if (const auto def = DockModel::defaultEntryForId(ent.appId); def.has_value()) {
                        if (ent.iconFile.empty()) {
                            ent.iconFile = def->iconFile;
                        }
                        if (ent.matchers.empty()) {
                            ent.matchers = def->matchers;
                        }
                    } else if (ent.matchers.empty()) {
                        ent.matchers = {ent.appId, ent.name};
                    }
                    ent.pinned = true;
                    ent.available = true;
                    if (!ent.appId.empty()) {
                        parsed.push_back(std::move(ent));
                    }
                }
                pos = end + 1;
            }
            dock.clearPins();
            for (const auto& p : parsed) {
                dock.pinApp(p);
            }
        }
    }

    return true;
}

bool ConfigStore::save(const PersonalizationConfig& cfg, const DockModel& dock) const {
    PersonalizationConfig clean = cfg;
    clean.validate();

    std::ostringstream app;
    app << "{\n"
        << "  \"schema_version\": 1,\n"
        << "  \"theme_mode\": \"" << themeModeToString(clean.appearance().themeMode) << "\",\n"
        << "  \"accent_color\": \"" << jsonEscape(clean.appearance().accentHex) << "\",\n"
        << "  \"transparency_intensity\": " << clean.appearance().transparencyIntensity << ",\n"
        << "  \"blur_intensity\": " << clean.appearance().blurIntensity << ",\n"
        << "  \"surface_style\": \"" << surfaceStyleToString(clean.appearance().surfaceStyle) << "\",\n"
        << "  \"corner_radius\": \"" << cornerToString(clean.appearance().cornerRadius) << "\",\n"
        << "  \"reduced_motion\": " << (clean.appearance().reducedMotion ? "true" : "false") << "\n"
        << "}\n";

    std::ostringstream desk;
    desk << "{\n"
         << "  \"schema_version\": 1,\n"
         << "  \"dock_size\": \"" << dockSizeToString(clean.desktop().dockSize) << "\",\n"
         << "  \"dock_icon_size\": " << clean.desktop().dockIconSize << ",\n"
         << "  \"dock_position\": \"bottom\",\n"
         << "  \"dock_autohide\": " << (clean.desktop().dockAutoHide ? "true" : "false") << ",\n"
         << "  \"topbar_compact\": " << (clean.desktop().topbarCompact ? "true" : "false") << ",\n"
         << "  \"clock_format\": \"" << (clean.desktop().clock24h ? "24h" : "12h") << "\",\n"
         << "  \"show_seconds\": " << (clean.desktop().showSeconds ? "true" : "false") << ",\n"
         << "  \"notifications_enabled\": " << (clean.desktop().notificationsEnabled ? "true" : "false") << ",\n"
         << "  \"workspace_count\": " << clean.desktop().workspaceCount << ",\n"
         << "  \"lock_timeout_seconds\": " << clean.desktop().lockTimeoutSeconds << "\n"
         << "}\n";

    std::ostringstream pins;
    pins << "{\n  \"schema_version\": 1,\n  \"pins\": [\n";
    const auto& list = dock.pins();
    for (std::size_t i = 0; i < list.size(); ++i) {
        pins << "    {\"app_id\": \"" << jsonEscape(list[i].appId)
             << "\", \"name\": \"" << jsonEscape(list[i].name)
             << "\", \"icon_file\": \"" << jsonEscape(list[i].iconFile) << "\""
             << ", \"matchers\": [";
        for (std::size_t j = 0; j < list[i].matchers.size(); ++j) {
            pins << "\"" << jsonEscape(list[i].matchers[j]) << "\"";
            if (j + 1 < list[i].matchers.size()) {
                pins << ", ";
            }
        }
        pins << "]}";
        if (i + 1 < list.size()) {
            pins << ",";
        }
        pins << "\n";
    }
    pins << "  ]\n}\n";

    return atomicWriteFile(appearancePath(), app.str()) &&
           atomicWriteFile(desktopPath(), desk.str()) &&
           atomicWriteFile(dockPinsPath(), pins.str());
}

}  // namespace giri::shell
