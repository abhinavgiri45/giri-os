#include "girishell/R2UpdateBackend.hpp"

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
#include <set>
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

constexpr std::array<std::uint32_t, 64> kSha256K = {
    0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
    0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
    0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
    0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
    0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
    0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
    0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
    0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u, 0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u
};

inline std::uint32_t rotr32(std::uint32_t x, unsigned n) noexcept {
    return (x >> n) | (x << (32u - n));
}

struct Sha256Ctx {
    std::array<std::uint32_t, 8> h = {
        0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
        0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u
    };
    std::uint64_t totalBits = 0;
    std::array<std::uint8_t, 64> buf{};
    std::size_t bufLen = 0;

    void compress(const std::uint8_t* block) noexcept {
        std::array<std::uint32_t, 64> w{};
        for (std::size_t i = 0; i < 16; ++i) {
            w[i] = (static_cast<std::uint32_t>(block[i * 4]) << 24) |
                   (static_cast<std::uint32_t>(block[i * 4 + 1]) << 16) |
                   (static_cast<std::uint32_t>(block[i * 4 + 2]) << 8) |
                   static_cast<std::uint32_t>(block[i * 4 + 3]);
        }
        for (std::size_t i = 16; i < 64; ++i) {
            const std::uint32_t s0 = rotr32(w[i - 15], 7) ^ rotr32(w[i - 15], 18) ^ (w[i - 15] >> 3);
            const std::uint32_t s1 = rotr32(w[i - 2], 17) ^ rotr32(w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        std::uint32_t a = h[0], b = h[1], c = h[2], d = h[3];
        std::uint32_t e = h[4], f = h[5], g = h[6], hh = h[7];
        for (std::size_t i = 0; i < 64; ++i) {
            const std::uint32_t S1 = rotr32(e, 6) ^ rotr32(e, 11) ^ rotr32(e, 25);
            const std::uint32_t ch = (e & f) ^ ((~e) & g);
            const std::uint32_t temp1 = hh + S1 + ch + kSha256K[i] + w[i];
            const std::uint32_t S0 = rotr32(a, 2) ^ rotr32(a, 13) ^ rotr32(a, 22);
            const std::uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
            const std::uint32_t temp2 = S0 + maj;
            hh = g; g = f; f = e; e = d + temp1;
            d = c; c = b; b = a; a = temp1 + temp2;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d;
        h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
    }

    void update(const std::uint8_t* data, std::size_t len) noexcept {
        totalBits += static_cast<std::uint64_t>(len) * 8ULL;
        while (len > 0) {
            const std::size_t take = std::min(len, 64 - bufLen);
            std::memcpy(buf.data() + bufLen, data, take);
            bufLen += take;
            data += take;
            len -= take;
            if (bufLen == 64) {
                compress(buf.data());
                bufLen = 0;
            }
        }
    }

    std::array<std::uint8_t, 32> finalize() noexcept {
        buf[bufLen++] = 0x80u;
        if (bufLen > 56) {
            while (bufLen < 64) buf[bufLen++] = 0;
            compress(buf.data());
            bufLen = 0;
        }
        while (bufLen < 56) buf[bufLen++] = 0;
        for (int i = 7; i >= 0; --i) {
            buf[bufLen++] = static_cast<std::uint8_t>((totalBits >> (i * 8)) & 0xffu);
        }
        compress(buf.data());
        std::array<std::uint8_t, 32> digest{};
        for (std::size_t i = 0; i < 8; ++i) {
            digest[i * 4] = static_cast<std::uint8_t>((h[i] >> 24) & 0xffu);
            digest[i * 4 + 1] = static_cast<std::uint8_t>((h[i] >> 16) & 0xffu);
            digest[i * 4 + 2] = static_cast<std::uint8_t>((h[i] >> 8) & 0xffu);
            digest[i * 4 + 3] = static_cast<std::uint8_t>(h[i] & 0xffu);
        }
        return digest;
    }
};

std::string bytesToHex(const std::array<std::uint8_t, 32>& b) {
    static constexpr char kHex[] = "0123456789abcdef";
    std::string out(64, '0');
    for (std::size_t i = 0; i < 32; ++i) {
        out[i * 2] = kHex[(b[i] >> 4) & 0xf];
        out[i * 2 + 1] = kHex[b[i] & 0xf];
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

std::string toLowerAscii(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return s;
}

std::string stripQuotes(const std::string& s) {
    if (s.size() >= 2 && ((s.front() == '"' && s.back() == '"') || (s.front() == '\'' && s.back() == '\''))) {
        return s.substr(1, s.size() - 2);
    }
    return s;
}

void secureWipeString(std::string& s) noexcept {
    volatile char* p = s.data();
    for (std::size_t i = 0; i < s.size(); ++i) {
        p[i] = '\0';
    }
    s.clear();
}

std::string utcIsoCompactNow() {
    std::time_t now = std::time(nullptr);
    struct tm tmbuf {};
    gmtime_r(&now, &tmbuf);
    char buf[32];
    std::strftime(buf, sizeof(buf), "%Y%m%dT%H%M%SZ", &tmbuf);
    return std::string(buf);
}

std::string utcMonthNow() {
    std::time_t now = std::time(nullptr);
    struct tm tmbuf {};
    gmtime_r(&now, &tmbuf);
    char buf[16];
    std::strftime(buf, sizeof(buf), "%Y-%m", &tmbuf);
    return std::string(buf);
}

bool writeFileAtomic0600(const std::string& path, const std::string& data) {
    struct stat st {};
    if (lstat(path.c_str(), &st) == 0 && S_ISLNK(st.st_mode)) return false;
    fs::path p(path);
    std::error_code ec;
    if (p.has_parent_path()) fs::create_directories(p.parent_path(), ec);
    if (ec) return false;
    std::string tmpl = path + ".tmp.XXXXXX";
    std::vector<char> buf(tmpl.begin(), tmpl.end());
    buf.push_back('\0');
    int fd = mkstemp(buf.data());
    if (fd < 0) return false;
    (void)fchmod(fd, 0600);
    const char* ptr = data.data();
    std::size_t rem = data.size();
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

std::string makeTemp0600Path(const char* prefix) {
    std::string tmpl = std::string("/tmp/") + prefix + ".XXXXXX";
    std::vector<char> buf(tmpl.begin(), tmpl.end());
    buf.push_back('\0');
    const int fd = mkstemp(buf.data());
    if (fd < 0) return {};
    (void)fchmod(fd, 0600);
    (void)::close(fd);
    return std::string(buf.data());
}

std::string curlConfigQuote(const std::string& val) {
    std::string out;
    out.reserve(val.size() + 4);
    for (char c : val) {
        if (c == '\\' || c == '"') out.push_back('\\');
        if (c == '\r' || c == '\n') continue;
        out.push_back(c);
    }
    return out;
}

bool writeCurlHeaderConfig(const std::string& cfgPath, const std::map<std::string, std::string>& headers) {
    std::ostringstream oss;
    for (const auto& kv : headers) {
        oss << "header = \"" << curlConfigQuote(kv.first + ": " + kv.second) << "\"\n";
    }
    return writeFileAtomic0600(cfgPath, oss.str());
}

bool runExecCapture(const std::string& exe, const std::vector<std::string>& args, int& outExitCode, std::string& outStdout, std::string& outStderr) {
    int outPipe[2] = {-1, -1};
    int errPipe[2] = {-1, -1};
    if (::pipe(outPipe) != 0) return false;
    if (::pipe(errPipe) != 0) {
        ::close(outPipe[0]); ::close(outPipe[1]);
        return false;
    }
    pid_t pid = ::fork();
    if (pid < 0) {
        ::close(outPipe[0]); ::close(outPipe[1]);
        ::close(errPipe[0]); ::close(errPipe[1]);
        return false;
    }
    if (pid == 0) {
        ::dup2(outPipe[1], STDOUT_FILENO);
        ::dup2(errPipe[1], STDERR_FILENO);
        ::close(outPipe[0]); ::close(outPipe[1]);
        ::close(errPipe[0]); ::close(errPipe[1]);
        std::vector<char*> argv;
        argv.reserve(args.size() + 2);
        argv.push_back(const_cast<char*>(exe.c_str()));
        for (const auto& a : args) argv.push_back(const_cast<char*>(a.c_str()));
        argv.push_back(nullptr);
        ::execvp(exe.c_str(), argv.data());
        _exit(127);
    }
    ::close(outPipe[1]);
    ::close(errPipe[1]);
    outStdout.clear();
    outStderr.clear();
    char buf[4096];
    for (;;) {
        ssize_t n = ::read(outPipe[0], buf, sizeof(buf));
        if (n <= 0) { if (n < 0 && errno == EINTR) continue; break; }
        if (outStdout.size() < 4U * 1024U * 1024U) outStdout.append(buf, static_cast<std::size_t>(n));
    }
    for (;;) {
        ssize_t n = ::read(errPipe[0], buf, sizeof(buf));
        if (n <= 0) { if (n < 0 && errno == EINTR) continue; break; }
        if (outStderr.size() < 64U * 1024U) outStderr.append(buf, static_cast<std::size_t>(n));
    }
    ::close(outPipe[0]);
    ::close(errPipe[0]);
    int status = 0;
    while (::waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR) return false;
    }
    outExitCode = WIFEXITED(status) ? WEXITSTATUS(status) : 128;
    return true;
}

struct ParsedHeaders {
    int httpStatus = 0;
    bool hasContentLength = false;
    std::uint64_t contentLength = 0;
    std::string etag;
    std::string contentType;
    std::string lastModified;
    std::string sha256Meta;
    int retryAfterSec = -1;
};

ParsedHeaders parseHttpHeadersFile(const std::string& path) {
    ParsedHeaders h;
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
                    h = ParsedHeaders{};
                    h.httpStatus = code;
                }
            }
            continue;
        }
        const std::size_t colon = line.find(':');
        if (colon == std::string::npos) continue;
        const std::string k = toLowerAscii(trim(line.substr(0, colon)));
        const std::string v = trim(line.substr(colon + 1));
        if (k == "content-length") {
            errno = 0;
            char* endp = nullptr;
            unsigned long long n = std::strtoull(v.c_str(), &endp, 10);
            if (errno == 0 && endp != v.c_str()) {
                h.hasContentLength = true;
                h.contentLength = static_cast<std::uint64_t>(n);
            }
        } else if (k == "etag") {
            h.etag = stripQuotes(v);
        } else if (k == "content-type") {
            h.contentType = v;
        } else if (k == "last-modified") {
            h.lastModified = v;
        } else if (k == "x-amz-meta-sha256") {
            h.sha256Meta = toLowerAscii(v);
        } else if (k == "retry-after") {
            const int secs = std::atoi(v.c_str());
            if (secs >= 0) h.retryAfterSec = secs;
        }
    }
    return h;
}

bool isTransientFailure(int curlRc, int httpStatus) noexcept {
    if (httpStatus == 408 || httpStatus == 429 || httpStatus == 500 ||
        httpStatus == 502 || httpStatus == 503 || httpStatus == 504) {
        return true;
    }
    return curlRc == 7 || curlRc == 18 || curlRc == 28 || curlRc == 52 || curlRc == 56;
}

void sleepBackoff(const RetryPolicy& retry, int attempt, int retryAfterSec) {
    int ms = retry.baseBackoffMs;
    for (int i = 0; i < attempt && ms < retry.maxBackoffMs; ++i) {
        ms = std::min(retry.maxBackoffMs, ms * 2);
    }
    if (retryAfterSec > 0) {
        ms = std::min(retry.maxBackoffMs, std::max(ms, retryAfterSec * 1000));
    }
    if (ms > 0) {
        std::this_thread::sleep_for(std::chrono::milliseconds(ms));
    }
}

bool extractHostHeaderFromUrl(const std::string& url, std::string& outHost) {
    const std::size_t schemeEnd = url.find("://");
    if (schemeEnd == std::string::npos) return false;
    const std::size_t hostStart = schemeEnd + 3;
    const std::size_t slash = url.find('/', hostStart);
    outHost = (slash == std::string::npos) ? url.substr(hostStart) : url.substr(hostStart, slash - hostStart);
    return !outHost.empty();
}

std::string percentEncodeQueryValue(const std::string& s) {
    static constexpr char kHex[] = "0123456789ABCDEF";
    std::string out;
    out.reserve(s.size());
    for (unsigned char c : s) {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
            out.push_back(static_cast<char>(c));
        } else {
            out.push_back('%');
            out.push_back(kHex[(c >> 4) & 0xf]);
            out.push_back(kHex[c & 0xf]);
        }
    }
    return out;
}

std::string extractXmlTagValue(const std::string& xml, const char* tag) {
    const std::string open = std::string("<") + tag + ">";
    const std::string close = std::string("</") + tag + ">";
    const std::size_t a = xml.find(open);
    if (a == std::string::npos) return {};
    const std::size_t b = xml.find(close, a + open.size());
    if (b == std::string::npos) return {};
    return xml.substr(a + open.size(), b - (a + open.size()));
}

