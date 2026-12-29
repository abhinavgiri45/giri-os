#include "girishell/FirstBootModel.hpp"

#include <cctype>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

namespace fs = std::filesystem;

namespace girishell {
namespace {

std::string jsonEscape(const std::string& input) {
    std::string out;
    out.reserve(input.size() + 8);
    for (unsigned char ch : input) {
        switch (ch) {
            case '"':  out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (ch >= 0x20) {
                    out.push_back(static_cast<char>(ch));
                }
                break;
        }
    }
    return out;
}

bool readFileText(const std::string& path, std::string& outText) {
    std::ifstream ifs(path);
    if (!ifs.is_open()) {
        return false;
    }
    std::ostringstream oss;
    oss << ifs.rdbuf();
    outText = oss.str();
    return true;
}

bool isSymlinkPath(const std::string& path) {
    struct stat st {};
    if (lstat(path.c_str(), &st) == 0) {
        return S_ISLNK(st.st_mode);
    }
    return false;
}

bool writeTextAtomic0600(const std::string& path, const std::string& content) {
    if (path.empty() || isSymlinkPath(path)) {
        return false;
    }
    fs::path target(path);
    std::error_code ec;
    if (target.has_parent_path()) {
        fs::create_directories(target.parent_path(), ec);
        if (ec) {
            return false;
        }
    }

    std::string tmpl = path + ".tmp.XXXXXX";
    std::vector<char> buf(tmpl.begin(), tmpl.end());
    buf.push_back('\0');
    int fd = mkstemp(buf.data());
    if (fd < 0) {
        return false;
    }
    (void)fchmod(fd, 0600);

    const char* ptr = content.data();
    std::size_t remaining = content.size();
    bool ok = true;
    while (remaining > 0) {
        ssize_t written = ::write(fd, ptr, remaining);
        if (written < 0) {
            if (errno == EINTR) {
                continue;
            }
            ok = false;
            break;
        }
        ptr += written;
        remaining -= static_cast<std::size_t>(written);
    }
    if (ok && fsync(fd) != 0) {
        ok = false;
    }
    if (::close(fd) != 0) {
        ok = false;
    }
    if (!ok || std::rename(buf.data(), path.c_str()) != 0) {
        ::unlink(buf.data());
        return false;
    }
    return true;
}

bool extractJsonString(const std::string& json, const char* key, std::string& outVal) {
    std::string needle = std::string("\"") + key + "\"";
    std::size_t pos = json.find(needle);
    if (pos == std::string::npos) {
        return false;
    }
    pos = json.find(':', pos + needle.size());
    if (pos == std::string::npos) {
        return false;
    }
    ++pos;
    while (pos < json.size() && std::isspace(static_cast<unsigned char>(json[pos]))) {
        ++pos;
    }
    if (pos >= json.size() || json[pos] != '"') {
        return false;
    }
    ++pos;
    std::string val;
    while (pos < json.size() && json[pos] != '"') {
        if (json[pos] == '\\' && pos + 1 < json.size()) {
            ++pos;
            switch (json[pos]) {
                case 'n': val.push_back('\n'); break;
                case 'r': val.push_back('\r'); break;
                case 't': val.push_back('\t'); break;
                case '"': val.push_back('"'); break;
                case '\\': val.push_back('\\'); break;
                default: val.push_back(json[pos]); break;
            }
        } else {
            val.push_back(json[pos]);
        }
        ++pos;
    }
    if (pos >= json.size()) {
        return false;
    }
    outVal = val;
    return true;
}

bool extractJsonBool(const std::string& json, const char* key, bool& outVal) {
    std::string needle = std::string("\"") + key + "\"";
    std::size_t pos = json.find(needle);
    if (pos == std::string::npos) {
        return false;
    }
    pos = json.find(':', pos + needle.size());
    if (pos == std::string::npos) {
        return false;
    }
    ++pos;
    while (pos < json.size() && std::isspace(static_cast<unsigned char>(json[pos]))) {
        ++pos;
    }
    if (json.compare(pos, 4, "true") == 0) {
        outVal = true;
        return true;
    }
    if (json.compare(pos, 5, "false") == 0) {
        outVal = false;
        return true;
    }
    return false;
}

bool extractJsonInt(const std::string& json, const char* key, int& outVal) {
    std::string needle = std::string("\"") + key + "\"";
    std::size_t pos = json.find(needle);
    if (pos == std::string::npos) {
        return false;
    }
    pos = json.find(':', pos + needle.size());
    if (pos == std::string::npos) {
        return false;
    }
    ++pos;
    while (pos < json.size() && std::isspace(static_cast<unsigned char>(json[pos]))) {
        ++pos;
    }
    char* endPtr = nullptr;
    long parsed = std::strtol(json.c_str() + pos, &endPtr, 10);
    if (endPtr == json.c_str() + pos) {
        return false;
    }
    outVal = static_cast<int>(parsed);
    return true;
}

} // namespace

std::size_t FirstBootModel::stepCount() {
    return static_cast<std::size_t>(FirstBootStep::Count);
}

const char* FirstBootModel::stepTitle(std::size_t index) {
    static constexpr const char* kTitles[] = {
        "Welcome",
        "Language",
        "Region",
        "Keyboard",
        "Network",
        "Time Zone",
        "User Setup",
        "Appearance",
        "Desktop Profile",
        "Accessibility",
        "Privacy",
        "Summary"
    };
    if (index >= stepCount()) {
        return "Unknown";
    }
    return kTitles[index];
}

bool FirstBootModel::isLiveSessionFromPaths(const std::string& procCmdline,
                                            bool runLiveExists,
                                            bool libLiveExists) {
    if (runLiveExists || libLiveExists) {
        return true;
    }
    return procCmdline.find("boot=live") != std::string::npos ||
           procCmdline.find("live-media") != std::string::npos;
}

bool FirstBootModel::isLiveSession() {
    std::error_code ec1;
    std::error_code ec2;
    const bool runLive = fs::exists("/run/live", ec1);
    const bool libLive = fs::exists("/lib/live/mount", ec2);
    std::string cmdline;
    (void)readFileText("/proc/cmdline", cmdline);
    return isLiveSessionFromPaths(cmdline, runLive, libLive);
}

bool FirstBootModel::isSafeUsername(const std::string& username) {
    if (username.empty() || username.size() > 32) {
        return false;
    }
    const unsigned char first = static_cast<unsigned char>(username[0]);
    if (!(std::islower(first) || first == '_')) {
        return false;
    }
    for (unsigned char ch : username) {
        if (!(std::islower(ch) || std::isdigit(ch) || ch == '_' || ch == '-')) {
            return false;
        }
    }
    return true;
}

bool FirstBootModel::isSafeToken(const std::string& value, std::size_t maxLen) {
    if (value.empty() || value.size() > maxLen) {
        return false;
    }
    for (unsigned char ch : value) {
        if (ch < 0x20 || ch == '`' || ch == ';' || ch == '|' || ch == '&' || ch == '$') {
            return false;
        }
    }
    return true;
}

std::vector<FirstBootStep> FirstBootModel::activeSteps(const FirstBootConfig& cfg) {
    std::vector<FirstBootStep> list;
    list.reserve(stepCount());
    for (std::size_t i = 0; i < stepCount(); ++i) {
        auto step = static_cast<FirstBootStep>(i);
        if (step == FirstBootStep::UserSetup && cfg.accountAlreadyProvisioned) {
            continue;
        }
        list.push_back(step);
    }
    return list;
}

FirstBootValidationResult FirstBootModel::validate(const FirstBootConfig& cfg) {
    if (!isSafeToken(cfg.language)) {
        return {false, "Invalid language value"};
    }
    if (!isSafeToken(cfg.region)) {
        return {false, "Invalid region value"};
    }
    if (!isSafeToken(cfg.keyboard)) {
        return {false, "Invalid keyboard layout value"};
    }
    if (!isSafeToken(cfg.timezone)) {
        return {false, "Invalid time zone value"};
    }
    if (cfg.themeMode != "dark" && cfg.themeMode != "light") {
        return {false, "Theme mode must be 'dark' or 'light'"};
    }
    if (cfg.desktopProfile != "modern" && cfg.desktopProfile != "classic") {
        return {false, "Desktop profile must be 'modern' or 'classic'"};
    }
    if (!cfg.username.empty() && !isSafeUsername(cfg.username)) {
        return {false, "Username must match [a-z_][a-z0-9_-]{0,31}"};
    }
    if (!isSafeToken(cfg.wallpaperChoice, 255)) {
        return {false, "Invalid wallpaper choice"};
    }
    return {true, ""};
}

std::string FirstBootModel::toJson(const FirstBootConfig& cfg) {
    std::ostringstream oss;
    oss << "{\n"
        << "  \"schema_version\": " << cfg.schemaVersion << ",\n"
        << "  \"language\": \"" << jsonEscape(cfg.language) << "\",\n"
        << "  \"region\": \"" << jsonEscape(cfg.region) << "\",\n"
        << "  \"keyboard\": \"" << jsonEscape(cfg.keyboard) << "\",\n"
        << "  \"timezone\": \"" << jsonEscape(cfg.timezone) << "\",\n"
        << "  \"username\": \"" << jsonEscape(cfg.username) << "\",\n"
        << "  \"fullname\": \"" << jsonEscape(cfg.fullname) << "\",\n"
        << "  \"account_already_provisioned\": " << (cfg.accountAlreadyProvisioned ? "true" : "false") << ",\n"
        << "  \"privacy_telemetry\": " << (cfg.privacyTelemetry ? "true" : "false") << ",\n"
        << "  \"privacy_crash_reports\": " << (cfg.privacyCrashReports ? "true" : "false") << ",\n"
        << "  \"theme_mode\": \"" << jsonEscape(cfg.themeMode) << "\",\n"
        << "  \"desktop_profile\": \"" << jsonEscape(cfg.desktopProfile) << "\",\n"
        << "  \"wallpaper_choice\": \"" << jsonEscape(cfg.wallpaperChoice) << "\",\n"
        << "  \"reduced_motion\": " << (cfg.reducedMotion ? "true" : "false") << ",\n"
        << "  \"a11y_high_contrast\": " << (cfg.a11yHighContrast ? "true" : "false") << ",\n"
        << "  \"a11y_screen_reader\": " << (cfg.a11yScreenReader ? "true" : "false") << ",\n"
        << "  \"a11y_osk\": " << (cfg.a11yOsk ? "true" : "false") << ",\n"
        << "  \"last_completed_step\": " << cfg.lastCompletedStep << "\n"
        << "}\n";
    return oss.str();
}

bool FirstBootModel::loadFromFile(const std::string& path, FirstBootConfig& outCfg) {
    if (isSymlinkPath(path)) {
        return false;
    }
    std::string raw;
    if (!readFileText(path, raw) || raw.find('{') == std::string::npos || raw.find('}') == std::string::npos) {
        return false;
    }
    FirstBootConfig parsed = outCfg;
    (void)extractJsonInt(raw, "schema_version", parsed.schemaVersion);
    (void)extractJsonString(raw, "language", parsed.language);
    (void)extractJsonString(raw, "region", parsed.region);
    (void)extractJsonString(raw, "keyboard", parsed.keyboard);
    (void)extractJsonString(raw, "timezone", parsed.timezone);
    (void)extractJsonString(raw, "username", parsed.username);
    (void)extractJsonString(raw, "fullname", parsed.fullname);
    (void)extractJsonBool(raw, "account_already_provisioned", parsed.accountAlreadyProvisioned);
    (void)extractJsonBool(raw, "privacy_telemetry", parsed.privacyTelemetry);
    (void)extractJsonBool(raw, "privacy_crash_reports", parsed.privacyCrashReports);
    (void)extractJsonString(raw, "theme_mode", parsed.themeMode);
    (void)extractJsonString(raw, "desktop_profile", parsed.desktopProfile);
    (void)extractJsonString(raw, "wallpaper_choice", parsed.wallpaperChoice);
    (void)extractJsonBool(raw, "reduced_motion", parsed.reducedMotion);
    (void)extractJsonBool(raw, "a11y_high_contrast", parsed.a11yHighContrast);
    (void)extractJsonBool(raw, "a11y_screen_reader", parsed.a11yScreenReader);
    (void)extractJsonBool(raw, "a11y_osk", parsed.a11yOsk);
    (void)extractJsonInt(raw, "last_completed_step", parsed.lastCompletedStep);
    if (!validate(parsed).ok) {
        return false;
    }
    outCfg = std::move(parsed);
    return true;
}

bool FirstBootModel::saveToFileAtomic(const std::string& path, const FirstBootConfig& cfg) {
    if (!validate(cfg).ok) {
        return false;
    }
    return writeTextAtomic0600(path, toJson(cfg));
}

bool FirstBootModel::writeCompletionFlag(const std::string& userFlagPath,
                                         const std::string& systemFlagPath,
                                         bool liveSession) {
    if (!writeTextAtomic0600(userFlagPath, "done\n")) {
        return false;
    }
    // Live sessions must never persist a system-wide completion marker.
    if (!liveSession && !systemFlagPath.empty()) {
        (void)writeTextAtomic0600(systemFlagPath, "done\n");
    }
    return true;
}

bool FirstBootModel::isCompleted(const std::string& userFlagPath,
                                 const std::string& systemFlagPath) {
    std::error_code ec1;
    std::error_code ec2;
    return (!userFlagPath.empty() && fs::exists(userFlagPath, ec1)) ||
           (!systemFlagPath.empty() && fs::exists(systemFlagPath, ec2));
}

} // namespace girishell
