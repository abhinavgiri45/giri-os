#include "girishell/AppDiscovery.hpp"
#include "girishell/DockModel.hpp"
#include "girishell/FirstBootModel.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>

#if defined(__linux__) || defined(__unix__)
#  include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace giri::shell {

namespace {

std::string trimCopy(const std::string& s) {
    std::size_t a = 0;
    while (a < s.size() && std::isspace(static_cast<unsigned char>(s[a]))) {
        ++a;
    }
    std::size_t b = s.size();
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) {
        --b;
    }
    return s.substr(a, b - a);
}

std::string lowerAscii(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return s;
}

bool containsShellOperator(const std::string& tok) {
    if (tok == ";" || tok == "|" || tok == "||" || tok == "&&" || tok == "&" || tok == ">" || tok == ">>" || tok == "<") {
        return true;
    }
    return tok.find('`') != std::string::npos || tok.find("$(") != std::string::npos || tok.find(';') != std::string::npos;
}

bool isFieldCode(const std::string& tok) {
    return tok.size() == 2 && tok[0] == '%' && std::isalpha(static_cast<unsigned char>(tok[1]));
}

bool desktopListMatchesCurrent(const std::string& rawList, const std::vector<std::string>& currentDesktops) {
    std::stringstream ss(rawList);
    std::string item;
    while (std::getline(ss, item, ';')) {
        const std::string val = lowerAscii(trimCopy(item));
        if (val.empty()) {
            continue;
        }
        for (const auto& cur : currentDesktops) {
            if (val == cur) {
                return true;
            }
        }
    }
    return false;
}

std::vector<std::string> currentDesktopNames() {
    std::vector<std::string> out = {"girispace"};
    if (const char* env = std::getenv("XDG_CURRENT_DESKTOP"); env && env[0] != '\0') {
        std::stringstream ss(env);
        std::string item;
        while (std::getline(ss, item, ':')) {
            const std::string low = lowerAscii(trimCopy(item));
            if (!low.empty() && std::find(out.begin(), out.end(), low) == out.end()) {
                out.push_back(low);
            }
        }
    }
    return out;
}

bool isCuratedHiddenSystemUtility(const std::string& desktopIdLower) {
    static const std::set<std::string> kHidden = {
        "picom",
        "obconf",
        "lightdm-gtk-greeter-settings",
        "rofi",
        "rofi-theme-selector",
        "org.xfce.mousepad",
        "org.xfce.mousepad-settings",
        "mousepad",
        "display-im6.q16",
        "kdesystemsettings",
        "systemsettings",
        "thunar-settings",
        "thunar-volman-settings",
        "thunar-bulk-rename",
        "install-debian",
        "calamares",
        "install-giri",
        "nm-connection-editor",
        "pavucontrol",
        "winetricks",
    };
    if (desktopIdLower == "giri-welcome") {
        std::string userFlag;
        if (const char* xdg = std::getenv("XDG_CONFIG_HOME"); xdg && xdg[0] != '\0') {
            userFlag = std::string(xdg) + "/giri/first-boot-done";
        } else if (const char* home = std::getenv("HOME"); home && home[0] != '\0') {
            userFlag = std::string(home) + "/.config/giri/first-boot-done";
        }
        if (girishell::FirstBootModel::isCompleted(userFlag, "/var/lib/giri/first-boot-done")) {
            return true;
        }
    }
    return kHidden.count(desktopIdLower) > 0U;
}

std::string rawDesktopStem(const fs::path& p) {
    return lowerAscii(p.stem().string());
}

}  // namespace

std::vector<std::string> parseExecArgv(const std::string& execLine) {
    std::vector<std::string> tokens;
    std::string cur;
    bool inSingle = false;
    bool inDouble = false;
    bool escaped = false;

    for (char ch : execLine) {
        if (escaped) {
            cur.push_back(ch);
            escaped = false;
            continue;
        }
        if (ch == '\\' && !inSingle) {
            escaped = true;
            continue;
        }
        if (ch == '\'' && !inDouble) {
            inSingle = !inSingle;
            continue;
        }
        if (ch == '"' && !inSingle) {
            inDouble = !inDouble;
            continue;
        }
        if (!inSingle && !inDouble && std::isspace(static_cast<unsigned char>(ch))) {
            if (!cur.empty()) {
                tokens.push_back(cur);
                cur.clear();
            }
            continue;
        }
        cur.push_back(ch);
    }
    if (!cur.empty()) {
        tokens.push_back(cur);
    }
    if (inSingle || inDouble || escaped) {
        return {};
    }

    std::vector<std::string> cleaned;
    cleaned.reserve(tokens.size());
    for (const auto& tok : tokens) {
        if (containsShellOperator(tok)) {
            return {};
        }
        if (isFieldCode(tok)) {
            continue;
        }
        cleaned.push_back(tok);
    }
    return cleaned;
}