std::vector<std::string> extractAllXmlTagValues(const std::string& xml, const char* tag) {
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

bool hasFreeDiskBytes(const std::string& pathForDir, std::uint64_t requiredBytes) {
    fs::path dir = fs::path(pathForDir).parent_path();
    if (dir.empty()) dir = ".";
    std::error_code ec;
    fs::create_directories(dir, ec);
    struct statvfs vfs {};
    if (::statvfs(dir.c_str(), &vfs) != 0) return true;
    const std::uint64_t avail = static_cast<std::uint64_t>(vfs.f_bavail) * static_cast<std::uint64_t>(vfs.f_frsize);
    return avail >= requiredBytes;
}

bool extractJsonString(const std::string& obj, const char* key, std::string& outVal) {
    const std::string needle = std::string("\"") + key + "\"";
    std::size_t pos = obj.find(needle);
    if (pos == std::string::npos) return false;
    pos = obj.find(':', pos + needle.size());
    if (pos == std::string::npos) return false;
    ++pos;
    while (pos < obj.size() && std::isspace(static_cast<unsigned char>(obj[pos]))) ++pos;
    if (pos >= obj.size() || obj[pos] != '"') return false;
    ++pos;
    std::string val;
    while (pos < obj.size() && obj[pos] != '"') {
        if (obj[pos] == '\\' && pos + 1 < obj.size()) ++pos;
        val.push_back(obj[pos++]);
    }
    if (pos >= obj.size()) return false;
    outVal = val;
    return true;
}

bool extractJsonUint64(const std::string& obj, const char* key, std::uint64_t& outVal) {
    const std::string needle = std::string("\"") + key + "\"";
    std::size_t pos = obj.find(needle);
    if (pos == std::string::npos) return false;
    pos = obj.find(':', pos + needle.size());
    if (pos == std::string::npos) return false;
    ++pos;
    while (pos < obj.size() && std::isspace(static_cast<unsigned char>(obj[pos]))) ++pos;
    if (pos >= obj.size() || !std::isdigit(static_cast<unsigned char>(obj[pos]))) return false;
    errno = 0;
    char* endp = nullptr;
    unsigned long long v = std::strtoull(obj.c_str() + pos, &endp, 10);
    if (errno != 0 || endp == obj.c_str() + pos) return false;
    outVal = static_cast<std::uint64_t>(v);
    return true;
}

bool isValidHex64(const std::string& s) {
    if (s.size() != 64) return false;
    return std::all_of(s.begin(), s.end(), [](unsigned char c) {
        return std::isxdigit(c) != 0;
    });
}

bool isSafeToken(const std::string& s, std::size_t maxLen = 64) {
    if (s.empty() || s.size() > maxLen) return false;
    return std::all_of(s.begin(), s.end(), [](unsigned char c) {
        return std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '+' || c == '~';
    });
}

std::string readWholeFile(const std::string& path) {
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs.is_open()) return {};
    std::ostringstream oss;
    oss << ifs.rdbuf();
    return oss.str();
}

std::uint64_t clampCeiling(std::uint64_t configured, std::uint64_t hardMax) noexcept {
    if (configured == 0 || configured > hardMax) return hardMax;
    return configured;
}

std::string loadAndFormatPartEtagsJson(const std::string& uploadId,
                                       const std::string& objKey,
                                       const std::string& shaHex,
                                       std::uint64_t fileSize,
                                       const std::map<int, std::string>& completedParts) {
    std::ostringstream oss;
    oss << "{\n"
        << "  \"upload_id\": \"" << uploadId << "\",\n"
        << "  \"object_key\": \"" << objKey << "\",\n"
        << "  \"sha256\": \"" << shaHex << "\",\n"
        << "  \"file_size\": " << fileSize << ",\n"
        << "  \"parts\": [\n";
    std::size_t idx = 0;
    for (const auto& kv : completedParts) {
        if (idx++ > 0) oss << ",\n";
        oss << "    {\"part_number\": " << kv.first << ", \"etag\": \"" << kv.second << "\"}";
    }
    oss << "\n  ]\n}\n";
    return oss.str();
}

void parseResumePartsJson(const std::string& json,
                          std::string& outUploadId,
                          std::string& outObjKey,
                          std::string& outSha,
                          std::uint64_t& outSize,
                          std::map<int, std::string>& outParts) {
    outParts.clear();
    (void)extractJsonString(json, "upload_id", outUploadId);
    (void)extractJsonString(json, "object_key", outObjKey);
    (void)extractJsonString(json, "sha256", outSha);
    (void)extractJsonUint64(json, "file_size", outSize);
    const std::size_t arrPos = json.find("\"parts\"");
    if (arrPos == std::string::npos) return;
    const std::size_t ob = json.find('[', arrPos);
    const std::size_t cb = (ob == std::string::npos) ? std::string::npos : json.find(']', ob);
    if (ob == std::string::npos || cb == std::string::npos) return;
    std::size_t cur = ob + 1;
    while (cur < cb) {
        const std::size_t s = json.find('{', cur);
        if (s == std::string::npos || s >= cb) break;
        const std::size_t e = json.find('}', s);
        if (e == std::string::npos || e > cb) break;
        const std::string sub = json.substr(s, e - s + 1);
        std::uint64_t pn = 0;
        std::string etag;
        if (extractJsonUint64(sub, "part_number", pn) && extractJsonString(sub, "etag", etag) && pn > 0 && pn <= 10000) {
            outParts[static_cast<int>(pn)] = etag;
        }
        cur = e + 1;
    }
}

void replaceAllInPlace(std::string& s, const std::string& from, const std::string& to) {
    if (from.empty()) return;
    std::size_t pos = 0;
    while ((pos = s.find(from, pos)) != std::string::npos) {
        s.replace(pos, from.size(), to);
        pos += to.size();
    }
}

}  // namespace

// ---- HttpSignedRepoBackend ----

HttpSignedRepoBackend::HttpSignedRepoBackend(const std::string& baseUrl,
                                             bool allowLoopbackHttp,
                                             std::string idLabel,
                                             const RetryPolicy& retry)
    : m_baseUrl(trim(baseUrl))
    , m_idLabel(std::move(idLabel))
    , m_allowLoopbackHttp(allowLoopbackHttp)
    , m_retry(retry) {
    while (!m_baseUrl.empty() && m_baseUrl.back() == '/') m_baseUrl.pop_back();
    m_urlSafe = R2UpdateSupport::isAllowedEndpointUrl(m_baseUrl, m_allowLoopbackHttp);
}

std::string HttpSignedRepoBackend::buildUrl(const std::string& objectKey) const {
    if (!m_urlSafe || !R2UpdateSupport::isSafeObjectKey(objectKey)) return {};
    return m_baseUrl + "/" + objectKey;
}

FetchResult HttpSignedRepoBackend::fetchText(const std::string& objectKey) {
    FetchResult r;
    const std::string url = buildUrl(objectKey);
    if (url.empty()) {
        r.error = "Invalid endpoint URL or unsafe object key.";
        return r;
    }
    const std::string hdrFile = makeTemp0600Path("giri_r2_hdr");
    if (hdrFile.empty()) {
        r.error = "Failed to allocate temporary header file.";
        return r;
    }
    const int maxAttempts = std::max(1, m_retry.maxRetries + 1);
    for (int attempt = 0; attempt < maxAttempts; ++attempt) {
        r.attempts = attempt + 1;
        std::vector<std::string> args = {
            "-sS", "--connect-timeout", std::to_string(std::max(1, m_retry.connectTimeoutSec)),
            "--max-time", std::to_string(std::max(1, m_retry.requestTimeoutSec)),
            "--proto", m_allowLoopbackHttp ? "=http,https" : "=https",
            "--max-filesize", "4194304",
            "-D", hdrFile,
            url
        };
        int rc = 0;
        std::string out, err;
        if (!runExecCapture("curl", args, rc, out, err)) {
            r.error = "Failed to execute curl.";
            break;
        }
        const ParsedHeaders ph = parseHttpHeadersFile(hdrFile);
        r.httpStatus = ph.httpStatus;
        r.hasContentLength = ph.hasContentLength;
        r.contentLength = ph.contentLength;
        r.etag = ph.etag;
        if (rc == 0 && ph.httpStatus >= 200 && ph.httpStatus < 300) {
            if (ph.hasContentLength && static_cast<std::uint64_t>(out.size()) != ph.contentLength) {
                r.error = "Content-Length mismatch on text fetch.";
                if (attempt + 1 < maxAttempts) { sleepBackoff(m_retry, attempt, -1); continue; }
                break;
            }
            r.ok = true;
            r.body = std::move(out);
            r.error.clear();
            break;
        }
        r.error = !err.empty() ? trim(err) : ("HTTP status " + std::to_string(ph.httpStatus));
        if (attempt + 1 < maxAttempts && isTransientFailure(rc, ph.httpStatus)) {
            sleepBackoff(m_retry, attempt, ph.retryAfterSec);
            continue;
        }
        break;
    }
    ::unlink(hdrFile.c_str());
    return r;
}

FetchResult HttpSignedRepoBackend::fetchFileResumable(const std::string& objectKey, const std::string& destPath) {
    FetchResult r;
    const std::string url = buildUrl(objectKey);
    if (url.empty() || destPath.empty()) {
        r.error = "Invalid endpoint URL, object key, or destination path.";
        return r;
    }
    struct stat dstSt {};
    if (lstat(destPath.c_str(), &dstSt) == 0 && S_ISLNK(dstSt.st_mode)) {
        r.error = "Refusing symlink destination path.";
        return r;
    }
    const std::string partPath = destPath + ".part";
    struct stat partSt {};
    if (lstat(partPath.c_str(), &partSt) == 0 && S_ISLNK(partSt.st_mode)) {
        r.error = "Refusing symlink partial download path.";
        return r;
    }
    if (!hasFreeDiskBytes(destPath, 4ULL * 1024ULL * 1024ULL)) {
        r.errorCode = "INSUFFICIENT_DISK_SPACE";
        r.error = "Insufficient free disk space to download update artifact.";
        return r;
    }
    const std::string hdrFile = makeTemp0600Path("giri_r2_fhdr");
    if (hdrFile.empty()) {
        r.error = "Failed to allocate temporary header file.";
        return r;
    }
    const int maxAttempts = std::max(1, m_retry.maxRetries + 1);
    for (int attempt = 0; attempt < maxAttempts; ++attempt) {
        r.attempts = attempt + 1;
        const bool hadPartial = (lstat(partPath.c_str(), &partSt) == 0 && S_ISREG(partSt.st_mode) && partSt.st_size > 0);
        const std::uint64_t priorSize = hadPartial ? static_cast<std::uint64_t>(partSt.st_size) : 0ULL;
        std::vector<std::string> args = {
            "-sS", "--connect-timeout", std::to_string(std::max(1, m_retry.connectTimeoutSec)),
            "--max-time", std::to_string(std::max(1, m_retry.requestTimeoutSec)),
            "--proto", m_allowLoopbackHttp ? "=http,https" : "=https",
            "-D", hdrFile,
            "-o", partPath
        };
        if (hadPartial) {
            args.push_back("-C");
            args.push_back("-");
        }
        args.push_back(url);

        int rc = 0;
        std::string out, err;
        if (!runExecCapture("curl", args, rc, out, err)) {
            r.error = "Failed to execute curl.";
            break;
        }
        const ParsedHeaders ph = parseHttpHeadersFile(hdrFile);
        r.httpStatus = ph.httpStatus;
        r.hasContentLength = ph.hasContentLength;
        r.contentLength = ph.contentLength;
        r.etag = ph.etag;
        r.resumed = hadPartial && (ph.httpStatus == 206);

        // If server ignored Range (rc=33) or returned 416, restart cleanly from byte 0
        if (hadPartial && (rc == 33 || ph.httpStatus == 416)) {
            ::unlink(partPath.c_str());
            if (attempt + 1 < maxAttempts) continue;
        }
        if (rc == 0 && (ph.httpStatus == 200 || ph.httpStatus == 206)) {
            if (ph.hasContentLength && stat(partPath.c_str(), &partSt) == 0) {
                const std::uint64_t expected = r.resumed ? (priorSize + ph.contentLength) : ph.contentLength;
                if (static_cast<std::uint64_t>(partSt.st_size) != expected) {
                    r.error = "Downloaded size does not match Content-Length.";
                    if (attempt + 1 < maxAttempts) { sleepBackoff(m_retry, attempt, -1); continue; }
                    ::unlink(partPath.c_str());
                    break;
                }
            }
            if (std::rename(partPath.c_str(), destPath.c_str()) != 0) {
                r.error = "Failed to atomically finalize downloaded artifact.";
                break;
            }
            r.ok = true;
            r.error.clear();
            break;
        }
        r.error = !err.empty() ? trim(err) : ("HTTP status " + std::to_string(ph.httpStatus));
        if (attempt + 1 < maxAttempts && isTransientFailure(rc, ph.httpStatus)) {
            sleepBackoff(m_retry, attempt, ph.retryAfterSec);
            continue;
        }
        break;
    }
    ::unlink(hdrFile.c_str());
    return r;
}

