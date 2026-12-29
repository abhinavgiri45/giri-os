#include "girishell/AccessibilityConfig.hpp"

#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "girishell/ConfigStore.hpp"

namespace fs = std::filesystem;

namespace giri::shell {

namespace {

std::string jsonEscape(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (char c : s) {
        switch (c) {
            case '\\': out += "\\\\"; break;
            case '"': out += "\\\""; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (static_cast<unsigned char>(c) >= 0x20U) {
                    out += c;
                }
                break;
        }
    }
    return out;
}

bool extractBool(const std::string& raw, const std::string& key, bool& out) {
    const std::string needle = "\"" + key + "\"";
    std::size_t pos = raw.find(needle);
    if (pos == std::string::npos) return false;
    pos = raw.find(':', pos + needle.size());
    if (pos == std::string::npos) return false;
    ++pos;
    while (pos < raw.size() && (raw[pos] == ' ' || raw[pos] == '\t' || raw[pos] == '\n' || raw[pos] == '\r')) ++pos;
    if (raw.compare(pos, 4, "true") == 0) { out = true; return true; }
    if (raw.compare(pos, 5, "false") == 0) { out = false; return true; }
    return false;
}

bool extractInt(const std::string& raw, const std::string& key, int& out) {
    const std::string needle = "\"" + key + "\"";
    std::size_t pos = raw.find(needle);
    if (pos == std::string::npos) return false;
    pos = raw.find(':', pos + needle.size());
    if (pos == std::string::npos) return false;
    ++pos;
    while (pos < raw.size() && (raw[pos] == ' ' || raw[pos] == '\t')) ++pos;
    errno = 0;
    char* endp = nullptr;
    const long v = std::strtol(raw.c_str() + pos, &endp, 10);
    if (errno == 0 && endp != raw.c_str() + pos && v >= -100000L && v <= 100000L) {
        out = static_cast<int>(v);
        return true;
    }
    return false;
}

bool extractString(const std::string& raw, const std::string& key, std::string& out) {
    const std::string needle = "\"" + key + "\"";
    std::size_t pos = raw.find(needle);
    if (pos == std::string::npos) return false;
    pos = raw.find(':', pos + needle.size());
    if (pos == std::string::npos) return false;
    pos = raw.find('"', pos + 1);
    if (pos == std::string::npos) return false;
    ++pos;
    std::string val;
    while (pos < raw.size()) {
        char c = raw[pos++];
        if (c == '"') { out = std::move(val); return true; }
        if (c == '\\' && pos < raw.size()) {
            char esc = raw[pos++];
            if (esc == '"' || esc == '\\') val += esc;
            else if (esc == 'n') val += '\n';
            else if (esc == 't') val += '\t';
        } else {
            val += c;
        }
    }
    return false;
}

}  // namespace

std::string AccessibilityConfig::defaultPath(const std::string& configDir) {
    if (configDir.empty()) return {};
    return configDir + "/accessibility.json";
}

void AccessibilityConfig::validate(AccessibilitySettings& s) {
    if (s.oskLayout != "en" && s.oskLayout != "fr" && s.oskLayout != "sym") {
        s.oskLayout = "en";
    }
    s.ttsRate = std::clamp(s.ttsRate, -100, 100);
    if (s.sttEngine != "auto" && s.sttEngine != "vosk" && s.sttEngine != "whisper" && s.sttEngine != "pocketsphinx") {
        s.sttEngine = "auto";
    }
    // STT must remain disabled until explicit consent is granted.
    if (!s.sttConsentGranted) {
        s.sttEnabled = false;
    }
    s.textScalePct = std::clamp(s.textScalePct, 100, 200);
    if (s.cursorSize != 24 && s.cursorSize != 32 && s.cursorSize != 48) {
        s.cursorSize = (s.cursorSize >= 40) ? 48 : (s.cursorSize >= 28 ? 32 : 24);
    }
    s.magnifierZoomPct = std::clamp(s.magnifierZoomPct, 150, 400);
    s.captionFontSize = std::clamp(s.captionFontSize, 14, 32);
    // Guard voice identifier against shell metacharacters.
    std::string cleanVoice;
    for (char c : s.ttsVoice) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '+') {
            cleanVoice += c;
        }
    }
    if (cleanVoice.size() > 64) cleanVoice.resize(64);
    s.ttsVoice = std::move(cleanVoice);
}

