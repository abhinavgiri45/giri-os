#include "girishell/StoreModel.hpp"

#include <algorithm>
#include <cctype>
#include <cerrno>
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

std::string jsonEscape(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (unsigned char c : s) {
        switch (c) {
            case '"':  out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c >= 0x20) out.push_back(static_cast<char>(c));
                break;
        }
    }
    return out;
}

std::string trim(const std::string& s) {
    std::size_t a = 0;
    while (a < s.size() && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    std::size_t b = s.size();
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

bool writeTextAtomic0600(const std::string& path, const std::string& content) {
    if (path.empty()) return false;
    struct stat st {};
    if (lstat(path.c_str(), &st) == 0 && S_ISLNK(st.st_mode)) return false;
    fs::path p(path);
    std::error_code ec;
    if (p.has_parent_path()) {
        fs::create_directories(p.parent_path(), ec);
        if (ec) return false;
    }
    std::string tmpl = path + ".tmp.XXXXXX";
    std::vector<char> buf(tmpl.begin(), tmpl.end());
    buf.push_back('\0');
    int fd = mkstemp(buf.data());
    if (fd < 0) return false;
    (void)fchmod(fd, 0600);
    const char* ptr = content.data();
    std::size_t rem = content.size();
    bool ok = true;
    while (rem > 0) {
        ssize_t n = ::write(fd, ptr, rem);
        if (n < 0) {
            if (errno == EINTR) continue;
            ok = false;
            break;
        }
        ptr += n;
        rem -= static_cast<std::size_t>(n);
    }
    if (ok && fsync(fd) != 0) ok = false;
    if (::close(fd) != 0) ok = false;
    if (!ok || std::rename(buf.data(), path.c_str()) != 0) {
        ::unlink(buf.data());
        return false;
    }
    return true;
}

std::string extractJsonString(const std::string& obj, const char* key) {
    std::string needle = std::string("\"") + key + "\"";
    std::size_t pos = obj.find(needle);
    if (pos == std::string::npos) return {};
    pos = obj.find(':', pos + needle.size());
    if (pos == std::string::npos) return {};
    pos = obj.find('"', pos + 1);
    if (pos == std::string::npos) return {};
    ++pos;
    std::string val;
    while (pos < obj.size() && obj[pos] != '"') {
        if (obj[pos] == '\\' && pos + 1 < obj.size()) {
            ++pos;
            if (obj[pos] == 'n') val.push_back('\n');
            else if (obj[pos] == 't') val.push_back('\t');
            else val.push_back(obj[pos]);
        } else {
            val.push_back(obj[pos]);
        }
        ++pos;
    }
    return val;
}

}  // namespace

const char* StoreModel::sourceBadge(PackageSourceKind src) noexcept {
    return (src == PackageSourceKind::FlatpakFlathub) ? "Flatpak (Flathub)" : "Debian APT";
}

bool StoreModel::isValidDebianPackageName(const std::string& pkg) {
    if (pkg.size() < 2 || pkg.size() > 127) {
        return false;
    }
    const unsigned char first = static_cast<unsigned char>(pkg[0]);
    if (!(std::islower(first) || std::isdigit(first))) {
        return false;
    }
    // Reject trailing '-' or '+' which apt-get interprets as install/remove modifiers (GIRI-SEC-002).
    if (pkg.back() == '-' || pkg.back() == '+') {
        return false;
    }
    if (pkg.find("..") != std::string::npos) {
        return false;
    }
    return std::all_of(pkg.begin(), pkg.end(), [](unsigned char c) {
        return std::islower(c) || std::isdigit(c) || c == '+' || c == '.' || c == '-';
    });
}

bool StoreModel::isValidFlatpakAppId(const std::string& appId) {
    if (appId.size() < 5 || appId.size() > 255) {
        return false;
    }
    if (appId.front() == '-' || appId.front() == '.' || appId.back() == '.') {
        return false;
    }
    if (appId.find("..") != std::string::npos) {
        return false;
    }
    int dots = 0;
    for (unsigned char c : appId) {
        if (c == '.') {
            ++dots;
        } else if (!(std::isalnum(c) || c == '_' || c == '-')) {
            return false;
        }
    }
    return dots >= 2;
}

std::vector<StoreAppEntry> StoreModel::parseFlatpakListOutput(const std::string& tsv, bool installedFlag) {
    std::vector<StoreAppEntry> out;
    std::istringstream iss(tsv);
    std::string line;
    while (std::getline(iss, line)) {
        if (line.empty()) continue;
        std::vector<std::string> cols;
        std::istringstream ls(line);
        std::string field;
        while (std::getline(ls, field, '\t')) {
            cols.push_back(trim(field));
        }
        if (cols.empty() || !isValidFlatpakAppId(cols[0])) {
            continue;
        }
        StoreAppEntry e;
        e.id = cols[0];
        e.title = (cols.size() > 1 && !cols[1].empty()) ? cols[1] : cols[0];
        e.summary = (cols.size() > 2) ? cols[2] : "";
        e.version = (cols.size() > 3) ? cols[3] : "";
        e.publisher = (cols.size() > 4 && !cols[4].empty()) ? cols[4] : "flathub";
        e.category = "Flatpak";
        e.source = PackageSourceKind::FlatpakFlathub;
        e.installed = installedFlag;
        out.push_back(std::move(e));
    }
    return out;
}

std::string StoreModel::sharedUserLockPath() {
    const char* xdg = std::getenv("XDG_RUNTIME_DIR");
    if (xdg && *xdg != '\0') {
        return std::string(xdg) + "/giri-pkg-tx.lock";
    }
    const char* home = std::getenv("HOME");
    if (home && *home != '\0') {
        return std::string(home) + "/.cache/giri/giri-pkg-tx.lock";
    }
    // Fail closed rather than using world-shared /tmp (GIRI-SEC-013 / SEC-016).
    return {};
}

std::string StoreModel::defaultHistoryPath(const std::string& configDir) {
    if (!configDir.empty()) {
        return configDir + "/store-history.json";
    }
    const char* xdg = std::getenv("XDG_CONFIG_HOME");
    if (xdg && *xdg != '\0') {
        return std::string(xdg) + "/giri/store-history.json";
    }
    const char* home = std::getenv("HOME");
    if (home && *home != '\0') {
        return std::string(home) + "/.config/giri/store-history.json";
    }
    return {};
}

std::vector<StoreHistoryEntry> StoreModel::loadHistory(const std::string& path) {
    std::vector<StoreHistoryEntry> out;
    if (path.empty()) return out;
    struct stat st {};
    if (lstat(path.c_str(), &st) != 0 || S_ISLNK(st.st_mode) || !S_ISREG(st.st_mode)) {
        return out;
    }
    std::ifstream ifs(path);
    if (!ifs.is_open()) return out;
    std::ostringstream oss;
    oss << ifs.rdbuf();
    const std::string raw = oss.str();

    std::size_t pos = 0;
    while (true) {
        const std::size_t start = raw.find('{', pos);
        if (start == std::string::npos) break;
        const std::size_t end = raw.find('}', start + 1);
        if (end == std::string::npos) break;
        const std::string obj = raw.substr(start, end - start + 1);
        pos = end + 1;

        StoreHistoryEntry e;
        e.timestampUtc = extractJsonString(obj, "timestamp_utc");
        e.action = extractJsonString(obj, "action");
        e.source = extractJsonString(obj, "source");
        e.appId = extractJsonString(obj, "app_id");
        e.detail = extractJsonString(obj, "detail");
        e.ok = (obj.find("\"ok\": true") != std::string::npos || obj.find("\"ok\":true") != std::string::npos);
        if (!e.appId.empty() && !e.action.empty()) {
            out.push_back(std::move(e));
        }
    }
    return out;
}

bool StoreModel::appendHistoryAtomic(const std::string& path, const StoreHistoryEntry& entry, std::size_t maxEntries) {
    auto list = loadHistory(path);
    list.insert(list.begin(), entry);
    if (maxEntries > 0 && list.size() > maxEntries) {
        list.resize(maxEntries);
    }
    std::ostringstream oss;
    oss << "[\n";
    for (std::size_t i = 0; i < list.size(); ++i) {
        const auto& e = list[i];
        oss << "  {\n"
            << "    \"timestamp_utc\": \"" << jsonEscape(e.timestampUtc) << "\",\n"
            << "    \"action\": \"" << jsonEscape(e.action) << "\",\n"
            << "    \"source\": \"" << jsonEscape(e.source) << "\",\n"
            << "    \"app_id\": \"" << jsonEscape(e.appId) << "\",\n"
            << "    \"ok\": " << (e.ok ? "true" : "false") << ",\n"
            << "    \"detail\": \"" << jsonEscape(e.detail) << "\"\n"
            << "  }" << (i + 1 < list.size() ? "," : "") << "\n";
    }
    oss << "]\n";
    return writeTextAtomic0600(path, oss.str());
}

}  // namespace girishell