ObjectMetadata HttpSignedRepoBackend::headObject(const std::string& objectKey) {
    ObjectMetadata m;
    const std::string url = buildUrl(objectKey);
    if (url.empty()) {
        m.error = "Invalid endpoint URL or unsafe object key.";
        return m;
    }
    const std::string hdrFile = makeTemp0600Path("giri_r2_head");
    if (hdrFile.empty()) {
        m.error = "Failed to allocate temporary header file.";
        return m;
    }
    std::vector<std::string> args = {
        "-sS", "-I",
        "--connect-timeout", std::to_string(std::max(1, m_retry.connectTimeoutSec)),
        "--max-time", std::to_string(std::max(1, m_retry.requestTimeoutSec)),
        "--proto", m_allowLoopbackHttp ? "=http,https" : "=https",
        "-D", hdrFile,
        "-o", "/dev/null",
        url
    };
    int rc = 0;
    std::string out, err;
    if (runExecCapture("curl", args, rc, out, err)) {
        const ParsedHeaders ph = parseHttpHeadersFile(hdrFile);
        m.httpStatus = ph.httpStatus;
        m.exists = (rc == 0 && ph.httpStatus == 200);
        m.hasContentLength = ph.hasContentLength;
        m.contentLength = ph.contentLength;
        m.etag = ph.etag;
        m.contentType = ph.contentType;
        m.lastModified = ph.lastModified;
        m.sha256Metadata = ph.sha256Meta;
        if (!m.exists && ph.httpStatus != 404) {
            m.error = !err.empty() ? trim(err) : ("HEAD returned HTTP " + std::to_string(ph.httpStatus));
        }
    } else {
        m.error = "Failed to execute curl.";
    }
    ::unlink(hdrFile.c_str());
    return m;
}

bool HttpSignedRepoBackend::objectExists(const std::string& objectKey) {
    const ObjectMetadata m = headObject(objectKey);
    return m.exists && m.httpStatus == 200;
}

// ---- CloudflareR2StorageBackend ----

CloudflareR2StorageBackend::CloudflareR2StorageBackend(R2StorageConfig config)
    : m_cfg(std::move(config)) {
    if (m_cfg.region.empty()) m_cfg.region = "auto";
    m_cfg.safetyStorageBytes = clampCeiling(m_cfg.safetyStorageBytes, R2FreeTierCeilings::kMaxStorageBytes);
    m_cfg.safetyClassAOps = clampCeiling(m_cfg.safetyClassAOps, R2FreeTierCeilings::kMaxClassAOps);
    m_cfg.safetyClassBOps = clampCeiling(m_cfg.safetyClassBOps, R2FreeTierCeilings::kMaxClassBOps);

    if (m_cfg.accessKeyId.empty() || m_cfg.secretAccessKey.empty() || m_cfg.bucket.empty()) {
        m_configError = "Cloudflare R2 backend securely disabled: missing bucket or credentials.";
        return;
    }
    if (!isSafeToken(m_cfg.bucket, 63)) {
        m_configError = "Invalid R2 bucket identifier.";
        return;
    }
    if (m_cfg.s3Endpoint.empty()) {
        if (m_cfg.accountId.empty() || !isSafeToken(m_cfg.accountId, 64)) {
            m_configError = "Cloudflare R2 backend securely disabled: missing or invalid R2 account ID.";
            return;
        }
        m_endpoint = "https://" + m_cfg.accountId + ".r2.cloudflarestorage.com";
    } else {
        m_endpoint = trim(m_cfg.s3Endpoint);
        while (!m_endpoint.empty() && m_endpoint.back() == '/') m_endpoint.pop_back();
    }
    const bool allowLoop = (m_cfg.mode == R2ConfigMode::TestLoopback) && m_cfg.allowLoopbackHttp;
    if (!R2UpdateSupport::isAllowedEndpointUrl(m_endpoint, allowLoop)) {
        m_configError = "Cloudflare R2 endpoint rejected (HTTPS required in production).";
        return;
    }
    if (!extractHostHeaderFromUrl(m_endpoint, m_hostHeader)) {
        m_configError = "Unable to parse R2 endpoint host.";
        return;
    }
    m_configured = true;
}

CloudflareR2StorageBackend::~CloudflareR2StorageBackend() {
    secureWipeString(m_cfg.secretAccessKey);
    secureWipeString(m_cfg.accessKeyId);
}

std::string CloudflareR2StorageBackend::buildCanonicalPath(const std::string& objectKey) const {
    if (objectKey.empty()) return "/" + m_cfg.bucket;
    return "/" + m_cfg.bucket + "/" + objectKey;
}

std::string CloudflareR2StorageBackend::buildObjectUrl(const std::string& objectKey,
                                                       const std::string& canonicalQuery) const {
    std::string url = m_endpoint + buildCanonicalPath(objectKey);
    if (!canonicalQuery.empty()) url += "?" + canonicalQuery;
    return url;
}

std::string CloudflareR2StorageBackend::redact(const std::string& text) const {
    return R2UpdateSupport::redactSecrets(text, m_cfg.accessKeyId, m_cfg.secretAccessKey);
}

bool CloudflareR2StorageBackend::checkAndReserveUsage(std::uint64_t addBytes,
                                                      std::uint64_t addClassA,
                                                      std::uint64_t addClassB,
                                                      std::string& outReason) const {
    if (m_cfg.usageStatePath.empty()) {
        if (m_cfg.allowUnverifiedEmptyUsage) {
            R2UsageSnapshot empty;
            empty.monthKey = utcMonthNow();
            empty.valid = true;
            return R2UpdateSupport::checkPublishAllowed(
                empty, addBytes, addClassA, addClassB, outReason,
                m_cfg.safetyStorageBytes, m_cfg.safetyClassAOps, m_cfg.safetyClassBOps);
        }
        outReason = "Blocked: usage state path not configured; cannot verify R2 free-tier headroom safely.";
        return false;
    }
    R2UsageSnapshot u = R2UpdateSupport::loadUsage(m_cfg.usageStatePath);
    if (!u.valid) {
        if (!m_cfg.allowUnverifiedEmptyUsage) {
            outReason = "Blocked: R2 usage metrics unavailable or unreadable; owner review required before write.";
            return false;
        }
        u = R2UsageSnapshot{};
        u.monthKey = utcMonthNow();
        u.valid = true;
    }
    return R2UpdateSupport::checkPublishAllowed(
        u, addBytes, addClassA, addClassB, outReason,
        m_cfg.safetyStorageBytes, m_cfg.safetyClassAOps, m_cfg.safetyClassBOps);
}

void CloudflareR2StorageBackend::recordUsageDelta(std::uint64_t addBytes,
                                                  std::uint64_t addClassA,
                                                  std::uint64_t addClassB) const {
    if (m_cfg.usageStatePath.empty()) return;
    R2UsageSnapshot u = R2UpdateSupport::loadUsage(m_cfg.usageStatePath);
    if (!u.valid) {
        if (!m_cfg.allowUnverifiedEmptyUsage) return;
        u = R2UsageSnapshot{};
    }
    const std::string curMonth = utcMonthNow();
    if (u.monthKey != curMonth) {
        u.monthKey = curMonth;
        u.classAOps = 0;
        u.classBOps = 0;
    }
    u.storageBytes += addBytes;
    u.classAOps += addClassA;
    u.classBOps += addClassB;
    u.valid = true;
    (void)R2UpdateSupport::saveUsageAtomic(m_cfg.usageStatePath, u);
}

std::map<std::string, std::string> CloudflareR2StorageBackend::signRequest(
    const std::string& method,
    const std::string& canonicalUri,
    const std::string& canonicalQuery,
    const std::string& payloadSha256Hex,
    const std::map<std::string, std::string>& extraHeaders) const {
    return R2UpdateSupport::buildSigV4Headers(
        method, m_hostHeader, canonicalUri, canonicalQuery,
        m_cfg.region, m_cfg.accessKeyId, m_cfg.secretAccessKey,
        utcIsoCompactNow(), payloadSha256Hex, extraHeaders);
}

FetchResult CloudflareR2StorageBackend::fetchText(const std::string& objectKey) {
    FetchResult r;
    if (!m_configured) {
        r.errorCode = "BACKEND_DISABLED";
        r.error = m_configError;
        return r;
    }
    if (!R2UpdateSupport::isSafeObjectKey(objectKey)) {
        r.errorCode = "UNSAFE_KEY";
        r.error = "Unsafe object key rejected.";
        return r;
    }
    const std::string uri = buildCanonicalPath(objectKey);
    const std::string url = buildObjectUrl(objectKey);
    const std::string emptySha = R2UpdateSupport::sha256Hex("");
    const bool allowLoop = (m_cfg.mode == R2ConfigMode::TestLoopback) && m_cfg.allowLoopbackHttp;
    const std::string hdrFile = makeTemp0600Path("giri_r2s3_hdr");
    const std::string cfgFile = makeTemp0600Path("giri_r2s3_cfg");
    if (hdrFile.empty() || cfgFile.empty()) {
        if (!hdrFile.empty()) ::unlink(hdrFile.c_str());
        if (!cfgFile.empty()) ::unlink(cfgFile.c_str());
        r.error = "Failed to allocate temporary request files.";
        return r;
    }
    const int maxAttempts = std::max(1, m_cfg.retry.maxRetries + 1);
    for (int attempt = 0; attempt < maxAttempts; ++attempt) {
        r.attempts = attempt + 1;
        const auto headers = signRequest("GET", uri, "", emptySha, {});
        if (!writeCurlHeaderConfig(cfgFile, headers)) {
            r.error = "Failed to write temporary authorization config.";
            break;
        }
        std::vector<std::string> args = {
            "-sS", "-K", cfgFile,
            "--connect-timeout", std::to_string(std::max(1, m_cfg.retry.connectTimeoutSec)),
            "--max-time", std::to_string(std::max(1, m_cfg.retry.requestTimeoutSec)),
            "--proto", allowLoop ? "=http,https" : "=https",
            "--max-filesize", "4194304",
            "-D", hdrFile,
            url
        };
        int rc = 0;
        std::string out, err;
        if (!runExecCapture("curl", args, rc, out, err)) {
            r.error = "Failed to execute curl.";
            break;
        }
        const ParsedHeaders ph = parseHttpHeadersFile(hdrFile);
        r.httpStatus = ph.httpStatus;
        r.hasContentLength = ph.hasContentLength;
        r.contentLength = ph.contentLength;
        r.etag = ph.etag;
        if (rc == 0 && ph.httpStatus >= 200 && ph.httpStatus < 300) {
            if (ph.hasContentLength && static_cast<std::uint64_t>(out.size()) != ph.contentLength) {
                r.error = "Content-Length mismatch on R2 fetchText.";
                if (attempt + 1 < maxAttempts) { sleepBackoff(m_cfg.retry, attempt, -1); continue; }
                break;
            }
            recordUsageDelta(0, 0, 1);
            r.ok = true;
            r.body = std::move(out);
            r.error.clear();
            break;
        }
        r.error = redact(!err.empty() ? trim(err) : ("R2 GET failed with HTTP " + std::to_string(ph.httpStatus)));
        if (attempt + 1 < maxAttempts && isTransientFailure(rc, ph.httpStatus)) {
            sleepBackoff(m_cfg.retry, attempt, ph.retryAfterSec);
            continue;
        }
        break;
    }
    ::unlink(cfgFile.c_str());
    ::unlink(hdrFile.c_str());
    return r;
}

