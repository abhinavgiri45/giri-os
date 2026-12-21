#ifndef GIRISHELL_CONFIG_STORE_HPP
#define GIRISHELL_CONFIG_STORE_HPP

#include <string>

#include "girishell/DockModel.hpp"
#include "girishell/PersonalizationConfig.hpp"

namespace giri::shell {

// Atomic, symlink-safe (0600) per-user JSON configuration persistence matching
// ~/.config/giri/{appearance,desktop,dock-pins}.json.
class ConfigStore {
public:
    explicit ConfigStore(std::string configDir = {});

    const std::string& configDir() const noexcept { return m_configDir; }
    std::string appearancePath() const;
    std::string desktopPath() const;
    std::string dockPinsPath() const;

    bool load(PersonalizationConfig& cfg, DockModel& dock) const;
    bool save(const PersonalizationConfig& cfg, const DockModel& dock) const;

    static bool atomicWriteFile(const std::string& path, const std::string& content);

private:
    std::string m_configDir;
};

}  // namespace giri::shell

#endif  // GIRISHELL_CONFIG_STORE_HPP