std::string mapDesktopCategory(const std::string& rawCategories) {
    std::stringstream ss(rawCategories);
    std::string item;
    while (std::getline(ss, item, ';')) {
        const std::string key = lowerAscii(trimCopy(item));
        if (key == "system" || key == "utility" || key == "core" || key == "package") {
            return "System";
        }
        if (key == "development" || key == "ide" || key == "programming") {
            return "Dev";
        }
        if (key == "audiovideo" || key == "audio" || key == "video" || key == "graphics" ||
            key == "game" || key == "network" || key == "webbrowser") {
            return "Media";
        }
        if (key == "settings" || key == "desktopsettings" || key == "hardware") {
            return "Settings";
        }
        if (key == "office") {
            return "Office";
        }
    }
    return "Other";
}

bool executableExists(const std::string& command) {
    if (command.empty()) {
        return false;
    }
    if (command.find('/') != std::string::npos) {
#if defined(__linux__) || defined(__unix__)
        return ::access(command.c_str(), X_OK) == 0;
#else
        std::error_code ec;
        return fs::is_regular_file(command, ec);
#endif
    }
    const char* pathEnv = std::getenv("PATH");
    if (!pathEnv || pathEnv[0] == '\0') {
        return false;
    }
    std::stringstream ss(pathEnv);
    std::string dir;
#if defined(_WIN32)
    const char sep = ';';
#else
    const char sep = ':';
#endif
    while (std::getline(ss, dir, sep)) {
        if (dir.empty()) {
            continue;
        }
        const fs::path cand = fs::path(dir) / command;
#if defined(__linux__) || defined(__unix__)
        if (::access(cand.c_str(), X_OK) == 0) {
            return true;
        }
#else
        std::error_code ec;
        if (fs::is_regular_file(cand, ec)) {
            return true;
        }
#endif
    }
    return false;
}

bool parseDesktopFile(const std::string& path, DesktopAppEntry& out, bool checkExecutable) {
    std::ifstream ifs(path);
    if (!ifs.is_open()) {
        return false;
    }

    bool inEntry = false;
    std::string type = "Application";
    std::string name;
    std::string comment;
    std::string execRaw;
    std::string tryExec;
    std::string categories;
    std::string icon;
    std::string onlyShowIn;
    std::string notShowIn;
    bool hidden = false;
    bool noDisplay = false;
    bool terminal = false;

    std::string line;
    while (std::getline(ifs, line)) {
        const std::string trimmed = trimCopy(line);
        if (trimmed.empty() || trimmed[0] == '#') {
            continue;
        }
        if (trimmed.front() == '[' && trimmed.back() == ']') {
            if (inEntry) {
                break;
            }
            inEntry = (trimmed == "[Desktop Entry]");
            continue;
        }
        if (!inEntry) {
            continue;
        }
        const auto eq = trimmed.find('=');
        if (eq == std::string::npos) {
            continue;
        }
        const std::string key = trimCopy(trimmed.substr(0, eq));
        if (key.find('[') != std::string::npos) {
            continue;
        }
        const std::string val = trimCopy(trimmed.substr(eq + 1));
        if (key == "Type") {
            type = val;
        } else if (key == "Name" && name.empty()) {
            name = val;
        } else if (key == "Comment" && comment.empty()) {
            comment = val;
        } else if (key == "Exec" && execRaw.empty()) {
            execRaw = val;
        } else if (key == "TryExec" && tryExec.empty()) {
            tryExec = val;
        } else if (key == "Categories" && categories.empty()) {
            categories = val;
        } else if (key == "Icon" && icon.empty()) {
            icon = val;
        } else if (key == "OnlyShowIn" && onlyShowIn.empty()) {
            onlyShowIn = val;
        } else if (key == "NotShowIn" && notShowIn.empty()) {
            notShowIn = val;
        } else if (key == "Hidden") {
            hidden = (lowerAscii(val) == "true");
        } else if (key == "NoDisplay") {
            noDisplay = (lowerAscii(val) == "true");
        } else if (key == "Terminal") {
            terminal = (lowerAscii(val) == "true");
        }
    }

    if (type != "Application" || hidden || noDisplay || name.empty() || execRaw.empty()) {
        return false;
    }
    const auto desktops = currentDesktopNames();
    if (!onlyShowIn.empty() && !desktopListMatchesCurrent(onlyShowIn, desktops)) {
        return false;
    }
    if (!notShowIn.empty() && desktopListMatchesCurrent(notShowIn, desktops)) {
        return false;
    }
    if (checkExecutable && !tryExec.empty() && !executableExists(tryExec)) {
        return false;
    }
    std::vector<std::string> argv = parseExecArgv(execRaw);
    if (argv.empty()) {
        return false;
    }
    if (checkExecutable && !executableExists(argv[0])) {
        return false;
    }

    out = DesktopAppEntry{};
    out.desktopId = DockModel::normalizeAppId(path);
    out.name = name;
    out.comment = comment.empty() ? "Installed Application" : comment;
    out.category = mapDesktopCategory(categories);
    out.icon = icon;
    out.desktopFile = path;
    out.argv = std::move(argv);
    out.terminal = terminal;
    return true;
}