FetchResult CloudflareR2StorageBackend::fetchFileResumable(const std::string& objectKey, const std::string& destPath) {
    FetchResult r;
    if (!m_configured) {
        r.errorCode = "BACKEND_DISABLED";
        r.error = m_configError;
        return r;
    }
    if (!R2UpdateSupport::isSafeObjectKey(objectKey) || destPath.empty()) {
        r.errorCode = "UNSAFE_KEY";
        r.error = "Unsafe object key or empty destination path.";
        return r;
    }
    struct stat dstSt {};
    if (lstat(destPath.c_str(), &dstSt) == 0 && S_ISLNK(dstSt.st_mode)) {
        r.error = "Refusing symlink destination path.";
        return r;
    }
    const std::string partPath = destPath + ".part";
    struct stat partSt {};
    if (lstat(partPath.c_str(), &partSt) == 0 && S_ISLNK(partSt.st_mode)) {
        r.error = "Refusing symlink partial download path.";
        return r;
    }
    if (!hasFreeDiskBytes(destPath, 4ULL * 1024ULL * 1024ULL)) {
        r.errorCode = "INSUFFICIENT_DISK_SPACE";
        r.error = "Insufficient free disk space to download update artifact.";
        return r;
    }
    const std::string uri = buildCanonicalPath(objectKey);
    const std::string url = buildObjectUrl(objectKey);
    const std::string emptySha = R2UpdateSupport::sha256Hex("");
    const bool allowLoop = (m_cfg.mode == R2ConfigMode::TestLoopback) && m_cfg.allowLoopbackHttp;
    const std::string hdrFile = makeTemp0600Path("giri_r2s3_fhdr");
    const std::string cfgFile = makeTemp0600Path("giri_r2s3_fcfg");
    if (hdrFile.empty() || cfgFile.empty()) {
        if (!hdrFile.empty()) ::unlink(hdrFile.c_str());
        if (!cfgFile.empty()) ::unlink(cfgFile.c_str());
        r.error = "Failed to allocate temporary request files.";
        return r;
    }
    const int maxAttempts = std::max(1, m_cfg.retry.maxRetries + 1);
    for (int attempt = 0; attempt < maxAttempts; ++attempt) {
        r.attempts = attempt + 1;
        const bool hadPartial = (lstat(partPath.c_str(), &partSt) == 0 && S_ISREG(partSt.st_mode) && partSt.st_size > 0);
        const std::uint64_t priorSize = hadPartial ? static_cast<std::uint64_t>(partSt.st_size) : 0ULL;
        // Note: curl "-C -" generates the Range header and opens partPath for append.
        // Do not also insert "range" into extra headers or curl will emit duplicate Range headers.
        const auto headers = signRequest("GET", uri, "", emptySha, {});
        if (!writeCurlHeaderConfig(cfgFile, headers)) {
            r.error = "Failed to write temporary authorization config.";
            break;
        }
        std::vector<std::string> args = {
            "-sS", "-K", cfgFile,
            "--connect-timeout", std::to_string(std::max(1, m_cfg.retry.connectTimeoutSec)),
            "--max-time", std::to_string(std::max(1, m_cfg.retry.requestTimeoutSec)),
            "--proto", allowLoop ? "=http,https" : "=https",
            "-D", hdrFile,
            "-o", partPath
        };
        if (hadPartial) {
            args.push_back("-C");
            args.push_back("-");
        }
        args.push_back(url);

        int rc = 0;
        std::string out, err;
        if (!runExecCapture("curl", args, rc, out, err)) {
            r.error = "Failed to execute curl.";
            break;
        }
        const ParsedHeaders ph = parseHttpHeadersFile(hdrFile);
        r.httpStatus = ph.httpStatus;
        r.hasContentLength = ph.hasContentLength;
        r.contentLength = ph.contentLength;
        r.etag = ph.etag;
        r.resumed = hadPartial && (ph.httpStatus == 206);

        if (hadPartial && (rc == 33 || ph.httpStatus == 416)) {
            ::unlink(partPath.c_str());
            if (attempt + 1 < maxAttempts) continue;
        }
        if (rc == 0 && (ph.httpStatus == 200 || ph.httpStatus == 206)) {
            if (ph.hasContentLength && stat(partPath.c_str(), &partSt) == 0) {
                const std::uint64_t expected = r.resumed ? (priorSize + ph.contentLength) : ph.contentLength;
                if (static_cast<std::uint64_t>(partSt.st_size) != expected) {
                    r.error = "Downloaded size does not match Content-Length.";
                    if (attempt + 1 < maxAttempts) { sleepBackoff(m_cfg.retry, attempt, -1); continue; }
                    ::unlink(partPath.c_str());
                    break;
                }
            }
            if (std::rename(partPath.c_str(), destPath.c_str()) != 0) {
                r.error = "Failed to atomically finalize downloaded artifact.";
                break;
            }
            recordUsageDelta(0, 0, 1);
            r.ok = true;
            r.error.clear();
            break;
        }
        r.error = redact(!err.empty() ? trim(err) : ("R2 download failed with HTTP " + std::to_string(ph.httpStatus)));
        if (attempt + 1 < maxAttempts && isTransientFailure(rc, ph.httpStatus)) {
            sleepBackoff(m_cfg.retry, attempt, ph.retryAfterSec);
            continue;
        }
        break;
    }
    ::unlink(cfgFile.c_str());
    ::unlink(hdrFile.c_str());
    return r;
}

ObjectMetadata CloudflareR2StorageBackend::headObject(const std::string& objectKey) {
    ObjectMetadata m;
    if (!m_configured) {
        m.error = m_configError;
        return m;
    }
    if (!R2UpdateSupport::isSafeObjectKey(objectKey)) {
        m.error = "Unsafe object key rejected.";
        return m;
    }
    const std::string uri = buildCanonicalPath(objectKey);
    const std::string url = buildObjectUrl(objectKey);
    const std::string emptySha = R2UpdateSupport::sha256Hex("");
    const bool allowLoop = (m_cfg.mode == R2ConfigMode::TestLoopback) && m_cfg.allowLoopbackHttp;
    const std::string hdrFile = makeTemp0600Path("giri_r2s3_head");
    const std::string cfgFile = makeTemp0600Path("giri_r2s3_hcfg");
    if (hdrFile.empty() || cfgFile.empty()) {
        if (!hdrFile.empty()) ::unlink(hdrFile.c_str());
        if (!cfgFile.empty()) ::unlink(cfgFile.c_str());
        m.error = "Failed to allocate temporary request files.";
        return m;
    }
    const auto headers = signRequest("HEAD", uri, "", emptySha, {});
    if (writeCurlHeaderConfig(cfgFile, headers)) {
        std::vector<std::string> args = {
            "-sS", "-I", "-K", cfgFile,
            "--connect-timeout", std::to_string(std::max(1, m_cfg.retry.connectTimeoutSec)),
            "--max-time", std::to_string(std::max(1, m_cfg.retry.requestTimeoutSec)),
            "--proto", allowLoop ? "=http,https" : "=https",
            "-D", hdrFile,
            "-o", "/dev/null",
            url
        };
        int rc = 0;
        std::string out, err;
        if (runExecCapture("curl", args, rc, out, err)) {
            const ParsedHeaders ph = parseHttpHeadersFile(hdrFile);
            m.httpStatus = ph.httpStatus;
            m.exists = (rc == 0 && ph.httpStatus == 200);
            m.hasContentLength = ph.hasContentLength;
            m.contentLength = ph.contentLength;
            m.etag = ph.etag;
            m.contentType = ph.contentType;
            m.lastModified = ph.lastModified;
            m.sha256Metadata = ph.sha256Meta;
            recordUsageDelta(0, 0, 1);
            if (!m.exists && ph.httpStatus != 404) {
                m.error = redact(!err.empty() ? trim(err) : ("R2 HEAD returned HTTP " + std::to_string(ph.httpStatus)));
            }
        } else {
            m.error = "Failed to execute curl.";
        }
    } else {
        m.error = "Failed to write temporary authorization config.";
    }
    ::unlink(cfgFile.c_str());
    ::unlink(hdrFile.c_str());
    return m;
}

bool CloudflareR2StorageBackend::objectExists(const std::string& objectKey) {
    const ObjectMetadata m = headObject(objectKey);
    return m.exists && m.httpStatus == 200;
}

StorageOpResult CloudflareR2StorageBackend::putObject(const std::string& objectKey,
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
        r.errorCode = "READ_ONLY_ROLE";
        r.error = "Upload refused: backend configured with read-only client role.";
        return r;
    }
    if (!R2UpdateSupport::isSafeObjectKey(objectKey)) {
        r.errorCode = "UNSAFE_KEY";
        r.error = "Unsafe object key rejected.";
        return r;
    }
    struct stat st {};
    if (lstat(localPath.c_str(), &st) != 0 || S_ISLNK(st.st_mode) || !S_ISREG(st.st_mode)) {
        r.errorCode = "INVALID_SOURCE";
        r.error = "Source artifact missing or symlink.";
        return r;
    }
    std::string actualSha;
    if (!R2UpdateSupport::sha256FileHex(localPath, actualSha)) {
        r.errorCode = "HASH_FAILED";
        r.error = "Failed computing SHA-256 of upload artifact.";
        return r;
    }
    if (!expectedSha256Hex.empty() && actualSha != toLowerAscii(expectedSha256Hex)) {
        r.errorCode = "SHA256_MISMATCH";
        r.error = "Source artifact SHA-256 does not match expected hash.";
        return r;
    }
    const std::uint64_t fsize = static_cast<std::uint64_t>(st.st_size);
    if (!m_cfg.allowOverwriteExisting) {
        const ObjectMetadata existing = headObject(objectKey);
        if (existing.exists) {
            r.httpStatus = 409;
            r.alreadyExists = true;
            r.errorCode = "IMMUTABLE_ARTIFACT_EXISTS";
            r.error = "Refusing to silently overwrite existing published artifact.";
            return r;
        }
    }
    std::string usageReason;
    if (!checkAndReserveUsage(fsize, 1, 1, usageReason)) {
        r.usageBlocked = true;
        r.errorCode = "FREE_TIER_GUARD_BLOCKED";
        r.error = usageReason;
        return r;
    }
    const std::string mime = contentType.empty() ? R2UpdateSupport::mimeTypeForObjectKey(objectKey) : contentType;
    const std::string uri = buildCanonicalPath(objectKey);
    const std::string url = buildObjectUrl(objectKey);
    const bool allowLoop = (m_cfg.mode == R2ConfigMode::TestLoopback) && m_cfg.allowLoopbackHttp;
    const std::string hdrFile = makeTemp0600Path("giri_r2s3_phdr");
    const std::string cfgFile = makeTemp0600Path("giri_r2s3_pcfg");
    if (hdrFile.empty() || cfgFile.empty()) {
        if (!hdrFile.empty()) ::unlink(hdrFile.c_str());
        if (!cfgFile.empty()) ::unlink(cfgFile.c_str());
        r.error = "Failed to allocate temporary request files.";
        return r;
    }
    const int maxAttempts = std::max(1, m_cfg.retry.maxRetries + 1);
    for (int attempt = 0; attempt < maxAttempts; ++attempt) {
        r.attempts = attempt + 1;
        std::map<std::string, std::string> extra = {
            {"content-type", mime},
            {"x-amz-meta-sha256", actualSha}
        };
        const auto headers = signRequest("PUT", uri, "", actualSha, extra);
        if (!writeCurlHeaderConfig(cfgFile, headers)) {
            r.error = "Failed to write temporary authorization config.";
            break;
        }
        std::vector<std::string> args = {
            "-sS", "-X", "PUT", "-K", cfgFile,
            "--connect-timeout", std::to_string(std::max(1, m_cfg.retry.connectTimeoutSec)),
            "--max-time", std::to_string(std::max(1, m_cfg.retry.requestTimeoutSec)),
            "--proto", allowLoop ? "=http,https" : "=https",
            "-T", localPath,
            "-D", hdrFile,
            url
        };
        int rc = 0;
        std::string out, err;
        if (!runExecCapture("curl", args, rc, out, err)) {
            r.error = "Failed to execute curl.";
            break;
        }
        const ParsedHeaders ph = parseHttpHeadersFile(hdrFile);
        r.httpStatus = ph.httpStatus;
        r.etag = ph.etag;
        if (rc == 0 && (ph.httpStatus == 200 || ph.httpStatus == 201 || ph.httpStatus == 204)) {
            recordUsageDelta(fsize, 1, 0);
            r.ok = true;
            r.bytesTransferred = fsize;
            r.errorCode.clear();
            r.error.clear();
            break;
        }
        r.errorCode = "UPLOAD_FAILED";
        r.error = redact(!err.empty() ? trim(err) : ("R2 PUT failed with HTTP " + std::to_string(ph.httpStatus)));
        if (attempt + 1 < maxAttempts && isTransientFailure(rc, ph.httpStatus)) {
            sleepBackoff(m_cfg.retry, attempt, ph.retryAfterSec);
            continue;
        }
        break;
    }
    ::unlink(cfgFile.c_str());
    ::unlink(hdrFile.c_str());
    return r;
}

