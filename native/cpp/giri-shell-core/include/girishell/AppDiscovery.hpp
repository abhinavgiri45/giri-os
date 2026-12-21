#ifndef GIRISHELL_APP_DISCOVERY_HPP
#define GIRISHELL_APP_DISCOVERY_HPP

#include <string>
#include <vector>

namespace giri::shell {

struct DesktopAppEntry {
    std::string desktopId;
    std::string name;
    std::string comment;
    std::string category;
    std::string icon;
    std::string desktopFile;
    std::vector<std::string> argv;
    bool terminal{false};
};

// Tokenizes an XDG Exec= line safely: strips %f/%u/%F/%U field codes and
// rejects shell operators (;, &&, ||, |, `, $()).
std::vector<std::string> parseExecArgv(const std::string& execLine);

// Maps XDG Categories= value to Giri Launcher category bucket.
std::string mapDesktopCategory(const std::string& rawCategories);

// Checks whether an executable path exists and is executable (searches PATH).
bool executableExists(const std::string& command);

// Parses a single XDG .desktop file; returns true on valid visible Application.
bool parseDesktopFile(const std::string& path, DesktopAppEntry& out, bool checkExecutable = true);

// Discovers deduplicated, installed XDG applications from provided or standard dirs.
std::vector<DesktopAppEntry> discoverApplications(
    const std::vector<std::string>& searchDirs = {},
    bool checkExecutable = true
);

// Filters applications by category ("All" matches everything) and case-insensitive query.
std::vector<DesktopAppEntry> filterApplications(
    const std::vector<DesktopAppEntry>& apps,
    const std::string& category,
    const std::string& query
);

}  // namespace giri::shell

#endif  // GIRISHELL_APP_DISCOVERY_HPP
