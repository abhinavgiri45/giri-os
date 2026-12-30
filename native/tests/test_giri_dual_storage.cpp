#include <gtest/gtest.h>

#include "girishell/DualStorageBackend.hpp"
#include "girishell/ReleaseSecurity.hpp"

#include <arpa/inet.h>
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <netinet/in.h>
#include <sstream>
#include <string>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include <vector>

namespace fs = std::filesystem;

namespace {

// ============================================================================
// Self-contained POSIX loopback HTTP mock server for GitHub Releases & B2 S3.
// MOCK ONLY — these tests DO NOT access live GitHub Releases or Backblaze B2.
// ============================================================================

struct DualMockReq {
    std::string method;
    std::string target;
    std::map<std::string, std::string> headers;
    std::string body;
};

struct DualMockObj {
    std::string body;
    std::string contentType;
    std::string etag;
    std::string sha256Meta;
};

std::string lowAscii(std::string s) {
    for (char& c : s) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return s;
}

int hexNibble(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
    if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
    return -1;
}

std::string queryParamDecoded(const std::string& query, const std::string& key) {
    const std::string needle = key + "=";
    std::size_t pos = 0;
    while (pos <= query.size()) {
        const std::size_t amp = query.find('&', pos);
        const std::size_t end = (amp == std::string::npos) ? query.size() : amp;
        const std::string part = query.substr(pos, end - pos);
        if (part.rfind(needle, 0) == 0) {
            const std::string raw = part.substr(needle.size());
            std::string out;
            out.reserve(raw.size());
            for (std::size_t i = 0; i < raw.size(); ++i) {
                if (raw[i] == '%' && i + 2 < raw.size()) {
                    const int hi = hexNibble(raw[i + 1]);
                    const int lo = hexNibble(raw[i + 2]);
                    if (hi >= 0 && lo >= 0) {
                        out.push_back(static_cast<char>(static_cast<unsigned char>((hi << 4) | lo)));
                        i += 2;
                        continue;
                    }
                } else if (raw[i] == '+') {
                    out.push_back(' ');
                    continue;
                }
                out.push_back(raw[i]);
            }
            return out;
        }
        if (amp == std::string::npos) break;
        pos = amp + 1;
    }
    return {};
}

std::string readAllFile(const fs::path& p) {
    std::ifstream ifs(p, std::ios::binary);
    std::ostringstream oss;
    oss << ifs.rdbuf();
    return oss.str();
}

void writeFileBin(const fs::path& p, const std::string& data) {
    fs::create_directories(p.parent_path());
    std::ofstream ofs(p, std::ios::binary | std::ios::trunc);
    ofs.write(data.data(), static_cast<std::streamsize>(data.size()));
}

int runShellQuiet(const std::string& cmd) {
    const int rc = std::system(cmd.c_str());
    return WIFEXITED(rc) ? WEXITSTATUS(rc) : -1;
}

class DualMockServer {
public:
    DualMockServer() {
        m_fd = ::socket(AF_INET, SOCK_STREAM, 0);
        if (m_fd < 0) return;
        int opt = 1;
        ::setsockopt(m_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        addr.sin_port = 0;
        if (::bind(m_fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) return;
        socklen_t len = sizeof(addr);
        if (::getsockname(m_fd, reinterpret_cast<sockaddr*>(&addr), &len) != 0) return;
        m_port = ntohs(addr.sin_port);
        if (::listen(m_fd, 16) != 0) return;
        m_running = true;
        m_thread = std::thread([this]() { loop(); });
    }

    ~DualMockServer() { stop(); }

    void stop() {
        if (!m_running.exchange(false)) return;
        if (m_fd >= 0) {
            ::shutdown(m_fd, SHUT_RDWR);
            ::close(m_fd);
            m_fd = -1;
        }
        if (m_thread.joinable()) m_thread.join();
    }

    int port() const noexcept { return m_port; }
    std::string baseUrl() const { return "http://127.0.0.1:" + std::to_string(m_port); }

    std::mutex mu;
    std::string githubReleasesJson{"[]"};
    int forceStatusOnce = 0;
    bool forceAuthError = false;
    std::string redirectPrefix;
    std::string redirectLocation;
    std::map<std::string, DualMockObj> objects;
    std::map<std::string, std::map<int, std::string>> mpParts;
    std::vector<std::string> abortedUploads;
    std::vector<DualMockReq> requests;
    int uploadCounter = 0;

private:
    int m_fd = -1;
    int m_port = 0;
    std::atomic<bool> m_running{false};
    std::thread m_thread;

    static void sendResp(int cfd, int code, const std::string& reason,
                         const std::string& ctype, const std::string& body,
                         const std::map<std::string, std::string>& extra = {}) {
        std::ostringstream oss;
        oss << "HTTP/1.1 " << code << " " << reason << "\r\n"
            << "Content-Type: " << ctype << "\r\n"
            << "Content-Length: " << body.size() << "\r\n"
            << "Connection: close\r\n";
        for (const auto& kv : extra) {
            oss << kv.first << ": " << kv.second << "\r\n";
        }
        oss << "\r\n" << body;
        const std::string wire = oss.str();
        std::size_t sent = 0;
        while (sent < wire.size()) {
            const ssize_t n = ::send(cfd, wire.data() + sent, wire.size() - sent, 0);
            if (n <= 0) break;
            sent += static_cast<std::size_t>(n);
        }
    }

    void handleClient(int cfd) {
        std::string raw;
        char buf[4096];
        std::size_t hdrEnd = std::string::npos;
        while (hdrEnd == std::string::npos) {
            const ssize_t n = ::recv(cfd, buf, sizeof(buf), 0);
            if (n <= 0) { ::close(cfd); return; }
            raw.append(buf, static_cast<std::size_t>(n));
            hdrEnd = raw.find("\r\n\r\n");
            if (raw.size() > 1024U * 1024U) { ::close(cfd); return; }
        }
        const std::string head = raw.substr(0, hdrEnd);
        std::string body = raw.substr(hdrEnd + 4);
        std::istringstream iss(head);
        std::string reqLine;
        std::getline(iss, reqLine);
        if (!reqLine.empty() && reqLine.back() == '\r') reqLine.pop_back();
        std::istringstream rl(reqLine);
        DualMockReq req;
        rl >> req.method >> req.target;
        std::string line;
        std::size_t contentLen = 0;
        while (std::getline(iss, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            const std::size_t c = line.find(':');
            if (c == std::string::npos) continue;
            std::string k = lowAscii(line.substr(0, c));
            std::string v = line.substr(c + 1);
            while (!v.empty() && (v.front() == ' ' || v.front() == '\t')) v.erase(v.begin());
            if (k == "content-length") contentLen = static_cast<std::size_t>(std::strtoull(v.c_str(), nullptr, 10));
            req.headers[k] = v;
        }
        while (body.size() < contentLen) {
            const ssize_t n = ::recv(cfd, buf, sizeof(buf), 0);
            if (n <= 0) break;
            body.append(buf, static_cast<std::size_t>(n));
        }
        if (body.size() > contentLen) body.resize(contentLen);
        req.body = body;

        std::lock_guard<std::mutex> lk(mu);
        requests.push_back(req);

        if (forceStatusOnce > 0) {
            const int st = forceStatusOnce;
            forceStatusOnce = 0;
            sendResp(cfd, st, "Injected", "text/plain", "transient error");
            ::close(cfd);
            return;
        }

        if (!redirectPrefix.empty() && req.target.rfind(redirectPrefix, 0) == 0) {
            sendResp(cfd, 302, "Found", "text/html", "<html>redirecting-body</html>",
                     {{"Location", redirectLocation}});
            ::close(cfd);
            return;
        }

        // GitHub Releases API endpoint
        if (req.target.find("/repos/") == 0 && req.target.find("/releases") != std::string::npos) {
            sendResp(cfd, 200, "OK", "application/json", githubReleasesJson);
            ::close(cfd);
            return;
        }

        // Separate path & query
        const std::size_t qPos = req.target.find('?');
        const std::string path = (qPos == std::string::npos) ? req.target : req.target.substr(0, qPos);
        const std::string query = (qPos == std::string::npos) ? std::string{} : req.target.substr(qPos + 1);

        if (forceAuthError && path.find("/b2-bucket") == 0) {
            sendResp(cfd, 403, "Forbidden", "application/xml", "<Error><Code>AccessDenied</Code></Error>");
            ::close(cfd);
            return;
        }

        // B2 ListObjectsV2
        if (req.method == "GET" && path == "/b2-bucket" && query.find("list-type=2") != std::string::npos) {
            const std::string listPrefix = queryParamDecoded(query, "prefix");
            std::ostringstream xml;
            xml << "<ListBucketResult><IsTruncated>false</IsTruncated>";
            for (const auto& kv : objects) {
                if (!listPrefix.empty() && kv.first.rfind(listPrefix, 0) != 0) continue;
                xml << "<Contents><Key>" << kv.first << "</Key></Contents>";
            }
            xml << "</ListBucketResult>";
            sendResp(cfd, 200, "OK", "application/xml", xml.str());
            ::close(cfd);
            return;
        }

        std::string objKey = path;
        if (objKey.rfind("/b2-bucket/", 0) == 0) objKey = objKey.substr(11);
        else if (!objKey.empty() && objKey.front() == '/') objKey.erase(objKey.begin());

        // Multipart initiate
        if (req.method == "POST" && query.find("uploads=") != std::string::npos) {
            const std::string uid = "mp-" + std::to_string(++uploadCounter);
            mpParts[uid] = {};
            sendResp(cfd, 200, "OK", "application/xml",
                     "<InitiateMultipartUploadResult><UploadId>" + uid + "</UploadId></InitiateMultipartUploadResult>");
            ::close(cfd);
            return;
        }
        // Multipart upload part
        if (req.method == "PUT" && query.find("partNumber=") != std::string::npos) {
            const std::size_t pnPos = query.find("partNumber=") + 11;
            const int partNum = std::atoi(query.c_str() + pnPos);
            const std::size_t uidPos = query.find("uploadId=") + 9;
            const std::string uid = query.substr(uidPos);
            mpParts[uid][partNum] = req.body;
            const std::string etag = "etag-p" + std::to_string(partNum);
            sendResp(cfd, 200, "OK", "text/plain", "", {{"ETag", "\"" + etag + "\""}});
            ::close(cfd);
            return;
        }
        // Multipart abort
        if (req.method == "DELETE" && query.find("uploadId=") != std::string::npos) {
            const std::string uid = query.substr(query.find("uploadId=") + 9);
            mpParts.erase(uid);
            abortedUploads.push_back(uid);
            sendResp(cfd, 204, "No Content", "text/plain", "");
            ::close(cfd);
            return;
        }
        // Multipart complete
        if (req.method == "POST" && query.find("uploadId=") != std::string::npos) {
            const std::string uid = query.substr(query.find("uploadId=") + 9);
            std::string merged;
            for (const auto& kv : mpParts[uid]) merged += kv.second;
            mpParts.erase(uid);
            objects[objKey] = {merged, "application/octet-stream", "mp-etag-done", ""};
            sendResp(cfd, 200, "OK", "application/xml",
                     "<CompleteMultipartUploadResult><ETag>\"mp-etag-done\"</ETag></CompleteMultipartUploadResult>");
            ::close(cfd);
            return;
        }

        if (req.method == "PUT") {
            const std::string etag = "etag-" + std::to_string(req.body.size());
            objects[objKey] = {req.body, req.headers["content-type"], etag, req.headers["x-amz-meta-sha256"]};
            sendResp(cfd, 200, "OK", "text/plain", "", {{"ETag", "\"" + etag + "\""}});
            ::close(cfd);
            return;
        }
        if (req.method == "HEAD") {
            const auto it = objects.find(objKey);
            if (it == objects.end()) {
                sendResp(cfd, 404, "Not Found", "text/plain", "");
            } else {
                std::map<std::string, std::string> hdrs = {
                    {"ETag", "\"" + it->second.etag + "\""},
                    {"Content-Length", std::to_string(it->second.body.size())}
                };
                if (!it->second.sha256Meta.empty()) {
                    hdrs["x-amz-meta-sha256"] = it->second.sha256Meta;
                }
                sendResp(cfd, 200, "OK", it->second.contentType.empty() ? "application/octet-stream" : it->second.contentType,
                         "", hdrs);
            }
            ::close(cfd);
            return;
        }
        if (req.method == "GET") {
            const auto it = objects.find(objKey);
            if (it == objects.end()) {
                sendResp(cfd, 404, "Not Found", "text/plain", "missing");
                ::close(cfd);
                return;
            }
            const auto rngIt = req.headers.find("range");
            if (rngIt != req.headers.end() && rngIt->second.rfind("bytes=", 0) == 0) {
                const std::size_t dash = rngIt->second.find('-');
                const std::size_t start = static_cast<std::size_t>(std::strtoull(rngIt->second.c_str() + 6, nullptr, 10));
                if (dash != std::string::npos && start < it->second.body.size()) {
                    const std::string slice = it->second.body.substr(start);
                    sendResp(cfd, 206, "Partial Content",
                             it->second.contentType.empty() ? "application/octet-stream" : it->second.contentType,
                             slice,
                             {{"Content-Range", "bytes " + std::to_string(start) + "-" +
                                                std::to_string(it->second.body.size() - 1) + "/" +
                                                std::to_string(it->second.body.size())}});
                    ::close(cfd);
                    return;
                }
            }
            sendResp(cfd, 200, "OK",
                     it->second.contentType.empty() ? "application/octet-stream" : it->second.contentType,
                     it->second.body,
                     {{"ETag", "\"" + it->second.etag + "\""}});
            ::close(cfd);
            return;
        }
        if (req.method == "DELETE") {
            const auto erased = objects.erase(objKey);
            sendResp(cfd, erased ? 204 : 404, erased ? "No Content" : "Not Found", "text/plain", "");
            ::close(cfd);
            return;
        }
        sendResp(cfd, 400, "Bad Request", "text/plain", "unsupported");
        ::close(cfd);
    }

    void loop() {
        while (m_running.load()) {
            sockaddr_in ca{};
            socklen_t cl = sizeof(ca);
            const int cfd = ::accept(m_fd, reinterpret_cast<sockaddr*>(&ca), &cl);
            if (cfd < 0) continue;
            handleClient(cfd);
        }
    }
};

}  // namespace

TEST(ReleaseSecurityTest, ChannelFingerprintExpiryAndDowngradeRules) {
    std::string ch;
    EXPECT_TRUE(girishell::ReleaseSecurity::normalizeChannel("stable", ch));
    EXPECT_EQ(ch, "stable");
    EXPECT_TRUE(girishell::ReleaseSecurity::normalizeChannel("nightly", ch));
    EXPECT_EQ(ch, "preview");
    EXPECT_FALSE(girishell::ReleaseSecurity::normalizeChannel("canary", ch));

    std::string fpr;
    EXPECT_TRUE(girishell::ReleaseSecurity::isValidFingerprint40("aaaa bbbb cccc dddd eeee ffff 0000 1111 2222 3333", fpr));
    EXPECT_EQ(fpr, "AAAABBBBCCCCDDDDEEEEFFFF0000111122223333");
    EXPECT_FALSE(girishell::ReleaseSecurity::isValidFingerprint40("DEADBEEF", fpr));  // short ID rejected

    std::string reason;
    EXPECT_FALSE(girishell::ReleaseSecurity::isMetadataExpired("2027-06-01T00:00:00Z", "2026-12-30T10:00:00Z", reason));
    EXPECT_TRUE(girishell::ReleaseSecurity::isMetadataExpired("2026-01-01T00:00:00Z", "2026-12-30T10:00:00Z", reason));
    EXPECT_TRUE(girishell::ReleaseSecurity::isMetadataExpired("not-a-timestamp", "2026-12-30T10:00:00Z", reason));

    girishell::ReleaseMetadata meta;
    meta.channel = "beta";
    meta.arch = "amd64";
    meta.releaseSerial = 5;
    girishell::ReleaseVerifyPolicy pol;
    pol.expectedChannel = "stable";
    pol.minAcceptedSerial = 1;
    std::string msg;
    EXPECT_EQ(girishell::ReleaseSecurity::checkChannelArchAndDowngrade(meta, pol, msg),
              girishell::ReleaseVerifyError::ChannelMismatch);
    pol.expectedChannel = "beta";
    pol.minAcceptedSerial = 6;
    EXPECT_EQ(girishell::ReleaseSecurity::checkChannelArchAndDowngrade(meta, pol, msg),
              girishell::ReleaseVerifyError::DowngradeRejected);
    pol.minAcceptedSerial = 5;
    EXPECT_EQ(girishell::ReleaseSecurity::checkChannelArchAndDowngrade(meta, pol, msg),
              girishell::ReleaseVerifyError::Ok);

    std::string sf, pf;
    const std::string statusOut =
        "[GNUPG:] VALIDSIG AAAABBBBCCCCDDDDEEEEFFFF0000111122223333 2026-12-30 1798624800 0 4 0 22 8 00 1111222233334444555566667777888899990000\n";
    EXPECT_TRUE(girishell::ReleaseSecurity::extractValidSigFingerprintFromGpgStatus(statusOut, sf, pf));
    EXPECT_EQ(sf, "AAAABBBBCCCCDDDDEEEEFFFF0000111122223333");
    EXPECT_EQ(pf, "1111222233334444555566667777888899990000");
}

TEST(ReleaseSecurityTest, DisposableEd25519KeyVerificationAndTamperRejection) {
    if (runShellQuiet("command -v gpg >/dev/null 2>&1 && command -v gpgv >/dev/null 2>&1") != 0) {
        GTEST_SKIP() << "gpg/gpgv unavailable on this host";
    }
    const fs::path tmp = fs::temp_directory_path() / ("giri_relsec_" + std::to_string(::getpid()));
    std::error_code ecClean1;
    fs::remove_all(tmp, ecClean1);
    const fs::path gpgHome = tmp / "gnupg";
    const fs::path relDir = tmp / "release";
    fs::create_directories(gpgHome);
    fs::create_directories(relDir);
    ::chmod(gpgHome.c_str(), 0700);

    // Clearly labeled DISPOSABLE TEST KEY (NOT a production release key!)
    const std::string genCmd =
        "GNUPGHOME='" + gpgHome.string() + "' gpg --batch --passphrase '' --quick-gen-key "
        "'Giri OS DISPOSABLE TEST KEY <test@invalid.local>' ed25519 sign 1m >/dev/null 2>&1";
    ASSERT_EQ(runShellQuiet(genCmd), 0);

    const std::string fprPath = (tmp / "fpr.txt").string();
    ASSERT_EQ(runShellQuiet("GNUPGHOME='" + gpgHome.string() + "' gpg --with-colons --list-keys | awk -F: '/^fpr:/{print $10; exit}' > '" + fprPath + "'"), 0);
    std::string fpr = readAllFile(fprPath);
    while (!fpr.empty() && (fpr.back() == '\n' || fpr.back() == '\r')) fpr.pop_back();
    ASSERT_EQ(fpr.size(), 40u);

    const fs::path keyring = tmp / "trusted.gpg";
    ASSERT_EQ(runShellQuiet("GNUPGHOME='" + gpgHome.string() + "' gpg --export '" + fpr + "' > '" + keyring.string() + "'"), 0);

    const std::string pkgData = "giri-test-deb-payload-v1";
    const std::string pkgSha = girishell::R2UpdateSupport::sha256Hex(pkgData);
    writeFileBin(relDir / "giri-test_0.1_amd64.deb", pkgData);

    const std::string manifest =
        "{\n"
        "  \"schema_version\": 1,\n"
        "  \"product\": \"giri-os\",\n"
        "  \"channel\": \"beta\",\n"
        "  \"arch\": \"amd64\",\n"
        "  \"version\": \"0.1.0-beta.1\",\n"
        "  \"release_serial\": 10,\n"
        "  \"issued_at_utc\": \"2026-12-30T10:00:00Z\",\n"
        "  \"expires_at_utc\": \"2027-03-01T00:00:00Z\",\n"
        "  \"signer_fingerprint\": \"" + fpr + "\",\n"
        "  \"artifacts\": [\n"
        "    {\"name\": \"giri-test\", \"version\": \"0.1\", \"arch\": \"amd64\", \"kind\": \"deb\", "
        "\"relative_path\": \"giri-test_0.1_amd64.deb\", \"sha256\": \"" + pkgSha + "\", \"size_bytes\": " + std::to_string(pkgData.size()) + "}\n"
        "  ]\n"
        "}\n";
    writeFileBin(relDir / "manifest.json", manifest);
    ASSERT_EQ(runShellQuiet("GNUPGHOME='" + gpgHome.string() + "' gpg --batch --yes --armor --detach-sign -u '" + fpr + "' -o '" + (relDir / "manifest.json.asc").string() + "' '" + (relDir / "manifest.json").string() + "'"), 0);

    girishell::ReleaseVerifyPolicy pol;
    pol.expectedChannel = "beta";
    pol.trustedFingerprints40 = {fpr};
    pol.minAcceptedSerial = 10;
    pol.nowUtc = "2026-12-30T12:00:00Z";

    // 1. Valid bundle succeeds
    auto okRes = girishell::ReleaseSecurity::verifySignedReleaseBundle(relDir.string(), keyring.string(), pol);
    EXPECT_TRUE(okRes.ok) << okRes.message;
    EXPECT_EQ(okRes.verifiedFingerprint40, fpr);

    // 2. Untrusted pinned fingerprint fails even though key is in keyring
    auto untrustedPol = pol;
    untrustedPol.trustedFingerprints40 = {"0000111122223333444455556666777788889999"};
    auto badPin = girishell::ReleaseSecurity::verifySignedReleaseBundle(relDir.string(), keyring.string(), untrustedPol);
    EXPECT_FALSE(badPin.ok);
    EXPECT_EQ(badPin.code, girishell::ReleaseVerifyError::UntrustedKeyFingerprint);

    // 3. Expired metadata fails closed
    auto expPol = pol;
    expPol.nowUtc = "2027-04-01T00:00:00Z";
    auto expRes = girishell::ReleaseSecurity::verifySignedReleaseBundle(relDir.string(), keyring.string(), expPol);
    EXPECT_FALSE(expRes.ok);
    EXPECT_EQ(expRes.code, girishell::ReleaseVerifyError::ExpiredMetadata);

    // 4. Downgrade serial rejected
    auto dgPol = pol;
    dgPol.minAcceptedSerial = 11;
    auto dgRes = girishell::ReleaseSecurity::verifySignedReleaseBundle(relDir.string(), keyring.string(), dgPol);
    EXPECT_FALSE(dgRes.ok);
    EXPECT_EQ(dgRes.code, girishell::ReleaseVerifyError::DowngradeRejected);

    // 5. Wrong channel rejected
    auto chPol = pol;
    chPol.expectedChannel = "stable";
    auto chRes = girishell::ReleaseSecurity::verifySignedReleaseBundle(relDir.string(), keyring.string(), chPol);
    EXPECT_FALSE(chRes.ok);
    EXPECT_EQ(chRes.code, girishell::ReleaseVerifyError::ChannelMismatch);

    // 6. Modified artifact fails hash check
    writeFileBin(relDir / "giri-test_0.1_amd64.deb", "giri-test-deb-TAMPERED!!");
    auto hashRes = girishell::ReleaseSecurity::verifySignedReleaseBundle(relDir.string(), keyring.string(), pol);
    EXPECT_FALSE(hashRes.ok);
    EXPECT_EQ(hashRes.code, girishell::ReleaseVerifyError::HashMismatch);

    // 7. Modified manifest fails signature check
    writeFileBin(relDir / "giri-test_0.1_amd64.deb", pkgData);
    writeFileBin(relDir / "manifest.json", manifest + "\n ");
    auto sigRes = girishell::ReleaseSecurity::verifySignedReleaseBundle(relDir.string(), keyring.string(), pol);
    EXPECT_FALSE(sigRes.ok);
    EXPECT_EQ(sigRes.code, girishell::ReleaseVerifyError::InvalidSignature);

    std::error_code ecCleanEnd1;
    fs::remove_all(tmp, ecCleanEnd1);
}

TEST(DualStorageBackendTest, GitHubReleasesDefaultB2OptionalAndSelectionFallback) {
    DualMockServer srv;
    ASSERT_GT(srv.port(), 0);
    const fs::path tmp = fs::temp_directory_path() / ("giri_dual_" + std::to_string(::getpid()));
    std::error_code ecClean2;
    fs::remove_all(tmp, ecClean2);
    fs::create_directories(tmp);

    const std::string pkgBody = "0123456789ABCDEF-github-pkg";
    const std::string pkgSha = girishell::R2UpdateSupport::sha256Hex(pkgBody);
    {
        std::lock_guard<std::mutex> lk(srv.mu);
        srv.objects["assets/pkg.deb"] = {pkgBody, "application/vnd.debian.binary-package", "gh-etag", ""};
        srv.githubReleasesJson =
            "["
            "{\"tag_name\":\"v0.1.0-beta.1\",\"name\":\"Beta 1\",\"body\":\"Beta release notes\",\"draft\":false,\"prerelease\":true,\"published_at\":\"2026-12-30T10:00:00Z\",\"assets\":["
            "{\"name\":\"pkg.deb\",\"size\":" + std::to_string(pkgBody.size()) + ",\"browser_download_url\":\"" + srv.baseUrl() + "/assets/pkg.deb\",\"content_type\":\"application/octet-stream\"},"
            "{\"name\":\"huge.iso\",\"size\":2147483648,\"browser_download_url\":\"" + srv.baseUrl() + "/assets/huge.iso\",\"content_type\":\"application/octet-stream\"}"
            "]},"
            "{\"tag_name\":\"v0.1.0-draft\",\"name\":\"Draft\",\"body\":\"hidden\",\"draft\":true,\"prerelease\":false,\"assets\":[]}"
            "]";
    }

    // URL allowlist & asset-size limits
    EXPECT_TRUE(girishell::GitHubReleasesStorageBackend::isAllowedGitHubUrl("https://api.github.com/repos/a/b/releases", false));
    EXPECT_FALSE(girishell::GitHubReleasesStorageBackend::isAllowedGitHubUrl("https://evil.example.com/pkg.deb", false));
    EXPECT_TRUE(girishell::GitHubReleasesStorageBackend::isAssetSizeAllowed(girishell::GitHubReleasesLimits::kMaxAssetBytes - 1));
    EXPECT_FALSE(girishell::GitHubReleasesStorageBackend::isAssetSizeAllowed(girishell::GitHubReleasesLimits::kMaxAssetBytes));

    // GitHub backend (default) works with zero B2 config
    girishell::GitHubReleasesConfig ghCfg;
    ghCfg.mode = girishell::R2ConfigMode::TestLoopback;
    ghCfg.allowLoopbackHttp = true;
    ghCfg.owner = "abhinavgiri45";
    ghCfg.repo = "giri-os";
    ghCfg.apiBaseUrl = srv.baseUrl();
    ghCfg.retry.baseBackoffMs = 10;
    ghCfg.retry.maxBackoffMs = 30;
    girishell::GitHubReleasesStorageBackend gh(ghCfg);
    ASSERT_TRUE(gh.isConfigured());

    std::string notes, err;
    EXPECT_TRUE(gh.fetchReleaseNotes("beta", notes, err));
    EXPECT_EQ(notes, "Beta release notes");
    EXPECT_FALSE(gh.objectExists("beta/missing.deb"));
    EXPECT_FALSE(gh.fetchText("beta/huge.iso").ok);

    // Retry transient 503 -> 200 and resumable .part download
    {
        std::lock_guard<std::mutex> lk(srv.mu);
        srv.forceStatusOnce = 503;
    }
    const fs::path dlPath = tmp / "pkg.deb";
    writeFileBin(dlPath.string() + ".part", pkgBody.substr(0, 8));
    auto res206 = gh.fetchFileResumable("beta/pkg.deb", dlPath.string());
    EXPECT_TRUE(res206.ok) << res206.error;
    EXPECT_TRUE(res206.resumed);
    EXPECT_EQ(readAllFile(dlPath), pkgBody);

    // Backblaze B2 validation rejects missing/mismatched/non-HTTPS config (zero invented endpoints)
    std::string b2Err;
    EXPECT_FALSE(girishell::BackblazeB2StorageBackend::validateEndpointForRegion(
        "https://s3.eu-central-003.backblazeb2.com", "us-west-004", false, b2Err));
    EXPECT_TRUE(girishell::BackblazeB2StorageBackend::validateEndpointForRegion(
        "https://s3.us-west-004.backblazeb2.com", "us-west-004", false, b2Err));
    EXPECT_FALSE(girishell::BackblazeB2StorageBackend::checkB2CostGuard(
        7ULL * 1024ULL * 1024ULL * 1024ULL, 2ULL * 1024ULL * 1024ULL * 1024ULL, 0,
        girishell::BackblazeB2Ceilings::kMaxFreeStorageBytes, b2Err));

    // Backblaze B2 mock auth failure redacts credentials
    girishell::BackblazeB2Config b2Cfg;
    b2Cfg.mode = girishell::R2ConfigMode::TestLoopback;
    b2Cfg.allowLoopbackHttp = true;
    b2Cfg.role = girishell::R2CredentialRole::Publisher;
    b2Cfg.bucketName = "b2-bucket";
    b2Cfg.region = "us-west-004";
    b2Cfg.endpoint = srv.baseUrl();
    b2Cfg.keyId = "TEST_B2_KEY_ID_SECRET";
    b2Cfg.applicationKey = "TEST_B2_APP_KEY_ULTRA_SECRET";
    b2Cfg.allowUnverifiedEmptyUsage = true;
    b2Cfg.usageStatePath = (tmp / "b2-usage.json").string();
    b2Cfg.retry.baseBackoffMs = 10;
    b2Cfg.retry.maxRetries = 1;
    girishell::BackblazeB2StorageBackend b2(b2Cfg);
    ASSERT_TRUE(b2.isConfigured());

    {
        std::lock_guard<std::mutex> lk(srv.mu);
        srv.forceAuthError = true;
    }
    auto authFail = b2.fetchText("iso/test.iso");
    EXPECT_FALSE(authFail.ok);
    EXPECT_EQ(authFail.errorCode, "AUTH_FAILED");
    EXPECT_EQ(authFail.error.find("TEST_B2_APP_KEY_ULTRA_SECRET"), std::string::npos);

    // Multipart upload + abort cleanup of incomplete upload
    {
        std::lock_guard<std::mutex> lk(srv.mu);
        srv.forceAuthError = false;
    }
    const fs::path bigFile = tmp / "big.bin";
    const std::string bigBody = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
    writeFileBin(bigFile, bigBody);
    const std::string bigSha = girishell::R2UpdateSupport::sha256Hex(bigBody);
    const std::string resumePath = (tmp / "mp-resume.json").string();
    auto mpRes = b2.putObjectMultipartResumable("iso/big.bin", bigFile.string(), bigSha, 12, resumePath);
    EXPECT_TRUE(mpRes.ok) << mpRes.error;
    EXPECT_FALSE(fs::exists(resumePath));
    EXPECT_TRUE(b2.objectExists("iso/big.bin"));
    auto listRes = b2.listObjects("iso/");
    EXPECT_TRUE(listRes.ok);
    EXPECT_EQ(listRes.keys.size(), 1u);
    if (listRes.keys.size() == 1u) {
        EXPECT_EQ(listRes.keys[0], "iso/big.bin");
    }

    auto abortRes = b2.abortMultipartUpload("iso/orphaned.bin", "mp-orphan-1");
    EXPECT_TRUE(abortRes.ok);
    {
        std::lock_guard<std::mutex> lk(srv.mu);
        ASSERT_EQ(srv.abortedUploads.size(), 1u);
        EXPECT_EQ(srv.abortedUploads[0], "mp-orphan-1");
    }

    // Backend selection & safe fallback checks (PRIMARY: Backblaze B2, SECONDARY: Private GitHub)
    EXPECT_EQ(girishell::UpdateStorageSelector::parseBackendKind(""), girishell::UpdateStorageBackendKind::BackblazeB2);
    EXPECT_EQ(girishell::UpdateStorageSelector::parseBackendKind("backblaze-b2"), girishell::UpdateStorageBackendKind::BackblazeB2);
    EXPECT_EQ(girishell::UpdateStorageSelector::parseBackendKind("b2"), girishell::UpdateStorageBackendKind::BackblazeB2);
    EXPECT_EQ(girishell::UpdateStorageSelector::parseBackendKind("github"), girishell::UpdateStorageBackendKind::GitHubReleases);
    EXPECT_EQ(girishell::UpdateStorageSelector::parseBackendKind("evil-mirror"), girishell::UpdateStorageBackendKind::Invalid);

    // Canonical env contract checks (reject deprecated GIRI_B2_BUCKET_NAME alias!)
    auto badAliasEnv = girishell::UpdateStorageSelector::loadConfigFromMap({
        {"GIRI_B2_BUCKET_NAME", "giri-os-releases"},
        {"GIRI_B2_REGION", "us-west-004"},
        {"GIRI_B2_ENDPOINT", "https://s3.us-west-004.backblazeb2.com"},
        {"GIRI_B2_KEY_ID", "mock-id"},
        {"GIRI_B2_APPLICATION_KEY", "mock-key"}
    });
    EXPECT_FALSE(badAliasEnv.configured);
    auto goodB2Env = girishell::UpdateStorageSelector::loadConfigFromMap({
        {"GIRI_B2_BUCKET", "giri-os-releases"},
        {"GIRI_B2_REGION", "us-west-004"},
        {"GIRI_B2_ENDPOINT", "https://s3.us-west-004.backblazeb2.com"},
        {"GIRI_B2_KEY_ID", "mock-id"},
        {"GIRI_B2_APPLICATION_KEY", "mock-key"}
    });
    EXPECT_TRUE(goodB2Env.configured);

    // Single PUT + post-upload HEAD size & x-amz-meta-sha256 verification
    const fs::path putFile = tmp / "single.bin";
    const std::string putBody = "giri-os-b2-single-verify";
    writeFileBin(putFile, putBody);
    const std::string putSha = girishell::R2UpdateSupport::sha256Hex(putBody);
    auto putRes = b2.putObject("releases/single.bin", putFile.string(), putSha);
    EXPECT_TRUE(putRes.ok) << putRes.error;
    std::string verErr;
    EXPECT_TRUE(b2.verifyUploadedObject("releases/single.bin", putBody.size(), putSha, verErr)) << verErr;
    EXPECT_FALSE(b2.verifyUploadedObject("releases/single.bin", putBody.size() + 1, putSha, verErr));
    EXPECT_FALSE(b2.verifyUploadedObject("releases/single.bin", putBody.size(), std::string(64, '0'), verErr));
    EXPECT_EQ(girishell::BackblazeB2StorageBackend::stripUrlQueryForLog(
                  "https://s3.us-west-004.backblazeb2.com/giri-os-releases/a.iso?X-Amz-Signature=secret"),
              "https://s3.us-west-004.backblazeb2.com/giri-os-releases/a.iso?[REDACTED]");

    std::string selCode, selErr;
    // Default (Backblaze B2 primary) fails closed when B2 is absent
    EXPECT_EQ(girishell::UpdateStorageSelector::selectBackendForArtifact(
                  girishell::UpdateStorageBackendKind::BackblazeB2,
                  1024, &gh, nullptr, selCode, selErr),
              nullptr);
    EXPECT_EQ(selCode, "B2_NOT_CONFIGURED");
    // Oversized (>= 2 GiB) refused when B2 absent
    EXPECT_EQ(girishell::UpdateStorageSelector::selectBackendForArtifact(
                  girishell::UpdateStorageBackendKind::GitHubReleases,
                  girishell::GitHubReleasesLimits::kMaxAssetBytes, &gh, nullptr, selCode, selErr),
              nullptr);
    EXPECT_EQ(selCode, "OVERSIZED_NO_B2_CONFIGURED");
    // Oversized selects B2 when configured
    EXPECT_EQ(girishell::UpdateStorageSelector::selectBackendForArtifact(
                  girishell::UpdateStorageBackendKind::GitHubReleases,
                  girishell::GitHubReleasesLimits::kMaxAssetBytes, &gh, &b2, selCode, selErr),
              &b2);

    // Independent dual health check: one backend missing/failing never corrupts the other
    auto health = girishell::UpdateStorageSelector::checkDualHealth(&b2, nullptr, "releases/single.bin");
    EXPECT_TRUE(health.primaryB2.configured);
    EXPECT_TRUE(health.primaryB2.reachable);
    EXPECT_FALSE(health.secondaryGitHub.configured);
    EXPECT_EQ(health.secondaryGitHub.errorCode, "NOT_CONFIGURED");

    // Safe fallback: B2 explicitly selected but object missing -> falls back to GitHub for < 2 GiB AND verifies SHA-256
    girishell::ReleaseVerifyResult vr;
    vr.ok = true;
    vr.code = girishell::ReleaseVerifyError::Ok;
    vr.verifiedFingerprint40 = "AAAABBBBCCCCDDDDEEEEFFFF0000111122223333";
    girishell::ReleaseArtifactEntry ae;
    ae.name = "pkg";
    ae.version = "0.1";
    ae.arch = "amd64";
    ae.kind = "deb";
    ae.relativePath = "pkg.deb";
    ae.sizeBytes = pkgBody.size();
    ae.sha256Hex = pkgSha;

    auto dec = girishell::UpdateStorageSelector::fetchVerifiedArtifact(
        girishell::UpdateStorageBackendKind::BackblazeB2, vr, ae, "beta/pkg.deb", (tmp / "fb").string(), &gh, &b2);
    EXPECT_TRUE(dec.ok) << dec.error;
    EXPECT_TRUE(dec.usedFallback);
    EXPECT_EQ(dec.selectedBackendId, "github-releases");

    // Wrong hash rejected even after fallback download
    ae.sha256Hex = std::string(64, '0');
    auto badHash = girishell::UpdateStorageSelector::fetchVerifiedArtifact(
        girishell::UpdateStorageBackendKind::GitHubReleases, vr, ae, "beta/pkg.deb", (tmp / "bh").string(), &gh, nullptr);
    EXPECT_FALSE(badHash.ok);
    EXPECT_EQ(badHash.errorCode, "HASH_MISMATCH");

    // Unverified metadata blocks download completely
    vr.ok = false;
    vr.code = girishell::ReleaseVerifyError::InvalidSignature;
    auto unv = girishell::UpdateStorageSelector::fetchVerifiedArtifact(
        girishell::UpdateStorageBackendKind::GitHubReleases, vr, ae, "beta/pkg.deb", (tmp / "uv").string(), &gh, nullptr);
    EXPECT_FALSE(unv.ok);

    // Regression: untrusted HTTP 302 redirect rejected & pre-existing .part stays intact
    {
        std::lock_guard<std::mutex> lk(srv.mu);
        srv.objects["assets/redir.deb"] = {pkgBody, "application/octet-stream", "gh-redir", ""};
        srv.redirectPrefix = "/assets/redir.deb";
        srv.redirectLocation = "https://evil.example.com/steal";
        srv.githubReleasesJson =
            "[{\"tag_name\":\"v0.1.0-beta.2\",\"name\":\"Beta 2\",\"body\":\"r\",\"draft\":false,\"prerelease\":true,\"published_at\":\"2026-12-30T11:00:00Z\",\"assets\":["
            "{\"name\":\"redir.deb\",\"size\":" + std::to_string(pkgBody.size()) + ",\"browser_download_url\":\"" + srv.baseUrl() + "/assets/redir.deb\",\"content_type\":\"application/octet-stream\"}"
            "]}]";
    }
    girishell::GitHubReleasesStorageBackend ghRedir(ghCfg);
    auto redirTxt = ghRedir.fetchText("beta/redir.deb");
    EXPECT_FALSE(redirTxt.ok);
    EXPECT_EQ(redirTxt.errorCode, "REDIRECT_DISALLOWED");

    const fs::path redirDest = tmp / "redir.deb";
    const std::string keepPart = "KEEP-ME!";
    writeFileBin(redirDest.string() + ".part", keepPart);
    auto redirDl = ghRedir.fetchFileResumable("beta/redir.deb", redirDest.string());
    EXPECT_FALSE(redirDl.ok);
    EXPECT_EQ(redirDl.errorCode, "REDIRECT_DISALLOWED");
    EXPECT_EQ(readAllFile(redirDest.string() + ".part"), keepPart);

    // Regression: symlink .part file refused
    const fs::path symTarget = tmp / "victim.bin";
    writeFileBin(symTarget, "victim");
    const fs::path symDest = tmp / "sym.deb";
    std::error_code symEc;
    fs::create_symlink(symTarget, symDest.string() + ".part", symEc);
    ASSERT_FALSE(symEc);
    auto symRes = ghRedir.fetchFileResumable("beta/redir.deb", symDest.string());
    EXPECT_FALSE(symRes.ok);
    EXPECT_EQ(symRes.errorCode, "SYMLINK_REFUSED");
    EXPECT_EQ(readAllFile(symTarget), "victim");

    std::error_code ecCleanEnd2;
    fs::remove_all(tmp, ecCleanEnd2);
    srv.stop();
}

TEST(ReleaseSecurityTest, NestedJsonCannotShadowTopLevelAndRejectsDuplicatesAndZeroSize) {
    const std::string sha = std::string(64, 'a');
    girishell::ReleaseMetadata meta;
    std::string err;

    // Valid manifest where an artifact contains a nested "channel":"stable" and notes mention "artifacts"
    const std::string goodJson =
        "{"
        "\"schema_version\":1,"
        "\"product\":\"giri-os\","
        "\"channel\":\"beta\","
        "\"arch\":\"amd64\","
        "\"version\":\"0.1.0-beta.1\","
        "\"release_serial\":1,"
        "\"expires_at_utc\":\"2027-06-01T00:00:00Z\","
        "\"note\":\"mentions \\\"artifacts\\\": [{\\\"name\\\":\\\"fake\\\"}]\","
        "\"artifacts\":["
        "{\"name\":\"giri-pkg\",\"version\":\"0.1\",\"arch\":\"amd64\",\"kind\":\"deb\","
        "\"relative_path\":\"giri-pkg_0.1_amd64.deb\",\"sha256\":\"" + sha + "\",\"size_bytes\":128,"
        "\"meta\":{\"channel\":\"stable\"}}"
        "]"
        "}";
    EXPECT_TRUE(girishell::ReleaseSecurity::parseReleaseMetadataJson(goodJson, meta, err)) << err;
    EXPECT_EQ(meta.channel, "beta");
    ASSERT_EQ(meta.artifacts.size(), 1u);
    EXPECT_EQ(meta.artifacts[0].name, "giri-pkg");

    // Duplicate relative_path rejected
    const std::string dupJson =
        "{"
        "\"schema_version\":1,\"product\":\"giri-os\",\"channel\":\"beta\",\"arch\":\"amd64\","
        "\"version\":\"0.1.0-beta.1\",\"release_serial\":1,\"expires_at_utc\":\"2027-06-01T00:00:00Z\","
        "\"artifacts\":["
        "{\"name\":\"a\",\"version\":\"0.1\",\"arch\":\"amd64\",\"kind\":\"deb\",\"relative_path\":\"dup.deb\",\"sha256\":\"" + sha + "\",\"size_bytes\":10},"
        "{\"name\":\"b\",\"version\":\"0.1\",\"arch\":\"amd64\",\"kind\":\"deb\",\"relative_path\":\"dup.deb\",\"sha256\":\"" + sha + "\",\"size_bytes\":10}"
        "]}";
    EXPECT_FALSE(girishell::ReleaseSecurity::parseReleaseMetadataJson(dupJson, meta, err));

    // Zero-size deb/iso rejected
    const std::string zeroDebJson =
        "{"
        "\"schema_version\":1,\"product\":\"giri-os\",\"channel\":\"beta\",\"arch\":\"amd64\","
        "\"version\":\"0.1.0-beta.1\",\"release_serial\":1,\"expires_at_utc\":\"2027-06-01T00:00:00Z\","
        "\"artifacts\":["
        "{\"name\":\"a\",\"version\":\"0.1\",\"arch\":\"amd64\",\"kind\":\"iso\",\"relative_path\":\"giri.iso\",\"sha256\":\"" + sha + "\",\"size_bytes\":0}"
        "]}";
    EXPECT_FALSE(girishell::ReleaseSecurity::parseReleaseMetadataJson(zeroDebJson, meta, err));
}

TEST(GitHubAppAuthTest, FallbackRepoGuardsJwtLimitsExpiryRedactionAndPartialReport) {
    std::string err, json;
    EXPECT_FALSE(girishell::GitHubAppAuth::validatePrivateFallbackRepo("abhinavgiri45/giri-os", err));
    EXPECT_TRUE(girishell::GitHubAppAuth::validatePrivateFallbackRepo("abhinavgiri45/giri-os-private-releases", err));

    const std::string dummyPem = std::string("-----BEGIN ") + "RSA PRIVATE KEY-----\nMOCK-DISPOSABLE\n-----END " + "RSA PRIVATE KEY-----\n";
    EXPECT_FALSE(girishell::GitHubAppAuth::validateAppConfig("abc", "123", "abhinavgiri45/giri-os-private-releases", dummyPem, err));
    EXPECT_FALSE(girishell::GitHubAppAuth::validateAppConfig("123", "456", "abhinavgiri45/giri-os", dummyPem, err));
    EXPECT_FALSE(girishell::GitHubAppAuth::validateAppConfig("123", "456", "abhinavgiri45/giri-os-private-releases", "not-a-pem", err));
    EXPECT_TRUE(girishell::GitHubAppAuth::validateAppConfig("123", "456", "abhinavgiri45/giri-os-private-releases", dummyPem, err)) << err;

    EXPECT_TRUE(girishell::GitHubAppAuth::buildJwtPayloadJson("123", 1798624740, 1798625340, json, err));
    EXPECT_EQ(json, "{\"iat\":1798624740,\"exp\":1798625340,\"iss\":\"123\"}");
    EXPECT_FALSE(girishell::GitHubAppAuth::buildJwtPayloadJson("123", 1798624740, 1798625341, json, err));

    EXPECT_TRUE(girishell::GitHubAppAuth::isInstallationTokenExpired("2026-01-01T00:00:00Z", "2026-12-30T12:00:00Z", err));
    EXPECT_FALSE(girishell::GitHubAppAuth::isInstallationTokenExpired("2027-06-01T00:00:00Z", "2026-12-30T12:00:00Z", err));

    const std::string redacted = girishell::GitHubAppAuth::redactToken(
        "tok=ghs_MOCKTOKEN123 " + dummyPem, "ghs_MOCKTOKEN123");
    EXPECT_EQ(redacted.find("ghs_MOCKTOKEN123"), std::string::npos);
    EXPECT_EQ(redacted.find("MOCK-DISPOSABLE"), std::string::npos);

    auto ghEnv = girishell::UpdateStorageSelector::loadFallbackConfigFromMap({
        {"GIRI_GITHUB_FALLBACK_APP_ID", "123"},
        {"GIRI_GITHUB_FALLBACK_INSTALLATION_ID", "456"},
        {"GIRI_GITHUB_FALLBACK_REPOSITORY", "abhinavgiri45/giri-os-private-releases"},
        {"GIRI_GITHUB_FALLBACK_PRIVATE_KEY", dummyPem}
    });
    EXPECT_TRUE(ghEnv.configured);

    bool modeValid = false;
    EXPECT_EQ(girishell::UpdateStorageSelector::parsePublishMode("both", modeValid), girishell::DualPublishMode::Both);
    EXPECT_TRUE(modeValid);
    EXPECT_EQ(girishell::UpdateStorageSelector::parsePublishMode("primary-only", modeValid), girishell::DualPublishMode::PrimaryOnly);
    EXPECT_EQ(girishell::UpdateStorageSelector::parsePublishMode("secondary-only", modeValid), girishell::DualPublishMode::SecondaryOnly);
    (void)girishell::UpdateStorageSelector::parsePublishMode("bogus", modeValid);
    EXPECT_FALSE(modeValid);

    // Partial dual-backend publish MUST NOT report allRequestedSucceeded=true
    girishell::DualPublishReport rep;
    rep.mode = girishell::DualPublishMode::Both;
    rep.primaryB2.attempted = true;
    rep.primaryB2.ok = true;
    rep.secondaryGitHub.attempted = true;
    rep.secondaryGitHub.ok = false;
    girishell::UpdateStorageSelector::finalizeDualPublishReport(rep);
    EXPECT_FALSE(rep.allRequestedSucceeded);
    EXPECT_TRUE(rep.partialSuccess);
}
