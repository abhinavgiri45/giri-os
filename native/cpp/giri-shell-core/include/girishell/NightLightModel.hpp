#pragma once

#include <string>
#include <vector>

namespace girishell {

struct NightLightPreset {
    std::string key;
    std::string name;
    int kelvin = 6500;
    std::string gamma;
    std::string description;
};

struct NightLightConfig {
    bool enabled = false;
    std::string mode = "manual";
    std::string currentPreset = "day";
    std::string scheduleStart = "20:00";
    std::string scheduleEnd = "07:00";
};

class NightLightModel {
public:
    static const std::vector<NightLightPreset>& presets();
    static bool findPreset(const std::string& key, NightLightPreset& outPreset);
    static bool isValidGamma(const std::string& gamma);

    static bool loadConfig(const std::string& path, NightLightConfig& outCfg);
    static bool saveConfigAtomic(const std::string& path, const NightLightConfig& cfg);
    static bool applyPreset(NightLightConfig& cfg, const std::string& presetKey);
    static std::string toggle(NightLightConfig& cfg);
};

} // namespace girishell
