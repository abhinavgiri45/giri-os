#include "girishell/DualStorageBackend.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include <vector>

namespace fs = std::filesystem;

namespace girishell {
namespace {

std::string trimDual(const std::string& s) {
    std::size_t a = 0;
    while (a < s.size() && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    std::size_t b = s.size();
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

std::string lowerDual(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return s;
}

std::string stripQuotesDual(const std::string& s) {
    if (s.size() >= 2 && ((s.front() == '"' && s.back() == '"') || (s.front() == '\'' && s.back() == '\''))) {
        return s.substr(1, s.size() - 2);
    }
    return s;
}

void wipeSecret(std::string& s) noexcept {
    volatile char* p = s.data();
    for (std::size_t i = 0; i < s.size(); ++i) {
        p[i] = '\0';
    }
    s.clear();
}

bool isSafeIdentToken(const std::string& s, std::size_t maxLen) noexcept {
    if (s.empty() || s.size() > maxLen) return false;
    return std::all_of(s.begin(), s.end(), [](unsigned char c) {
        return std::isalnum(c) != 0 || c == '-' || c == '_' || c == '.';
    });
}

std::string utcCompactNow() {
    const std::time_t now = std::time(nullptr);
    struct tm tmbuf {};
    gmtime_r(&now, &tmbuf);
    char buf[32];
    std::strftime(buf, sizeof(buf), "%Y%m%dT%H%M%SZ", &tmbuf);
    return std::string(buf);
}

bool writeAtomic0600(const std::string& path, const std::string& data) {
    struct stat st {};
    if (lstat(path.c_str(), &st) == 0 && S_ISLNK(st.st_mode)) return false;
    const fs::path p(path);
    std::error_code ec;
    if (p.has_parent_path()) fs::create_directories(p.parent_path(), ec);
    if (ec) return false;
    std::string tmpl = path + ".tmp.XXXXXX";
    std::vector<char> buf(tmpl.begin(), tmpl.end());
    buf.push_back('\0');
    const int fd = mkstemp(buf.data());
    if (fd < 0) return false;
    (void)fchmod(fd, 0600);
    const char* ptr = data.data();
    std::size_t rem = data.size();
    bool ok = true;
    while (rem > 0) {
        const ssize_t n = ::write(fd, ptr, rem);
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

std::string makeTmp0600(const char* prefix) {
    std::string tmpl = std::string("/tmp/") + prefix + ".XXXXXX";
    std::vector<char> buf(tmpl.begin(), tmpl.end());
    buf.push_back('\0');
    const int fd = mkstemp(buf.data());
    if (fd < 0) return {};
    (void)fchmod(fd, 0600);
    (void)::close(fd);
    return std::string(buf.data());
}

std::string quoteCurlCfg(const std::string& val) {
    std::string out;
    out.reserve(val.size() + 4);
    for (char c : val) {
        if (c == '\\' || c == '"') out.push_back('\\');
        if (c == '\r' || c == '\n') continue;
        out.push_back(c);
    }
    return out;
}

bool writeCurlCfg(const std::string& cfgPath, const std::map<std::string, std::string>& headers) {
    std::ostringstream oss;
    for (const auto& kv : headers) {
        oss << "header = \"" << quoteCurlCfg(kv.first + ": " + kv.second) << "\"\n";
    }
    return writeAtomic0600(cfgPath, oss.str());
}

bool execCurl(const std::vector<std::string>& args,
              int& outRc,
              std::string& outStdout,
              std::string& outStderr) {
    int outPipe[2] = {-1, -1};
    int errPipe[2] = {-1, -1};
    if (::pipe(outPipe) != 0) return false;
    if (::pipe(errPipe) != 0) {
        ::close(outPipe[0]);
        ::close(outPipe[1]);
        return false;
    }
    const pid_t pid = ::fork();
    if (pid < 0) {
        ::close(outPipe[0]);
        ::close(outPipe[1]);
        ::close(errPipe[0]);
        ::close(errPipe[1]);
        return false;
    }
    if (pid == 0) {
        ::dup2(outPipe[1], STDOUT_FILENO);
        ::dup2(errPipe[1], STDERR_FILENO);
        ::close(outPipe[0]);
        ::close(outPipe[1]);
        ::close(errPipe[0]);
        ::close(errPipe[1]);
        std::vector<char*> argv;
        argv.reserve(args.size() + 2);
        const char* exe = "curl";
        argv.push_back(const_cast<char*>(exe));
        for (const auto& a : args) argv.push_back(const_cast<char*>(a.c_str()));
        argv.push_back(nullptr);
        ::execvp(exe, argv.data());
        _exit(127);
    }
    ::close(outPipe[1]);
    ::close(errPipe[1]);
    outStdout.clear();
    outStderr.clear();
    char buf[4096];
    for (;;) {
        const ssize_t n = ::read(outPipe[0], buf, sizeof(buf));
        if (n <= 0) {
            if (n < 0 && errno == EINTR) continue;
            break;
        }
        if (outStdout.size() < 4U * 1024U * 1024U) outStdout.append(buf, static_cast<std::size_t>(n));
    }
    for (;;) {
        const ssize_t n = ::read(errPipe[0], buf, sizeof(buf));
        if (n <= 0) {
            if (n < 0 && errno == EINTR) continue;
            break;
        }
        if (outStderr.size() < 64U * 1024U) outStderr.append(buf, static_cast<std::size_t>(n));
    }
    ::close(outPipe[0]);
    ::close(errPipe[0]);
    int status = 0;
    while (::waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR) return false;
    }
    outRc = WIFEXITED(status) ? WEXITSTATUS(status) : 128;
    return true;
}

struct HttpRespHeaders {
    int status = 0;
    bool hasLen = false;
    std::uint64_t len = 0;
    std::string etag;
    std::string contentType;
    std::string contentRange;
    std::string lastModified;
    std::string location;
    std::string sha256Meta;
    int retryAfter = -1;
};

HttpRespHeaders parseHdrFile(const std::string& path) {
    HttpRespHeaders h;
    std::ifstream ifs(path);
    if (!ifs.is_open()) return h;
    std::string line;
    while (std::getline(ifs, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.rfind("HTTP/", 0) == 0) {
            const std::size_t sp = line.find(' ');
            if (sp != std::string::npos) {
                const int code = std::atoi(line.c_str() + sp + 1);
                if (code > 0) {
                    h = HttpRespHeaders{};
                    h.status = code;
                }
            }
            continue;
        }
        const std::size_t colon = line.find(':');
        if (colon == std::string::npos) continue;
        const std::string k = lowerDual(trimDual(line.substr(0, colon)));
        const std::string v = trimDual(line.substr(colon + 1));
        if (k == "content-length") {
            errno = 0;
            char* endp = nullptr;
            const unsigned long long n = std::strtoull(v.c_str(), &endp, 10);
            if (errno == 0 && endp != v.c_str()) {
                h.hasLen = true;
                h.len = static_cast<std::uint64_t>(n);
            }
        } else if (k == "etag") {
            h.etag = stripQuotesDual(v);
        } else if (k == "content-type") {
            h.contentType = v;
        } else if (k == "content-range") {
            h.contentRange = v;
        } else if (k == "last-modified") {
            h.lastModified = v;
        } else if (k == "location") {
            h.location = v;
        } else if (k == "x-amz-meta-sha256") {
            h.sha256Meta = lowerDual(v);
        } else if (k == "retry-after") {
            const int secs = std::atoi(v.c_str());
            if (secs >= 0) h.retryAfter = secs;
        }
    }
    return h;
}

bool isTransientHttpOrCurl(int rc, int httpStatus) noexcept {
    if (httpStatus == 408 || httpStatus == 429 || httpStatus == 500 ||
        httpStatus == 502 || httpStatus == 503 || httpStatus == 504) {
        return true;
    }
    return rc == 7 || rc == 18 || rc == 28 || rc == 52 || rc == 56;
}

void backoffSleep(const RetryPolicy& retry, int attempt, int retryAfterSec) {
    int ms = retry.baseBackoffMs;
    for (int i = 0; i < attempt && ms < retry.maxBackoffMs; ++i) {
        ms = std::min(retry.maxBackoffMs, ms * 2);
    }
    if (retryAfterSec > 0) {
        ms = std::min(retry.maxBackoffMs, std::max(ms, retryAfterSec * 1000));
    }
    if (ms > 0) std::this_thread::sleep_for(std::chrono::milliseconds(ms));
}

bool extractHostFromUrl(const std::string& url, std::string& outHost) {
    const std::size_t sc = url.find("://");
    if (sc == std::string::npos) return false;
    const std::size_t start = sc + 3;
    const std::size_t delim = url.find_first_of("/?#", start);
    outHost = (delim == std::string::npos) ? url.substr(start) : url.substr(start, delim - start);
    return !outHost.empty();
}

bool appendFileNoFollow(const std::string& srcPath, const std::string& dstPath) {
    const int inFd = ::open(srcPath.c_str(), O_RDONLY | O_NOFOLLOW);
    if (inFd < 0) return false;
    const int outFd = ::open(dstPath.c_str(), O_WRONLY | O_APPEND | O_NOFOLLOW);
    if (outFd < 0) {
        ::close(inFd);
        return false;
    }
    char buf[8192];
    bool ok = true;
    for (;;) {
        const ssize_t n = ::read(inFd, buf, sizeof(buf));
        if (n == 0) break;
        if (n < 0) {
            if (errno == EINTR) continue;
            ok = false;
            break;
        }
        std::size_t off = 0;
        while (off < static_cast<std::size_t>(n)) {
            const ssize_t w = ::write(outFd, buf + off, static_cast<std::size_t>(n) - off);
            if (w < 0) {
                if (errno == EINTR) continue;
                ok = false;
                break;
            }
            off += static_cast<std::size_t>(w);
        }
        if (!ok) break;
    }
    if (ok && ::fsync(outFd) != 0) ok = false;
    if (::close(outFd) != 0) ok = false;
    ::close(inFd);
    return ok;
}

bool contentRangeStartsAt(const std::string& contentRange, std::uint64_t expectedStart) {
    const std::string prefix = "bytes " + std::to_string(expectedStart) + "-";
    return lowerDual(trimDual(contentRange)).rfind(prefix, 0) == 0;
}

std::string pctEncode(const std::string& s) {
    static constexpr char kHex[] = "0123456789ABCDEF";
    std::string out;
    out.reserve(s.size());
    for (unsigned char c : s) {
        if (std::isalnum(c) != 0 || c == '-' || c == '_' || c == '.' || c == '~') {
            out.push_back(static_cast<char>(c));
        } else {
            out.push_back('%');
            out.push_back(kHex[(c >> 4) & 0xf]);
            out.push_back(kHex[c & 0xf]);
        }
    }
    return out;
}

std::string xmlTagVal(const std::string& xml, const char* tag) {
    const std::string open = std::string("<") + tag + ">";
    const std::string close = std::string("</") + tag + ">";
    const std::size_t a = xml.find(open);
    if (a == std::string::npos) return {};
    const std::size_t b = xml.find(close, a + open.size());
    if (b == std::string::npos) return {};
    return xml.substr(a + open.size(), b - (a + open.size()));
}

std::vector<std::string> xmlAllTagVals(const std::string& xml, const char* tag) {
    std::vector<std::string> out;
    const std::string open = std::string("<") + tag + ">";
    const std::string close = std::string("</") + tag + ">";
    std::size_t pos = 0;
    while (pos < xml.size()) {
        const std::size_t a = xml.find(open, pos);
        if (a == std::string::npos) break;
        const std::size_t b = xml.find(close, a + open.size());
        if (b == std::string::npos) break;
        out.push_back(xml.substr(a + open.size(), b - (a + open.size())));
        pos = b + close.size();
    }
    return out;
}

// Minimal balanced JSON brace scanner for GitHub Releases API objects/arrays.
bool findMatchingDelim(const std::string& s, std::size_t start, char openC, char closeC, std::size_t& outEnd) {
    if (start >= s.size() || s[start] != openC) return false;
    int depth = 0;
    bool inStr = false;
    bool esc = false;
    for (std::size_t i = start; i < s.size(); ++i) {
        const char c = s[i];
        if (inStr) {
            if (esc) esc = false;
            else if (c == '\\') esc = true;
            else if (c == '"') inStr = false;
            continue;
        }
        if (c == '"') inStr = true;
        else if (c == openC) ++depth;
        else if (c == closeC) {
            --depth;
            if (depth == 0) {
                outEnd = i;
                return true;
            }
        }
    }
    return false;
}

bool jsonGetStr(const std::string& obj, const char* key, std::string& out) {
    const std::string pat = std::string("\"") + key + "\"";
    std::size_t pos = 0;
    int depth = 0;
    bool inStr = false;
    bool esc = false;
    while (pos < obj.size()) {
        const char c = obj[pos];
        if (inStr) {
            if (esc) { esc = false; ++pos; continue; }
            if (c == '\\') { esc = true; ++pos; continue; }
            if (c == '"') inStr = false;
            ++pos;
            continue;
        }
        if (c == '{' || c == '[') { ++depth; ++pos; continue; }
        if (c == '}' || c == ']') { --depth; ++pos; continue; }
        if (depth == 1 && obj.compare(pos, pat.size(), pat) == 0) {
            std::size_t i = pos + pat.size();
            while (i < obj.size() && std::isspace(static_cast<unsigned char>(obj[i]))) ++i;
            if (i < obj.size() && obj[i] == ':') {
                ++i;
                while (i < obj.size() && std::isspace(static_cast<unsigned char>(obj[i]))) ++i;
                if (i >= obj.size() || obj[i] != '"') return false;
                ++i;
                std::string val;
                while (i < obj.size()) {
                    const char ch = obj[i++];
                    if (ch == '\\' && i < obj.size()) {
                        const char e = obj[i++];
                        if (e == 'n') val.push_back('\n');
                        else if (e == 'r') val.push_back('\r');
                        else if (e == 't') val.push_back('\t');
                        else val.push_back(e);
                        continue;
                    }
                    if (ch == '"') {
                        out = std::move(val);
                        return true;
                    }
                    val.push_back(ch);
                }
                return false;
            }
        }
        if (c == '"') inStr = true;
        ++pos;
    }
    return false;
}

bool jsonGetBool(const std::string& obj, const char* key, bool& out) {
    const std::string pat = std::string("\"") + key + "\"";
    std::size_t pos = 0;
    int depth = 0;
    bool inStr = false;
    bool esc = false;
    while (pos < obj.size()) {
        const char c = obj[pos];
        if (inStr) {
            if (esc) { esc = false; ++pos; continue; }
            if (c == '\\') { esc = true; ++pos; continue; }
            if (c == '"') inStr = false;
            ++pos;
            continue;
        }
        if (c == '{' || c == '[') { ++depth; ++pos; continue; }
        if (c == '}' || c == ']') { --depth; ++pos; continue; }
        if (depth == 1 && obj.compare(pos, pat.size(), pat) == 0) {
            std::size_t i = pos + pat.size();
            while (i < obj.size() && std::isspace(static_cast<unsigned char>(obj[i]))) ++i;
            if (i < obj.size() && obj[i] == ':') {
                ++i;
                while (i < obj.size() && std::isspace(static_cast<unsigned char>(obj[i]))) ++i;
                if (obj.compare(i, 4, "true") == 0) { out = true; return true; }
                if (obj.compare(i, 5, "false") == 0) { out = false; return true; }
                return false;
            }
        }
        if (c == '"') inStr = true;
        ++pos;
    }
    return false;
}

bool jsonGetU64(const std::string& obj, const char* key, std::uint64_t& out) {
    const std::string pat = std::string("\"") + key + "\"";
    std::size_t pos = 0;
    int depth = 0;
    bool inStr = false;
    bool esc = false;
    while (pos < obj.size()) {
        const char c = obj[pos];
        if (inStr) {
            if (esc) { esc = false; ++pos; continue; }
            if (c == '\\') { esc = true; ++pos; continue; }
            if (c == '"') inStr = false;
            ++pos;
            continue;
        }
        if (c == '{' || c == '[') { ++depth; ++pos; continue; }
        if (c == '}' || c == ']') { --depth; ++pos; continue; }
        if (depth == 1 && obj.compare(pos, pat.size(), pat) == 0) {
            std::size_t i = pos + pat.size();
            while (i < obj.size() && std::isspace(static_cast<unsigned char>(obj[i]))) ++i;
            if (i < obj.size() && obj[i] == ':') {
                ++i;
                while (i < obj.size() && std::isspace(static_cast<unsigned char>(obj[i]))) ++i;
                if (i >= obj.size() || !std::isdigit(static_cast<unsigned char>(obj[i]))) return false;
                errno = 0;
                char* endp = nullptr;
                const unsigned long long v = std::strtoull(obj.c_str() + i, &endp, 10);
                if (errno != 0 || endp == obj.c_str() + i) return false;
                out = static_cast<std::uint64_t>(v);
                return true;
            }
        }
        if (c == '"') inStr = true;
        ++pos;
    }
    return false;
}

bool jsonGetTopArray(const std::string& obj, const char* key, std::string& outArr) {
    const std::string pat = std::string("\"") + key + "\"";
    std::size_t pos = 0;
    int depth = 0;
    bool inStr = false;
    bool esc = false;
    while (pos < obj.size()) {
        const char c = obj[pos];
        if (inStr) {
            if (esc) { esc = false; ++pos; continue; }
            if (c == '\\') { esc = true; ++pos; continue; }
            if (c == '"') inStr = false;
            ++pos;
            continue;
        }
        if (c == '{' || c == '[') { ++depth; ++pos; continue; }
        if (c == '}' || c == ']') { --depth; ++pos; continue; }
        if (depth == 1 && obj.compare(pos, pat.size(), pat) == 0) {
            std::size_t i = pos + pat.size();
            while (i < obj.size() && std::isspace(static_cast<unsigned char>(obj[i]))) ++i;
            if (i < obj.size() && obj[i] == ':') {
                ++i;
                while (i < obj.size() && std::isspace(static_cast<unsigned char>(obj[i]))) ++i;
                std::size_t endIdx = 0;
                if (findMatchingDelim(obj, i, '[', ']', endIdx)) {
                    outArr = obj.substr(i, endIdx - i + 1);
                    return true;
                }
                return false;
            }
        }
        if (c == '"') inStr = true;
        ++pos;
    }
    return false;
}

std::vector<std::string> splitTopLevelObjects(const std::string& arrJson) {
    std::vector<std::string> items;
    const std::string t = trimDual(arrJson);
    if (t.size() < 2 || t.front() != '[') return items;
    std::size_t i = 1;
    while (i < t.size()) {
        while (i < t.size() && (std::isspace(static_cast<unsigned char>(t[i])) || t[i] == ',')) ++i;
        if (i >= t.size() || t[i] == ']') break;
        if (t[i] == '{') {
            std::size_t endIdx = 0;
            if (!findMatchingDelim(t, i, '{', '}', endIdx)) break;
            items.push_back(t.substr(i, endIdx - i + 1));
            i = endIdx + 1;
        } else {
            ++i;
        }
    }
    return items;
}

std::string formatMultipartResumeJson(const std::string& uploadId,
                                      const std::string& objectKey,
                                      const std::string& sha256Hex,
                                      std::uint64_t totalSize,
                                      const std::map<int, std::string>& parts) {
    std::ostringstream oss;
    oss << "{\n"
        << "  \"upload_id\": \"" << uploadId << "\",\n"
        << "  \"object_key\": \"" << objectKey << "\",\n"
        << "  \"sha256\": \"" << sha256Hex << "\",\n"
        << "  \"total_size\": " << totalSize << ",\n"
        << "  \"parts\": {\n";
    bool first = true;
    for (const auto& kv : parts) {
        if (!first) oss << ",\n";
        oss << "    \"" << kv.first << "\": \"" << kv.second << "\"";
        first = false;
    }
    oss << "\n  }\n}\n";
    return oss.str();
}

bool parseMultipartResumeJson(const std::string& raw,
                              std::string& outUploadId,
                              std::string& outObjectKey,
                              std::string& outSha,
                              std::map<int, std::string>& outParts) {
    outParts.clear();
    if (!jsonGetStr(raw, "upload_id", outUploadId) ||
        !jsonGetStr(raw, "object_key", outObjectKey) ||
        !jsonGetStr(raw, "sha256", outSha)) {
        return false;
    }
    const std::size_t pPos = raw.find("\"parts\"");
    if (pPos == std::string::npos) return true;
    const std::size_t ob = raw.find('{', pPos);
    std::size_t cb = 0;
    if (ob == std::string::npos || !findMatchingDelim(raw, ob, '{', '}', cb)) return true;
    std::istringstream iss(raw.substr(ob + 1, cb - ob - 1));
    std::string line;
    while (std::getline(iss, line)) {
        const std::size_t colon = line.find(':');
        if (colon == std::string::npos) continue;
        const std::string k = stripQuotesDual(trimDual(line.substr(0, colon)));
        std::string v = trimDual(line.substr(colon + 1));
        if (!v.empty() && v.back() == ',') v.pop_back();
        v = stripQuotesDual(trimDual(v));
        const int num = std::atoi(k.c_str());
        if (num > 0 && !v.empty()) outParts[num] = v;
    }
    return true;
}

bool checkFreeSpace(const std::string& targetPath, std::uint64_t requiredBytes) {
    fs::path p(targetPath);
    fs::path probe = p.has_parent_path() ? p.parent_path() : fs::path(".");
    std::error_code ec;
    while (!probe.empty() && !fs::exists(probe, ec)) {
        probe = probe.parent_path();
    }
    if (probe.empty()) probe = ".";
    struct statvfs vfs {};
    if (::statvfs(probe.c_str(), &vfs) != 0) return false;
    const std::uint64_t avail = static_cast<std::uint64_t>(vfs.f_bavail) * static_cast<std::uint64_t>(vfs.f_frsize);
    return avail >= requiredBytes;
}

}  // namespace

// ============================================================================
// GitHubReleasesStorageBackend
// ============================================================================

GitHubReleasesStorageBackend::GitHubReleasesStorageBackend(GitHubReleasesConfig config)
    : m_cfg(std::move(config)) {
    while (!m_cfg.apiBaseUrl.empty() && m_cfg.apiBaseUrl.back() == '/') m_cfg.apiBaseUrl.pop_back();
    if (!isSafeIdentToken(m_cfg.owner, 64) || !isSafeIdentToken(m_cfg.repo, 100)) {
        m_configError = "Invalid GitHub repository owner/name.";
        return;
    }
    const bool allowLoop = (m_cfg.mode == R2ConfigMode::TestLoopback) && m_cfg.allowLoopbackHttp;
    if (!isAllowedGitHubUrl(m_cfg.apiBaseUrl, allowLoop)) {
        m_configError = "Disallowed GitHub API endpoint URL.";
        return;
    }
    m_configured = true;
}

GitHubReleasesStorageBackend::~GitHubReleasesStorageBackend() {
    wipeSecret(m_cfg.readOnlyToken);
}

std::string GitHubReleasesStorageBackend::redact(const std::string& s) const {
    if (m_cfg.readOnlyToken.empty()) return s;
    std::string out = s;
    std::size_t pos = 0;
    while ((pos = out.find(m_cfg.readOnlyToken, pos)) != std::string::npos) {
        out.replace(pos, m_cfg.readOnlyToken.size(), "[REDACTED-GH-TOKEN]");
        pos += 20;
    }
    return out;
}

bool GitHubReleasesStorageBackend::isAllowedGitHubUrl(const std::string& url, bool allowLoopbackHttp) {
    if (!R2UpdateSupport::isAllowedEndpointUrl(url, allowLoopbackHttp)) return false;
    std::string host;
    if (!extractHostFromUrl(url, host)) return false;
    const std::string lh = lowerDual(host);
    if (allowLoopbackHttp && (lh.rfind("127.0.0.1:", 0) == 0 || lh == "127.0.0.1" ||
                              lh.rfind("localhost:", 0) == 0 || lh == "localhost")) {
        return true;
    }
    return lh == "api.github.com" ||
           lh == "github.com" ||
           lh == "objects.githubusercontent.com" ||
           lh == "release-assets.githubusercontent.com";
}

std::string GitHubReleasesStorageBackend::classifyReleaseChannel(const std::string& tagName, bool prerelease) {
    const std::string low = lowerDual(tagName);
    if (low.find("preview") != std::string::npos || low.find("nightly") != std::string::npos ||
        low.find("alpha") != std::string::npos) {
        return "preview";
    }
    if (low.find("beta") != std::string::npos || low.find("-rc") != std::string::npos || prerelease) {
        return "beta";
    }
    return "stable";
}

bool GitHubReleasesStorageBackend::parseReleasesJsonArray(const std::string& json,
                                                          std::vector<GitHubReleaseInfo>& outReleases,
                                                          std::string& outError) {
    outReleases.clear();
    const std::string t = trimDual(json);
    if (t.empty() || t.front() != '[') {
        outError = "GitHub Releases API response is not a JSON array.";
        return false;
    }
    for (const auto& relObj : splitTopLevelObjects(t)) {
        GitHubReleaseInfo info;
        if (!jsonGetStr(relObj, "tag_name", info.tagName)) continue;
        (void)jsonGetStr(relObj, "name", info.name);
        (void)jsonGetStr(relObj, "body", info.body);
        (void)jsonGetBool(relObj, "draft", info.draft);
        (void)jsonGetBool(relObj, "prerelease", info.prerelease);
        (void)jsonGetStr(relObj, "published_at", info.publishedAtUtc);
        info.channel = classifyReleaseChannel(info.tagName, info.prerelease);

        std::string assetsJson;
        if (jsonGetTopArray(relObj, "assets", assetsJson)) {
            for (const auto& aObj : splitTopLevelObjects(assetsJson)) {
                GitHubReleaseAsset a;
                if (!jsonGetStr(aObj, "name", a.name)) continue;
                (void)jsonGetU64(aObj, "size", a.sizeBytes);
                (void)jsonGetStr(aObj, "browser_download_url", a.downloadUrl);
                (void)jsonGetStr(aObj, "content_type", a.contentType);
                info.assets.push_back(std::move(a));
            }
        }
        outReleases.push_back(std::move(info));
    }
    return true;
}

bool GitHubReleasesStorageBackend::fetchReleases(std::vector<GitHubReleaseInfo>& outReleases,
                                                 int& outHttpStatus,
                                                 std::string& outError) {
    outReleases.clear();
    outHttpStatus = 0;
    if (!m_configured) {
        outError = m_configError;
        return false;
    }
    const bool allowLoop = (m_cfg.mode == R2ConfigMode::TestLoopback) && m_cfg.allowLoopbackHttp;
    const std::string url = m_cfg.apiBaseUrl + "/repos/" + m_cfg.owner + "/" + m_cfg.repo + "/releases";
    const std::string hdrFile = makeTmp0600("giri_gh_hdr");
    const std::string cfgFile = makeTmp0600("giri_gh_cfg");
    if (hdrFile.empty() || cfgFile.empty()) {
        if (!hdrFile.empty()) ::unlink(hdrFile.c_str());
        if (!cfgFile.empty()) ::unlink(cfgFile.c_str());
        outError = "Failed to allocate temporary request files.";
        return false;
    }
    std::map<std::string, std::string> headers = {
        {"Accept", "application/vnd.github+json"},
        {"User-Agent", "giri-os-updater/1.0"}
    };
    if (!m_cfg.readOnlyToken.empty()) {
        headers["Authorization"] = "Bearer " + m_cfg.readOnlyToken;
    }
    if (!writeCurlCfg(cfgFile, headers)) {
        ::unlink(hdrFile.c_str());
        ::unlink(cfgFile.c_str());
        outError = "Failed to persist curl header config.";
        return false;
    }
    const int maxAttempts = std::max(1, m_cfg.retry.maxRetries);
    for (int attempt = 0; attempt < maxAttempts; ++attempt) {
        std::vector<std::string> args = {
            "-sS", "-K", cfgFile,
            "--connect-timeout", std::to_string(std::max(1, m_cfg.retry.connectTimeoutSec)),
            "--max-time", std::to_string(std::max(1, m_cfg.retry.requestTimeoutSec)),
            "--proto", allowLoop ? "=http,https" : "=https",
            "-D", hdrFile,
            url
        };
        int rc = 0;
        std::string out, err;
        if (!execCurl(args, rc, out, err)) {
            outError = "Failed to execute curl.";
            break;
        }
        const HttpRespHeaders ph = parseHdrFile(hdrFile);
        outHttpStatus = ph.status;
        if (rc == 0 && ph.status >= 200 && ph.status < 300) {
            if (!parseReleasesJsonArray(out, outReleases, outError)) {
                ::unlink(hdrFile.c_str());
                ::unlink(cfgFile.c_str());
                return false;
            }
            m_cachedReleases = outReleases;
            m_hasCache = true;
            ::unlink(hdrFile.c_str());
            ::unlink(cfgFile.c_str());
            return true;
        }
        outError = redact(!err.empty() ? trimDual(err) : ("GitHub Releases API failed (HTTP " + std::to_string(ph.status) + ")."));
        if (attempt + 1 < maxAttempts && isTransientHttpOrCurl(rc, ph.status)) {
            backoffSleep(m_cfg.retry, attempt, ph.retryAfter);
            continue;
        }
        break;
    }
    ::unlink(hdrFile.c_str());
    ::unlink(cfgFile.c_str());
    return false;
}

bool GitHubReleasesStorageBackend::resolveLatestForChannel(const std::string& channel,
                                                           GitHubReleaseInfo& outRelease,
                                                           int& outHttpStatus,
                                                           std::string& outError) {
    std::string canon;
    if (!ReleaseSecurity::normalizeChannel(channel, canon)) {
        outError = "Unsupported channel: " + channel;
        return false;
    }
    std::vector<GitHubReleaseInfo> releases;
    if (m_hasCache) {
        releases = m_cachedReleases;
        outHttpStatus = 200;
    } else if (!fetchReleases(releases, outHttpStatus, outError)) {
        return false;
    }
    for (const auto& r : releases) {
        if (r.draft) continue;
        if (r.channel == canon) {
            outRelease = r;
            return true;
        }
    }
    outHttpStatus = 404;
    outError = "No published GitHub Release found for channel '" + canon + "'.";
    return false;
}

bool GitHubReleasesStorageBackend::fetchReleaseNotes(const std::string& channel,
                                                     std::string& outNotes,
                                                     std::string& outError) {
    GitHubReleaseInfo rel;
    int status = 0;
    if (!resolveLatestForChannel(channel, rel, status, outError)) return false;
    outNotes = rel.body;
    return true;
}

bool GitHubReleasesStorageBackend::findAssetUrl(const std::string& objectKey,
                                                GitHubReleaseAsset& outAsset,
                                                int& outHttpStatus,
                                                std::string& outError) {
    if (!R2UpdateSupport::isSafeObjectKey(objectKey)) {
        outError = "Unsafe GitHub asset key rejected.";
        return false;
    }
    const std::size_t slash = objectKey.find('/');
    if (slash == std::string::npos || slash + 1 >= objectKey.size()) {
        outError = "GitHub asset key must have format '<channel-or-tag>/<assetName>'.";
        return false;
    }
    const std::string scope = objectKey.substr(0, slash);
    const std::string assetName = objectKey.substr(slash + 1);
    std::vector<GitHubReleaseInfo> releases;
    if (m_hasCache) {
        releases = m_cachedReleases;
        outHttpStatus = 200;
    } else if (!fetchReleases(releases, outHttpStatus, outError)) {
        return false;
    }
    const bool allowLoop = (m_cfg.mode == R2ConfigMode::TestLoopback) && m_cfg.allowLoopbackHttp;
    std::string canonCh;
    const bool isChannelScope = ReleaseSecurity::normalizeChannel(scope, canonCh);
    for (const auto& r : releases) {
        if (r.draft) continue;
        const bool match = isChannelScope ? (r.channel == canonCh) : (r.tagName == scope);
        if (!match) continue;
        for (const auto& a : r.assets) {
            if (a.name != assetName) continue;
            if (!isAssetSizeAllowed(a.sizeBytes)) {
                outHttpStatus = 413;
                outError = "GitHub Release asset exceeds official 2 GiB individual asset limit.";
                return false;
            }
            if (!isAllowedGitHubUrl(a.downloadUrl, allowLoop)) {
                outHttpStatus = 403;
                outError = "Disallowed untrusted GitHub asset download URL rejected.";
                return false;
            }
            outAsset = a;
            return true;
        }
    }
    outHttpStatus = 404;
    outError = "Asset '" + assetName + "' not found in GitHub Releases (" + scope + ").";
    return false;
}

FetchResult GitHubReleasesStorageBackend::fetchText(const std::string& objectKey) {
    FetchResult r;
    GitHubReleaseAsset asset;
    if (!findAssetUrl(objectKey, asset, r.httpStatus, r.error)) {
        r.errorCode = (r.httpStatus == 413) ? "ASSET_TOO_LARGE_FOR_GITHUB" : "NOT_FOUND";
        return r;
    }
    const bool allowLoop = (m_cfg.mode == R2ConfigMode::TestLoopback) && m_cfg.allowLoopbackHttp;
    const std::string hdrFile = makeTmp0600("giri_gha_hdr");
    const std::string cfgFile = makeTmp0600("giri_gha_cfg");
    if (hdrFile.empty() || cfgFile.empty()) {
        if (!hdrFile.empty()) ::unlink(hdrFile.c_str());
        if (!cfgFile.empty()) ::unlink(cfgFile.c_str());
        r.error = "Failed to allocate temporary request files.";
        return r;
    }
    const int maxAttempts = std::max(1, m_cfg.retry.maxRetries);
    for (int attempt = 0; attempt < maxAttempts; ++attempt) {
        r.attempts = attempt + 1;
        std::string curUrl = asset.downloadUrl;
        std::string curHost;
        (void)extractHostFromUrl(curUrl, curHost);
        bool sendAuth = !m_cfg.readOnlyToken.empty();
        bool hopFailed = false;
        bool retryNeeded = false;
        for (int hop = 0; hop <= 3; ++hop) {
            std::map<std::string, std::string> hopHeaders = {{"User-Agent", "giri-os-updater/1.0"}};
            if (sendAuth) hopHeaders["Authorization"] = "Bearer " + m_cfg.readOnlyToken;
            if (!writeCurlCfg(cfgFile, hopHeaders)) {
                r.error = "Failed to write curl config.";
                hopFailed = true;
                break;
            }
            // Explicit redirect handling: NEVER pass -L blindly so every hop is allowlist-checked
            // and Authorization is stripped on cross-origin redirects.
            std::vector<std::string> args = {
                "-sS", "-K", cfgFile,
                "--connect-timeout", std::to_string(std::max(1, m_cfg.retry.connectTimeoutSec)),
                "--max-time", std::to_string(std::max(1, m_cfg.retry.requestTimeoutSec)),
                "--proto", allowLoop ? "=http,https" : "=https",
                "-D", hdrFile,
                curUrl
            };
            int rc = 0;
            std::string out, err;
            if (!execCurl(args, rc, out, err)) {
                r.error = "Failed to execute curl.";
                hopFailed = true;
                break;
            }
            const HttpRespHeaders ph = parseHdrFile(hdrFile);
            r.httpStatus = ph.status;
            if (rc == 0 && (ph.status == 301 || ph.status == 302 || ph.status == 303 || ph.status == 307 || ph.status == 308)) {
                if (ph.location.empty() || !isAllowedGitHubUrl(ph.location, allowLoop)) {
                    r.errorCode = "REDIRECT_DISALLOWED";
                    r.error = "Refused untrusted redirect destination from GitHub asset host.";
                    hopFailed = true;
                    break;
                }
                if (hop == 3) {
                    r.errorCode = "TOO_MANY_REDIRECTS";
                    r.error = "Exceeded maximum redirect hops (3) fetching GitHub asset.";
                    hopFailed = true;
                    break;
                }
                std::string nextHost;
                (void)extractHostFromUrl(ph.location, nextHost);
                if (lowerDual(nextHost) != lowerDual(curHost)) sendAuth = false;
                curHost = nextHost;
                curUrl = ph.location;
                continue;
            }
            if (rc == 0 && ph.status >= 200 && ph.status < 300) {
                r.ok = true;
                r.body = std::move(out);
                r.hasContentLength = ph.hasLen;
                r.contentLength = ph.len;
                r.etag = ph.etag;
                r.error.clear();
                break;
            }
            r.error = redact(!err.empty() ? trimDual(err) : ("GitHub asset fetch failed (HTTP " + std::to_string(ph.status) + ")."));
            if (attempt + 1 < maxAttempts && isTransientHttpOrCurl(rc, ph.status)) {
                backoffSleep(m_cfg.retry, attempt, ph.retryAfter);
                retryNeeded = true;
            }
            hopFailed = true;
            break;
        }
        if (r.ok || (!retryNeeded && hopFailed)) break;
    }
    ::unlink(hdrFile.c_str());
    ::unlink(cfgFile.c_str());
    return r;
}

FetchResult GitHubReleasesStorageBackend::fetchFileResumable(const std::string& objectKey, const std::string& destPath) {
    FetchResult r;
    struct stat dst {};
    if (lstat(destPath.c_str(), &dst) == 0 && S_ISLNK(dst.st_mode)) {
        r.errorCode = "SYMLINK_REFUSED";
        r.error = "Refusing symlink destination path.";
        return r;
    }
    GitHubReleaseAsset asset;
    if (!findAssetUrl(objectKey, asset, r.httpStatus, r.error)) {
        r.errorCode = (r.httpStatus == 413) ? "ASSET_TOO_LARGE_FOR_GITHUB" : "NOT_FOUND";
        return r;
    }
    if (!checkFreeSpace(destPath, asset.sizeBytes + 1024ULL * 1024ULL)) {
        r.errorCode = "INSUFFICIENT_DISK";
        r.error = "Insufficient free disk space for GitHub Release download.";
        return r;
    }
    const fs::path dp(destPath);
    std::error_code ec;
    if (dp.has_parent_path()) fs::create_directories(dp.parent_path(), ec);
    const std::string partPath = destPath + ".part";
    struct stat pst {};
    if (lstat(partPath.c_str(), &pst) == 0 && S_ISLNK(pst.st_mode)) {
        r.errorCode = "SYMLINK_REFUSED";
        r.error = "Refusing symlink partial download path.";
        return r;
    }
    const std::string hopPath = partPath + ".hop";
    struct stat hst {};
    if (lstat(hopPath.c_str(), &hst) == 0 && S_ISLNK(hst.st_mode)) {
        r.errorCode = "SYMLINK_REFUSED";
        r.error = "Refusing symlink temporary hop download path.";
        return r;
    }
    const bool hadPart = (lstat(partPath.c_str(), &pst) == 0 && S_ISREG(pst.st_mode) && pst.st_size > 0);
    const std::uint64_t origPartSize = hadPart ? static_cast<std::uint64_t>(pst.st_size) : 0ULL;
    const bool allowLoop = (m_cfg.mode == R2ConfigMode::TestLoopback) && m_cfg.allowLoopbackHttp;
    const std::string hdrFile = makeTmp0600("giri_ghd_hdr");
    const std::string cfgFile = makeTmp0600("giri_ghd_cfg");
    if (hdrFile.empty() || cfgFile.empty()) {
        if (!hdrFile.empty()) ::unlink(hdrFile.c_str());
        if (!cfgFile.empty()) ::unlink(cfgFile.c_str());
        r.error = "Failed to allocate temporary download files.";
        return r;
    }
    const int maxAttempts = std::max(1, m_cfg.retry.maxRetries);
    for (int attempt = 0; attempt < maxAttempts; ++attempt) {
        r.attempts = attempt + 1;
        std::string curUrl = asset.downloadUrl;
        std::string curHost;
        (void)extractHostFromUrl(curUrl, curHost);
        bool sendAuth = !m_cfg.readOnlyToken.empty();
        bool hopFailed = false;
        bool retryNeeded = false;
        for (int hop = 0; hop <= 3; ++hop) {
            ::unlink(hopPath.c_str());
            ::unlink(hdrFile.c_str());
            std::map<std::string, std::string> hopHeaders = {{"User-Agent", "giri-os-updater/1.0"}};
            if (sendAuth) hopHeaders["Authorization"] = "Bearer " + m_cfg.readOnlyToken;
            if (hadPart) hopHeaders["Range"] = "bytes=" + std::to_string(origPartSize) + "-";
            if (!writeCurlCfg(cfgFile, hopHeaders)) {
                r.error = "Failed to write curl config.";
                hopFailed = true;
                break;
            }
            // Write each hop to a fresh same-filesystem hopFile with explicit Range so
            // HTTP 302/503/403 bodies can never corrupt .part.
            std::vector<std::string> args = {
                "-sS", "-K", cfgFile,
                "--connect-timeout", std::to_string(std::max(1, m_cfg.retry.connectTimeoutSec)),
                "--max-time", std::to_string(std::max(1, m_cfg.retry.requestTimeoutSec)),
                "--proto", allowLoop ? "=http,https" : "=https",
                "-o", hopPath,
                "-D", hdrFile,
                curUrl
            };
            int rc = 0;
            std::string out, err;
            if (!execCurl(args, rc, out, err)) {
                ::unlink(hopPath.c_str());
                r.error = "Failed to execute curl.";
                hopFailed = true;
                break;
            }
            const HttpRespHeaders ph = parseHdrFile(hdrFile);
            r.httpStatus = ph.status;
            if (rc == 0 && (ph.status == 301 || ph.status == 302 || ph.status == 303 || ph.status == 307 || ph.status == 308)) {
                ::unlink(hopPath.c_str());
                if (ph.location.empty() || !isAllowedGitHubUrl(ph.location, allowLoop)) {
                    r.errorCode = "REDIRECT_DISALLOWED";
                    r.error = "Refused untrusted redirect destination downloading GitHub asset.";
                    hopFailed = true;
                    break;
                }
                if (hop == 3) {
                    r.errorCode = "TOO_MANY_REDIRECTS";
                    r.error = "Exceeded maximum redirect hops (3) downloading GitHub asset.";
                    hopFailed = true;
                    break;
                }
                std::string nextHost;
                (void)extractHostFromUrl(ph.location, nextHost);
                if (lowerDual(nextHost) != lowerDual(curHost)) sendAuth = false;
                curHost = nextHost;
                curUrl = ph.location;
                continue;
            }
            if (rc == 0 && ph.status == 206 && hadPart) {
                if (!contentRangeStartsAt(ph.contentRange, origPartSize) ||
                    !appendFileNoFollow(hopPath, partPath) ||
                    std::rename(partPath.c_str(), destPath.c_str()) != 0) {
                    ::unlink(hopPath.c_str());
                    r.errorCode = "RESUME_RANGE_ERROR";
                    r.error = "Failed to safely append resumed HTTP 206 range for GitHub asset.";
                    hopFailed = true;
                    break;
                }
                ::unlink(hopPath.c_str());
                r.ok = true;
                r.resumed = true;
                r.hasContentLength = ph.hasLen;
                r.contentLength = asset.sizeBytes;
                r.etag = ph.etag;
                r.error.clear();
                break;
            }
            if (rc == 0 && ph.status == 200) {
                if (std::rename(hopPath.c_str(), destPath.c_str()) != 0) {
                    ::unlink(hopPath.c_str());
                    r.error = "Failed to commit downloaded GitHub asset.";
                    hopFailed = true;
                    break;
                }
                if (hadPart) ::unlink(partPath.c_str());
                r.ok = true;
                r.resumed = false;
                r.hasContentLength = ph.hasLen;
                r.contentLength = asset.sizeBytes;
                r.etag = ph.etag;
                r.error.clear();
                break;
            }
            ::unlink(hopPath.c_str());
            r.error = redact(!err.empty() ? trimDual(err) : ("GitHub asset download failed (HTTP " + std::to_string(ph.status) + ")."));
            if (attempt + 1 < maxAttempts && isTransientHttpOrCurl(rc, ph.status)) {
                backoffSleep(m_cfg.retry, attempt, ph.retryAfter);
                retryNeeded = true;
            }
            hopFailed = true;
            break;
        }
        if (r.ok || (!retryNeeded && hopFailed)) break;
    }
    ::unlink(hopPath.c_str());
    ::unlink(hdrFile.c_str());
    ::unlink(cfgFile.c_str());
    return r;
}

bool GitHubReleasesStorageBackend::objectExists(const std::string& objectKey) {
    GitHubReleaseAsset a;
    int st = 0;
    std::string err;
    return findAssetUrl(objectKey, a, st, err);
}

ObjectMetadata GitHubReleasesStorageBackend::headObject(const std::string& objectKey) {
    ObjectMetadata m;
    GitHubReleaseAsset a;
    if (!findAssetUrl(objectKey, a, m.httpStatus, m.error)) return m;
    m.exists = true;
    m.httpStatus = 200;
    m.hasContentLength = true;
    m.contentLength = a.sizeBytes;
    m.contentType = a.contentType;
    return m;
}

ListObjectsResult GitHubReleasesStorageBackend::listObjects(const std::string& prefix) {
    ListObjectsResult r;
    std::vector<GitHubReleaseInfo> releases;
    if (!fetchReleases(releases, r.httpStatus, r.error)) return r;
    for (const auto& rel : releases) {
        if (rel.draft) continue;
        for (const auto& a : rel.assets) {
            const std::string key = rel.channel + "/" + a.name;
            if (prefix.empty() || key.rfind(prefix, 0) == 0) {
                r.keys.push_back(key);
            }
        }
    }
    std::sort(r.keys.begin(), r.keys.end());
    r.ok = true;
    r.httpStatus = 200;
    return r;
}

// ============================================================================
// BackblazeB2StorageBackend
// ============================================================================

bool BackblazeB2StorageBackend::validateEndpointForRegion(const std::string& endpoint,
                                                          const std::string& region,
                                                          bool allowLoopbackHttp,
                                                          std::string& outError) {
    if (region.empty() || !isSafeIdentToken(region, 48)) {
        outError = "GIRI_B2_REGION is missing or contains invalid characters (no region invented).";
        return false;
    }
    if (!R2UpdateSupport::isAllowedEndpointUrl(endpoint, allowLoopbackHttp)) {
        outError = "GIRI_B2_ENDPOINT must be a valid https:// URL (no invented endpoint).";
        return false;
    }
    std::string host;
    if (!extractHostFromUrl(endpoint, host)) {
        outError = "GIRI_B2_ENDPOINT host could not be parsed.";
        return false;
    }
    const std::string lh = lowerDual(host);
    if (allowLoopbackHttp && (lh.rfind("127.0.0.1:", 0) == 0 || lh == "127.0.0.1" ||
                              lh.rfind("localhost:", 0) == 0 || lh == "localhost")) {
        outError.clear();
        return true;
    }
    const std::string expectedHost = "s3." + lowerDual(region) + ".backblazeb2.com";
    if (lh != expectedHost) {
        outError = "GIRI_B2_ENDPOINT host '" + host + "' does not match Backblaze B2 region host '" + expectedHost + "'.";
        return false;
    }
    outError.clear();
    return true;
}

bool BackblazeB2StorageBackend::checkB2CostGuard(std::uint64_t currentStoredBytes,
                                                 std::uint64_t addStoredBytes,
                                                 std::uint64_t monthlyEgressBytes,
                                                 std::uint64_t maxFreeStorageBytes,
                                                 std::string& outReason) {
    const std::uint64_t effMax = std::min(maxFreeStorageBytes, BackblazeB2Ceilings::kMaxFreeStorageBytes);
    if (addStoredBytes > effMax || currentStoredBytes > effMax - addStoredBytes) {
        outReason = "Blocked: Backblaze B2 upload would exceed conservative 8 GiB free-tier storage ceiling (< 10 GB free).";
        return false;
    }
    const std::uint64_t projStored = currentStoredBytes + addStoredBytes;
    const std::uint64_t maxFreeEgress = static_cast<std::uint64_t>(
        static_cast<double>(std::max<std::uint64_t>(projStored, 1ULL)) * BackblazeB2Ceilings::kMaxEgressMultiplier);
    if (projStored > 0 && monthlyEgressBytes > maxFreeEgress) {
        outReason = "Blocked: Backblaze B2 tracked egress exceeds conservative 2.5x monthly stored ceiling (< 3x free egress).";
        return false;
    }
    outReason = "Within conservative Backblaze B2 no-surprise-cost ceilings.";
    return true;
}

BackblazeB2StorageBackend::BackblazeB2StorageBackend(BackblazeB2Config config)
    : m_cfg(std::move(config)) {
    while (!m_cfg.endpoint.empty() && m_cfg.endpoint.back() == '/') m_cfg.endpoint.pop_back();
    if (!isSafeIdentToken(m_cfg.bucketName, 63)) {
        m_configError = "Backblaze B2 disabled: GIRI_B2_BUCKET missing or invalid.";
        return;
    }
    const bool allowLoop = (m_cfg.mode == R2ConfigMode::TestLoopback) && m_cfg.allowLoopbackHttp;
    if (!validateEndpointForRegion(m_cfg.endpoint, m_cfg.region, allowLoop, m_configError)) {
        return;
    }
    if (m_cfg.keyId.empty() || m_cfg.applicationKey.empty()) {
        m_configError = "Backblaze B2 disabled: bucket-restricted GIRI_B2_KEY_ID / GIRI_B2_APPLICATION_KEY missing.";
        return;
    }
    m_endpoint = m_cfg.endpoint;
    if (!extractHostFromUrl(m_endpoint, m_hostHeader)) {
        m_configError = "Failed to parse Backblaze B2 host header.";
        return;
    }
    m_cfg.safetyStorageBytes = std::min(m_cfg.safetyStorageBytes, BackblazeB2Ceilings::kMaxFreeStorageBytes);
    m_configured = true;
}

BackblazeB2StorageBackend::~BackblazeB2StorageBackend() {
    wipeSecret(m_cfg.keyId);
    wipeSecret(m_cfg.applicationKey);
}

std::string BackblazeB2StorageBackend::buildCanonicalPath(const std::string& objectKey) const {
    if (objectKey.empty()) return "/" + m_cfg.bucketName;
    return "/" + m_cfg.bucketName + "/" + objectKey;
}

std::string BackblazeB2StorageBackend::buildObjectUrl(const std::string& objectKey,
                                                      const std::string& canonicalQuery) const {
    std::string url = m_endpoint + buildCanonicalPath(objectKey);
    if (!canonicalQuery.empty()) url += "?" + canonicalQuery;
    return url;
}

std::string BackblazeB2StorageBackend::redact(const std::string& s) const {
    return R2UpdateSupport::redactSecrets(s, m_cfg.keyId, m_cfg.applicationKey);
}

std::map<std::string, std::string> BackblazeB2StorageBackend::signRequest(
    const std::string& method,
    const std::string& canonicalUri,
    const std::string& canonicalQuery,
    const std::string& payloadSha256Hex,
    const std::map<std::string, std::string>& extraHeaders) const {
    return R2UpdateSupport::buildSigV4Headers(
        method, m_hostHeader, canonicalUri, canonicalQuery, m_cfg.region,
        m_cfg.keyId, m_cfg.applicationKey, utcCompactNow(), payloadSha256Hex, extraHeaders);
}

FetchResult BackblazeB2StorageBackend::fetchText(const std::string& objectKey) {
    FetchResult r;
    if (!m_configured) {
        r.errorCode = "BACKEND_DISABLED";
        r.error = m_configError;
        return r;
    }
    if (!R2UpdateSupport::isSafeObjectKey(objectKey)) {
        r.errorCode = "UNSAFE_KEY";
        r.error = "Unsafe Backblaze B2 object key rejected.";
        return r;
    }
    const bool allowLoop = (m_cfg.mode == R2ConfigMode::TestLoopback) && m_cfg.allowLoopbackHttp;
    const std::string hdrFile = makeTmp0600("giri_b2_hdr");
    const std::string cfgFile = makeTmp0600("giri_b2_cfg");
    if (hdrFile.empty() || cfgFile.empty()) {
        if (!hdrFile.empty()) ::unlink(hdrFile.c_str());
        if (!cfgFile.empty()) ::unlink(cfgFile.c_str());
        r.error = "Failed to allocate temporary request files.";
        return r;
    }
    const std::string uri = buildCanonicalPath(objectKey);
    const std::string url = buildObjectUrl(objectKey);
    const std::string emptySha = R2UpdateSupport::sha256Hex("");
    const int maxAttempts = std::max(1, m_cfg.retry.maxRetries);
    for (int attempt = 0; attempt < maxAttempts; ++attempt) {
        r.attempts = attempt + 1;
        const auto headers = signRequest("GET", uri, "", emptySha, {});
        if (!writeCurlCfg(cfgFile, headers)) {
            r.error = "Failed to write curl header config.";
            break;
        }
        std::vector<std::string> args = {
            "-sS", "-K", cfgFile,
            "--connect-timeout", std::to_string(std::max(1, m_cfg.retry.connectTimeoutSec)),
            "--max-time", std::to_string(std::max(1, m_cfg.retry.requestTimeoutSec)),
            "--proto", allowLoop ? "=http,https" : "=https",
            "-D", hdrFile,
            url
        };
        int rc = 0;
        std::string out, err;
        if (!execCurl(args, rc, out, err)) {
            r.error = "Failed to execute curl.";
            break;
        }
        const HttpRespHeaders ph = parseHdrFile(hdrFile);
        r.httpStatus = ph.status;
        if (rc == 0 && ph.status >= 200 && ph.status < 300) {
            r.ok = true;
            r.body = std::move(out);
            r.hasContentLength = ph.hasLen;
            r.contentLength = ph.len;
            r.etag = ph.etag;
            r.error.clear();
            break;
        }
        r.errorCode = (ph.status == 401 || ph.status == 403) ? "AUTH_FAILED" : "HTTP_ERROR";
        r.error = redact(!err.empty() ? trimDual(err) : ("Backblaze B2 GET failed (HTTP " + std::to_string(ph.status) + ")."));
        if (attempt + 1 < maxAttempts && isTransientHttpOrCurl(rc, ph.status)) {
            backoffSleep(m_cfg.retry, attempt, ph.retryAfter);
            continue;
        }
        break;
    }
    ::unlink(hdrFile.c_str());
    ::unlink(cfgFile.c_str());
    return r;
}

FetchResult BackblazeB2StorageBackend::fetchFileResumable(const std::string& objectKey, const std::string& destPath) {
    FetchResult r;
    if (!m_configured) {
        r.errorCode = "BACKEND_DISABLED";
        r.error = m_configError;
        return r;
    }
    if (!R2UpdateSupport::isSafeObjectKey(objectKey)) {
        r.errorCode = "UNSAFE_KEY";
        r.error = "Unsafe Backblaze B2 object key rejected.";
        return r;
    }
    struct stat dst {};
    if (lstat(destPath.c_str(), &dst) == 0 && S_ISLNK(dst.st_mode)) {
        r.errorCode = "SYMLINK_REFUSED";
        r.error = "Refusing symlink destination path.";
        return r;
    }
    const fs::path dp(destPath);
    std::error_code ec;
    if (dp.has_parent_path()) fs::create_directories(dp.parent_path(), ec);
    const std::string partPath = destPath + ".part";
    struct stat pst {};
    if (lstat(partPath.c_str(), &pst) == 0 && S_ISLNK(pst.st_mode)) {
        r.errorCode = "SYMLINK_REFUSED";
        r.error = "Refusing symlink partial download path.";
        return r;
    }
    const std::string hopPath = partPath + ".hop";
    struct stat hst {};
    if (lstat(hopPath.c_str(), &hst) == 0 && S_ISLNK(hst.st_mode)) {
        r.errorCode = "SYMLINK_REFUSED";
        r.error = "Refusing symlink temporary hop download path.";
        return r;
    }
    const bool hadPart = (lstat(partPath.c_str(), &pst) == 0 && S_ISREG(pst.st_mode) && pst.st_size > 0);
    const std::uint64_t origPartSize = hadPart ? static_cast<std::uint64_t>(pst.st_size) : 0ULL;
    const bool allowLoop = (m_cfg.mode == R2ConfigMode::TestLoopback) && m_cfg.allowLoopbackHttp;
    const std::string hdrFile = makeTmp0600("giri_b2d_hdr");
    const std::string cfgFile = makeTmp0600("giri_b2d_cfg");
    if (hdrFile.empty() || cfgFile.empty()) {
        if (!hdrFile.empty()) ::unlink(hdrFile.c_str());
        if (!cfgFile.empty()) ::unlink(cfgFile.c_str());
        r.error = "Failed to allocate temporary request files.";
        return r;
    }
    const std::string uri = buildCanonicalPath(objectKey);
    const std::string url = buildObjectUrl(objectKey);
    const std::string emptySha = R2UpdateSupport::sha256Hex("");
    const int maxAttempts = std::max(1, m_cfg.retry.maxRetries);
    for (int attempt = 0; attempt < maxAttempts; ++attempt) {
        r.attempts = attempt + 1;
        ::unlink(hopPath.c_str());
        ::unlink(hdrFile.c_str());
        std::map<std::string, std::string> extra;
        if (hadPart) extra["range"] = "bytes=" + std::to_string(origPartSize) + "-";
        const auto headers = signRequest("GET", uri, "", emptySha, extra);
        if (!writeCurlCfg(cfgFile, headers)) {
            r.error = "Failed to write curl header config.";
            break;
        }
        std::vector<std::string> args = {
            "-sS", "-K", cfgFile,
            "--connect-timeout", std::to_string(std::max(1, m_cfg.retry.connectTimeoutSec)),
            "--max-time", std::to_string(std::max(1, m_cfg.retry.requestTimeoutSec)),
            "--proto", allowLoop ? "=http,https" : "=https",
            "-o", hopPath,
            "-D", hdrFile,
            url
        };
        int rc = 0;
        std::string out, err;
        if (!execCurl(args, rc, out, err)) {
            ::unlink(hopPath.c_str());
            r.error = "Failed to execute curl.";
            break;
        }
        const HttpRespHeaders ph = parseHdrFile(hdrFile);
        r.httpStatus = ph.status;
        if (rc == 0 && ph.status == 206 && hadPart) {
            if (!contentRangeStartsAt(ph.contentRange, origPartSize) ||
                !appendFileNoFollow(hopPath, partPath) ||
                std::rename(partPath.c_str(), destPath.c_str()) != 0) {
                ::unlink(hopPath.c_str());
                r.errorCode = "RESUME_RANGE_ERROR";
                r.error = "Failed to safely append resumed HTTP 206 range for B2 artifact.";
                break;
            }
            ::unlink(hopPath.c_str());
            r.ok = true;
            r.resumed = true;
            r.hasContentLength = ph.hasLen;
            r.contentLength = ph.len;
            r.etag = ph.etag;
            r.error.clear();
            break;
        }
        if (rc == 0 && ph.status == 200) {
            if (std::rename(hopPath.c_str(), destPath.c_str()) != 0) {
                ::unlink(hopPath.c_str());
                r.error = "Failed to commit downloaded B2 artifact.";
                break;
            }
            if (hadPart) ::unlink(partPath.c_str());
            r.ok = true;
            r.resumed = false;
            r.hasContentLength = ph.hasLen;
            r.contentLength = ph.len;
            r.etag = ph.etag;
            r.error.clear();
            break;
        }
        ::unlink(hopPath.c_str());
        r.errorCode = (ph.status == 401 || ph.status == 403) ? "AUTH_FAILED" : "HTTP_ERROR";
        r.error = redact(!err.empty() ? trimDual(err) : ("Backblaze B2 download failed (HTTP " + std::to_string(ph.status) + ")."));
        if (attempt + 1 < maxAttempts && isTransientHttpOrCurl(rc, ph.status)) {
            backoffSleep(m_cfg.retry, attempt, ph.retryAfter);
            continue;
        }
        break;
    }
    ::unlink(hopPath.c_str());
    ::unlink(hdrFile.c_str());
    ::unlink(cfgFile.c_str());
    return r;
}

ObjectMetadata BackblazeB2StorageBackend::headObject(const std::string& objectKey) {
    ObjectMetadata m;
    if (!m_configured) {
        m.error = m_configError;
        return m;
    }
    if (!R2UpdateSupport::isSafeObjectKey(objectKey)) {
        m.error = "Unsafe Backblaze B2 object key rejected.";
        return m;
    }
    const bool allowLoop = (m_cfg.mode == R2ConfigMode::TestLoopback) && m_cfg.allowLoopbackHttp;
    const std::string hdrFile = makeTmp0600("giri_b2h_hdr");
    const std::string cfgFile = makeTmp0600("giri_b2h_cfg");
    if (hdrFile.empty() || cfgFile.empty()) {
        if (!hdrFile.empty()) ::unlink(hdrFile.c_str());
        if (!cfgFile.empty()) ::unlink(cfgFile.c_str());
        m.error = "Failed to allocate temporary request files.";
        return m;
    }
    const auto headers = signRequest("HEAD", buildCanonicalPath(objectKey), "", R2UpdateSupport::sha256Hex(""), {});
    if (writeCurlCfg(cfgFile, headers)) {
        std::vector<std::string> args = {
            "-sS", "-I", "-K", cfgFile,
            "--connect-timeout", std::to_string(std::max(1, m_cfg.retry.connectTimeoutSec)),
            "--max-time", std::to_string(std::max(1, m_cfg.retry.requestTimeoutSec)),
            "--proto", allowLoop ? "=http,https" : "=https",
            "-D", hdrFile,
            buildObjectUrl(objectKey)
        };
        int rc = 0;
        std::string out, err;
        if (execCurl(args, rc, out, err)) {
            const HttpRespHeaders ph = parseHdrFile(hdrFile);
            m.httpStatus = ph.status;
            if (rc == 0 && ph.status >= 200 && ph.status < 300) {
                m.exists = true;
                m.hasContentLength = ph.hasLen;
                m.contentLength = ph.len;
                m.etag = ph.etag;
                m.contentType = ph.contentType;
                m.lastModified = ph.lastModified;
                m.sha256Metadata = ph.sha256Meta;
            } else if (ph.status != 404) {
                m.error = redact(!err.empty() ? trimDual(err) : ("B2 HEAD failed (HTTP " + std::to_string(ph.status) + ")."));
            }
        }
    }
    ::unlink(hdrFile.c_str());
    ::unlink(cfgFile.c_str());
    return m;
}

bool BackblazeB2StorageBackend::objectExists(const std::string& objectKey) {
    return headObject(objectKey).exists;
}

std::string BackblazeB2StorageBackend::stripUrlQueryForLog(const std::string& url) {
    const std::size_t q = url.find('?');
    return (q == std::string::npos) ? url : (url.substr(0, q) + "?[REDACTED]");
}

bool BackblazeB2StorageBackend::verifyUploadedObject(const std::string& objectKey,
                                                     std::uint64_t expectedSizeBytes,
                                                     const std::string& expectedSha256Hex,
                                                     std::string& outError) {
    const ObjectMetadata m = headObject(objectKey);
    if (!m.exists) {
        outError = "Uploaded B2 object missing during post-upload HEAD verification: " + objectKey;
        return false;
    }
    if (!m.hasContentLength || m.contentLength != expectedSizeBytes) {
        outError = "Uploaded B2 object size mismatch for " + objectKey +
                   " (expected " + std::to_string(expectedSizeBytes) +
                   ", got " + std::to_string(m.contentLength) + ").";
        return false;
    }
    const std::string expSha = lowerDual(trimDual(expectedSha256Hex));
    if (!expSha.empty() && !m.sha256Metadata.empty() && lowerDual(m.sha256Metadata) != expSha) {
        outError = "Uploaded B2 object x-amz-meta-sha256 mismatch for " + objectKey + ".";
        return false;
    }
    outError.clear();
    return true;
}

StorageOpResult BackblazeB2StorageBackend::putObject(const std::string& objectKey,
                                                     const std::string& localPath,
                                                     const std::string& expectedSha256Hex,
                                                     const std::string& contentType) {
    StorageOpResult r;
    if (!m_configured) {
        r.errorCode = "BACKEND_DISABLED";
        r.error = m_configError;
        return r;
    }
    if (m_cfg.role != R2CredentialRole::Publisher) {
        r.httpStatus = 403;
        r.errorCode = "PUBLISHER_ROLE_REQUIRED";
        r.error = "Backblaze B2 upload refused: Publisher role required.";
        return r;
    }
    if (!R2UpdateSupport::isSafeObjectKey(objectKey)) {
        r.errorCode = "UNSAFE_KEY";
        r.error = "Unsafe object key rejected.";
        return r;
    }
    struct stat st {};
    if (lstat(localPath.c_str(), &st) != 0 || S_ISLNK(st.st_mode) || !S_ISREG(st.st_mode)) {
        r.errorCode = "INPUT_MISSING_OR_SYMLINK";
        r.error = "Upload source missing or symlink.";
        return r;
    }
    const std::uint64_t fsize = static_cast<std::uint64_t>(st.st_size);
    std::string actualSha;
    if (!R2UpdateSupport::sha256FileHex(localPath, actualSha) ||
        (!expectedSha256Hex.empty() && actualSha != lowerDual(expectedSha256Hex))) {
        r.errorCode = "HASH_MISMATCH";
        r.error = "Upload source SHA-256 verification failed.";
        return r;
    }
    std::string costReason;
    const R2UsageSnapshot snap = m_cfg.usageStatePath.empty() ? R2UsageSnapshot{} : R2UpdateSupport::loadUsage(m_cfg.usageStatePath);
    if (!m_cfg.allowUnverifiedEmptyUsage && !snap.valid) {
        r.usageBlocked = true;
        r.errorCode = "COST_GUARD_USAGE_UNKNOWN";
        r.error = "Backblaze B2 upload blocked: usage state missing/unverified.";
        return r;
    }
    if (!checkB2CostGuard(snap.storageBytes, fsize, m_cfg.monthlyEgressBytes, m_cfg.safetyStorageBytes, costReason)) {
        r.usageBlocked = true;
        r.errorCode = "COST_GUARD_BLOCKED";
        r.error = costReason;
        return r;
    }
    if (!m_cfg.allowOverwriteExisting && headObject(objectKey).exists) {
        r.alreadyExists = true;
        r.httpStatus = 409;
        r.errorCode = "IMMUTABLE_PATH_EXISTS";
        r.error = "Refusing to overwrite immutable B2 object path.";
        return r;
    }
    const std::string ctype = contentType.empty() ? R2UpdateSupport::mimeTypeForObjectKey(objectKey) : contentType;
    const std::string hdrFile = makeTmp0600("giri_b2p_hdr");
    const std::string cfgFile = makeTmp0600("giri_b2p_cfg");
    if (hdrFile.empty() || cfgFile.empty()) {
        if (!hdrFile.empty()) ::unlink(hdrFile.c_str());
        if (!cfgFile.empty()) ::unlink(cfgFile.c_str());
        r.error = "Failed to allocate temporary request files.";
        return r;
    }
    const bool allowLoop = (m_cfg.mode == R2ConfigMode::TestLoopback) && m_cfg.allowLoopbackHttp;
    std::map<std::string, std::string> extra = {
        {"content-type", ctype},
        {"x-amz-meta-sha256", actualSha}
    };
    if (m_cfg.enableSseB2 && m_cfg.mode == R2ConfigMode::Production) {
        extra["x-amz-server-side-encryption"] = "AES256";
    }
    const int maxAttempts = std::max(1, m_cfg.retry.maxRetries);
    for (int attempt = 0; attempt < maxAttempts; ++attempt) {
        r.attempts = attempt + 1;
        const auto headers = signRequest("PUT", buildCanonicalPath(objectKey), "", actualSha, extra);
        if (!writeCurlCfg(cfgFile, headers)) {
            r.error = "Failed to write curl header config.";
            break;
        }
        std::vector<std::string> args = {
            "-sS", "-X", "PUT", "-K", cfgFile,
            "--connect-timeout", std::to_string(std::max(1, m_cfg.retry.connectTimeoutSec)),
            "--max-time", std::to_string(std::max(1, m_cfg.retry.requestTimeoutSec)),
            "--proto", allowLoop ? "=http,https" : "=https",
            "-T", localPath,
            "-D", hdrFile,
            buildObjectUrl(objectKey)
        };
        int rc = 0;
        std::string out, err;
        if (!execCurl(args, rc, out, err)) {
            r.error = "Failed to execute curl.";
            break;
        }
        const HttpRespHeaders ph = parseHdrFile(hdrFile);
        r.httpStatus = ph.status;
        if (rc == 0 && ph.status >= 200 && ph.status < 300) {
            r.ok = true;
            r.bytesTransferred = fsize;
            r.etag = ph.etag;
            r.errorCode.clear();
            r.error.clear();
            if (!m_cfg.usageStatePath.empty()) {
                R2UsageSnapshot upd = snap;
                if (!upd.valid) upd.monthKey = utcCompactNow().substr(0, 7);
                upd.storageBytes += fsize;
                upd.classAOps += 1;
                (void)R2UpdateSupport::saveUsageAtomic(m_cfg.usageStatePath, upd);
            }
            break;
        }
        r.errorCode = (ph.status == 401 || ph.status == 403) ? "AUTH_FAILED" : "PUT_FAILED";
        r.error = redact(!err.empty() ? trimDual(err) : ("Backblaze B2 PUT failed (HTTP " + std::to_string(ph.status) + ")."));
        if (attempt + 1 < maxAttempts && isTransientHttpOrCurl(rc, ph.status)) {
            backoffSleep(m_cfg.retry, attempt, ph.retryAfter);
            continue;
        }
        break;
    }
    ::unlink(hdrFile.c_str());
    ::unlink(cfgFile.c_str());
    return r;
}

StorageOpResult BackblazeB2StorageBackend::abortMultipartUpload(const std::string& objectKey,
                                                                const std::string& uploadId,
                                                                const std::string& resumeStatePath) {
    StorageOpResult r;
    if (!m_configured) {
        r.errorCode = "BACKEND_DISABLED";
        r.error = m_configError;
        return r;
    }
    if (m_cfg.role != R2CredentialRole::Publisher) {
        r.httpStatus = 403;
        r.errorCode = "PUBLISHER_ROLE_REQUIRED";
        r.error = "Backblaze B2 multipart abort refused: Publisher role required.";
        return r;
    }
    if (!R2UpdateSupport::isSafeObjectKey(objectKey) || uploadId.empty()) {
        r.errorCode = "INVALID_ABORT_ARGS";
        r.error = "Invalid object key or uploadId.";
        return r;
    }
    const bool allowLoop = (m_cfg.mode == R2ConfigMode::TestLoopback) && m_cfg.allowLoopbackHttp;
    const std::string query = "uploadId=" + pctEncode(uploadId);
    const std::string hdrFile = makeTmp0600("giri_b2a_hdr");
    const std::string cfgFile = makeTmp0600("giri_b2a_cfg");
    if (hdrFile.empty() || cfgFile.empty()) {
        if (!hdrFile.empty()) ::unlink(hdrFile.c_str());
        if (!cfgFile.empty()) ::unlink(cfgFile.c_str());
        r.error = "Failed to allocate temporary files.";
        return r;
    }
    const auto headers = signRequest("DELETE", buildCanonicalPath(objectKey), query, R2UpdateSupport::sha256Hex(""), {});
    if (writeCurlCfg(cfgFile, headers)) {
        std::vector<std::string> args = {
            "-sS", "-X", "DELETE", "-K", cfgFile,
            "--connect-timeout", std::to_string(std::max(1, m_cfg.retry.connectTimeoutSec)),
            "--max-time", std::to_string(std::max(1, m_cfg.retry.requestTimeoutSec)),
            "--proto", allowLoop ? "=http,https" : "=https",
            "-D", hdrFile,
            buildObjectUrl(objectKey, query)
        };
        int rc = 0;
        std::string out, err;
        if (execCurl(args, rc, out, err)) {
            const HttpRespHeaders ph = parseHdrFile(hdrFile);
            r.httpStatus = ph.status;
            if (rc == 0 && (ph.status == 200 || ph.status == 204)) {
                r.ok = true;
                r.uploadId = uploadId;
                if (!resumeStatePath.empty()) ::unlink(resumeStatePath.c_str());
            } else {
                r.errorCode = "MULTIPART_ABORT_FAILED";
                r.error = redact(!err.empty() ? trimDual(err) : ("B2 AbortMultipartUpload failed (HTTP " + std::to_string(ph.status) + ")."));
            }
        }
    }
    ::unlink(hdrFile.c_str());
    ::unlink(cfgFile.c_str());
    return r;
}

StorageOpResult BackblazeB2StorageBackend::putObjectMultipartResumable(const std::string& objectKey,
                                                                       const std::string& localPath,
                                                                       const std::string& expectedSha256Hex,
                                                                       std::size_t partSizeBytes,
                                                                       const std::string& resumeStatePath,
                                                                       const std::string& contentType) {
    StorageOpResult r;
    if (!m_configured) {
        r.errorCode = "BACKEND_DISABLED";
        r.error = m_configError;
        return r;
    }
    if (m_cfg.role != R2CredentialRole::Publisher) {
        r.httpStatus = 403;
        r.errorCode = "PUBLISHER_ROLE_REQUIRED";
        r.error = "Backblaze B2 multipart upload refused: Publisher role required.";
        return r;
    }
    if (!R2UpdateSupport::isSafeObjectKey(objectKey) || resumeStatePath.empty()) {
        r.errorCode = "INVALID_ARGS";
        r.error = "Unsafe object key or missing resume state path.";
        return r;
    }
    struct stat st {};
    if (lstat(localPath.c_str(), &st) != 0 || S_ISLNK(st.st_mode) || !S_ISREG(st.st_mode)) {
        r.errorCode = "INPUT_MISSING_OR_SYMLINK";
        r.error = "Upload source missing or symlink.";
        return r;
    }
    const std::uint64_t fsize = static_cast<std::uint64_t>(st.st_size);
    std::string actualSha;
    if (!R2UpdateSupport::sha256FileHex(localPath, actualSha) ||
        (!expectedSha256Hex.empty() && actualSha != lowerDual(expectedSha256Hex))) {
        r.errorCode = "HASH_MISMATCH";
        r.error = "Upload source SHA-256 verification failed.";
        return r;
    }
    std::string costReason;
    const R2UsageSnapshot snap = m_cfg.usageStatePath.empty() ? R2UsageSnapshot{} : R2UpdateSupport::loadUsage(m_cfg.usageStatePath);
    if (!m_cfg.allowUnverifiedEmptyUsage && !snap.valid) {
        r.usageBlocked = true;
        r.errorCode = "COST_GUARD_USAGE_UNKNOWN";
        r.error = "Backblaze B2 multipart upload blocked: usage state missing/unverified.";
        return r;
    }
    if (!checkB2CostGuard(snap.storageBytes, fsize, m_cfg.monthlyEgressBytes, m_cfg.safetyStorageBytes, costReason)) {
        r.usageBlocked = true;
        r.errorCode = "COST_GUARD_BLOCKED";
        r.error = costReason;
        return r;
    }

    const std::size_t effPartSize = std::max<std::size_t>(1, partSizeBytes);
    const std::string ctype = contentType.empty() ? R2UpdateSupport::mimeTypeForObjectKey(objectKey) : contentType;
    const bool allowLoop = (m_cfg.mode == R2ConfigMode::TestLoopback) && m_cfg.allowLoopbackHttp;
    const std::string uri = buildCanonicalPath(objectKey);

    std::string uploadId;
    std::map<int, std::string> completedParts;
    struct stat rst {};
    if (lstat(resumeStatePath.c_str(), &rst) == 0 && S_ISLNK(rst.st_mode)) {
        r.errorCode = "SYMLINK_REFUSED";
        r.error = "Refusing symlink multipart resume state path.";
        return r;
    }
    if (lstat(resumeStatePath.c_str(), &rst) == 0 && S_ISREG(rst.st_mode)) {
        std::ifstream ifs(resumeStatePath);
        std::ostringstream oss;
        oss << ifs.rdbuf();
        std::string savedKey, savedSha;
        if (parseMultipartResumeJson(oss.str(), uploadId, savedKey, savedSha, completedParts) &&
            savedKey == objectKey && lowerDual(savedSha) == actualSha) {
            r.uploadId = uploadId;
        } else {
            uploadId.clear();
            completedParts.clear();
        }
    }

    const std::string hdrFile = makeTmp0600("giri_b2mp_hdr");
    const std::string cfgFile = makeTmp0600("giri_b2mp_cfg");
    const std::string partFile = makeTmp0600("giri_b2mp_part");
    if (hdrFile.empty() || cfgFile.empty() || partFile.empty()) {
        if (!hdrFile.empty()) ::unlink(hdrFile.c_str());
        if (!cfgFile.empty()) ::unlink(cfgFile.c_str());
        if (!partFile.empty()) ::unlink(partFile.c_str());
        r.error = "Failed to allocate temporary multipart files.";
        return r;
    }

    if (uploadId.empty()) {
        std::map<std::string, std::string> initHeaders = {
            {"content-type", ctype},
            {"x-amz-meta-sha256", actualSha}
        };
        if (m_cfg.enableSseB2 && m_cfg.mode == R2ConfigMode::Production) {
            initHeaders["x-amz-server-side-encryption"] = "AES256";
        }
        const auto headers = signRequest("POST", uri, "uploads=", R2UpdateSupport::sha256Hex(""), initHeaders);
        if (writeCurlCfg(cfgFile, headers)) {
            std::vector<std::string> args = {
                "-sS", "-X", "POST", "-K", cfgFile,
                "--connect-timeout", std::to_string(std::max(1, m_cfg.retry.connectTimeoutSec)),
                "--max-time", std::to_string(std::max(1, m_cfg.retry.requestTimeoutSec)),
                "--proto", allowLoop ? "=http,https" : "=https",
                "-D", hdrFile,
                buildObjectUrl(objectKey, "uploads=")
            };
            int rc = 0;
            std::string out, err;
            if (execCurl(args, rc, out, err)) {
                const HttpRespHeaders ph = parseHdrFile(hdrFile);
                r.httpStatus = ph.status;
                if (rc == 0 && ph.status >= 200 && ph.status < 300) {
                    uploadId = xmlTagVal(out, "UploadId");
                    r.uploadId = uploadId;
                    if (!uploadId.empty()) {
                        (void)writeAtomic0600(resumeStatePath, formatMultipartResumeJson(uploadId, objectKey, actualSha, fsize, completedParts));
                    }
                } else {
                    r.errorCode = "MULTIPART_INIT_FAILED";
                    r.error = redact(!err.empty() ? trimDual(err) : "B2 InitiateMultipartUpload failed.");
                }
            }
        }
    }

    if (uploadId.empty()) {
        if (r.errorCode.empty()) r.errorCode = "MULTIPART_INIT_FAILED";
        ::unlink(hdrFile.c_str());
        ::unlink(cfgFile.c_str());
        ::unlink(partFile.c_str());
        return r;
    }

    std::ifstream src(localPath, std::ios::binary);
    std::vector<char> chunk(effPartSize);
    int partNum = 0;
    bool allOk = true;
    while (src.good()) {
        src.read(chunk.data(), static_cast<std::streamsize>(effPartSize));
        const std::streamsize got = src.gcount();
        if (got <= 0) break;
        ++partNum;
        if (completedParts.count(partNum) > 0) continue;
        const std::string pData(chunk.data(), static_cast<std::size_t>(got));
        const std::string pSha = R2UpdateSupport::sha256Hex(pData);
        if (!writeAtomic0600(partFile, pData)) {
            r.errorCode = "MULTIPART_TEMP_WRITE_FAILED";
            r.error = "Failed writing temporary multipart chunk.";
            allOk = false;
            break;
        }
        const std::string q = "partNumber=" + std::to_string(partNum) + "&uploadId=" + pctEncode(uploadId);
        const int maxAttempts = std::max(1, m_cfg.retry.maxRetries);
        bool partOk = false;
        for (int attempt = 0; attempt < maxAttempts; ++attempt) {
            r.attempts += 1;
            const auto headers = signRequest("PUT", uri, q, pSha, {{"content-type", "application/octet-stream"}});
            if (!writeCurlCfg(cfgFile, headers)) break;
            std::vector<std::string> args = {
                "-sS", "-X", "PUT", "-K", cfgFile,
                "--connect-timeout", std::to_string(std::max(1, m_cfg.retry.connectTimeoutSec)),
                "--max-time", std::to_string(std::max(1, m_cfg.retry.requestTimeoutSec)),
                "--proto", allowLoop ? "=http,https" : "=https",
                "-T", partFile,
                "-D", hdrFile,
                buildObjectUrl(objectKey, q)
            };
            int rc = 0;
            std::string out, err;
            if (!execCurl(args, rc, out, err)) break;
            const HttpRespHeaders ph = parseHdrFile(hdrFile);
            r.httpStatus = ph.status;
            if (rc == 0 && ph.status >= 200 && ph.status < 300 && !ph.etag.empty()) {
                completedParts[partNum] = ph.etag;
                (void)writeAtomic0600(resumeStatePath, formatMultipartResumeJson(uploadId, objectKey, actualSha, fsize, completedParts));
                partOk = true;
                break;
            }
            r.errorCode = "MULTIPART_PART_FAILED";
            r.error = redact(!err.empty() ? trimDual(err) : ("B2 multipart part " + std::to_string(partNum) + " failed (HTTP " + std::to_string(ph.status) + ")."));
            if (attempt + 1 < maxAttempts && isTransientHttpOrCurl(rc, ph.status)) {
                backoffSleep(m_cfg.retry, attempt, ph.retryAfter);
                continue;
            }
            break;
        }
        if (!partOk) {
            allOk = false;
            break;
        }
    }

    if (allOk) {
        std::ostringstream xml;
        xml << "<CompleteMultipartUpload>";
        for (const auto& kv : completedParts) {
            xml << "<Part><PartNumber>" << kv.first << "</PartNumber><ETag>\"" << kv.second << "\"</ETag></Part>";
        }
        xml << "</CompleteMultipartUpload>";
        const std::string xmlStr = xml.str();
        const std::string xmlSha = R2UpdateSupport::sha256Hex(xmlStr);
        if (writeAtomic0600(partFile, xmlStr)) {
            const std::string compQ = "uploadId=" + pctEncode(uploadId);
            const auto headers = signRequest("POST", uri, compQ, xmlSha, {{"content-type", "application/xml"}});
            if (writeCurlCfg(cfgFile, headers)) {
                std::vector<std::string> args = {
                    "-sS", "-X", "POST", "-K", cfgFile,
                    "--connect-timeout", std::to_string(std::max(1, m_cfg.retry.connectTimeoutSec)),
                    "--max-time", std::to_string(std::max(1, m_cfg.retry.requestTimeoutSec)),
                    "--proto", allowLoop ? "=http,https" : "=https",
                    "--data-binary", "@" + partFile,
                    "-D", hdrFile,
                    buildObjectUrl(objectKey, compQ)
                };
                int rc = 0;
                std::string out, err;
                if (execCurl(args, rc, out, err)) {
                    const HttpRespHeaders ph = parseHdrFile(hdrFile);
                    r.httpStatus = ph.status;
                    if (rc == 0 && ph.status >= 200 && ph.status < 300) {
                        r.ok = true;
                        r.bytesTransferred = fsize;
                        r.etag = stripQuotesDual(xmlTagVal(out, "ETag"));
                        if (r.etag.empty()) r.etag = ph.etag;
                        r.errorCode.clear();
                        r.error.clear();
                        ::unlink(resumeStatePath.c_str());
                        if (!m_cfg.usageStatePath.empty()) {
                            R2UsageSnapshot upd = snap;
                            if (!upd.valid) upd.monthKey = utcCompactNow().substr(0, 7);
                            upd.storageBytes += fsize;
                            upd.classAOps += static_cast<std::uint64_t>(completedParts.size() + 2);
                            (void)R2UpdateSupport::saveUsageAtomic(m_cfg.usageStatePath, upd);
                        }
                    } else {
                        r.errorCode = "MULTIPART_COMPLETE_FAILED";
                        r.error = redact(!err.empty() ? trimDual(err) : "B2 multipart completion failed.");
                    }
                }
            }
        }
    }

    ::unlink(hdrFile.c_str());
    ::unlink(cfgFile.c_str());
    ::unlink(partFile.c_str());
    return r;
}

ListObjectsResult BackblazeB2StorageBackend::listObjects(const std::string& prefix) {
    ListObjectsResult r;
    if (!m_configured) {
        r.error = m_configError;
        return r;
    }
    const bool allowLoop = (m_cfg.mode == R2ConfigMode::TestLoopback) && m_cfg.allowLoopbackHttp;
    const std::string query = prefix.empty() ? "list-type=2" : ("list-type=2&prefix=" + pctEncode(prefix));
    const std::string hdrFile = makeTmp0600("giri_b2l_hdr");
    const std::string cfgFile = makeTmp0600("giri_b2l_cfg");
    if (hdrFile.empty() || cfgFile.empty()) {
        if (!hdrFile.empty()) ::unlink(hdrFile.c_str());
        if (!cfgFile.empty()) ::unlink(cfgFile.c_str());
        r.error = "Failed to allocate temporary request files.";
        return r;
    }
    const auto headers = signRequest("GET", buildCanonicalPath(""), query, R2UpdateSupport::sha256Hex(""), {});
    if (writeCurlCfg(cfgFile, headers)) {
        std::vector<std::string> args = {
            "-sS", "-K", cfgFile,
            "--connect-timeout", std::to_string(std::max(1, m_cfg.retry.connectTimeoutSec)),
            "--max-time", std::to_string(std::max(1, m_cfg.retry.requestTimeoutSec)),
            "--proto", allowLoop ? "=http,https" : "=https",
            "-D", hdrFile,
            buildObjectUrl("", query)
        };
        int rc = 0;
        std::string out, err;
        if (execCurl(args, rc, out, err)) {
            const HttpRespHeaders ph = parseHdrFile(hdrFile);
            r.httpStatus = ph.status;
            if (rc == 0 && ph.status >= 200 && ph.status < 300) {
                r.ok = true;
                r.keys = xmlAllTagVals(out, "Key");
                r.truncated = (xmlTagVal(out, "IsTruncated") == "true");
            } else {
                r.error = redact(!err.empty() ? trimDual(err) : ("B2 ListObjectsV2 failed (HTTP " + std::to_string(ph.status) + ")."));
            }
        }
    }
    ::unlink(hdrFile.c_str());
    ::unlink(cfgFile.c_str());
    return r;
}

StorageOpResult BackblazeB2StorageBackend::deleteObject(const std::string& objectKey,
                                                        bool explicitMaintenanceAuthorized) {
    StorageOpResult r;
    if (!m_configured) {
        r.errorCode = "BACKEND_DISABLED";
        r.error = m_configError;
        return r;
    }
    if (m_cfg.role != R2CredentialRole::Publisher || !m_cfg.allowMaintenanceDelete || !explicitMaintenanceAuthorized) {
        r.httpStatus = 403;
        r.errorCode = "DELETE_NOT_AUTHORIZED";
        r.error = "Backblaze B2 DELETE refused: requires Publisher role, config opt-in, and explicit authorization.";
        return r;
    }
    if (!R2UpdateSupport::isSafeObjectKey(objectKey)) {
        r.errorCode = "UNSAFE_KEY";
        r.error = "Unsafe object key rejected.";
        return r;
    }
    const bool allowLoop = (m_cfg.mode == R2ConfigMode::TestLoopback) && m_cfg.allowLoopbackHttp;
    const std::string hdrFile = makeTmp0600("giri_b2x_hdr");
    const std::string cfgFile = makeTmp0600("giri_b2x_cfg");
    if (hdrFile.empty() || cfgFile.empty()) {
        if (!hdrFile.empty()) ::unlink(hdrFile.c_str());
        if (!cfgFile.empty()) ::unlink(cfgFile.c_str());
        r.error = "Failed to allocate temporary request files.";
        return r;
    }
    const auto headers = signRequest("DELETE", buildCanonicalPath(objectKey), "", R2UpdateSupport::sha256Hex(""), {});
    if (writeCurlCfg(cfgFile, headers)) {
        std::vector<std::string> args = {
            "-sS", "-X", "DELETE", "-K", cfgFile,
            "--connect-timeout", std::to_string(std::max(1, m_cfg.retry.connectTimeoutSec)),
            "--max-time", std::to_string(std::max(1, m_cfg.retry.requestTimeoutSec)),
            "--proto", allowLoop ? "=http,https" : "=https",
            "-D", hdrFile,
            buildObjectUrl(objectKey)
        };
        int rc = 0;
        std::string out, err;
        if (execCurl(args, rc, out, err)) {
            const HttpRespHeaders ph = parseHdrFile(hdrFile);
            r.httpStatus = ph.status;
            if (rc == 0 && (ph.status == 200 || ph.status == 204)) {
                r.ok = true;
            } else {
                r.errorCode = "DELETE_FAILED";
                r.error = redact(!err.empty() ? trimDual(err) : ("Backblaze B2 DELETE failed (HTTP " + std::to_string(ph.status) + ")."));
            }
        }
    }
    ::unlink(hdrFile.c_str());
    ::unlink(cfgFile.c_str());
    return r;
}

// ============================================================================
// GitHubAppAuth (publisher-side validation & JWT helpers — NEVER client keys!)
// ============================================================================

bool GitHubAppAuth::validatePrivateFallbackRepo(const std::string& repo, std::string& outError) {
    const std::string t = trimDual(repo);
    const std::size_t slash = t.find('/');
    if (slash == std::string::npos || slash == 0 || slash + 1 >= t.size() ||
        t.find('/', slash + 1) != std::string::npos) {
        outError = "GIRI_GITHUB_FALLBACK_REPOSITORY must have exact format 'owner/repo'.";
        return false;
    }
    const std::string owner = t.substr(0, slash);
    const std::string name = t.substr(slash + 1);
    if (!isSafeIdentToken(owner, 64) || !isSafeIdentToken(name, 100)) {
        outError = "GIRI_GITHUB_FALLBACK_REPOSITORY contains unsafe characters.";
        return false;
    }
    if (lowerDual(t) == lowerDual(kPublicSourceRepo)) {
        outError = "Refusing public source repository 'abhinavgiri45/giri-os' as private fallback target.";
        return false;
    }
    outError.clear();
    return true;
}

bool GitHubAppAuth::validateAppConfig(const std::string& appId,
                                      const std::string& installationId,
                                      const std::string& repository,
                                      const std::string& pemPrivateKey,
                                      std::string& outError) {
    auto isDigits = [](const std::string& s) {
        return !s.empty() && s.size() <= 20 &&
               std::all_of(s.begin(), s.end(), [](unsigned char c) { return std::isdigit(c) != 0; });
    };
    const std::string aid = trimDual(appId);
    const std::string iid = trimDual(installationId);
    if (!isDigits(aid)) {
        outError = "GIRI_GITHUB_FALLBACK_APP_ID must be a numeric GitHub App ID.";
        return false;
    }
    if (!isDigits(iid)) {
        outError = "GIRI_GITHUB_FALLBACK_INSTALLATION_ID must be a numeric installation ID.";
        return false;
    }
    if (!validatePrivateFallbackRepo(repository, outError)) {
        return false;
    }
    if (pemPrivateKey.find("-----BEGIN ") == std::string::npos ||
        pemPrivateKey.find("PRIVATE KEY-----") == std::string::npos ||
        pemPrivateKey.find("-----END ") == std::string::npos) {
        outError = "GIRI_GITHUB_FALLBACK_PRIVATE_KEY is missing or not a valid PEM private key.";
        return false;
    }
    outError.clear();
    return true;
}

bool GitHubAppAuth::buildJwtPayloadJson(const std::string& appId,
                                        std::int64_t issuedAtEpochSec,
                                        std::int64_t expiresAtEpochSec,
                                        std::string& outJson,
                                        std::string& outError) {
    const std::string aid = trimDual(appId);
    if (aid.empty() || !std::all_of(aid.begin(), aid.end(), [](unsigned char c) { return std::isdigit(c) != 0; })) {
        outError = "Invalid numeric GitHub App ID for JWT payload.";
        return false;
    }
    if (issuedAtEpochSec <= 0 || expiresAtEpochSec <= issuedAtEpochSec ||
        (expiresAtEpochSec - issuedAtEpochSec) > kMaxJwtLifetimeSec) {
        outError = "GitHub App JWT lifetime invalid (must satisfy 0 < exp - iat <= 600 seconds).";
        return false;
    }
    outJson = "{\"iat\":" + std::to_string(issuedAtEpochSec) +
              ",\"exp\":" + std::to_string(expiresAtEpochSec) +
              ",\"iss\":\"" + aid + "\"}";
    outError.clear();
    return true;
}

bool GitHubAppAuth::isInstallationTokenExpired(const std::string& expiresAtUtc,
                                               const std::string& nowUtc,
                                               std::string& outReason) {
    return ReleaseSecurity::isMetadataExpired(expiresAtUtc, nowUtc, outReason);
}

std::string GitHubAppAuth::redactToken(std::string text, const std::string& token) {
    if (!token.empty()) {
        std::size_t pos = 0;
        while ((pos = text.find(token, pos)) != std::string::npos) {
            text.replace(pos, token.size(), "[REDACTED-GH-APP-TOKEN]");
            pos += 23;
        }
    }
    const std::size_t pemStart = text.find("-----BEGIN ");
    if (pemStart != std::string::npos) {
        const std::size_t pemEnd = text.find("PRIVATE KEY-----", pemStart);
        if (pemEnd != std::string::npos) {
            const std::size_t endTail = text.find("-----END ", pemEnd);
            if (endTail != std::string::npos) {
                const std::size_t closeLine = text.find("-----", endTail + 9);
                const std::size_t replaceEnd = (closeLine != std::string::npos) ? (closeLine + 5) : text.size();
                text.replace(pemStart, replaceEnd - pemStart, "[REDACTED-PEM-PRIVATE-KEY]");
            }
        }
    }
    return text;
}

// ============================================================================
// UpdateStorageSelector (PRIMARY: Backblaze B2, SECONDARY: Private GitHub)
// ============================================================================

UpdateStorageBackendKind UpdateStorageSelector::parseBackendKind(const std::string& raw) {
    const std::string v = lowerDual(trimDual(raw));
    if (v.empty() || v == "backblaze-b2" || v == "b2") return UpdateStorageBackendKind::BackblazeB2;
    if (v == "github" || v == "github-releases") return UpdateStorageBackendKind::GitHubReleases;
    return UpdateStorageBackendKind::Invalid;
}

const char* UpdateStorageSelector::backendKindName(UpdateStorageBackendKind kind) noexcept {
    switch (kind) {
        case UpdateStorageBackendKind::BackblazeB2: return "backblaze-b2";
        case UpdateStorageBackendKind::GitHubReleases: return "github-releases";
        case UpdateStorageBackendKind::Invalid: return "invalid";
    }
    return "invalid";
}

DualPublishMode UpdateStorageSelector::parsePublishMode(const std::string& raw, bool& outValid) {
    const std::string v = lowerDual(trimDual(raw));
    outValid = true;
    if (v.empty() || v == "both") return DualPublishMode::Both;
    if (v == "primary-only") return DualPublishMode::PrimaryOnly;
    if (v == "secondary-only") return DualPublishMode::SecondaryOnly;
    outValid = false;
    return DualPublishMode::Both;
}

B2EnvVars UpdateStorageSelector::loadConfigFromMap(const std::map<std::string, std::string>& envMap) {
    B2EnvVars out;
    auto get = [&](const char* k) -> std::string {
        const auto it = envMap.find(k);
        return (it == envMap.end()) ? std::string{} : trimDual(it->second);
    };
    out.backendSelector = get(kEnvBackendSelector);
    out.bucketName = get(kEnvB2Bucket);
    out.region = get(kEnvB2Region);
    out.endpoint = get(kEnvB2Endpoint);
    out.keyId = get(kEnvB2KeyId);
    out.applicationKey = get(kEnvB2AppKey);
    out.configured = !out.bucketName.empty() && !out.region.empty() &&
                     !out.endpoint.empty() && !out.keyId.empty() && !out.applicationKey.empty();
    return out;
}

GitHubFallbackEnvVars UpdateStorageSelector::loadFallbackConfigFromMap(const std::map<std::string, std::string>& envMap) {
    GitHubFallbackEnvVars out;
    auto get = [&](const char* k) -> std::string {
        const auto it = envMap.find(k);
        return (it == envMap.end()) ? std::string{} : trimDual(it->second);
    };
    out.appId = get(kEnvGhFallbackAppId);
    out.installationId = get(kEnvGhFallbackInstallationId);
    out.repository = get(kEnvGhFallbackRepo);
    out.privateKeyPem = get(kEnvGhFallbackPrivateKey);
    std::string err;
    out.configured = GitHubAppAuth::validateAppConfig(
        out.appId, out.installationId, out.repository, out.privateKeyPem, err);
    return out;
}

DualHealthReport UpdateStorageSelector::checkDualHealth(IUpdateStorageBackend* b2Backend,
                                                        IUpdateStorageBackend* githubBackend,
                                                        const std::string& probeKey) {
    DualHealthReport rep;
    auto probe = [&](IUpdateStorageBackend* b, const char* id, DestinationHealth& out) {
        out.backendId = id;
        if (!b || !b->isConfigured()) {
            out.configured = false;
            out.errorCode = "NOT_CONFIGURED";
            out.error = std::string(id) + " is not configured.";
            return;
        }
        out.configured = true;
        if (probeKey.empty()) {
            out.reachable = false;
            out.errorCode = "NO_PROBE_KEY";
            out.error = "No probe object key supplied.";
            return;
        }
        const ObjectMetadata m = b->headObject(probeKey);
        out.httpStatus = m.httpStatus;
        out.reachable = (m.httpStatus >= 200 && m.httpStatus < 300) || (m.httpStatus == 404);
        if (!out.reachable) {
            out.errorCode = (m.httpStatus == 401 || m.httpStatus == 403) ? "AUTH_FAILED" : "UNREACHABLE";
            out.error = m.error.empty() ? ("Probe failed (HTTP " + std::to_string(m.httpStatus) + ").") : m.error;
        }
    };
    probe(b2Backend, "backblaze-b2", rep.primaryB2);
    probe(githubBackend, "github-releases", rep.secondaryGitHub);
    return rep;
}

void UpdateStorageSelector::finalizeDualPublishReport(DualPublishReport& report) {
    const bool wantB2 = (report.mode == DualPublishMode::Both || report.mode == DualPublishMode::PrimaryOnly);
    const bool wantGh = (report.mode == DualPublishMode::Both || report.mode == DualPublishMode::SecondaryOnly);
    const bool b2Ok = !wantB2 || (report.primaryB2.attempted && report.primaryB2.ok);
    const bool ghOk = !wantGh || (report.secondaryGitHub.attempted && report.secondaryGitHub.ok);
    report.allRequestedSucceeded = b2Ok && ghOk;
    if (report.mode == DualPublishMode::Both) {
        report.partialSuccess = (report.primaryB2.ok != report.secondaryGitHub.ok);
    } else {
        report.partialSuccess = false;
    }
}

IUpdateStorageBackend* UpdateStorageSelector::selectBackendForArtifact(
    UpdateStorageBackendKind configuredKind,
    std::uint64_t expectedArtifactBytes,
    IUpdateStorageBackend* githubBackend,
    IUpdateStorageBackend* b2Backend,
    std::string& outErrorCode,
    std::string& outError) {
    outErrorCode.clear();
    outError.clear();
    if (configuredKind == UpdateStorageBackendKind::Invalid) {
        outErrorCode = "INVALID_BACKEND_SELECTOR";
        outError = "Unrecognized GIRI_UPDATE_STORAGE_BACKEND (allowed: 'backblaze-b2', 'github').";
        return nullptr;
    }
    const bool oversizedForGitHub = (expectedArtifactBytes >= GitHubReleasesLimits::kMaxAssetBytes);
    if (oversizedForGitHub) {
        if (b2Backend && b2Backend->isConfigured()) {
            return b2Backend;
        }
        outErrorCode = "OVERSIZED_NO_B2_CONFIGURED";
        outError = "Artifact exceeds GitHub Releases 2 GiB asset limit, and primary Backblaze B2 is not configured.";
        return nullptr;
    }
    if (configuredKind == UpdateStorageBackendKind::BackblazeB2) {
        if (b2Backend && b2Backend->isConfigured()) {
            return b2Backend;
        }
        outErrorCode = "B2_NOT_CONFIGURED";
        outError = "Primary Backblaze B2 backend is not configured.";
        return nullptr;
    }
    if (githubBackend && githubBackend->isConfigured()) {
        return githubBackend;
    }
    outErrorCode = "GITHUB_NOT_CONFIGURED";
    outError = "Secondary private GitHub fallback backend is not configured.";
    return nullptr;
}

ArtifactFetchDecision UpdateStorageSelector::fetchVerifiedArtifact(
    UpdateStorageBackendKind configuredKind,
    const ReleaseVerifyResult& verifiedRelease,
    const ReleaseArtifactEntry& artifact,
    const std::string& objectKey,
    const std::string& destDir,
    IUpdateStorageBackend* githubBackend,
    IUpdateStorageBackend* b2Backend) {
    ArtifactFetchDecision dec;
    if (!verifiedRelease.ok) {
        dec.errorCode = ReleaseSecurity::errorName(verifiedRelease.code);
        dec.error = "Refusing download: release metadata has not passed signature verification.";
        return dec;
    }
    IUpdateStorageBackend* primary = selectBackendForArtifact(
        configuredKind, artifact.sizeBytes, githubBackend, b2Backend, dec.errorCode, dec.error);
    if (!primary) return dec;

    const std::string fileName = fs::path(artifact.relativePath).filename().string();
    const std::string destPath = destDir + "/" + fileName;

    auto tryFetch = [&](IUpdateStorageBackend* backend) -> bool {
        dec.selectedBackendId = backend->backendId();
        const FetchResult fr = backend->fetchFileResumable(objectKey, destPath);
        if (!fr.ok) {
            dec.errorCode = fr.errorCode.empty() ? "DOWNLOAD_FAILED" : fr.errorCode;
            dec.error = fr.error;
            return false;
        }
        std::string vErr;
        const ReleaseVerifyError ve = ReleaseSecurity::verifyArtifactFile(destPath, artifact, vErr);
        if (ve != ReleaseVerifyError::Ok) {
            ::unlink(destPath.c_str());
            dec.errorCode = ReleaseSecurity::errorName(ve);
            dec.error = vErr;
            return false;
        }
        dec.ok = true;
        dec.localPath = destPath;
        dec.verifiedFingerprint40 = verifiedRelease.verifiedFingerprint40;
        dec.errorCode.clear();
        dec.error.clear();
        return true;
    };

    if (tryFetch(primary)) return dec;

    // Deliberate, safe fallback: ONLY if Backblaze B2 was selected and failed, AND the
    // artifact fits within GitHub Releases' < 2 GiB limit AND GitHub is configured.
    // Never silently fall back to an untrusted mirror, and never bypass signature/hash checks.
    const bool fitsGitHub = GitHubReleasesStorageBackend::isAssetSizeAllowed(artifact.sizeBytes);
    if (primary == b2Backend && fitsGitHub && githubBackend && githubBackend->isConfigured()) {
        const std::string b2Err = dec.error;
        if (tryFetch(githubBackend)) {
            dec.usedFallback = true;
            return dec;
        }
        dec.error = "Backblaze B2 failed (" + b2Err + "); GitHub fallback also failed (" + dec.error + ").";
    }
    return dec;
}

}  // namespace girishell
