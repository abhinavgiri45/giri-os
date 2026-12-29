#include "girishell/CalamaresConfigValidator.hpp"

#include <filesystem>
#include <fstream>
#include <sstream>

namespace fs = std::filesystem;

namespace girishell {
namespace {

bool readFile(const fs::path& p, std::string& out) {
    std::ifstream ifs(p);
    if (!ifs.is_open()) return false;
    std::ostringstream oss;
    oss << ifs.rdbuf();
    out = oss.str();
    return true;
}

std::string extractQuotedOrBareValue(const std::string& text, const std::string& key) {
    std::istringstream iss(text);
    std::string line;
    while (std::getline(iss, line)) {
        const std::size_t pos = line.find(key + ":");
        if (pos == std::string::npos) continue;
        std::string val = line.substr(pos + key.size() + 1);
        const auto s = val.find_first_not_of(" \t");
        if (s == std::string::npos) return {};
        val = val.substr(s);
        const auto e = val.find_last_not_of(" \t\r\n");
        if (e != std::string::npos) val.resize(e + 1);
        if (val.size() >= 2 && val.front() == '"' && val.back() == '"') {
            val = val.substr(1, val.size() - 2);
        }
        return val;
    }
    return {};
}

}  // namespace

CalamaresValidationReport CalamaresConfigValidator::validateDirectory(const std::string& calamaresDir) {
    CalamaresValidationReport r;
    const fs::path root(calamaresDir);
    std::string settings;
    if (!readFile(root / "settings.conf", settings)) {
        r.errors.push_back("Missing settings.conf");
        return r;
    }
    for (const char* mod : {"welcome", "locale", "keyboard", "partition", "users", "summary", "finished", "shellprocess@giri-cleanup", "bootloader"}) {
        if (settings.find(mod) == std::string::npos) {
            r.errors.push_back(std::string("settings.conf missing required module: ") + mod);
        }
    }

    const fs::path brandDir = root / "branding" / "giri";
    std::string brandDesc;
    if (!readFile(brandDir / "branding.desc", brandDesc)) {
        r.errors.push_back("Missing branding/giri/branding.desc");
    } else {
        for (const char* imgKey : {"productLogo", "productIcon", "productWelcome"}) {
            const std::string file = extractQuotedOrBareValue(brandDesc, imgKey);
            if (file.empty()) {
                r.errors.push_back(std::string("branding.desc missing image key: ") + imgKey);
            } else if (!fs::is_regular_file(brandDir / file)) {
                r.errors.push_back(std::string("branding.desc referenced asset missing: ") + file);
            }
        }
    }

    std::string users;
    if (!readFile(root / "modules" / "users.conf", users)) {
        r.errors.push_back("Missing modules/users.conf");
    } else {
        if (users.find("doAutologin:     false") == std::string::npos &&
            users.find("doAutologin: false") == std::string::npos) {
            r.errors.push_back("modules/users.conf must disable autologin (doAutologin: false)");
        }
        if (users.find("autologin") != std::string::npos && users.find("- autologin") != std::string::npos) {
            r.errors.push_back("modules/users.conf must not add installed users to the autologin group");
        }
    }

    std::string cleanup;
    if (!readFile(root / "modules" / "shellprocess-giri-cleanup.conf", cleanup)) {
        r.errors.push_back("Missing modules/shellprocess-giri-cleanup.conf");
    } else {
        if (cleanup.find("/etc/sudoers.d/giri-live") == std::string::npos ||
            cleanup.find("/etc/sudoers.d/live") == std::string::npos) {
            r.errors.push_back("shellprocess-giri-cleanup.conf must remove both giri-live and live sudoers files");
        }
        if (cleanup.find("visudo -c") == std::string::npos) {
            r.errors.push_back("shellprocess-giri-cleanup.conf must verify sudoers via visudo -c");
        }
        if (cleanup.find("autologin-user") == std::string::npos) {
            r.errors.push_back("shellprocess-giri-cleanup.conf must strip LightDM autologin keys");
        }
    }

    std::string bootloader;
    if (!readFile(root / "modules" / "bootloader.conf", bootloader)) {
        r.errors.push_back("Missing modules/bootloader.conf");
    } else if (bootloader.find("installEFIFallback: true") == std::string::npos) {
        r.warnings.push_back("modules/bootloader.conf should enable installEFIFallback: true for broad UEFI compatibility");
    }

    std::string packages;
    if (!readFile(root / "modules" / "packages.conf", packages)) {
        r.warnings.push_back("Missing modules/packages.conf (live-only cleanup packages not declared)");
    } else if (packages.find("calamares") == std::string::npos) {
        r.warnings.push_back("modules/packages.conf should remove calamares post-install");
    }

    r.ok = r.errors.empty();
    return r;
}

}  // namespace girishell
