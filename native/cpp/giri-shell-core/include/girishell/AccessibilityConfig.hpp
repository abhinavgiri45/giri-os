#ifndef GIRISHELL_ACCESSIBILITY_CONFIG_HPP
#define GIRISHELL_ACCESSIBILITY_CONFIG_HPP

#include <string>

namespace giri::shell {

struct AccessibilitySettings {
    // Screen Reader & OSK
    bool screenReaderEnabled{false};
    bool oskEnabled{false};
    std::string oskLayout{"en"};  // "en" | "fr" | "sym"

    // Text-to-Speech (Speech Dispatcher / espeak-ng)
    bool ttsEnabled{false};
    int ttsRate{0};               // -100..100
    std::string ttsVoice{};       // empty = default engine voice
    bool ttsSpeakNotifications{false};

    // Speech-to-Text (separate subsystem; explicit user consent required)
    bool sttEnabled{false};
    bool sttConsentGranted{false};
    std::string sttEngine{"auto"}; // "auto" | "vosk" | "whisper" | "pocketsphinx"

    // Visual Accessibility
    bool highContrast{false};
    int textScalePct{100};        // 100..200
    int cursorSize{24};           // 24 | 32 | 48
    bool magnifierEnabled{false};
    int magnifierZoomPct{200};    // 150..400
    bool reducedMotion{false};

    // Keyboard & Input Accessibility (XKB)
    bool stickyKeys{false};
    bool slowKeys{false};
    bool bounceKeys{false};
    bool mouseKeys{false};

    // Hearing & Captions
    bool visualBell{false};
    bool monoAudio{false};
    bool captionsEnabled{false};
    int captionFontSize{18};      // 14..32
};

class AccessibilityConfig {
public:
    static std::string defaultPath(const std::string& configDir);
    static void validate(AccessibilitySettings& s);
    static bool load(const std::string& path, AccessibilitySettings& out);
    static bool save(const std::string& path, const AccessibilitySettings& settings);
};

}  // namespace giri::shell

#endif  // GIRISHELL_ACCESSIBILITY_CONFIG_HPP
