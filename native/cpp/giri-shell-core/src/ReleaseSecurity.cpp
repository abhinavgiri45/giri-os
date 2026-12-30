#include "girishell/ReleaseSecurity.hpp"
#include "girishell/R2UpdateBackend.hpp"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

namespace fs = std::filesystem;

namespace girishell {
namespace {

std::string trimStr(const std::string& s) {
    std::size_t a = 0;
    while (a < s.size() && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    std::size_t b = s.size();
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

std::string toLowerStr(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return s;
}

std::string toUpperStr(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
        return static_cast<char>(std::toupper(c));
    });
    return s;
}

bool isValidHexLen(const std::string& s, std::size_t len) noexcept {
    if (s.size() != len) return false;
    return std::all_of(s.begin(), s.end(), [](unsigned char c) {
        return std::isxdigit(c) != 0;
    });
}

bool isSafeFieldToken(const std::string& s, std::size_t maxLen) noexcept {
    if (s.empty() || s.size() > maxLen) return false;
    return std::all_of(s.begin(), s.end(), [](unsigned char c) {
        return std::isalnum(c) != 0 || c == '-' || c == '_' || c == '.' || c == '+' || c == '~';
    });
}

bool extractJsonStr(const std::string& json, const char* key, std::string& out) {
    const std::string pat = std::string("\"") + key + "\"";
    std::size_t pos = 0;
    int depth = 0;
    bool inStr = false;
    bool esc = false;
    while (pos < json.size()) {
        const char c = json[pos];
        if (inStr) {
            if (esc) { esc = false; ++pos; continue; }
            if (c == '\\') { esc = true; ++pos; continue; }
            if (c == '"') inStr = false;
            ++pos;
            continue;
        }
        if (c == '{' || c == '[') { ++depth; ++pos; continue; }
        if (c == '}' || c == ']') { --depth; ++pos; continue; }
        if (depth == 1 && json.compare(pos, pat.size(), pat) == 0) {
            std::size_t i = pos + pat.size();
            while (i < json.size() && std::isspace(static_cast<unsigned char>(json[i]))) ++i;
            if (i < json.size() && json[i] == ':') {
                ++i;
                while (i < json.size() && std::isspace(static_cast<unsigned char>(json[i]))) ++i;
                if (i >= json.size() || json[i] != '"') return false;
                ++i;
                std::string val;
                while (i < json.size()) {
                    const char ch = json[i++];
                    if (ch == '\\' && i < json.size()) {
                        const char e = json[i++];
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

bool findMatchingDelimLocal(const std::string& s, std::size_t start, char openC, char closeC, std::size_t& outEnd) {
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

bool extractJsonTopArray(const std::string& json, const char* key, std::string& outArr) {
    const std::string pat = std::string("\"") + key + "\"";
    std::size_t pos = 0;
    int depth = 0;
    bool inStr = false;
    bool esc = false;
    while (pos < json.size()) {
        const char c = json[pos];
        if (inStr) {
            if (esc) { esc = false; ++pos; continue; }
            if (c == '\\') { esc = true; ++pos; continue; }
            if (c == '"') inStr = false;
            ++pos;
            continue;
        }
        if (c == '{' || c == '[') { ++depth; ++pos; continue; }
        if (c == '}' || c == ']') { --depth; ++pos; continue; }
        if (depth == 1 && json.compare(pos, pat.size(), pat) == 0) {
            std::size_t i = pos + pat.size();
            while (i < json.size() && std::isspace(static_cast<unsigned char>(json[i]))) ++i;
            if (i < json.size() && json[i] == ':') {
                ++i;
                while (i < json.size() && std::isspace(static_cast<unsigned char>(json[i]))) ++i;
                std::size_t endIdx = 0;
                if (findMatchingDelimLocal(json, i, '[', ']', endIdx)) {
                    outArr = json.substr(i, endIdx - i + 1);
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

bool extractJsonU64(const std::string& json, const char* key, std::uint64_t& out) {
    const std::string pat = std::string("\"") + key + "\"";
    std::size_t pos = 0;
    int depth = 0;
    bool inStr = false;
    bool esc = false;
    while (pos < json.size()) {
        const char c = json[pos];
        if (inStr) {
            if (esc) { esc = false; ++pos; continue; }
            if (c == '\\') { esc = true; ++pos; continue; }
            if (c == '"') inStr = false;
            ++pos;
            continue;
        }
        if (c == '{' || c == '[') { ++depth; ++pos; continue; }
        if (c == '}' || c == ']') { --depth; ++pos; continue; }
        if (depth == 1 && json.compare(pos, pat.size(), pat) == 0) {
            std::size_t i = pos + pat.size();
            while (i < json.size() && std::isspace(static_cast<unsigned char>(json[i]))) ++i;
            if (i < json.size() && json[i] == ':') {
                ++i;
                while (i < json.size() && std::isspace(static_cast<unsigned char>(json[i]))) ++i;
                if (i >= json.size() || !std::isdigit(static_cast<unsigned char>(json[i]))) return false;
                errno = 0;
                char* endp = nullptr;
                const unsigned long long v = std::strtoull(json.c_str() + i, &endp, 10);
                if (errno != 0 || endp == json.c_str() + i) return false;
                out = static_cast<std::uint64_t>(v);
                return true;
            }
        }
        if (c == '"') inStr = true;
        ++pos;
    }
    return false;
}

bool readRegularFile(const std::string& path, std::string& outBody) {
    struct stat st {};
    if (lstat(path.c_str(), &st) != 0 || S_ISLNK(st.st_mode) || !S_ISREG(st.st_mode)) return false;
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs.is_open()) return false;
    std::ostringstream oss;
    oss << ifs.rdbuf();
    outBody = oss.str();
    return true;
}

bool runExecCaptureLocal(const std::string& exe,
                         const std::vector<std::string>& args,
                         int& outExitCode,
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
        const ssize_t n = ::read(outPipe[0], buf, sizeof(buf));
        if (n <= 0) {
            if (n < 0 && errno == EINTR) continue;
            break;
        }
        if (outStdout.size() < 1024U * 1024U) outStdout.append(buf, static_cast<std::size_t>(n));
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
    outExitCode = WIFEXITED(status) ? WEXITSTATUS(status) : 128;
    return true;
}

bool isLeapYear(int y) noexcept {
    return (y % 4 == 0 && y % 100 != 0) || (y % 400 == 0);
}

int daysInMonth(int y, int m) noexcept {
    static constexpr int kDays[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (m < 1 || m > 12) return 0;
    if (m == 2 && isLeapYear(y)) return 29;
    return kDays[m - 1];
}

// Civil date to Unix epoch seconds (UTC, Howard Hinnant algorithm — zero locale/TZ dependency).
std::int64_t daysFromCivil(int y, unsigned m, unsigned d) noexcept {
    y -= (m <= 2) ? 1 : 0;
    const int era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = static_cast<unsigned>(y - era * 400);
    const unsigned doy = (153u * (m + (m > 2 ? static_cast<unsigned>(-3) : 9u)) + 2u) / 5u + d - 1u;
    const unsigned doe = yoe * 365u + yoe / 4u - yoe / 100u + doy;
    return static_cast<std::int64_t>(era) * 146097LL + static_cast<std::int64_t>(doe) - 719468LL;
}

std::string currentUtcIso8601() {
    const std::time_t now = std::time(nullptr);
    struct tm tmbuf {};
    gmtime_r(&now, &tmbuf);
    char buf[32];
    std::strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%SZ", &tmbuf);
    return std::string(buf);
}

}  // namespace

const char* ReleaseSecurity::errorName(ReleaseVerifyError code) noexcept {
    switch (code) {
        case ReleaseVerifyError::Ok: return "OK";
        case ReleaseVerifyError::MissingOrSymlink: return "MISSING_OR_SYMLINK";
        case ReleaseVerifyError::InvalidSignature: return "INVALID_SIGNATURE";
        case ReleaseVerifyError::UntrustedKeyFingerprint: return "UNTRUSTED_KEY_FINGERPRINT";
        case ReleaseVerifyError::MalformedMetadata: return "MALFORMED_METADATA";
        case ReleaseVerifyError::ExpiredMetadata: return "EXPIRED_METADATA";
        case ReleaseVerifyError::ChannelMismatch: return "CHANNEL_MISMATCH";
        case ReleaseVerifyError::ArchMismatch: return "ARCH_MISMATCH";
        case ReleaseVerifyError::DowngradeRejected: return "DOWNGRADE_REJECTED";
        case ReleaseVerifyError::HashMismatch: return "HASH_MISMATCH";
        case ReleaseVerifyError::SizeMismatch: return "SIZE_MISMATCH";
        case ReleaseVerifyError::UnsafePath: return "UNSAFE_PATH";
    }
    return "UNKNOWN";
}

bool ReleaseSecurity::normalizeChannel(const std::string& raw, std::string& outCanonical) {
    const std::string low = toLowerStr(trimStr(raw));
    if (low == "stable" || low == "beta" || low == "preview") {
        outCanonical = low;
        return true;
    }
    if (low == "nightly") {
        outCanonical = "preview";
        return true;
    }
    return false;
}

bool ReleaseSecurity::isValidFingerprint40(const std::string& raw, std::string& outUpper40) {
    std::string compact;
    compact.reserve(raw.size());
    for (char c : raw) {
        if (c == ' ' || c == '\t' || c == ':') continue;
        compact.push_back(c);
    }
    if (!isValidHexLen(compact, 40)) return false;
    outUpper40 = toUpperStr(compact);
    return true;
}

bool ReleaseSecurity::parseUtcIso8601(const std::string& raw, std::int64_t& outEpochSec) {
    const std::string s = trimStr(raw);
    if (s.size() != 20) return false;
    if (s[4] != '-' || s[7] != '-' || s[10] != 'T' || s[13] != ':' || s[16] != ':' || s[19] != 'Z') {
        return false;
    }
    for (std::size_t idx : {0u, 1u, 2u, 3u, 5u, 6u, 8u, 9u, 11u, 12u, 14u, 15u, 17u, 18u}) {
        if (!std::isdigit(static_cast<unsigned char>(s[idx]))) return false;
    }
    const int yr = std::atoi(s.substr(0, 4).c_str());
    const int mo = std::atoi(s.substr(5, 2).c_str());
    const int dy = std::atoi(s.substr(8, 2).c_str());
    const int hr = std::atoi(s.substr(11, 2).c_str());
    const int mi = std::atoi(s.substr(14, 2).c_str());
    const int sc = std::atoi(s.substr(17, 2).c_str());
    if (yr < 2020 || yr > 2100 || mo < 1 || mo > 12 || dy < 1 || dy > daysInMonth(yr, mo)) return false;
    if (hr < 0 || hr > 23 || mi < 0 || mi > 59 || sc < 0 || sc > 59) return false;
    const std::int64_t days = daysFromCivil(yr, static_cast<unsigned>(mo), static_cast<unsigned>(dy));
    outEpochSec = days * 86400LL + static_cast<std::int64_t>(hr) * 3600LL +
                  static_cast<std::int64_t>(mi) * 60LL + static_cast<std::int64_t>(sc);
    return true;
}

bool ReleaseSecurity::isMetadataExpired(const std::string& expiresAtUtc,
                                        const std::string& nowUtc,
                                        std::string& outReason) {
    std::int64_t expEpoch = 0;
    if (!parseUtcIso8601(expiresAtUtc, expEpoch)) {
        outReason = "Release metadata expires_at_utc is missing or malformed (fail closed).";
        return true;
    }
    const std::string effectiveNow = nowUtc.empty() ? currentUtcIso8601() : nowUtc;
    std::int64_t nowEpoch = 0;
    if (!parseUtcIso8601(effectiveNow, nowEpoch)) {
        outReason = "Evaluation clock timestamp is malformed (fail closed).";
        return true;
    }
    if (nowEpoch > expEpoch) {
        outReason = "Release metadata expired at " + expiresAtUtc + " (now=" + effectiveNow + ").";
        return true;
    }
    outReason.clear();
    return false;
}

ReleaseVerifyError ReleaseSecurity::checkChannelArchAndDowngrade(const ReleaseMetadata& meta,
                                                                const ReleaseVerifyPolicy& policy,
                                                                std::string& outMessage) {
    std::string expectedCh, actualCh;
    if (!normalizeChannel(policy.expectedChannel, expectedCh) ||
        !normalizeChannel(meta.channel, actualCh)) {
        outMessage = "Unsupported release channel.";
        return ReleaseVerifyError::ChannelMismatch;
    }
    if (actualCh != expectedCh) {
        outMessage = "Channel mismatch: expected " + expectedCh + " but metadata is for " + actualCh + ".";
        return ReleaseVerifyError::ChannelMismatch;
    }
    if (!policy.expectedArch.empty() && meta.arch != policy.expectedArch) {
        outMessage = "Architecture mismatch: expected " + policy.expectedArch + " but metadata is for " + meta.arch + ".";
        return ReleaseVerifyError::ArchMismatch;
    }
    if (meta.releaseSerial == 0) {
        outMessage = "Release metadata missing positive monotonic release_serial.";
        return ReleaseVerifyError::MalformedMetadata;
    }
    if (policy.minAcceptedSerial > 0 && meta.releaseSerial < policy.minAcceptedSerial) {
        outMessage = "Downgrade rejected: release_serial " + std::to_string(meta.releaseSerial) +
                     " is older than accepted floor " + std::to_string(policy.minAcceptedSerial) + ".";
        return ReleaseVerifyError::DowngradeRejected;
    }
    outMessage.clear();
    return ReleaseVerifyError::Ok;
}

bool ReleaseSecurity::parseReleaseMetadataJson(const std::string& json,
                                               ReleaseMetadata& outMeta,
                                               std::string& outError) {
    outMeta = ReleaseMetadata{};
    std::uint64_t sv = 0;
    if (!extractJsonU64(json, "schema_version", sv) || sv != 1) {
        outError = "Unsupported or missing metadata schema_version (expected 1).";
        return false;
    }
    outMeta.schemaVersion = 1;
    std::string rawCh, rawFpr;
    if (!extractJsonStr(json, "product", outMeta.product) ||
        !extractJsonStr(json, "channel", rawCh) ||
        !extractJsonStr(json, "arch", outMeta.arch) ||
        !extractJsonStr(json, "version", outMeta.version) ||
        !extractJsonU64(json, "release_serial", outMeta.releaseSerial) ||
        !extractJsonStr(json, "expires_at_utc", outMeta.expiresAtUtc)) {
        outError = "Release metadata missing required fields (product, channel, arch, version, release_serial, expires_at_utc).";
        return false;
    }
    if (!normalizeChannel(rawCh, outMeta.channel)) {
        outError = "Release metadata contains unsupported channel.";
        return false;
    }
    if (outMeta.arch != "amd64") {
        outError = "Release metadata contains unsupported architecture.";
        return false;
    }
    if (!isSafeFieldToken(outMeta.product, 64) || !isSafeFieldToken(outMeta.version, 64) || outMeta.releaseSerial == 0) {
        outError = "Release metadata failed token safety checks.";
        return false;
    }
    (void)extractJsonStr(json, "issued_at_utc", outMeta.issuedAtUtc);
    (void)extractJsonStr(json, "release_notes_path", outMeta.releaseNotesPath);
    if (!outMeta.releaseNotesPath.empty() && !R2UpdateSupport::isSafeObjectKey(outMeta.releaseNotesPath)) {
        outError = "Release metadata release_notes_path is unsafe.";
        return false;
    }
    if (extractJsonStr(json, "signer_fingerprint", rawFpr) && !rawFpr.empty()) {
        if (!isValidFingerprint40(rawFpr, outMeta.signerFingerprint40)) {
            outError = "Release metadata signer_fingerprint must be a full 40-hex OpenPGP fingerprint.";
            return false;
        }
    }

    std::string arrJson;
    if (!extractJsonTopArray(json, "artifacts", arrJson) &&
        !extractJsonTopArray(json, "packages", arrJson)) {
        outError = "Release metadata missing top-level artifacts/packages array.";
        return false;
    }
    std::size_t cur = 1;
    const std::size_t closeBr = arrJson.size() - 1;
    std::set<std::string> seenPaths;
    while (cur < closeBr) {
        while (cur < closeBr && (std::isspace(static_cast<unsigned char>(arrJson[cur])) || arrJson[cur] == ',')) ++cur;
        if (cur >= closeBr) break;
        if (arrJson[cur] != '{') {
            outError = "Malformed artifact entry in release metadata.";
            return false;
        }
        std::size_t objEnd = 0;
        if (!findMatchingDelimLocal(arrJson, cur, '{', '}', objEnd) || objEnd >= closeBr) {
            outError = "Malformed artifact object in release metadata.";
            return false;
        }
        const std::string sub = arrJson.substr(cur, objEnd - cur + 1);
        ReleaseArtifactEntry ae;
        std::string relPath;
        if (!extractJsonStr(sub, "name", ae.name) ||
            !extractJsonStr(sub, "version", ae.version) ||
            !extractJsonStr(sub, "arch", ae.arch) ||
            !extractJsonStr(sub, "sha256", ae.sha256Hex) ||
            !extractJsonU64(sub, "size_bytes", ae.sizeBytes)) {
            outError = "Artifact entry missing required fields.";
            return false;
        }
        if (!extractJsonStr(sub, "relative_path", relPath)) {
            if (!extractJsonStr(sub, "object_path", relPath)) {
                outError = "Artifact entry missing relative_path/object_path.";
                return false;
            }
        }
        ae.relativePath = relPath;
        if (!extractJsonStr(sub, "kind", ae.kind) || ae.kind.empty()) ae.kind = "deb";
        ae.sha256Hex = toLowerStr(ae.sha256Hex);
        if (!isSafeFieldToken(ae.name, 128) || !isSafeFieldToken(ae.version, 64) ||
            ae.arch != "amd64" || !R2UpdateSupport::isSafeObjectKey(ae.relativePath) ||
            !isValidHexLen(ae.sha256Hex, 64)) {
            outError = "Artifact entry failed strict safety/format validation.";
            return false;
        }
        if ((ae.kind == "deb" || ae.kind == "iso") && ae.sizeBytes == 0) {
            outError = "Artifact entry size_bytes must be positive for deb/iso.";
            return false;
        }
        if (!seenPaths.insert(ae.relativePath).second) {
            outError = "Duplicate artifact relative_path rejected: " + ae.relativePath;
            return false;
        }
        outMeta.artifacts.push_back(std::move(ae));
        cur = objEnd + 1;
    }
    return true;
}

bool ReleaseSecurity::extractValidSigFingerprintFromGpgStatus(const std::string& statusOutput,
                                                              std::string& outSigningFpr40,
                                                              std::string& outPrimaryFpr40) {
    outSigningFpr40.clear();
    outPrimaryFpr40.clear();
    std::istringstream iss(statusOutput);
    std::string line;
    while (std::getline(iss, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        // Format: [GNUPG:] VALIDSIG <signing-fpr> <date> <ts> <exp> <sig-ver> <res> <pub-algo> <hash-algo> <sig-class> <primary-fpr>
        static constexpr const char* kPrefix = "[GNUPG:] VALIDSIG ";
        if (line.rfind(kPrefix, 0) != 0) continue;
        std::istringstream fields(line.substr(18));
        std::vector<std::string> tok;
        std::string f;
        while (fields >> f) tok.push_back(std::move(f));
        if (tok.empty()) continue;
        std::string sigFpr;
        if (!isValidFingerprint40(tok[0], sigFpr)) continue;
        outSigningFpr40 = sigFpr;
        if (tok.size() >= 10) {
            std::string priFpr;
            if (isValidFingerprint40(tok[9], priFpr)) {
                outPrimaryFpr40 = priFpr;
            }
        }
        if (outPrimaryFpr40.empty()) outPrimaryFpr40 = outSigningFpr40;
        return true;
    }
    return false;
}

ReleaseVerifyError ReleaseSecurity::verifyDetachedSignatureWithPinnedKey(
    const std::string& dataPath,
    const std::string& ascSigPath,
    const std::string& keyringPath,
    const std::vector<std::string>& trustedFingerprints40,
    std::string& outVerifiedFpr40,
    std::string& outMessage) {
    outVerifiedFpr40.clear();
    struct stat st {};
    for (const auto* p : {&dataPath, &ascSigPath, &keyringPath}) {
        if (lstat(p->c_str(), &st) != 0 || S_ISLNK(st.st_mode) || !S_ISREG(st.st_mode)) {
            outMessage = "Signature verification input missing or symlink: " + *p;
            return ReleaseVerifyError::MissingOrSymlink;
        }
    }
    std::vector<std::string> normalizedPins;
    for (const auto& pin : trustedFingerprints40) {
        std::string up;
        if (!isValidFingerprint40(pin, up)) {
            outMessage = "Invalid pinned fingerprint in policy (must be 40-hex OpenPGP fingerprint).";
            return ReleaseVerifyError::UntrustedKeyFingerprint;
        }
        normalizedPins.push_back(std::move(up));
    }
    if (normalizedPins.empty()) {
        outMessage = "No pinned trusted signing fingerprints configured (fail closed).";
        return ReleaseVerifyError::UntrustedKeyFingerprint;
    }

    int rc = 0;
    std::string out, err;
    if (!runExecCaptureLocal("gpgv", {"--status-fd", "1", "--keyring", keyringPath, ascSigPath, dataPath}, rc, out, err)) {
        outMessage = "gpgv execution failed (ensure gpgv is installed).";
        return ReleaseVerifyError::InvalidSignature;
    }
    if (rc != 0) {
        outMessage = "Detached GPG signature rejected: " + (err.empty() ? ("exit " + std::to_string(rc)) : trimStr(err));
        return ReleaseVerifyError::InvalidSignature;
    }
    std::string signingFpr, primaryFpr;
    if (!extractValidSigFingerprintFromGpgStatus(out, signingFpr, primaryFpr)) {
        outMessage = "gpgv did not emit a valid 40-hex VALIDSIG fingerprint.";
        return ReleaseVerifyError::UntrustedKeyFingerprint;
    }
    const bool matched = std::any_of(normalizedPins.begin(), normalizedPins.end(), [&](const std::string& p) {
        return p == signingFpr || p == primaryFpr;
    });
    if (!matched) {
        outMessage = "Signer fingerprint " + signingFpr + " (primary " + primaryFpr + ") is not in trusted pinned list.";
        return ReleaseVerifyError::UntrustedKeyFingerprint;
    }
    outVerifiedFpr40 = signingFpr;
    outMessage.clear();
    return ReleaseVerifyError::Ok;
}

ReleaseVerifyError ReleaseSecurity::verifyArtifactFile(const std::string& filePath,
                                                       const ReleaseArtifactEntry& entry,
                                                       std::string& outMessage) {
    if (!R2UpdateSupport::isSafeObjectKey(entry.relativePath)) {
        outMessage = "Unsafe artifact relative path: " + entry.relativePath;
        return ReleaseVerifyError::UnsafePath;
    }
    struct stat st {};
    if (lstat(filePath.c_str(), &st) != 0 || S_ISLNK(st.st_mode) || !S_ISREG(st.st_mode)) {
        outMessage = "Artifact missing or symlink: " + filePath;
        return ReleaseVerifyError::MissingOrSymlink;
    }
    if (static_cast<std::uint64_t>(st.st_size) != entry.sizeBytes) {
        outMessage = "Artifact byte size mismatch for " + entry.name + ".";
        return ReleaseVerifyError::SizeMismatch;
    }
    std::string actualSha;
    if (!R2UpdateSupport::sha256FileHex(filePath, actualSha) || actualSha != toLowerStr(entry.sha256Hex)) {
        outMessage = "Artifact SHA-256 mismatch for " + entry.name + "; rejected.";
        return ReleaseVerifyError::HashMismatch;
    }
    outMessage.clear();
    return ReleaseVerifyError::Ok;
}

ReleaseVerifyResult ReleaseSecurity::verifySignedReleaseMetadata(
    const std::string& metadataPath,
    const std::string& ascSigPath,
    const std::string& keyringPath,
    const ReleaseVerifyPolicy& policy) {
    ReleaseVerifyResult res;
    res.code = verifyDetachedSignatureWithPinnedKey(
        metadataPath, ascSigPath, keyringPath, policy.trustedFingerprints40,
        res.verifiedFingerprint40, res.message);
    if (res.code != ReleaseVerifyError::Ok) return res;

    std::string body;
    if (!readRegularFile(metadataPath, body)) {
        res.code = ReleaseVerifyError::MissingOrSymlink;
        res.message = "Unable to read release metadata file.";
        return res;
    }
    if (!parseReleaseMetadataJson(body, res.metadata, res.message)) {
        res.code = ReleaseVerifyError::MalformedMetadata;
        return res;
    }
    if (!res.metadata.signerFingerprint40.empty() &&
        res.metadata.signerFingerprint40 != res.verifiedFingerprint40) {
        res.code = ReleaseVerifyError::UntrustedKeyFingerprint;
        res.message = "Metadata signer_fingerprint does not match cryptographic VALIDSIG fingerprint.";
        return res;
    }
    if (!policy.allowExpiredForTesting) {
        if (isMetadataExpired(res.metadata.expiresAtUtc, policy.nowUtc, res.message)) {
            res.code = ReleaseVerifyError::ExpiredMetadata;
            return res;
        }
    }
    res.code = checkChannelArchAndDowngrade(res.metadata, policy, res.message);
    if (res.code != ReleaseVerifyError::Ok) return res;

    res.ok = true;
    res.message = "Signed release metadata verified.";
    return res;
}

ReleaseVerifyResult ReleaseSecurity::verifySignedReleaseBundle(
    const std::string& releaseDir,
    const std::string& keyringPath,
    const ReleaseVerifyPolicy& policy) {
    const std::string mPath = releaseDir + "/manifest.json";
    const std::string sPath = releaseDir + "/manifest.json.asc";
    ReleaseVerifyResult res = verifySignedReleaseMetadata(mPath, sPath, keyringPath, policy);
    if (!res.ok) return res;
    for (const auto& art : res.metadata.artifacts) {
        const std::string fullPath = releaseDir + "/" + art.relativePath;
        const ReleaseVerifyError err = verifyArtifactFile(fullPath, art, res.message);
        if (err != ReleaseVerifyError::Ok) {
            res.ok = false;
            res.code = err;
            return res;
        }
    }
    res.message = "Signed release bundle and all artifacts verified.";
    return res;
}

}  // namespace girishell