StorageOpResult CloudflareR2StorageBackend::putObjectMultipartResumable(const std::string& objectKey,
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
        r.errorCode = "READ_ONLY_ROLE";
        r.error = "Multipart upload refused: read-only client role.";
        return r;
    }
    if (!R2UpdateSupport::isSafeObjectKey(objectKey) || partSizeBytes == 0 || resumeStatePath.empty()) {
        r.errorCode = "INVALID_ARGS";
        r.error = "Invalid key, part size, or resume state path.";
        return r;
    }
    struct stat st {};
    if (lstat(localPath.c_str(), &st) != 0 || S_ISLNK(st.st_mode) || !S_ISREG(st.st_mode)) {
        r.errorCode = "INVALID_SOURCE";
        r.error = "Source artifact missing or symlink.";
        return r;
    }
    std::string actualSha;
    if (!R2UpdateSupport::sha256FileHex(localPath, actualSha)) {
        r.errorCode = "HASH_FAILED";
        r.error = "Failed computing SHA-256 of upload artifact.";
        return r;
    }
    if (!expectedSha256Hex.empty() && actualSha != toLowerAscii(expectedSha256Hex)) {
        r.errorCode = "SHA256_MISMATCH";
        r.error = "Source artifact SHA-256 does not match expected hash.";
        return r;
    }
    const std::uint64_t fsize = static_cast<std::uint64_t>(st.st_size);
    const std::uint64_t partCount = (fsize == 0) ? 1ULL : ((fsize + partSizeBytes - 1ULL) / partSizeBytes);

    if (!m_cfg.allowOverwriteExisting) {
        const ObjectMetadata existing = headObject(objectKey);
        if (existing.exists) {
            r.httpStatus = 409;
            r.alreadyExists = true;
            r.errorCode = "IMMUTABLE_ARTIFACT_EXISTS";
            r.error = "Refusing to overwrite existing published artifact.";
            return r;
        }
    }
    std::string usageReason;
    if (!checkAndReserveUsage(fsize, partCount + 2ULL, 1ULL, usageReason)) {
        r.usageBlocked = true;
        r.errorCode = "FREE_TIER_GUARD_BLOCKED";
        r.error = usageReason;
        return r;
    }

    const bool allowLoop = (m_cfg.mode == R2ConfigMode::TestLoopback) && m_cfg.allowLoopbackHttp;
    const std::string uri = buildCanonicalPath(objectKey);
    const std::string mime = contentType.empty() ? R2UpdateSupport::mimeTypeForObjectKey(objectKey) : contentType;
    const std::string hdrFile = makeTemp0600Path("giri_r2mp_hdr");
    const std::string cfgFile = makeTemp0600Path("giri_r2mp_cfg");
    const std::string partFile = makeTemp0600Path("giri_r2mp_part");
    if (hdrFile.empty() || cfgFile.empty() || partFile.empty()) {
        if (!hdrFile.empty()) ::unlink(hdrFile.c_str());
        if (!cfgFile.empty()) ::unlink(cfgFile.c_str());
        if (!partFile.empty()) ::unlink(partFile.c_str());
        r.error = "Failed to allocate temporary multipart files.";
        return r;
    }

    // Load prior resume state if valid and matching file identity
    std::string uploadId;
    std::map<int, std::string> completedParts;
    if (fs::is_regular_file(resumeStatePath)) {
        std::string savedId, savedKey, savedSha;
        std::uint64_t savedSize = 0;
        std::map<int, std::string> savedParts;
        parseResumePartsJson(readWholeFile(resumeStatePath), savedId, savedKey, savedSha, savedSize, savedParts);
        if (!savedId.empty() && savedKey == objectKey && savedSha == actualSha && savedSize == fsize) {
            uploadId = savedId;
            completedParts = std::move(savedParts);
        }
    }

    if (uploadId.empty()) {
        const std::string initQuery = "uploads=";
        const std::string emptySha = R2UpdateSupport::sha256Hex("");
        std::map<std::string, std::string> initExtra = {
            {"content-type", mime},
            {"x-amz-meta-sha256", actualSha}
        };
        const auto headers = signRequest("POST", uri, initQuery, emptySha, initExtra);
        if (!writeCurlHeaderConfig(cfgFile, headers)) {
            ::unlink(hdrFile.c_str()); ::unlink(cfgFile.c_str()); ::unlink(partFile.c_str());
            r.error = "Failed to write auth config for multipart init.";
            return r;
        }
        std::vector<std::string> args = {
            "-sS", "-X", "POST", "-K", cfgFile,
            "--connect-timeout", std::to_string(std::max(1, m_cfg.retry.connectTimeoutSec)),
            "--max-time", std::to_string(std::max(1, m_cfg.retry.requestTimeoutSec)),
            "--proto", allowLoop ? "=http,https" : "=https",
            "-D", hdrFile,
            buildObjectUrl(objectKey, initQuery)
        };
        int rc = 0;
        std::string out, err;
        if (!runExecCapture("curl", args, rc, out, err)) {
            ::unlink(hdrFile.c_str()); ::unlink(cfgFile.c_str()); ::unlink(partFile.c_str());
            r.error = "Failed executing curl for multipart init.";
            return r;
        }
        const ParsedHeaders ph = parseHttpHeadersFile(hdrFile);
        r.httpStatus = ph.httpStatus;
        uploadId = extractXmlTagValue(out, "UploadId");
        if (rc != 0 || ph.httpStatus < 200 || ph.httpStatus >= 300 || uploadId.empty()) {
            ::unlink(hdrFile.c_str()); ::unlink(cfgFile.c_str()); ::unlink(partFile.c_str());
            r.errorCode = "MULTIPART_INIT_FAILED";
            r.error = redact(!err.empty() ? trim(err) : "Multipart upload initiation failed.");
            return r;
        }
        (void)writeFileAtomic0600(resumeStatePath, loadAndFormatPartEtagsJson(uploadId, objectKey, actualSha, fsize, completedParts));
        recordUsageDelta(0, 1, 0);
    }
    r.uploadId = uploadId;

    // Upload missing parts sequentially, persisting resume state after every part
    std::ifstream ifs(localPath, std::ios::binary);
    std::vector<char> chunk(partSizeBytes);
    bool allPartsOk = true;
    for (std::uint64_t idx = 0; idx < partCount; ++idx) {
        const int partNum = static_cast<int>(idx + 1);
        if (completedParts.count(partNum) != 0) {
            ifs.seekg(static_cast<std::streamoff>(partSizeBytes), std::ios::cur);
            continue;
        }
        ifs.read(chunk.data(), static_cast<std::streamsize>(partSizeBytes));
        const std::streamsize got = ifs.gcount();
        const std::string partData(chunk.data(), static_cast<std::size_t>(std::max<std::streamsize>(0, got)));
        if (!writeFileAtomic0600(partFile, partData)) {
            r.error = "Failed writing temporary multipart chunk.";
            allPartsOk = false;
            break;
        }
        const std::string partSha = R2UpdateSupport::sha256Hex(partData);
        const std::string partQuery = "partNumber=" + std::to_string(partNum) + "&uploadId=" + percentEncodeQueryValue(uploadId);
        const int maxAttempts = std::max(1, m_cfg.retry.maxRetries + 1);
        bool partDone = false;
        for (int attempt = 0; attempt < maxAttempts; ++attempt) {
            r.attempts += 1;
            const auto headers = signRequest("PUT", uri, partQuery, partSha, {});
            if (!writeCurlHeaderConfig(cfgFile, headers)) break;
            std::vector<std::string> args = {
                "-sS", "-X", "PUT", "-K", cfgFile,
                "--connect-timeout", std::to_string(std::max(1, m_cfg.retry.connectTimeoutSec)),
                "--max-time", std::to_string(std::max(1, m_cfg.retry.requestTimeoutSec)),
                "--proto", allowLoop ? "=http,https" : "=https",
                "-T", partFile,
                "-D", hdrFile,
                buildObjectUrl(objectKey, partQuery)
            };
            int rc = 0;
            std::string out, err;
            if (!runExecCapture("curl", args, rc, out, err)) break;
            const ParsedHeaders ph = parseHttpHeadersFile(hdrFile);
            r.httpStatus = ph.httpStatus;
            if (rc == 0 && ph.httpStatus >= 200 && ph.httpStatus < 300 && !ph.etag.empty()) {
                completedParts[partNum] = ph.etag;
                (void)writeFileAtomic0600(resumeStatePath, loadAndFormatPartEtagsJson(uploadId, objectKey, actualSha, fsize, completedParts));
                recordUsageDelta(0, 1, 0);
                partDone = true;
                break;
            }
            r.errorCode = "MULTIPART_PART_FAILED";
            r.error = redact(!err.empty() ? trim(err) : ("Multipart part " + std::to_string(partNum) + " failed (HTTP " + std::to_string(ph.httpStatus) + ")."));
            if (attempt + 1 < maxAttempts && isTransientFailure(rc, ph.httpStatus)) {
                sleepBackoff(m_cfg.retry, attempt, ph.retryAfterSec);
                continue;
            }
            break;
        }
        if (!partDone) {
            allPartsOk = false;
            break;
        }
    }

    if (allPartsOk) {
        std::ostringstream xml;
        xml << "<CompleteMultipartUpload>";
        for (const auto& kv : completedParts) {
            xml << "<Part><PartNumber>" << kv.first << "</PartNumber><ETag>\"" << kv.second << "\"</ETag></Part>";
        }
        xml << "</CompleteMultipartUpload>";
        const std::string xmlStr = xml.str();
        const std::string xmlSha = R2UpdateSupport::sha256Hex(xmlStr);
        if (writeFileAtomic0600(partFile, xmlStr)) {
            const std::string compQuery = "uploadId=" + percentEncodeQueryValue(uploadId);
            const auto headers = signRequest("POST", uri, compQuery, xmlSha, {{"content-type", "application/xml"}});
            if (writeCurlHeaderConfig(cfgFile, headers)) {
                std::vector<std::string> args = {
                    "-sS", "-X", "POST", "-K", cfgFile,
                    "--connect-timeout", std::to_string(std::max(1, m_cfg.retry.connectTimeoutSec)),
                    "--max-time", std::to_string(std::max(1, m_cfg.retry.requestTimeoutSec)),
                    "--proto", allowLoop ? "=http,https" : "=https",
                    "--data-binary", "@" + partFile,
                    "-D", hdrFile,
                    buildObjectUrl(objectKey, compQuery)
                };
                int rc = 0;
                std::string out, err;
                if (runExecCapture("curl", args, rc, out, err)) {
                    const ParsedHeaders ph = parseHttpHeadersFile(hdrFile);
                    r.httpStatus = ph.httpStatus;
                    if (rc == 0 && ph.httpStatus >= 200 && ph.httpStatus < 300) {
                        r.ok = true;
                        r.bytesTransferred = fsize;
                        r.etag = stripQuotes(extractXmlTagValue(out, "ETag"));
                        if (r.etag.empty()) r.etag = ph.etag;
                        r.errorCode.clear();
                        r.error.clear();
                        ::unlink(resumeStatePath.c_str());
                        recordUsageDelta(fsize, 1, 0);
                    } else {
                        r.errorCode = "MULTIPART_COMPLETE_FAILED";
                        r.error = redact(!err.empty() ? trim(err) : "Multipart completion failed.");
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

ListObjectsResult CloudflareR2StorageBackend::listObjects(const std::string& prefix) {
    ListObjectsResult r;
    if (!m_configured) {
        r.error = m_configError;
        return r;
    }
    const std::string uri = buildCanonicalPath("");
    const std::string query = prefix.empty()
        ? "list-type=2"
        : ("list-type=2&prefix=" + percentEncodeQueryValue(prefix));
    const std::string url = buildObjectUrl("", query);
    const std::string emptySha = R2UpdateSupport::sha256Hex("");
    const bool allowLoop = (m_cfg.mode == R2ConfigMode::TestLoopback) && m_cfg.allowLoopbackHttp;
    const std::string hdrFile = makeTemp0600Path("giri_r2s3_lhdr");
    const std::string cfgFile = makeTemp0600Path("giri_r2s3_lcfg");
    if (hdrFile.empty() || cfgFile.empty()) {
        if (!hdrFile.empty()) ::unlink(hdrFile.c_str());
        if (!cfgFile.empty()) ::unlink(cfgFile.c_str());
        r.error = "Failed to allocate temporary request files.";
        return r;
    }
    const auto headers = signRequest("GET", uri, query, emptySha, {});
    if (writeCurlHeaderConfig(cfgFile, headers)) {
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
        if (runExecCapture("curl", args, rc, out, err)) {
            const ParsedHeaders ph = parseHttpHeadersFile(hdrFile);
            r.httpStatus = ph.httpStatus;
            if (rc == 0 && ph.httpStatus >= 200 && ph.httpStatus < 300) {
                r.ok = true;
                r.keys = extractAllXmlTagValues(out, "Key");
                r.truncated = (extractXmlTagValue(out, "IsTruncated") == "true");
                recordUsageDelta(0, 1, 0);
            } else {
                r.error = redact(!err.empty() ? trim(err) : ("R2 ListObjectsV2 failed (HTTP " + std::to_string(ph.httpStatus) + ")."));
            }
        } else {
            r.error = "Failed to execute curl.";
        }
    }
    ::unlink(cfgFile.c_str());
    ::unlink(hdrFile.c_str());
    return r;
}

StorageOpResult CloudflareR2StorageBackend::deleteObject(const std::string& objectKey, bool explicitMaintenanceAuthorized) {
    StorageOpResult r;
    if (!m_configured) {
        r.errorCode = "BACKEND_DISABLED";
        r.error = m_configError;
        return r;
    }
    if (m_cfg.role != R2CredentialRole::Publisher || !m_cfg.allowMaintenanceDelete || !explicitMaintenanceAuthorized) {
        r.httpStatus = 403;
        r.errorCode = "DELETE_NOT_AUTHORIZED";
        r.error = "Object deletion refused: requires Publisher role, config opt-in, and explicit maintenance authorization.";
        return r;
    }
    if (!R2UpdateSupport::isSafeObjectKey(objectKey)) {
        r.errorCode = "UNSAFE_KEY";
        r.error = "Unsafe object key rejected.";
        return r;
    }
    const std::string uri = buildCanonicalPath(objectKey);
    const std::string url = buildObjectUrl(objectKey);
    const std::string emptySha = R2UpdateSupport::sha256Hex("");
    const bool allowLoop = (m_cfg.mode == R2ConfigMode::TestLoopback) && m_cfg.allowLoopbackHttp;
    const std::string hdrFile = makeTemp0600Path("giri_r2s3_dhdr");
    const std::string cfgFile = makeTemp0600Path("giri_r2s3_dcfg");
    if (hdrFile.empty() || cfgFile.empty()) {
        if (!hdrFile.empty()) ::unlink(hdrFile.c_str());
        if (!cfgFile.empty()) ::unlink(cfgFile.c_str());
        r.error = "Failed to allocate temporary request files.";
        return r;
    }
    const auto headers = signRequest("DELETE", uri, "", emptySha, {});
    if (writeCurlHeaderConfig(cfgFile, headers)) {
        std::vector<std::string> args = {
            "-sS", "-X", "DELETE", "-K", cfgFile,
            "--connect-timeout", std::to_string(std::max(1, m_cfg.retry.connectTimeoutSec)),
            "--max-time", std::to_string(std::max(1, m_cfg.retry.requestTimeoutSec)),
            "--proto", allowLoop ? "=http,https" : "=https",
            "-D", hdrFile,
            url
        };
        int rc = 0;
        std::string out, err;
        if (runExecCapture("curl", args, rc, out, err)) {
            const ParsedHeaders ph = parseHttpHeadersFile(hdrFile);
            r.httpStatus = ph.httpStatus;
            if (rc == 0 && (ph.httpStatus == 200 || ph.httpStatus == 204)) {
                r.ok = true;
                recordUsageDelta(0, 1, 0);
            } else {
                r.errorCode = "DELETE_FAILED";
                r.error = redact(!err.empty() ? trim(err) : ("R2 DELETE failed (HTTP " + std::to_string(ph.httpStatus) + ")."));
            }
        }
    }
    ::unlink(cfgFile.c_str());
    ::unlink(hdrFile.c_str());
    return r;
}

// ---- LocalDirectoryRepoBackend ----

LocalDirectoryRepoBackend::LocalDirectoryRepoBackend(const std::string& rootDir)
    : m_rootDir(trim(rootDir)) {
    while (!m_rootDir.empty() && m_rootDir.back() == '/') m_rootDir.pop_back();
}

bool LocalDirectoryRepoBackend::resolveSafePath(const std::string& objectKey, std::string& outFull) const {
    if (m_rootDir.empty() || !R2UpdateSupport::isSafeObjectKey(objectKey)) return false;
    outFull = m_rootDir + "/" + objectKey;
    struct stat st {};
    if (lstat(outFull.c_str(), &st) != 0 || S_ISLNK(st.st_mode) || !S_ISREG(st.st_mode)) return false;
    return true;
}

FetchResult LocalDirectoryRepoBackend::fetchText(const std::string& objectKey) {
    FetchResult r;
    std::string full;
    if (!resolveSafePath(objectKey, full)) {
        r.httpStatus = 404;
        r.error = "Object not found or unsafe key.";
        return r;
    }
    std::ifstream ifs(full, std::ios::binary);
    if (!ifs.is_open()) {
        r.error = "Unable to open local mirror object.";
        return r;
    }
    std::ostringstream oss;
    oss << ifs.rdbuf();
    r.ok = true;
    r.httpStatus = 200;
    r.attempts = 1;
    r.body = oss.str();
    r.hasContentLength = true;
    r.contentLength = static_cast<std::uint64_t>(r.body.size());
    return r;
}

FetchResult LocalDirectoryRepoBackend::fetchFileResumable(const std::string& objectKey, const std::string& destPath) {
    FetchResult r;
    std::string full;
    if (!resolveSafePath(objectKey, full)) {
        r.httpStatus = 404;
        r.error = "Object not found or unsafe key.";
        return r;
    }
    struct stat dst {};
    if (lstat(destPath.c_str(), &dst) == 0 && S_ISLNK(dst.st_mode)) {
        r.error = "Refusing symlink destination path.";
        return r;
    }
    std::error_code ec;
    fs::path p(destPath);
    if (p.has_parent_path()) fs::create_directories(p.parent_path(), ec);
    const std::string partPath = destPath + ".part";
    fs::copy_file(full, partPath, fs::copy_options::overwrite_existing, ec);
    if (ec || std::rename(partPath.c_str(), destPath.c_str()) != 0) {
        ::unlink(partPath.c_str());
        r.error = "Failed to copy from local mirror.";
        return r;
    }
    struct stat st {};
    if (stat(destPath.c_str(), &st) == 0) {
        r.hasContentLength = true;
        r.contentLength = static_cast<std::uint64_t>(st.st_size);
    }
    r.ok = true;
    r.httpStatus = 200;
    r.attempts = 1;
    return r;
}

ObjectMetadata LocalDirectoryRepoBackend::headObject(const std::string& objectKey) {
    ObjectMetadata m;
    std::string full;
    if (!resolveSafePath(objectKey, full)) {
        m.httpStatus = 404;
        return m;
    }
    struct stat st {};
    if (stat(full.c_str(), &st) == 0) {
        m.exists = true;
        m.httpStatus = 200;
        m.hasContentLength = true;
        m.contentLength = static_cast<std::uint64_t>(st.st_size);
        m.contentType = R2UpdateSupport::mimeTypeForObjectKey(objectKey);
    }
    return m;
}

ListObjectsResult LocalDirectoryRepoBackend::listObjects(const std::string& prefix) {
    ListObjectsResult r;
    if (m_rootDir.empty() || !fs::is_directory(m_rootDir)) {
        r.error = "Local mirror directory unavailable.";
        return r;
    }
    std::error_code ec;
    for (const auto& entry : fs::recursive_directory_iterator(m_rootDir, ec)) {
        if (!entry.is_regular_file(ec) || entry.is_symlink(ec)) continue;
        std::string rel = fs::relative(entry.path(), m_rootDir, ec).generic_string();
        if (prefix.empty() || rel.rfind(prefix, 0) == 0) {
            r.keys.push_back(std::move(rel));
        }
    }
    std::sort(r.keys.begin(), r.keys.end());
    r.ok = true;
    r.httpStatus = 200;
    return r;
}

bool LocalDirectoryRepoBackend::objectExists(const std::string& objectKey) {
    std::string full;
    return resolveSafePath(objectKey, full);
}

// ---- R2UpdateSupport ----

std::string R2UpdateSupport::sha256Hex(const std::string& data) {
    Sha256Ctx ctx;
    if (!data.empty()) {
        ctx.update(reinterpret_cast<const std::uint8_t*>(data.data()), data.size());
    }
    return bytesToHex(ctx.finalize());
}

bool R2UpdateSupport::sha256FileHex(const std::string& path, std::string& outHex) {
    struct stat st {};
    if (lstat(path.c_str(), &st) != 0 || S_ISLNK(st.st_mode) || !S_ISREG(st.st_mode)) return false;
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs.is_open()) return false;
    Sha256Ctx ctx;
    std::array<char, 8192> buf{};
    while (ifs.good()) {
        ifs.read(buf.data(), static_cast<std::streamsize>(buf.size()));
        const std::streamsize got = ifs.gcount();
        if (got > 0) ctx.update(reinterpret_cast<const std::uint8_t*>(buf.data()), static_cast<std::size_t>(got));
    }
    outHex = bytesToHex(ctx.finalize());
    return true;
}

std::string R2UpdateSupport::hmacSha256Raw(const std::string& key, const std::string& msg) {
    std::array<std::uint8_t, 64> kPad{};
    if (key.size() > 64) {
        Sha256Ctx kctx;
        kctx.update(reinterpret_cast<const std::uint8_t*>(key.data()), key.size());
        const auto d = kctx.finalize();
        std::memcpy(kPad.data(), d.data(), 32);
    } else if (!key.empty()) {
        std::memcpy(kPad.data(), key.data(), key.size());
    }
    std::array<std::uint8_t, 64> ipad{}, opad{};
    for (std::size_t i = 0; i < 64; ++i) {
        ipad[i] = kPad[i] ^ 0x36u;
        opad[i] = kPad[i] ^ 0x5cu;
    }
    Sha256Ctx inner;
    inner.update(ipad.data(), 64);
    if (!msg.empty()) inner.update(reinterpret_cast<const std::uint8_t*>(msg.data()), msg.size());
    const auto innerDigest = inner.finalize();

    Sha256Ctx outer;
    outer.update(opad.data(), 64);
    outer.update(innerDigest.data(), 32);
    const auto digest = outer.finalize();
    return std::string(reinterpret_cast<const char*>(digest.data()), 32);
}

std::string R2UpdateSupport::hmacSha256Hex(const std::string& key, const std::string& msg) {
    const std::string raw = hmacSha256Raw(key, msg);
    std::array<std::uint8_t, 32> b{};
    std::memcpy(b.data(), raw.data(), 32);
    return bytesToHex(b);
}

bool R2UpdateSupport::isSafeObjectKey(const std::string& key) {
    if (key.empty() || key.size() > 256 || key.front() == '/' || key.back() == '/') return false;
    if (key.find("..") != std::string::npos || key.find("//") != std::string::npos || key.find('\\') != std::string::npos) return false;
    return std::all_of(key.begin(), key.end(), [](unsigned char c) {
        return std::isalnum(c) || c == '/' || c == '-' || c == '_' || c == '.' || c == '+' || c == '~';
    });
}

bool R2UpdateSupport::buildVersionedObjectKey(const std::string& channel,
                                              const std::string& arch,
                                              const std::string& relativePath,
                                              std::string& outKey) {
    if (channel != "stable" && channel != "beta" && channel != "nightly") return false;
    if (arch != "amd64") return false;
    if (!isSafeObjectKey(relativePath)) return false;
    outKey = "giri-os/v1/" + channel + "/" + arch + "/" + relativePath;
    return isSafeObjectKey(outKey);
}

bool R2UpdateSupport::isAllowedEndpointUrl(const std::string& url, bool allowLoopbackHttp) {
    if (url.empty() || url.size() > 512) return false;
    if (url.find_first_of(" \t\r\n;`$|&<>\"'") != std::string::npos) return false;
    const std::string low = toLowerAscii(url);
    if (low.rfind("https://", 0) == 0 && low.size() > 8) return true;
    if (allowLoopbackHttp && (low.rfind("http://127.0.0.1:", 0) == 0 ||
                              low.rfind("http://127.0.0.1/", 0) == 0 ||
                              low.rfind("http://localhost:", 0) == 0 ||
                              low.rfind("http://localhost/", 0) == 0)) {
        return true;
    }
    return false;
}

std::string R2UpdateSupport::mimeTypeForObjectKey(const std::string& objectKey) {
    const std::string low = toLowerAscii(objectKey);
    auto endsWith = [&](const char* suf) {
        const std::size_t n = std::strlen(suf);
        return low.size() >= n && low.compare(low.size() - n, n, suf) == 0;
    };
    if (endsWith(".deb")) return "application/vnd.debian.binary-package";
    if (endsWith(".json")) return "application/json";
    if (endsWith(".asc") || endsWith(".gpg") || endsWith(".sig")) return "application/pgp-signature";
    if (endsWith(".txt") || endsWith(".md") || endsWith("release") || endsWith("packages")) return "text/plain; charset=utf-8";
    if (endsWith(".gz")) return "application/gzip";
    if (endsWith(".xz")) return "application/x-xz";
    if (endsWith(".sha256")) return "text/plain; charset=utf-8";
    return "application/octet-stream";
}

std::string R2UpdateSupport::redactSecrets(std::string text,
                                           const std::string& accessKeyId,
                                           const std::string& secretAccessKey) {
    if (!accessKeyId.empty()) replaceAllInPlace(text, accessKeyId, "[REDACTED-KEY]");
    if (!secretAccessKey.empty()) replaceAllInPlace(text, secretAccessKey, "[REDACTED-SECRET]");
    const std::size_t sigPos = text.find("Signature=");
    if (sigPos != std::string::npos) {
        std::size_t end = text.find_first_of(",& \r\n\"", sigPos + 10);
        if (end == std::string::npos) end = text.size();
        text.replace(sigPos + 10, end - (sigPos + 10), "[REDACTED-SIG]");
    }
    return text;
}

std::map<std::string, std::string> R2UpdateSupport::buildSigV4Headers(
    const std::string& method,
    const std::string& hostHeader,
    const std::string& canonicalUri,
    const std::string& canonicalQuery,
    const std::string& region,
    const std::string& accessKeyId,
    const std::string& secretAccessKey,
    const std::string& amzDateIso8601,
    const std::string& payloadSha256Hex,
    const std::map<std::string, std::string>& extraHeaders) {
    const std::string dateStamp = amzDateIso8601.size() >= 8 ? amzDateIso8601.substr(0, 8) : amzDateIso8601;
    std::map<std::string, std::string> canon;
    canon["host"] = trim(hostHeader);
    canon["x-amz-content-sha256"] = toLowerAscii(payloadSha256Hex);
    canon["x-amz-date"] = amzDateIso8601;
    for (const auto& kv : extraHeaders) {
        canon[toLowerAscii(trim(kv.first))] = trim(kv.second);
    }
    std::ostringstream ch, sh;
    bool first = true;
    for (const auto& kv : canon) {
        ch << kv.first << ":" << kv.second << "\n";
        if (!first) sh << ";";
        sh << kv.first;
        first = false;
    }
    const std::string canonicalReq =
        method + "\n" +
        canonicalUri + "\n" +
        canonicalQuery + "\n" +
        ch.str() + "\n" +
        sh.str() + "\n" +
        toLowerAscii(payloadSha256Hex);
    const std::string scope = dateStamp + "/" + region + "/s3/aws4_request";
    const std::string stringToSign =
        "AWS4-HMAC-SHA256\n" +
        amzDateIso8601 + "\n" +
        scope + "\n" +
        sha256Hex(canonicalReq);
    const std::string kDate = hmacSha256Raw("AWS4" + secretAccessKey, dateStamp);
    const std::string kRegion = hmacSha256Raw(kDate, region);
    const std::string kService = hmacSha256Raw(kRegion, "s3");
    const std::string kSigning = hmacSha256Raw(kService, "aws4_request");
    const std::string signature = hmacSha256Hex(kSigning, stringToSign);

    std::map<std::string, std::string> outHeaders;
    outHeaders["x-amz-content-sha256"] = toLowerAscii(payloadSha256Hex);
    outHeaders["x-amz-date"] = amzDateIso8601;
    for (const auto& kv : extraHeaders) {
        outHeaders[toLowerAscii(trim(kv.first))] = trim(kv.second);
    }
    outHeaders["Authorization"] =
        "AWS4-HMAC-SHA256 Credential=" + accessKeyId + "/" + scope +
        ", SignedHeaders=" + sh.str() +
        ", Signature=" + signature;
    return outHeaders;
}

bool R2UpdateSupport::loadPublisherEnvFile(const std::string& envPath, R2EnvConfig& outCfg, std::string& outError) {
    outCfg = R2EnvConfig{};
    struct stat st {};
    if (lstat(envPath.c_str(), &st) != 0) {
        outError = "Local .env file not found.";
        return false;
    }
    if (S_ISLNK(st.st_mode) || !S_ISREG(st.st_mode)) {
        outError = "Refusing symlink or non-regular .env file.";
        return false;
    }
    if ((st.st_mode & 0077) != 0) {
        outError = "Insecure .env permissions; require chmod 0600 (owner-only).";
        return false;
    }
    std::ifstream ifs(envPath);
    if (!ifs.is_open()) {
        outError = "Unable to read .env file.";
        return false;
    }
    std::string line;
    while (std::getline(ifs, line)) {
        const std::string t = trim(line);
        if (t.empty() || t.front() == '#') continue;
        const std::size_t eq = t.find('=');
        if (eq == std::string::npos) continue;
        const std::string key = trim(t.substr(0, eq));
        const std::string val = stripQuotes(trim(t.substr(eq + 1)));
        if (key == "R2_ACCOUNT_ID") outCfg.accountId = val;
        else if (key == "R2_BUCKET") outCfg.bucket = val;
        else if (key == "R2_REGION") outCfg.region = val.empty() ? "auto" : val;
        else if (key == "R2_ACCESS_KEY_ID") outCfg.accessKeyId = val;
        else if (key == "R2_SECRET_ACCESS_KEY") outCfg.secretAccessKey = val;
        else if (key == "R2_READ_ACCESS_KEY_ID") outCfg.readAccessKeyId = val;
        else if (key == "R2_READ_SECRET_ACCESS_KEY") outCfg.readSecretAccessKey = val;
        else if (key == "R2_PUBLIC_BASE_URL") outCfg.publicBaseUrl = val;
        else if (key == "R2_S3_ENDPOINT") outCfg.s3EndpointOverride = val;
        else if (key == "R2_USAGE_STATE_PATH") outCfg.usageStatePath = val;
        else if (key == "R2_SAFETY_STORAGE_BYTES") outCfg.safetyStorageBytes = clampCeiling(std::strtoull(val.c_str(), nullptr, 10), R2FreeTierCeilings::kMaxStorageBytes);
        else if (key == "R2_SAFETY_CLASS_A") outCfg.safetyClassAOps = clampCeiling(std::strtoull(val.c_str(), nullptr, 10), R2FreeTierCeilings::kMaxClassAOps);
        else if (key == "R2_SAFETY_CLASS_B") outCfg.safetyClassBOps = clampCeiling(std::strtoull(val.c_str(), nullptr, 10), R2FreeTierCeilings::kMaxClassBOps);
    }
    if (outCfg.accountId.empty() || outCfg.bucket.empty() ||
        outCfg.accessKeyId.empty() || outCfg.secretAccessKey.empty() ||
        outCfg.publicBaseUrl.empty()) {
        outCfg = R2EnvConfig{};
        outError = "Missing one or more required R2 keys in .env (R2_ACCOUNT_ID, R2_BUCKET, R2_ACCESS_KEY_ID, R2_SECRET_ACCESS_KEY, R2_PUBLIC_BASE_URL).";
        return false;
    }
    if (!isAllowedEndpointUrl(outCfg.publicBaseUrl, false)) {
        outCfg = R2EnvConfig{};
        outError = "R2_PUBLIC_BASE_URL must be a valid https:// URL.";
        return false;
    }
    if (!outCfg.s3EndpointOverride.empty() && !isAllowedEndpointUrl(outCfg.s3EndpointOverride, false)) {
        outCfg = R2EnvConfig{};
        outError = "R2_S3_ENDPOINT must be a valid https:// URL.";
        return false;
    }
    if (!isSafeToken(outCfg.accountId, 64) || !isSafeToken(outCfg.bucket, 63)) {
        outCfg = R2EnvConfig{};
        outError = "Invalid characters in R2_ACCOUNT_ID or R2_BUCKET.";
        return false;
    }
    outCfg.valid = true;
    return true;
}

R2StorageConfig R2UpdateSupport::makeStorageConfigFromEnv(const R2EnvConfig& env,
                                                          R2CredentialRole role,
                                                          R2ConfigMode mode) {
    R2StorageConfig c;
    c.mode = mode;
    c.role = role;
    c.accountId = env.accountId;
    c.bucket = env.bucket;
    c.region = env.region.empty() ? "auto" : env.region;
    c.s3Endpoint = env.s3EndpointOverride;
    c.usageStatePath = env.usageStatePath;
    c.safetyStorageBytes = clampCeiling(env.safetyStorageBytes, R2FreeTierCeilings::kMaxStorageBytes);
    c.safetyClassAOps = clampCeiling(env.safetyClassAOps, R2FreeTierCeilings::kMaxClassAOps);
    c.safetyClassBOps = clampCeiling(env.safetyClassBOps, R2FreeTierCeilings::kMaxClassBOps);
    if (role == R2CredentialRole::ReadOnlyClient) {
        // Strictly use dedicated read-only keys; never silently fall back to publisher write keys!
        c.accessKeyId = env.readAccessKeyId;
        c.secretAccessKey = env.readSecretAccessKey;
    } else {
        c.accessKeyId = env.accessKeyId;
        c.secretAccessKey = env.secretAccessKey;
    }
    return c;
}

R2UsageSnapshot R2UpdateSupport::loadUsage(const std::string& statePath) {
    R2UsageSnapshot u;
    struct stat st {};
    if (lstat(statePath.c_str(), &st) != 0 || S_ISLNK(st.st_mode) || !S_ISREG(st.st_mode)) return u;
    std::ifstream ifs(statePath);
    if (!ifs.is_open()) return u;
    std::ostringstream oss;
    oss << ifs.rdbuf();
    const std::string raw = oss.str();
    const bool hasMonth = extractJsonString(raw, "month_key", u.monthKey);
    const bool hasBytes = extractJsonUint64(raw, "storage_bytes", u.storageBytes);
    const bool hasA = extractJsonUint64(raw, "class_a_ops", u.classAOps);
    const bool hasB = extractJsonUint64(raw, "class_b_ops", u.classBOps);
    u.valid = hasMonth && hasBytes && hasA && hasB;
    return u;
}

bool R2UpdateSupport::saveUsageAtomic(const std::string& statePath, const R2UsageSnapshot& usage) {
    std::ostringstream oss;
    oss << "{\n"
        << "  \"month_key\": \"" << usage.monthKey << "\",\n"
        << "  \"storage_bytes\": " << usage.storageBytes << ",\n"
        << "  \"class_a_ops\": " << usage.classAOps << ",\n"
        << "  \"class_b_ops\": " << usage.classBOps << "\n"
        << "}\n";
    return writeFileAtomic0600(statePath, oss.str());
}

bool R2UpdateSupport::checkPublishAllowed(const R2UsageSnapshot& current,
                                          std::uint64_t addBytes,
                                          std::uint64_t addClassA,
                                          std::uint64_t addClassB,
                                          std::string& outReason,
                                          std::uint64_t maxStorageBytes,
                                          std::uint64_t maxClassAOps,
                                          std::uint64_t maxClassBOps) {
    const std::uint64_t effStorage = clampCeiling(maxStorageBytes, R2FreeTierCeilings::kMaxStorageBytes);
    const std::uint64_t effA = clampCeiling(maxClassAOps, R2FreeTierCeilings::kMaxClassAOps);
    const std::uint64_t effB = clampCeiling(maxClassBOps, R2FreeTierCeilings::kMaxClassBOps);
    if (addBytes > effStorage || current.storageBytes > effStorage - addBytes) {
        outReason = "Blocked: publishing would exceed conservative R2 Standard free-tier storage ceiling.";
        return false;
    }
    if (addClassA > effA || current.classAOps > effA - addClassA) {
        outReason = "Blocked: publishing would exceed conservative monthly Class A ops ceiling.";
        return false;
    }
    if (addClassB > effB || current.classBOps > effB - addClassB) {
        outReason = "Blocked: publishing would exceed conservative monthly Class B ops ceiling.";
        return false;
    }
    outReason = "Within conservative Cloudflare R2 Standard free-allowance ceilings.";
    return true;
}

bool R2UpdateSupport::parseManifestJson(const std::string& json, SignedReleaseManifest& outManifest, std::string& outError) {
    outManifest = SignedReleaseManifest{};
    std::uint64_t sv = 0;
    if (!extractJsonUint64(json, "schema_version", sv) || sv != 1) {
        outError = "Unsupported or missing manifest schema_version.";
        return false;
    }
    outManifest.schemaVersion = 1;
    if (!extractJsonString(json, "product", outManifest.product) ||
        !extractJsonString(json, "channel", outManifest.channel) ||
        !extractJsonString(json, "arch", outManifest.arch) ||
        !extractJsonString(json, "version", outManifest.version)) {
        outError = "Manifest missing required top-level fields.";
        return false;
    }
    if (outManifest.channel != "stable" && outManifest.channel != "beta" && outManifest.channel != "nightly") {
        outError = "Manifest contains unsupported release channel.";
        return false;
    }
    if (outManifest.arch != "amd64") {
        outError = "Manifest architecture mismatch.";
        return false;
    }
    (void)extractJsonString(json, "release_date_utc", outManifest.releaseDateUtc);
    (void)extractJsonString(json, "release_notes_path", outManifest.releaseNotesPath);
    if (!outManifest.releaseNotesPath.empty() && !isSafeObjectKey(outManifest.releaseNotesPath)) {
        outError = "Manifest release_notes_path is unsafe.";
        return false;
    }

    const std::size_t arrPos = json.find("\"packages\"");
    if (arrPos == std::string::npos) {
        outError = "Manifest missing packages array.";
        return false;
    }
    const std::size_t openBr = json.find('[', arrPos);
    const std::size_t closeBr = (openBr == std::string::npos) ? std::string::npos : json.find(']', openBr);
    if (openBr == std::string::npos || closeBr == std::string::npos) {
        outError = "Malformed packages array in manifest.";
        return false;
    }
    std::size_t cur = openBr + 1;
    while (cur < closeBr) {
        const std::size_t objStart = json.find('{', cur);
        if (objStart == std::string::npos || objStart >= closeBr) break;
        const std::size_t objEnd = json.find('}', objStart);
        if (objEnd == std::string::npos || objEnd > closeBr) {
            outError = "Malformed package object in manifest.";
            return false;
        }
        const std::string sub = json.substr(objStart, objEnd - objStart + 1);
        ManifestPackageEntry pe;
        if (!extractJsonString(sub, "name", pe.name) ||
            !extractJsonString(sub, "version", pe.version) ||
            !extractJsonString(sub, "arch", pe.arch) ||
            !extractJsonString(sub, "object_path", pe.objectPath) ||
            !extractJsonString(sub, "sha256", pe.sha256Hex) ||
            !extractJsonUint64(sub, "size_bytes", pe.sizeBytes)) {
            outError = "Package entry missing required fields.";
            return false;
        }
        pe.sha256Hex = toLowerAscii(pe.sha256Hex);
        if (!isSafeToken(pe.name, 128) || !isSafeToken(pe.version, 64) ||
            pe.arch != "amd64" || !isSafeObjectKey(pe.objectPath) || !isValidHex64(pe.sha256Hex)) {
            outError = "Package entry failed strict safety/format validation.";
            return false;
        }
        outManifest.packages.push_back(std::move(pe));
        cur = objEnd + 1;
    }
    return true;
}

bool R2UpdateSupport::verifyDetachedSignature(const std::string& dataPath,
                                              const std::string& ascSigPath,
                                              const std::string& keyringPath,
                                              std::string& outError) {
    struct stat st {};
    for (const auto* p : {&dataPath, &ascSigPath, &keyringPath}) {
        if (lstat(p->c_str(), &st) != 0 || S_ISLNK(st.st_mode) || !S_ISREG(st.st_mode)) {
            outError = "Signature verification input missing or symlink.";
            return false;
        }
    }
    int rc = 0;
    std::string out, err;
    if (!runExecCapture("gpgv", {"--keyring", keyringPath, ascSigPath, dataPath}, rc, out, err)) {
        outError = "gpgv execution failed (ensure gpgv is installed).";
        return false;
    }
    if (rc != 0) {
        outError = "GPG signature verification REJECTED: " + (err.empty() ? ("exit " + std::to_string(rc)) : trim(err));
        return false;
    }
    return true;
}

PublishPlanReport R2UpdateSupport::validateAndPlanReleasePublish(const std::string& releaseDir,
                                                                 const std::string& keyringPath,
                                                                 const R2UsageSnapshot& currentUsage,
                                                                 bool requireValidUsageState,
                                                                 std::uint64_t maxStorageBytes,
                                                                 std::uint64_t maxClassAOps,
                                                                 std::uint64_t maxClassBOps) {
    PublishPlanReport rep;
    const std::string mPath = releaseDir + "/manifest.json";
    const std::string sPath = releaseDir + "/manifest.json.asc";
    std::string sigErr;
    if (!verifyDetachedSignature(mPath, sPath, keyringPath, sigErr)) {
        rep.errors.push_back(sigErr);
        return rep;
    }
    SignedReleaseManifest m;
    std::string parseErr;
    if (!parseManifestJson(readWholeFile(mPath), m, parseErr)) {
        rep.errors.push_back(parseErr);
        return rep;
    }
    std::set<std::string> seen;
    for (const auto& pe : m.packages) {
        const std::string full = releaseDir + "/" + pe.objectPath;
        struct stat st {};
        if (lstat(full.c_str(), &st) != 0 || S_ISLNK(st.st_mode) || !S_ISREG(st.st_mode)) {
            rep.errors.push_back("Missing or unsafe package file: " + pe.objectPath);
            continue;
        }
        if (static_cast<std::uint64_t>(st.st_size) != pe.sizeBytes) {
            rep.errors.push_back("Size mismatch for package: " + pe.objectPath);
            continue;
        }
        std::string actualSha;
        if (!sha256FileHex(full, actualSha) || actualSha != pe.sha256Hex) {
            rep.errors.push_back("SHA-256 mismatch for package: " + pe.objectPath);
            continue;
        }
        if (!seen.insert(pe.objectPath).second) {
            rep.errors.push_back("Duplicate package entry: " + pe.objectPath);
            continue;
        }
        rep.totalBytes += pe.sizeBytes;
        rep.uploadOrder.push_back(pe.objectPath);
    }
    if (!m.releaseNotesPath.empty()) {
        const std::string notesFull = releaseDir + "/" + m.releaseNotesPath;
        struct stat st {};
        if (lstat(notesFull.c_str(), &st) != 0 || S_ISLNK(st.st_mode) || !S_ISREG(st.st_mode)) {
            rep.errors.push_back("Missing or unsafe release notes file: " + m.releaseNotesPath);
        } else {
            rep.totalBytes += static_cast<std::uint64_t>(st.st_size);
            rep.uploadOrder.push_back(m.releaseNotesPath);
        }
    }
    // Signed manifest signature and manifest.json MUST upload LAST for atomic release visibility!
    struct stat ms {}, ss {};
    if (stat(mPath.c_str(), &ms) == 0) rep.totalBytes += static_cast<std::uint64_t>(ms.st_size);
    if (stat(sPath.c_str(), &ss) == 0) rep.totalBytes += static_cast<std::uint64_t>(ss.st_size);
    rep.uploadOrder.push_back("manifest.json.asc");
    rep.uploadOrder.push_back("manifest.json");
    rep.estimatedClassAOps = static_cast<std::uint64_t>(rep.uploadOrder.size());
    rep.estimatedClassBOps = static_cast<std::uint64_t>(rep.uploadOrder.size());

    if (!rep.errors.empty()) return rep;

    if (requireValidUsageState && !currentUsage.valid) {
        rep.usageBlocked = true;
        rep.errors.push_back("Usage metrics unavailable; owner review required before publishing.");
        return rep;
    }
    std::string usageReason;
    if (!checkPublishAllowed(currentUsage, rep.totalBytes, rep.estimatedClassAOps, rep.estimatedClassBOps,
                             usageReason, maxStorageBytes, maxClassAOps, maxClassBOps)) {
        rep.usageBlocked = true;
        rep.errors.push_back(usageReason);
        return rep;
    }
    rep.ok = true;
    return rep;
}

StorageOpResult R2UpdateSupport::publishApprovedRelease(IUpdateStorageBackend& backend,
                                                        const std::string& releaseDir,
                                                        const std::string& keyringPath,
                                                        const R2UsageSnapshot& currentUsage,
                                                        bool explicitOwnerApproved,
                                                        bool requireValidUsageState) {
    StorageOpResult r;
    if (!explicitOwnerApproved) {
        r.httpStatus = 403;
        r.errorCode = "APPROVAL_REQUIRED";
        r.error = "Publishing refused: explicit owner approval is required.";
        return r;
    }
    if (!backend.isConfigured()) {
        r.errorCode = "BACKEND_DISABLED";
        r.error = "Storage backend is not configured.";
        return r;
    }
    const PublishPlanReport plan = validateAndPlanReleasePublish(
        releaseDir, keyringPath, currentUsage, requireValidUsageState);
    if (!plan.ok) {
        r.usageBlocked = plan.usageBlocked;
        r.errorCode = plan.usageBlocked ? "FREE_TIER_GUARD_BLOCKED" : "RELEASE_VALIDATION_FAILED";
        r.error = plan.errors.empty() ? "Release validation failed." : plan.errors.front();
        return r;
    }
    SignedReleaseManifest m;
    std::string err;
    if (!parseManifestJson(readWholeFile(releaseDir + "/manifest.json"), m, err)) {
        r.errorCode = "MANIFEST_PARSE_FAILED";
        r.error = err;
        return r;
    }
    // Upload in safe order (packages & release notes FIRST, manifest.json LAST)
    for (const auto& rel : plan.uploadOrder) {
        std::string objKey;
        if (!buildVersionedObjectKey(m.channel, m.arch, rel, objKey)) {
            r.errorCode = "UNSAFE_KEY";
            r.error = "Unsafe object key in release plan: " + rel;
            return r;
        }
        const std::string localPath = releaseDir + "/" + rel;
        std::string sha;
        if (!sha256FileHex(localPath, sha)) {
            r.errorCode = "HASH_FAILED";
            r.error = "Failed hashing " + rel;
            return r;
        }
        const StorageOpResult up = backend.putObject(objKey, localPath, sha, mimeTypeForObjectKey(rel));
        if (!up.ok) {
            return up;
        }
        r.bytesTransferred += up.bytesTransferred;
        r.attempts += up.attempts;
    }
    r.ok = true;
    r.httpStatus = 200;
    return r;
}

bool R2UpdateSupport::fetchAndVerifyManifest(IUpdateStorageBackend& backend,
                                             const std::string& channel,
                                             const std::string& arch,
                                             const std::string& keyringPath,
                                             const std::string& workDir,
                                             SignedReleaseManifest& outManifest,
                                             std::string& outError) {
    if (!backend.isConfigured()) {
        outError = "Update storage backend is not configured.";
        return false;
    }
    std::string manifestKey, sigKey;
    if (!buildVersionedObjectKey(channel, arch, "manifest.json", manifestKey) ||
        !buildVersionedObjectKey(channel, arch, "manifest.json.asc", sigKey)) {
        outError = "Invalid channel or architecture.";
        return false;
    }
    const FetchResult mRes = backend.fetchText(manifestKey);
    if (!mRes.ok) {
        outError = "Failed to fetch manifest: " + mRes.error;
        return false;
    }
    const FetchResult sRes = backend.fetchText(sigKey);
    if (!sRes.ok) {
        outError = "Failed to fetch manifest detached signature: " + sRes.error;
        return false;
    }
    const std::string mPath = workDir + "/manifest.json";
    const std::string sPath = workDir + "/manifest.json.asc";
    if (!writeFileAtomic0600(mPath, mRes.body) || !writeFileAtomic0600(sPath, sRes.body)) {
        outError = "Failed to persist manifest/signature safely.";
        return false;
    }
    if (!verifyDetachedSignature(mPath, sPath, keyringPath, outError)) {
        ::unlink(mPath.c_str());
        ::unlink(sPath.c_str());
        return false;
    }
    if (!parseManifestJson(mRes.body, outManifest, outError)) {
        ::unlink(mPath.c_str());
        ::unlink(sPath.c_str());
        return false;
    }
    return true;
}

bool R2UpdateSupport::fetchAndVerifyPackage(IUpdateStorageBackend& backend,
                                            const SignedReleaseManifest& manifest,
                                            const ManifestPackageEntry& entry,
                                            const std::string& destDir,
                                            std::string& outLocalPath,
                                            std::string& outError) {
    if (entry.arch != manifest.arch) {
        outError = "Package architecture does not match signed manifest.";
        return false;
    }
    std::string objKey;
    if (!buildVersionedObjectKey(manifest.channel, manifest.arch, entry.objectPath, objKey)) {
        outError = "Unsafe package object path.";
        return false;
    }
    const std::string fileName = fs::path(entry.objectPath).filename().string();
    if (!isSafeToken(fileName, 180)) {
        outError = "Invalid package filename.";
        return false;
    }
    if (!hasFreeDiskBytes(destDir + "/" + fileName, entry.sizeBytes + (1024ULL * 1024ULL))) {
        outError = "Insufficient free disk space for package download.";
        return false;
    }
    const std::string destPath = destDir + "/" + fileName;
    const FetchResult fRes = backend.fetchFileResumable(objKey, destPath);
    if (!fRes.ok) {
        outError = "Package download failed: " + fRes.error;
        return false;
    }
    struct stat st {};
    if (lstat(destPath.c_str(), &st) != 0 || !S_ISREG(st.st_mode)) {
        outError = "Downloaded package missing or not a regular file.";
        return false;
    }
    if (static_cast<std::uint64_t>(st.st_size) != entry.sizeBytes) {
        ::unlink(destPath.c_str());
        outError = "Package size mismatch against signed manifest; rejected.";
        return false;
    }
    std::string actualSha;
    if (!sha256FileHex(destPath, actualSha) || actualSha != toLowerAscii(entry.sha256Hex)) {
        ::unlink(destPath.c_str());
        outError = "Package SHA-256 mismatch against signed manifest; rejected.";
        return false;
    }
    outLocalPath = destPath;
    return true;
}

}  // namespace girishell