bool AccessibilityConfig::load(const std::string& path, AccessibilitySettings& out) {
    out = AccessibilitySettings{};
    if (path.empty()) return false;
    std::error_code ec;
    const auto st = fs::symlink_status(path, ec);
    if (ec || fs::is_symlink(st) || !fs::is_regular_file(st)) {
        return false;
    }
    std::ifstream ifs(path);
    if (!ifs.is_open()) return false;
    std::ostringstream oss;
    oss << ifs.rdbuf();
    const std::string raw = oss.str();

    (void)extractBool(raw, "screen_reader_enabled", out.screenReaderEnabled);
    (void)extractBool(raw, "osk_enabled", out.oskEnabled);
    (void)extractString(raw, "osk_layout", out.oskLayout);
    (void)extractBool(raw, "tts_enabled", out.ttsEnabled);
    (void)extractInt(raw, "tts_rate", out.ttsRate);
    (void)extractString(raw, "tts_voice", out.ttsVoice);
    (void)extractBool(raw, "tts_speak_notifications", out.ttsSpeakNotifications);
    (void)extractBool(raw, "stt_enabled", out.sttEnabled);
    (void)extractBool(raw, "stt_consent_granted", out.sttConsentGranted);
    (void)extractString(raw, "stt_engine", out.sttEngine);
    (void)extractBool(raw, "high_contrast", out.highContrast);
    (void)extractInt(raw, "text_scale_pct", out.textScalePct);
    (void)extractInt(raw, "cursor_size", out.cursorSize);
    (void)extractBool(raw, "magnifier_enabled", out.magnifierEnabled);
    (void)extractInt(raw, "magnifier_zoom_pct", out.magnifierZoomPct);
    (void)extractBool(raw, "reduced_motion", out.reducedMotion);
    (void)extractBool(raw, "sticky_keys", out.stickyKeys);
    (void)extractBool(raw, "slow_keys", out.slowKeys);
    (void)extractBool(raw, "bounce_keys", out.bounceKeys);
    (void)extractBool(raw, "mouse_keys", out.mouseKeys);
    (void)extractBool(raw, "visual_bell", out.visualBell);
    (void)extractBool(raw, "mono_audio", out.monoAudio);
    (void)extractBool(raw, "captions_enabled", out.captionsEnabled);
    (void)extractInt(raw, "caption_font_size", out.captionFontSize);
    validate(out);
    return true;
}

bool AccessibilityConfig::save(const std::string& path, const AccessibilitySettings& settings) {
    if (path.empty()) return false;
    AccessibilitySettings s = settings;
    validate(s);
    auto b = [](bool v) { return v ? "true" : "false"; };
    std::ostringstream oss;
    oss << "{\n"
        << "  \"schema_version\": 1,\n"
        << "  \"screen_reader_enabled\": " << b(s.screenReaderEnabled) << ",\n"
        << "  \"osk_enabled\": " << b(s.oskEnabled) << ",\n"
        << "  \"osk_layout\": \"" << jsonEscape(s.oskLayout) << "\",\n"
        << "  \"tts_enabled\": " << b(s.ttsEnabled) << ",\n"
        << "  \"tts_rate\": " << s.ttsRate << ",\n"
        << "  \"tts_voice\": \"" << jsonEscape(s.ttsVoice) << "\",\n"
        << "  \"tts_speak_notifications\": " << b(s.ttsSpeakNotifications) << ",\n"
        << "  \"stt_enabled\": " << b(s.sttEnabled) << ",\n"
        << "  \"stt_consent_granted\": " << b(s.sttConsentGranted) << ",\n"
        << "  \"stt_engine\": \"" << jsonEscape(s.sttEngine) << "\",\n"
        << "  \"high_contrast\": " << b(s.highContrast) << ",\n"
        << "  \"text_scale_pct\": " << s.textScalePct << ",\n"
        << "  \"cursor_size\": " << s.cursorSize << ",\n"
        << "  \"magnifier_enabled\": " << b(s.magnifierEnabled) << ",\n"
        << "  \"magnifier_zoom_pct\": " << s.magnifierZoomPct << ",\n"
        << "  \"reduced_motion\": " << b(s.reducedMotion) << ",\n"
        << "  \"sticky_keys\": " << b(s.stickyKeys) << ",\n"
        << "  \"slow_keys\": " << b(s.slowKeys) << ",\n"
        << "  \"bounce_keys\": " << b(s.bounceKeys) << ",\n"
        << "  \"mouse_keys\": " << b(s.mouseKeys) << ",\n"
        << "  \"visual_bell\": " << b(s.visualBell) << ",\n"
        << "  \"mono_audio\": " << b(s.monoAudio) << ",\n"
        << "  \"captions_enabled\": " << b(s.captionsEnabled) << ",\n"
        << "  \"caption_font_size\": " << s.captionFontSize << "\n"
        << "}\n";
    return ConfigStore::atomicWriteFile(path, oss.str());
}

}  // namespace giri::shell