std::vector<DesktopAppEntry> discoverApplications(
    const std::vector<std::string>& searchDirs,
    bool checkExecutable
) {
    std::vector<std::string> dirs = searchDirs;
    const bool usingDefaultDirs = dirs.empty();
    if (usingDefaultDirs) {
        if (const char* xdgHome = std::getenv("XDG_DATA_HOME"); xdgHome && xdgHome[0] != '\0') {
            dirs.push_back(std::string(xdgHome) + "/applications");
        } else if (const char* home = std::getenv("HOME"); home && home[0] != '\0') {
            dirs.push_back(std::string(home) + "/.local/share/applications");
        }
        if (const char* xdgDirs = std::getenv("XDG_DATA_DIRS"); xdgDirs && xdgDirs[0] != '\0') {
            std::stringstream ss(xdgDirs);
            std::string d;
            while (std::getline(ss, d, ':')) {
                if (!d.empty()) {
                    const std::string cand = d + "/applications";
                    if (std::find(dirs.begin(), dirs.end(), cand) == dirs.end()) {
                        dirs.push_back(cand);
                    }
                }
            }
        }
        for (const char* sysDir : {"/usr/local/share/applications", "/usr/share/applications"}) {
            if (std::find(dirs.begin(), dirs.end(), sysDir) == dirs.end()) {
                dirs.emplace_back(sysDir);
            }
        }
    }

    std::vector<DesktopAppEntry> apps;
    std::set<std::string> seenDesktopIds;
    std::set<std::string> seenNames;
    for (const auto& dir : dirs) {
        std::error_code ec;
        if (!fs::is_directory(dir, ec)) {
            continue;
        }
        std::vector<fs::path> entries;
        for (const auto& it : fs::directory_iterator(dir, ec)) {
            if (it.is_regular_file(ec) && it.path().extension() == ".desktop") {
                entries.push_back(it.path());
            }
        }
        std::sort(entries.begin(), entries.end());
        for (const auto& p : entries) {
            const std::string desktopStem = rawDesktopStem(p);
            // XDG Desktop Entry Spec: higher-priority dirs mask lower-priority IDs even when Hidden/NoDisplay=true.
            if (!seenDesktopIds.insert(desktopStem).second) {
                continue;
            }
            if (usingDefaultDirs && isCuratedHiddenSystemUtility(desktopStem)) {
                continue;
            }
            DesktopAppEntry entry;
            if (!parseDesktopFile(p.string(), entry, checkExecutable)) {
                continue;
            }
            const std::string key = lowerAscii(entry.name);
            if (seenNames.insert(key).second) {
                apps.push_back(std::move(entry));
            }
        }
    }

    std::sort(apps.begin(), apps.end(), [](const DesktopAppEntry& a, const DesktopAppEntry& b) {
        return lowerAscii(a.name) < lowerAscii(b.name);
    });
    return apps;
}

std::vector<DesktopAppEntry> filterApplications(
    const std::vector<DesktopAppEntry>& apps,
    const std::string& category,
    const std::string& query
) {
    const std::string qLow = lowerAscii(trimCopy(query));
    std::vector<DesktopAppEntry> out;
    for (const auto& a : apps) {
        if (!category.empty() && category != "All" && a.category != category) {
            continue;
        }
        if (!qLow.empty()) {
            const bool matchName = lowerAscii(a.name).find(qLow) != std::string::npos;
            const bool matchDesc = lowerAscii(a.comment).find(qLow) != std::string::npos;
            if (!matchName && !matchDesc) {
                continue;
            }
        }
        out.push_back(a);
    }
    return out;
}

}  // namespace giri::shell
