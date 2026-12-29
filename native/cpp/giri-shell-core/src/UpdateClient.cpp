#include "girishell/UpdateClient.hpp"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>
#include <vector>

namespace fs = std::filesystem;

namespace girishell {
namespace {

std::string trimCopy(const std::string& s) {
    std::size_t start = 0;
    while (start < s.size() && std::isspace(static_cast<unsigned char>(s[start]))) {
        ++start;
    }
    std::size_t end = s.size();
    while (end > start && std::isspace(static_cast<unsigned char>(s[end - 1]))) {
        --end;
    }
    return s.substr(start, end - start);
}

std::string stripQuotes(const std::string& s) {
    if (s.size() >= 2 && ((s.front() == '"' && s.back() == '"') || (s.front() == '\'' && s.back() == '\''))) {
        return s.substr(1, s.size() - 2);
    }
    return s;
}

std::string jsonEscape(const std::string& input) {
    std::string out;
    out.reserve(input.size() + 8);
    for (unsigned char ch : input) {
        switch (ch) {
            case '"':  out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (ch >= 0x20) {
                    out.push_back(static_cast<char>(ch));
                }
                break;
        }
    }
    return out;
}

bool toLowerContains(const std::string& haystack, const std::string& needle) {
    std::string h = haystack;
    std::string n = needle;
    std::transform(h.begin(), h.end(), h.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    std::transform(n.begin(), n.end(), n.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return h.find(n) != std::string::npos;
}

bool writeTextAtomic0600(const std::string& path, const std::string& content) {
    if (path.empty()) {
        return false;
    }
    struct stat st {};
    if (lstat(path.c_str(), &st) == 0 && S_ISLNK(st.st_mode)) {
        return false;
    }
    fs::path p(path);
    std::error_code ec;
    if (p.has_parent_path()) {
        fs::create_directories(p.parent_path(), ec);
        if (ec) {
            return false;
        }
    }
    std::string tmpl = path + ".tmp.XXXXXX";
    std::vector<char> buf(tmpl.begin(), tmpl.end());
    buf.push_back('\0');
    int fd = mkstemp(buf.data());
    if (fd < 0) {
        return false;
    }
    (void)fchmod(fd, 0600);
    const char* ptr = content.data();
    std::size_t rem = content.size();
    bool ok = true;
    while (rem > 0) {
        ssize_t n = ::write(fd, ptr, rem);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            ok = false;
            break;
        }
        ptr += n;
        rem -= static_cast<std::size_t>(n);
    }
    if (ok && fsync(fd) != 0) {
        ok = false;
    }
    if (::close(fd) != 0) {
        ok = false;
    }
    if (!ok || std::rename(buf.data(), path.c_str()) != 0) {
        ::unlink(buf.data());
        return false;
    }
    return true;
}

bool extractStringField(const std::string& json, const char* key, std::string& outVal) {
    std::string needle = std::string("\"") + key + "\"";
    std::size_t pos = json.find(needle);
    if (pos == std::string::npos) {
        return false;
    }
    pos = json.find(':', pos + needle.size());
    if (pos == std::string::npos) {
        return false;
    }
    ++pos;
    while (pos < json.size() && std::isspace(static_cast<unsigned char>(json[pos]))) {
        ++pos;
    }
    if (pos >= json.size() || json[pos] != '"') {
        return false;
    }
    ++pos;
    std::string val;
    while (pos < json.size() && json[pos] != '"') {
        if (json[pos] == '\\' && pos + 1 < json.size()) {
            ++pos;
        }
        val.push_back(json[pos]);
        ++pos;
    }
    if (pos >= json.size()) {
        return false;
    }
    outVal = val;
    return true;
}

} // namespace

UpdateOperationLock::UpdateOperationLock(std::string lockPath)
    : m_lockPath(std::move(lockPath)) {}

UpdateOperationLock::~UpdateOperationLock() {
    release();
}

bool UpdateOperationLock::acquire() {
    if (m_held || m_lockPath.empty()) {
        return m_held;
    }
    fs::path p(m_lockPath);
    std::error_code ec;
    if (p.has_parent_path()) {
        fs::create_directories(p.parent_path(), ec);
    }
    int fd = ::open(m_lockPath.c_str(), O_CREAT | O_RDWR | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (fd < 0) {
        return false;
    }
    if (::flock(fd, LOCK_EX | LOCK_NB) != 0) {
        ::close(fd);
        return false;
    }
    m_fd = fd;
    m_held = true;
    return true;
}

void UpdateOperationLock::release() {
    if (m_fd >= 0) {
        (void)::flock(m_fd, LOCK_UN);
        ::close(m_fd);
        m_fd = -1;
    }
    m_held = false;
}

UpdateClient::UpdateClient(std::string rootPrefix, std::string historyPath)
    : m_rootPrefix(std::move(rootPrefix)), m_historyPath(std::move(historyPath)) {
    if (m_historyPath.empty()) {
        const char* home = std::getenv("HOME");
        if (::geteuid() == 0) {
            m_historyPath = prefixedPath("/var/log/giri-update/history.json");
        } else if (home && *home != '\0') {
            m_historyPath = std::string(home) + "/.local/share/giri-update/history.json";
        }
    }
}

std::string UpdateClient::prefixedPath(const char* absPath) const {
    if (m_rootPrefix.empty()) {
        return std::string(absPath);
    }
    std::string prefix = m_rootPrefix;
    while (!prefix.empty() && prefix.back() == '/') {
        prefix.pop_back();
    }
    return prefix + absPath;
}

OsReleaseInfo UpdateClient::readOsRelease() const {
    OsReleaseInfo info;
    std::ifstream ifs(prefixedPath("/etc/os-release"));
    if (!ifs.is_open()) {
        return info;
    }
    auto toLower = [](std::string s) {
        std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
            return static_cast<char>(std::tolower(c));
        });
        return s;
    };
    auto isKnownDebianCodename = [](const std::string& c) {
        return c == "bullseye" || c == "bookworm" || c == "trixie" || c == "forky" || c == "sid";
    };
    std::string line;
    std::string versionCodename;
    while (std::getline(ifs, line)) {
        std::string trimmed = trimCopy(line);
        if (trimmed.empty() || trimmed[0] == '#') {
            continue;
        }
        std::size_t eq = trimmed.find('=');
        if (eq == std::string::npos) {
            continue;
        }
        std::string key = trimCopy(trimmed.substr(0, eq));
        std::string val = stripQuotes(trimCopy(trimmed.substr(eq + 1)));
        if (key == "NAME") info.name = val;
        else if (key == "VERSION") info.version = val;
        else if (key == "ID") info.id = val;
        else if (key == "ID_LIKE") info.idLike = val;
        else if (key == "VERSION_ID") info.versionId = val;
        else if (key == "DEBIAN_CODENAME") info.debianCodename = toLower(val);
        else if (key == "VERSION_CODENAME") versionCodename = toLower(val);
    }
    if (info.debianCodename.empty() && isKnownDebianCodename(versionCodename)) {
        info.debianCodename = versionCodename;
    }
    if (info.debianCodename.empty()) {
        std::ifstream dvIfs(prefixedPath("/etc/debian_version"));
        std::string dv;
        if (dvIfs.is_open() && std::getline(dvIfs, dv)) {
            dv = toLower(trimCopy(dv));
            if (dv.rfind("11", 0) == 0 && (dv.size() == 2 || dv[2] == '.')) info.debianCodename = "bullseye";
            else if (dv.rfind("12", 0) == 0 && (dv.size() == 2 || dv[2] == '.')) info.debianCodename = "bookworm";
            else if (dv.rfind("13", 0) == 0 && (dv.size() == 2 || dv[2] == '.')) info.debianCodename = "trixie";
            else if (dv.rfind("14", 0) == 0 && (dv.size() == 2 || dv[2] == '.')) info.debianCodename = "forky";
            else if (isKnownDebianCodename(dv)) info.debianCodename = dv;
        }
    }
    if (info.debianCodename.empty()) {
        info.debianCodename = versionCodename;
    }
    return info;
}

AptSourcesAudit UpdateClient::inspectAptSources() const {
    static constexpr const char* kOfficialMirrors[] = {
        "deb.debian.org",
        "security.debian.org",
        "archive.debian.org",
        "ftp.debian.org"
    };

    AptSourcesAudit audit;
    std::vector<std::string> files;
    std::string mainList = prefixedPath("/etc/apt/sources.list");
    std::error_code ec;
    if (fs::is_regular_file(mainList, ec)) {
        files.push_back(mainList);
    }
    std::string dirPath = prefixedPath("/etc/apt/sources.list.d");
    if (fs::is_directory(dirPath, ec)) {
        for (const auto& ent : fs::directory_iterator(dirPath, ec)) {
            if (!ent.is_regular_file()) {
                continue;
            }
            std::string ext = ent.path().extension().string();
            if (ext == ".list" || ext == ".sources") {
                files.push_back(ent.path().string());
            }
        }
    }
    std::sort(files.begin(), files.end());
    audit.filesChecked = files;

    for (const auto& file : files) {
        std::ifstream ifs(file);
        if (!ifs.is_open()) {
            continue;
        }
        std::string line;
        int lineNo = 0;
        while (std::getline(ifs, line)) {
            ++lineNo;
            std::string trimmed = trimCopy(line);
            if (trimmed.empty() || trimmed[0] == '#') {
                continue;
            }
            audit.sources.push_back({file, lineNo, trimmed});
            if (toLowerContains(trimmed, "trusted=yes") ||
                toLowerContains(trimmed, "allow-insecure") ||
                toLowerContains(trimmed, "check-valid-until=false") ||
                toLowerContains(trimmed, "allow-unauthenticated")) {
                audit.summary += " WARNING: Insecure APT option detected in " + file + ":" + std::to_string(lineNo) + ".";
            }
            if (toLowerContains(trimmed, "http://")) {
                audit.summary += " NOTE: Plain HTTP mirror in " + file + ":" + std::to_string(lineNo) + " (GPG signatures still required).";
            }
            for (const char* mirror : kOfficialMirrors) {
                const std::string mStr = std::string(mirror);
                if (trimmed.find("https://" + mStr + "/") != std::string::npos ||
                    trimmed.find("https://" + mStr + " ") != std::string::npos ||
                    trimmed.find("http://" + mStr + "/") != std::string::npos ||
                    trimmed.find("http://" + mStr + " ") != std::string::npos) {
                    audit.officialDebianActive = true;
                }
            }
            if (trimmed.find("repo.girios.org") != std::string::npos) {
                audit.customGiriActive = true;
            }
        }
    }

    std::string prefix = audit.officialDebianActive
        ? "Official Debian 12 Bookworm repositories active."
        : "No official Debian mirrors detected.";
    prefix += audit.customGiriActive
        ? " Custom Giri OS repository mirror is active."
        : " Custom Giri OS repository mirror is not active (using upstream Debian).";
    audit.summary = prefix + audit.summary;
    return audit;
}

std::vector<KeyringEntry> UpdateClient::inspectKeyrings() const {
    std::vector<KeyringEntry> entries;
    const std::string dirs[2] = {
        prefixedPath("/etc/apt/trusted.gpg.d"),
        prefixedPath("/usr/share/keyrings")
    };
    for (const auto& d : dirs) {
        std::error_code ec;
        if (!fs::is_directory(d, ec)) {
            continue;
        }
        for (const auto& ent : fs::directory_iterator(d, ec)) {
            if (!ent.is_regular_file()) {
                continue;
            }
            std::string ext = ent.path().extension().string();
            if (ext == ".gpg" || ext == ".asc") {
                std::error_code sec;
                std::uint64_t sz = static_cast<std::uint64_t>(ent.file_size(sec));
                entries.push_back({ent.path().string(), ent.path().filename().string(), sec ? 0 : sz});
            }
        }
    }
    std::sort(entries.begin(), entries.end(), [](const KeyringEntry& a, const KeyringEntry& b) {
        return a.name < b.name;
    });
    return entries;
}

DiskSpaceStatus UpdateClient::checkDiskSpace(const std::string& targetPath) const {
    DiskSpaceStatus status;
    std::string probe = m_rootPrefix.empty() ? targetPath : m_rootPrefix;
    struct statvfs vfs {};
    if (::statvfs(probe.c_str(), &vfs) != 0) {
        status.checked = false;
        status.message = "Unable to query filesystem free space.";
        return status;
    }
    const std::uint64_t bsize = static_cast<std::uint64_t>(vfs.f_frsize);
    status.checked = true;
    status.freeMiB = (static_cast<std::uint64_t>(vfs.f_bavail) * bsize) / (1024ULL * 1024ULL);
    status.totalMiB = (static_cast<std::uint64_t>(vfs.f_blocks) * bsize) / (1024ULL * 1024ULL);
    status.sufficient = status.freeMiB >= kMinFreeSpaceMiB;
    status.message = status.sufficient
        ? "Sufficient disk space for system updates."
        : "Insufficient disk space (minimum 2048 MiB required).";
    return status;
}

bool UpdateClient::isRebootRequired() const {
    std::error_code ec;
    return fs::exists(prefixedPath("/var/run/reboot-required"), ec);
}

bool UpdateClient::isPolkitPolicyInstalled() const {
    std::error_code ec;
    return fs::is_regular_file(prefixedPath("/usr/share/polkit-1/actions/com.girios.updater.policy"), ec);
}

const char* UpdateClient::channelName(UpdateChannel ch) noexcept {
    switch (ch) {
        case UpdateChannel::Beta: return "beta";
        case UpdateChannel::Nightly: return "nightly";
        case UpdateChannel::Stable:
        default: return "stable";
    }
}

bool UpdateClient::parseChannel(const std::string& name, UpdateChannel& out) noexcept {
    std::string low = trimCopy(name);
    std::transform(low.begin(), low.end(), low.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (low == "stable") {
        out = UpdateChannel::Stable;
        return true;
    }
    if (low == "beta") {
        out = UpdateChannel::Beta;
        return true;
    }
    if (low == "nightly") {
        out = UpdateChannel::Nightly;
        return true;
    }
    return false;
}

const char* UpdateClient::categoryName(UpdateCategory cat) noexcept {
    switch (cat) {
        case UpdateCategory::Security: return "Security";
        case UpdateCategory::Application: return "Application";
        case UpdateCategory::System:
        default: return "System";
    }
}

UpdateCategory UpdateClient::categorizePackageUpdate(const std::string& pkgName, const std::string& originInfo) {
    if (toLowerContains(originInfo, "debian-security") ||
        toLowerContains(originInfo, "bookworm-security") ||
        toLowerContains(pkgName, "openssl") ||
        toLowerContains(pkgName, "libssl") ||
        toLowerContains(pkgName, "ca-certificates") ||
        toLowerContains(pkgName, "gnupg")) {
        return UpdateCategory::Security;
    }
    if (toLowerContains(pkgName, "brave") ||
        toLowerContains(pkgName, "firefox") ||
        toLowerContains(pkgName, "chromium") ||
        toLowerContains(pkgName, "mousepad") ||
        toLowerContains(pkgName, "viewnior") ||
        toLowerContains(pkgName, "thunar") ||
        toLowerContains(pkgName, "kitty")) {
        return UpdateCategory::Application;
    }
    return UpdateCategory::System;
}

std::vector<CategorizedUpdateItem> UpdateClient::parseCategorizedSimulation(const std::string& aptSimulateStdout) {
    std::vector<CategorizedUpdateItem> items;
    std::istringstream iss(aptSimulateStdout);
    std::string line;
    while (std::getline(iss, line)) {
        if (line.rfind("Inst ", 0) != 0) {
            continue;
        }
        std::size_t nameEnd = line.find(' ', 5);
        std::string pkg = (nameEnd == std::string::npos) ? line.substr(5) : line.substr(5, nameEnd - 5);
        std::string origin = (nameEnd == std::string::npos) ? std::string{} : line.substr(nameEnd + 1);
        items.push_back({pkg, line, categorizePackageUpdate(pkg, origin)});
    }
    return items;
}

MajorUpgradeReadiness UpdateClient::evaluateMajorUpgradeReadiness(
    const std::string& targetCodename,
    std::uint64_t freeMiB,
    bool lockHeld,
    bool homeBackupConfirmed
) {
    MajorUpgradeReadiness r;
    r.targetCodename = trimCopy(targetCodename);
    r.requiredFreeMiB = kMinMajorUpgradeFreeSpaceMiB;
    r.actualFreeMiB = freeMiB;

    if (r.targetCodename.empty() || !std::all_of(r.targetCodename.begin(), r.targetCodename.end(), [](unsigned char c) {
            return std::islower(c) || std::isdigit(c) || c == '-';
        })) {
        r.summary = "Blocked: invalid target Debian codename.";
        return r;
    }
    if (r.targetCodename == "bullseye" || r.targetCodename == "buster" || r.targetCodename == "stretch") {
        r.summary = "Blocked: downgrades to older Debian releases are prohibited.";
        return r;
    }
    if (!lockHeld) {
        r.summary = "Blocked: exclusive update operation lock must be held before major upgrade.";
        return r;
    }
    if (freeMiB < kMinMajorUpgradeFreeSpaceMiB) {
        r.summary = "Blocked: insufficient disk space for major upgrade (minimum 8192 MiB required).";
        return r;
    }
    if (!homeBackupConfirmed) {
        r.summary = "Blocked: user confirmation of /home, accounts, and settings backup is required.";
        return r;
    }
    r.ready = true;
    r.summary = "Eligible for guided major upgrade planning (preserving /home, accounts, settings, and apps).";
    return r;
}

std::unique_ptr<IUpdateBackend> UpdateClient::createDefaultBackend() {
    return std::make_unique<LocalAptReadOnlyBackend>();
}

UpdateChannel UpdateClient::loadChannelConfig(const std::string& path) const {
    if (path.empty() && m_historyPath.empty()) {
        return UpdateChannel::Stable;
    }
    const std::string cfgPath = path.empty()
        ? (fs::path(m_historyPath).parent_path() / "channel.json").string()
        : path;
    std::error_code ec;
    if (fs::is_symlink(cfgPath, ec) || !fs::is_regular_file(cfgPath, ec)) {
        return UpdateChannel::Stable;
    }
    std::ifstream ifs(cfgPath);
    if (!ifs.is_open()) {
        return UpdateChannel::Stable;
    }
    std::ostringstream oss;
    oss << ifs.rdbuf();
    std::string raw;
    if (extractStringField(oss.str(), "channel", raw)) {
        UpdateChannel parsed = UpdateChannel::Stable;
        if (parseChannel(raw, parsed)) {
            return parsed;
        }
    }
    return UpdateChannel::Stable;
}

bool UpdateClient::saveChannelConfigAtomic(UpdateChannel ch, const std::string& path) const {
    if (path.empty() && m_historyPath.empty()) {
        return false;
    }
    const std::string cfgPath = path.empty()
        ? (fs::path(m_historyPath).parent_path() / "channel.json").string()
        : path;
    std::ostringstream oss;
    oss << "{\n"
        << "  \"channel\": \"" << channelName(ch) << "\",\n"
        << "  \"backend\": \"local-apt-readonly\"\n"
        << "}\n";
    return writeTextAtomic0600(cfgPath, oss.str());
}

bool UpdateClient::areAptArgsSafe(const std::vector<std::string>& args) {
    static constexpr const char* kForbiddenSubstrings[] = {
        "allow-unauthenticated",
        "allowinsecurerepositories",
        "allow-insecure-repositories",
        "allowdowngradetoinsecurerepositories",
        "allow-downgrades",
        "allow-releaseinfo-change",
        "force-yes",
        "verify-peer=false",
        "check-date=false",
        "check-valid-until=false",
        "dir::etc::trusted",
        "pre-invoke",
        "post-invoke",
        "trusted=yes",
        "--config-file"
    };
    for (const auto& arg : args) {
        if (arg == "-o" || arg == "-c" ||
            arg.find('`') != std::string::npos ||
            arg.find("$(") != std::string::npos ||
            arg.find(';') != std::string::npos ||
            arg.find('&') != std::string::npos ||
            arg.find('|') != std::string::npos ||
            arg.find('\n') != std::string::npos ||
            arg.find('\r') != std::string::npos) {
            return false;
        }
        for (const char* bad : kForbiddenSubstrings) {
            if (toLowerContains(arg, bad)) {
                return false;
            }
        }
    }
    return true;
}

int UpdateClient::countUpgradableLines(const std::string& aptSimulateStdout) {
    std::istringstream iss(aptSimulateStdout);
    std::string line;
    int count = 0;
    while (std::getline(iss, line)) {
        if (line.rfind("Inst ", 0) == 0) {
            ++count;
        }
    }
    return count;
}

UpdateHistory UpdateClient::loadHistory() const {
    UpdateHistory hist;
    if (m_historyPath.empty()) {
        return hist;
    }
    std::error_code ec;
    const auto st = fs::symlink_status(m_historyPath, ec);
    if (ec || fs::is_symlink(st) || !fs::is_regular_file(st)) {
        return hist;
    }
    std::ifstream ifs(m_historyPath);
    if (!ifs.is_open()) {
        return hist;
    }
    std::ostringstream oss;
    oss << ifs.rdbuf();
    const std::string raw = oss.str();
    (void)extractStringField(raw, "os_name", hist.osName);
    (void)extractStringField(raw, "version", hist.version);
    (void)extractStringField(raw, "last_checked_utc", hist.lastCheckedUtc);
    (void)extractStringField(raw, "last_result", hist.lastResult);
    std::size_t pos = raw.find("\"upgradable_count\"");
    if (pos != std::string::npos) {
        pos = raw.find(':', pos);
        if (pos != std::string::npos) {
            errno = 0;
            char* endp = nullptr;
            const long val = std::strtol(raw.c_str() + pos + 1, &endp, 10);
            if (errno == 0 && endp != raw.c_str() + pos + 1 && val >= 0L && val <= 1000000L) {
                hist.upgradableCount = static_cast<int>(val);
            }
        }
    }
    return hist;
}

bool UpdateClient::saveHistoryAtomic(const UpdateHistory& history) const {
    if (m_historyPath.empty()) {
        return false;
    }
    std::ostringstream oss;
    oss << "{\n"
        << "  \"os_name\": \"" << jsonEscape(history.osName) << "\",\n"
        << "  \"version\": \"" << jsonEscape(history.version) << "\",\n"
        << "  \"last_checked_utc\": \"" << jsonEscape(history.lastCheckedUtc) << "\",\n"
        << "  \"last_result\": \"" << jsonEscape(history.lastResult) << "\",\n"
        << "  \"upgradable_count\": " << history.upgradableCount << "\n"
        << "}\n";
    return writeTextAtomic0600(m_historyPath, oss.str());
}

} // namespace girishell
