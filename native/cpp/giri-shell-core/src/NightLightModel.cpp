#include "girishell/NightLightModel.hpp"

#include <cctype>
#include <cerrno>
#include <cstdio>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

namespace fs = std::filesystem;

namespace girishell {
namespace {

bool extractStr(const std::string& json, const char* key, std::string& outVal) {
    std::string needle = std::string("\"") + key + "\"";
    std::size_t pos = json.find(needle);
    if (pos == std::string::npos) return false;
    pos = json.find(':', pos + needle.size());
    if (pos == std::string::npos) return false;
    ++pos;
    while (pos < json.size() && std::isspace(static_cast<unsigned char>(json[pos]))) ++pos;
    if (pos >= json.size() || json[pos] != '"') return false;
    ++pos;
    std::string val;
    while (pos < json.size() && json[pos] != '"') {
        if (json[pos] == '\\' && pos + 1 < json.size()) ++pos;
        val.push_back(json[pos]);
        ++pos;
    }
    if (pos >= json.size()) return false;
    outVal = val;
    return true;
}

bool extractBool(const std::string& json, const char* key, bool& outVal) {
    std::string needle = std::string("\"") + key + "\"";
    std::size_t pos = json.find(needle);
    if (pos == std::string::npos) return false;
    pos = json.find(':', pos + needle.size());
    if (pos == std::string::npos) return false;
    ++pos;
    while (pos < json.size() && std::isspace(static_cast<unsigned char>(json[pos]))) ++pos;
    if (json.compare(pos, 4, "true") == 0) { outVal = true; return true; }
    if (json.compare(pos, 5, "false") == 0) { outVal = false; return true; }
    return false;
}

} // namespace

const std::vector<NightLightPreset>& NightLightModel::presets() {
    static const std::vector<NightLightPreset> kPresets = {
        {"day", "Daylight (6500K)", 6500, "1.0:1.0:1.0", "Normal full-spectrum color profile"},
        {"sunset", "Sunset (4500K)", 4500, "1.0:0.88:0.75", "Subtle blue reduction for evening work"},
        {"warm", "Warm Night (3500K)", 3500, "1.0:0.78:0.60", "Comfortable amber tone for nighttime reading"},
        {"bedtime", "Bedtime (2800K)", 2800, "1.0:0.68:0.45", "Maximum blue suppression for low-light environments"}
    };
    return kPresets;
}

bool NightLightModel::findPreset(const std::string& key, NightLightPreset& outPreset) {
    for (const auto& p : presets()) {
        if (p.key == key) {
            outPreset = p;
            return true;
        }
    }
    return false;
}

bool NightLightModel::isValidGamma(const std::string& gamma) {
    std::istringstream iss(gamma);
    std::string part;
    int parts = 0;
    while (std::getline(iss, part, ':')) {
        ++parts;
        if (part.empty()) return false;
        char* endPtr = nullptr;
        double v = std::strtod(part.c_str(), &endPtr);
        if (!endPtr || *endPtr != '\0' || !std::isfinite(v) || v < 0.1 || v > 1.5) {
            return false;
        }
    }
    return parts == 3;
}

bool NightLightModel::loadConfig(const std::string& path, NightLightConfig& outCfg) {
    struct stat st {};
    if (lstat(path.c_str(), &st) == 0 && S_ISLNK(st.st_mode)) {
        return false;
    }
    std::ifstream ifs(path);
    if (!ifs.is_open()) {
        return false;
    }
    std::ostringstream oss;
    oss << ifs.rdbuf();
    std::string raw = oss.str();
    NightLightConfig cfg = outCfg;
    (void)extractBool(raw, "enabled", cfg.enabled);
    (void)extractStr(raw, "mode", cfg.mode);
    (void)extractStr(raw, "current_preset", cfg.currentPreset);
    (void)extractStr(raw, "schedule_start", cfg.scheduleStart);
    (void)extractStr(raw, "schedule_end", cfg.scheduleEnd);
    NightLightPreset dummy;
    if (!findPreset(cfg.currentPreset, dummy)) {
        cfg.currentPreset = "day";
        cfg.enabled = false;
    }
    outCfg = std::move(cfg);
    return true;
}

bool NightLightModel::saveConfigAtomic(const std::string& path, const NightLightConfig& cfg) {
    if (path.empty()) return false;
    struct stat st {};
    if (lstat(path.c_str(), &st) == 0 && S_ISLNK(st.st_mode)) {
        return false;
    }
    fs::path p(path);
    std::error_code ec;
    if (p.has_parent_path()) {
        fs::create_directories(p.parent_path(), ec);
    }
    auto jsonEsc = [](const std::string& in) -> std::string {
        std::string out;
        out.reserve(in.size() + 4);
        for (char c : in) {
            if (c == '\\') out += "\\\\";
            else if (c == '"') out += "\\\"";
            else if (c == '\n') out += "\\n";
            else if (c == '\r') out += "\\r";
            else if (static_cast<unsigned char>(c) >= 0x20U) out.push_back(c);
        }
        return out;
    };
    std::ostringstream oss;
    oss << "{\n"
        << "  \"enabled\": " << (cfg.enabled ? "true" : "false") << ",\n"
        << "  \"mode\": \"" << jsonEsc(cfg.mode) << "\",\n"
        << "  \"current_preset\": \"" << jsonEsc(cfg.currentPreset) << "\",\n"
        << "  \"schedule_start\": \"" << jsonEsc(cfg.scheduleStart) << "\",\n"
        << "  \"schedule_end\": \"" << jsonEsc(cfg.scheduleEnd) << "\"\n"
        << "}\n";
    std::string content = oss.str();
    std::string tmpl = path + ".tmp.XXXXXX";
    std::vector<char> buf(tmpl.begin(), tmpl.end());
    buf.push_back('\0');
    int fd = mkstemp(buf.data());
    if (fd < 0) return false;
    (void)fchmod(fd, 0600);
    ssize_t written = ::write(fd, content.data(), content.size());
    bool ok = (written == static_cast<ssize_t>(content.size())) && (fsync(fd) == 0);
    if (::close(fd) != 0) ok = false;
    if (!ok || std::rename(buf.data(), path.c_str()) != 0) {
        ::unlink(buf.data());
        return false;
    }
    return true;
}

bool NightLightModel::applyPreset(NightLightConfig& cfg, const std::string& presetKey) {
    NightLightPreset preset;
    if (!findPreset(presetKey, preset) || !isValidGamma(preset.gamma)) {
        return false;
    }
    cfg.currentPreset = preset.key;
    cfg.enabled = (preset.key != "day");
    return true;
}

std::string NightLightModel::toggle(NightLightConfig& cfg) {
    if (cfg.enabled) {
        (void)applyPreset(cfg, "day");
        return "Daylight";
    }
    (void)applyPreset(cfg, "warm");
    return "Warm Night";
}

} // namespace girishell
