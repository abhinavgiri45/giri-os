#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace girishell {

enum class FirstBootStep {
    Welcome = 0,
    Language = 1,
    Region = 2,
    Keyboard = 3,
    Network = 4,
    TimeZone = 5,
    UserSetup = 6,
    Appearance = 7,
    DesktopProfile = 8,
    Privacy = 9,
    Summary = 10,
    Count = 11
};

struct FirstBootConfig {
    int schemaVersion = 1;
    std::string language = "English (United States)";
    std::string region = "India (IN)";
    std::string keyboard = "US Standard (QWERTY)";
    std::string timezone = "Asia/Kolkata";
    std::string username;
    std::string fullname;
    bool accountAlreadyProvisioned = false;
    bool privacyTelemetry = false;
    bool privacyCrashReports = false;
    std::string themeMode = "dark";
    std::string desktopProfile = "modern";
    std::string wallpaperChoice = "giri-os-default-dark.png";
    bool reducedMotion = false;
    int lastCompletedStep = -1;
};

struct FirstBootValidationResult {
    bool ok = false;
    std::string error;
};

class FirstBootModel {
public:
    static std::size_t stepCount();
    static const char* stepTitle(std::size_t index);
    static bool isLiveSessionFromPaths(const std::string& procCmdline,
                                       bool runLiveExists,
                                       bool libLiveExists);
    static bool isLiveSession();

    static bool isSafeUsername(const std::string& username);
    static bool isSafeToken(const std::string& value, std::size_t maxLen = 128);

    // Returns steps to display; skips UserSetup when installer already created a user.
    static std::vector<FirstBootStep> activeSteps(const FirstBootConfig& cfg);

    static FirstBootValidationResult validate(const FirstBootConfig& cfg);

    // Serializes versioned JSON config without storing plaintext passwords.
    static std::string toJson(const FirstBootConfig& cfg);
    static bool loadFromFile(const std::string& path, FirstBootConfig& outCfg);
    static bool saveToFileAtomic(const std::string& path, const FirstBootConfig& cfg);
    static bool writeCompletionFlag(const std::string& userFlagPath,
                                    const std::string& systemFlagPath,
                                    bool liveSession);
    static bool isCompleted(const std::string& userFlagPath,
                            const std::string& systemFlagPath);
};

} // namespace girishell
