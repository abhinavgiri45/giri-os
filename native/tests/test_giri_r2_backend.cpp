#include <gtest/gtest.h>

#include "girishell/R2UpdateBackend.hpp"

#include <arpa/inet.h>
#include <atomic>
#include <chrono>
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
#include <thread>
#include <unistd.h>
#include <vector>

namespace fs = std::filesystem;

namespace {

// ============================================================================
// Self-contained POSIX loopback HTTP/1.1 mock S3/R2 server.
// MOCK ONLY — these tests DO NOT connect to or validate real Cloudflare R2.
// ============================================================================

struct MockObject {
    std::string body;
    std::string contentType;
    std::string etag;
    std::string sha256Meta;
};

struct MockRequestLog {
    std::string method;
    std::string target;
    std::map<std::string, std::string> headers;
    std::string body;
};

std::string toLow(std::string s) {
    for (char& c : s) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return s;
}

class MockR2Server {
public:
    MockR2Server() {
        m_listenFd = ::socket(AF_INET, SOCK_STREAM, 0);
        if (m_listenFd < 0) return;
        int opt = 1;
        ::setsockopt(m_listenFd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        addr.sin_port = 0;
        if (::bind(m_listenFd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) return;
        socklen_t len = sizeof(addr);
        if (::getsockname(m_listenFd, reinterpret_cast<sockaddr*>(&addr), &len) != 0) return;
        m_port = ntohs(addr.sin_port);
        if (::listen(m_listenFd, 16) != 0) return;
        m_running = true;
        m_thread = std::thread([this]() { serveLoop(); });
    }

    ~MockR2Server() { stop(); }

    void stop() {
        if (!m_running.exchange(false)) return;
        if (m_listenFd >= 0) {
            ::shutdown(m_listenFd, SHUT_RDWR);
            ::close(m_listenFd);
            m_listenFd = -1;
        }
        if (m_thread.joinable()) m_thread.join();
    }

    int port() const noexcept { return m_port; }
    std::string baseUrl() const { return "http://127.0.0.1:" + std::to_string(m_port); }

    std::mutex mu;
    std::map<std::string, MockObject> objects;
    std::vector<MockRequestLog> requests;
    std::map<std::string, std::map<int, std::string>> mpParts;
    std::map<std::string, std::string> mpKeyById;
    int nextUploadId = 1;
    int forceFailStatusOnce = 0;
    int force429Remaining = 0;
    int force503Remaining = 0;
    int failUploadPartOnce = 0;
    int sleepMsOnGet = 0;
    bool requireValidAuthPrefix = false;
    bool forceIgnoreRangeOnce = false;
    bool forceTruncateBodyOnce = false;
    std::string expectedCredKey;

private:
    int m_listenFd = -1;
    int m_port = 0;
    std::atomic<bool> m_running{false};
    std::thread m_thread;

    static void sendAll(int fd, const std::string& data) {
        std::size_t off = 0;
        while (off < data.size()) {
            const ssize_t n = ::send(fd, data.data() + off, data.size() - off, MSG_NOSIGNAL);
            if (n <= 0) break;
            off += static_cast<std::size_t>(n);
        }
    }

    static std::string makeResp(int code,
                                const std::string& reason,
                                const std::string& body,
                                const std::map<std::string, std::string>& hdrs = {},
                                bool isHead = false) {
        std::ostringstream oss;
        oss << "HTTP/1.1 " << code << " " << reason << "\r\n"
            << "Connection: close\r\n"
            << "Content-Length: " << body.size() << "\r\n";
        for (const auto& kv : hdrs) {
            oss << kv.first << ": " << kv.second << "\r\n";
        }
        oss << "\r\n";
        if (!isHead) oss << body;
        return oss.str();
    }

    void handleClient(int cfd) {
        struct timeval tv {};
        tv.tv_sec = 2;
        ::setsockopt(cfd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

        std::string raw;
        char buf[4096];
        std::size_t headerEnd = std::string::npos;
        while (headerEnd == std::string::npos) {
            const ssize_t n = ::recv(cfd, buf, sizeof(buf), 0);
            if (n <= 0) break;
            raw.append(buf, static_cast<std::size_t>(n));
            headerEnd = raw.find("\r\n\r\n");
            if (raw.size() > 2U * 1024U * 1024U) break;
        }
        if (headerEnd == std::string::npos) return;

        std::istringstream hss(raw.substr(0, headerEnd));
        std::string reqLine;
        if (!std::getline(hss, reqLine)) return;
        if (!reqLine.empty() && reqLine.back() == '\r') reqLine.pop_back();
        std::istringstream rl(reqLine);
        std::string method, target;
        rl >> method >> target;

        std::map<std::string, std::string> hdrs;
        std::string line;
        std::size_t contentLen = 0;
        while (std::getline(hss, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            const std::size_t colon = line.find(':');
            if (colon == std::string::npos) continue;
            std::string k = toLow(line.substr(0, colon));
            std::string v = line.substr(colon + 1);
            while (!v.empty() && v.front() == ' ') v.erase(v.begin());
            hdrs[k] = v;
            if (k == "content-length") contentLen = static_cast<std::size_t>(std::strtoull(v.c_str(), nullptr, 10));
        }

        std::string body = raw.substr(headerEnd + 4);
        while (body.size() < contentLen) {
            const ssize_t n = ::recv(cfd, buf, sizeof(buf), 0);
            if (n <= 0) break;
            body.append(buf, static_cast<std::size_t>(n));
        }
        if (body.size() > contentLen) body.resize(contentLen);

        std::string path = target;
        std::string query;
        const std::size_t qpos = target.find('?');
        if (qpos != std::string::npos) {
            path = target.substr(0, qpos);
            query = target.substr(qpos + 1);
        }

        std::string resp;
        int sleepNow = 0;
        {
            std::lock_guard<std::mutex> lk(mu);
            requests.push_back({method, target, hdrs, body});
            sleepNow = sleepMsOnGet;

            if (requireValidAuthPrefix) {
                const auto it = hdrs.find("authorization");
                if (it == hdrs.end() || it->second.rfind("AWS4-HMAC-SHA256 Credential=", 0) != 0 ||
                    (!expectedCredKey.empty() && it->second.find("Credential=" + expectedCredKey + "/") == std::string::npos)) {
                    resp = makeResp(403, "Forbidden", "<Error><Code>SignatureDoesNotMatch</Code></Error>");
                }
            }
            if (resp.empty() && force429Remaining > 0) {
                --force429Remaining;
                resp = makeResp(429, "Too Many Requests", "slow down", {{"Retry-After", "0"}});
            } else if (resp.empty() && force503Remaining > 0) {
                --force503Remaining;
                resp = makeResp(503, "Service Unavailable", "busy");
            } else if (resp.empty() && forceFailStatusOnce > 0) {
                const int code = forceFailStatusOnce;
                forceFailStatusOnce = 0;
                resp = makeResp(code, "Error", "forced error");
            } else if (resp.empty()) {
                if (method == "GET" && query.find("list-type=2") != std::string::npos) {
                    std::string prefix;
                    const std::size_t pp = query.find("prefix=");
                    if (pp != std::string::npos) prefix = query.substr(pp + 7);
                    // Minimal decode for %2F
                    std::size_t f = 0;
                    while ((f = prefix.find("%2F", f)) != std::string::npos) prefix.replace(f, 3, "/");
                    std::ostringstream xml;
                    xml << "<ListBucketResult><IsTruncated>false</IsTruncated>";
                    const std::string bucketPref = path + "/";
                    for (const auto& kv : objects) {
                        if (kv.first.rfind(bucketPref, 0) == 0) {
                            const std::string key = kv.first.substr(bucketPref.size());
                            if (prefix.empty() || key.rfind(prefix, 0) == 0) {
                                xml << "<Contents><Key>" << key << "</Key></Contents>";
                            }
                        }
                    }
                    xml << "</ListBucketResult>";
                    resp = makeResp(200, "OK", xml.str(), {{"Content-Type", "application/xml"}});
                } else if (method == "POST" && query.find("uploads=") != std::string::npos) {
                    const std::string uid = "mock-up-" + std::to_string(nextUploadId++);
                    mpKeyById[uid] = path;
                    mpParts[uid] = {};
                    resp = makeResp(200, "OK", "<InitiateMultipartUploadResult><UploadId>" + uid + "</UploadId></InitiateMultipartUploadResult>");
                } else if (method == "PUT" && query.find("partNumber=") != std::string::npos) {
                    const std::size_t pnPos = query.find("partNumber=") + 11;
                    const int pn = std::atoi(query.c_str() + pnPos);
                    if (failUploadPartOnce == pn) {
                        failUploadPartOnce = 0;
                        resp = makeResp(500, "Internal Server Error", "part dropped");
                    } else {
                        const std::size_t uidPos = query.find("uploadId=");
                        const std::string uid = uidPos == std::string::npos ? "" : query.substr(uidPos + 9);
                        mpParts[uid][pn] = body;
                        const std::string et = "part-etag-" + std::to_string(pn);
                        resp = makeResp(200, "OK", "", {{"ETag", "\"" + et + "\""}});
                    }
                } else if (method == "POST" && query.find("uploadId=") != std::string::npos) {
                    const std::string uid = query.substr(query.find("uploadId=") + 9);
                    std::string joined;
                    for (const auto& kv : mpParts[uid]) joined += kv.second;
                    objects[mpKeyById[uid]] = {joined, "application/vnd.debian.binary-package", "mp-etag-not-sha256", ""};
                    resp = makeResp(200, "OK", "<CompleteMultipartUploadResult><ETag>\"mp-etag-not-sha256\"</ETag></CompleteMultipartUploadResult>");
                } else if (method == "PUT") {
                    const std::string ct = hdrs.count("content-type") ? hdrs["content-type"] : "application/octet-stream";
                    const std::string sm = hdrs.count("x-amz-meta-sha256") ? hdrs["x-amz-meta-sha256"] : "";
                    objects[path] = {body, ct, "mock-opaque-etag-1234", sm};
                    resp = makeResp(200, "OK", "", {{"ETag", "\"mock-opaque-etag-1234\""}});
                } else if (method == "HEAD") {
                    auto it = objects.find(path);
                    if (it == objects.end()) {
                        resp = makeResp(404, "Not Found", "", {}, true);
                    } else {
                        std::map<std::string, std::string> oh = {
                            {"Content-Type", it->second.contentType},
                            {"ETag", "\"" + it->second.etag + "\""},
                            {"Last-Modified", "Tue, 29 Dec 2026 15:00:00 GMT"}
                        };
                        if (!it->second.sha256Meta.empty()) oh["x-amz-meta-sha256"] = it->second.sha256Meta;
                        resp = makeResp(200, "OK", it->second.body, oh, true);
                    }
                } else if (method == "GET") {
                    auto it = objects.find(path);
                    if (it == objects.end()) {
                        resp = makeResp(404, "Not Found", "missing");
                    } else if (forceTruncateBodyOnce) {
                        forceTruncateBodyOnce = false;
                        // Claim full Content-Length but send only half then close
                        std::ostringstream oss;
                        oss << "HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Length: "
                            << it->second.body.size() << "\r\n\r\n"
                            << it->second.body.substr(0, it->second.body.size() / 2);
                        resp = oss.str();
                    } else {
                        auto rit = hdrs.find("range");
                        if (rit != hdrs.end() && rit->second.rfind("bytes=", 0) == 0 && !forceIgnoreRangeOnce) {
                            const std::size_t off = static_cast<std::size_t>(std::strtoull(rit->second.c_str() + 6, nullptr, 10));
                            if (off >= it->second.body.size()) {
                                resp = makeResp(416, "Range Not Satisfiable", "");
                            } else {
                                const std::string slice = it->second.body.substr(off);
                                std::map<std::string, std::string> oh = {
                                    {"Content-Type", it->second.contentType},
                                    {"ETag", "\"" + it->second.etag + "\""},
                                    {"Content-Range", "bytes " + std::to_string(off) + "-" +
                                                      std::to_string(it->second.body.size() - 1) + "/" +
                                                      std::to_string(it->second.body.size())}
                                };
                                resp = makeResp(206, "Partial Content", slice, oh);
                            }
                        } else {
                            if (forceIgnoreRangeOnce) forceIgnoreRangeOnce = false;
                            resp = makeResp(200, "OK", it->second.body, {
                                {"Content-Type", it->second.contentType},
                                {"ETag", "\"" + it->second.etag + "\""}
                            });
                        }
                    }
                } else if (method == "DELETE") {
                    auto it = objects.find(path);
                    if (it == objects.end()) {
                        resp = makeResp(404, "Not Found", "");
                    } else {
                        objects.erase(it);
                        resp = makeResp(204, "No Content", "");
                    }
                } else {
                    resp = makeResp(405, "Method Not Allowed", "");
                }
            }
        }

        if (sleepNow > 0 && method == "GET") {
            std::this_thread::sleep_for(std::chrono::milliseconds(sleepNow));
        }
        sendAll(cfd, resp);
    }

    void serveLoop() {
        while (m_running) {
            int cfd = ::accept(m_listenFd, nullptr, nullptr);
            if (cfd < 0) continue;
            handleClient(cfd);
            ::close(cfd);
        }
    }
};

fs::path makeTmp(const std::string& name) {
    fs::path d = fs::temp_directory_path() / ("giri_r2_mock_" + name);
    std::error_code ec;
    fs::remove_all(d, ec);
    fs::create_directories(d, ec);
    return d;
}

void writeBin(const fs::path& p, const std::string& data) {
    fs::create_directories(p.parent_path());
    std::ofstream ofs(p, std::ios::binary);
    ofs << data;
}

std::string readBin(const fs::path& p) {
    std::ifstream ifs(p, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(ifs), std::istreambuf_iterator<char>());
}

girishell::R2StorageConfig makeMockCfg(const MockR2Server& srv,
                                       const fs::path& usageFile,
                                       girishell::R2CredentialRole role = girishell::R2CredentialRole::Publisher) {
    girishell::R2StorageConfig c;
    c.mode = girishell::R2ConfigMode::TestLoopback;
    c.role = role;
    c.allowLoopbackHttp = true;
    c.accountId = "mockacct";
    c.bucket = "giri-test-bucket";
    c.region = "auto";
    c.s3Endpoint = srv.baseUrl();
    c.accessKeyId = (role == girishell::R2CredentialRole::Publisher) ? "MOCK_PUB_KEY_ID" : "MOCK_READ_KEY_ID";
    c.secretAccessKey = "MOCK_SECRET_SENTINEL_99887766";
    c.usageStatePath = usageFile.string();
    c.retry.maxRetries = 2;
    c.retry.baseBackoffMs = 20;
    c.retry.maxBackoffMs = 80;
    c.retry.connectTimeoutSec = 2;
    c.retry.requestTimeoutSec = 3;
    return c;
}

void seedValidUsage(const fs::path& usageFile, std::uint64_t bytes = 0, std::uint64_t opsA = 0, std::uint64_t opsB = 0) {
    girishell::R2UsageSnapshot u{"2026-12", bytes, opsA, opsB, true};
    ASSERT_TRUE(girishell::R2UpdateSupport::saveUsageAtomic(usageFile.string(), u));
}

TEST(R2MockBackendTest, EndpointConfigSigV4AndDisabledSafety) {
    // Missing credentials => securely disabled, zero network attempts
    girishell::R2StorageConfig emptyCfg;
    girishell::CloudflareR2StorageBackend disabled(emptyCfg);
    EXPECT_FALSE(disabled.isConfigured());
    auto disRes = disabled.fetchText("giri-os/v1/stable/amd64/manifest.json");
    EXPECT_FALSE(disRes.ok);
    EXPECT_EQ(disRes.errorCode, "BACKEND_DISABLED");

    // Production mode rejects plain HTTP loopback!
    girishell::R2StorageConfig prodHttp;
    prodHttp.mode = girishell::R2ConfigMode::Production;
    prodHttp.allowLoopbackHttp = true;
    prodHttp.bucket = "b";
    prodHttp.s3Endpoint = "http://127.0.0.1:9999";
    prodHttp.accessKeyId = "k";
    prodHttp.secretAccessKey = "s";
    girishell::CloudflareR2StorageBackend prodReject(prodHttp);
    EXPECT_FALSE(prodReject.isConfigured());

    // Production default endpoint format
    girishell::R2StorageConfig prodOk;
    prodOk.accountId = "acct123";
    prodOk.bucket = "giri-updates";
    prodOk.accessKeyId = "k";
    prodOk.secretAccessKey = "s";
    girishell::CloudflareR2StorageBackend okBackend(prodOk);
    EXPECT_TRUE(okBackend.isConfigured());
    EXPECT_EQ(okBackend.endpointUrl(), "https://acct123.r2.cloudflarestorage.com");

    // Deterministic SigV4 header format (region=auto, service=s3)
    auto hdrs = girishell::R2UpdateSupport::buildSigV4Headers(
        "GET", "acct123.r2.cloudflarestorage.com", "/giri-updates/a.deb", "",
        "auto", "KEYID", "SECRET", "20261229T120000Z", girishell::R2UpdateSupport::sha256Hex(""));
    ASSERT_TRUE(hdrs.count("Authorization") != 0);
    EXPECT_NE(hdrs["Authorization"].find("AWS4-HMAC-SHA256 Credential=KEYID/20261229/auto/s3/aws4_request"), std::string::npos);
    EXPECT_NE(hdrs["Authorization"].find("SignedHeaders=host;x-amz-content-sha256;x-amz-date"), std::string::npos);
    EXPECT_EQ(hdrs["x-amz-date"], "20261229T120000Z");

    // ReadOnlyClient config refuses falling back to publisher write keys!
    girishell::R2EnvConfig env;
    env.accountId = "acct123";
    env.bucket = "b";
    env.accessKeyId = "PUB_KEY";
    env.secretAccessKey = "PUB_SEC";
    auto roCfg = girishell::R2UpdateSupport::makeStorageConfigFromEnv(env, girishell::R2CredentialRole::ReadOnlyClient);
    EXPECT_TRUE(roCfg.accessKeyId.empty());
    EXPECT_TRUE(roCfg.secretAccessKey.empty());

    // MIME mapping
    EXPECT_EQ(girishell::R2UpdateSupport::mimeTypeForObjectKey("pool/a.deb"), "application/vnd.debian.binary-package");
    EXPECT_EQ(girishell::R2UpdateSupport::mimeTypeForObjectKey("manifest.json"), "application/json");
    EXPECT_EQ(girishell::R2UpdateSupport::mimeTypeForObjectKey("manifest.json.asc"), "application/pgp-signature");
}

TEST(R2MockBackendTest, UploadHeadListImmutableDeleteAndSecretRedaction) {
    MockR2Server srv;
    srv.requireValidAuthPrefix = true;
    srv.expectedCredKey = "MOCK_PUB_KEY_ID";
    fs::path tmp = makeTmp("crud");
    fs::path usage = tmp / "usage.json";
    seedValidUsage(usage);

    const std::string payload = "mock-debian-package-bytes-0123456789";
    const std::string sha = girishell::R2UpdateSupport::sha256Hex(payload);
    fs::path pkgFile = tmp / "giri-demo_0.1_amd64.deb";
    writeBin(pkgFile, payload);

    girishell::CloudflareR2StorageBackend r2(makeMockCfg(srv, usage));
    ASSERT_TRUE(r2.isConfigured());
    const std::string key = "giri-os/v1/stable/amd64/pool/giri-demo_0.1_amd64.deb";

    // Upload refused on SHA mismatch
    auto badSha = r2.putObject(key, pkgFile.string(), std::string(64, '0'));
    EXPECT_FALSE(badSha.ok);
    EXPECT_EQ(badSha.errorCode, "SHA256_MISMATCH");

    // Valid authenticated PUT
    auto up = r2.putObject(key, pkgFile.string(), sha);
    ASSERT_TRUE(up.ok) << up.error;
    EXPECT_EQ(up.bytesTransferred, payload.size());
    EXPECT_EQ(up.etag, "mock-opaque-etag-1234");
    // Verify ETag is NOT confused with SHA-256
    EXPECT_NE(up.etag, sha);

    // HEAD metadata retrieval
    auto md = r2.headObject(key);
    ASSERT_TRUE(md.exists);
    EXPECT_EQ(md.httpStatus, 200);
    EXPECT_EQ(md.contentLength, payload.size());
    EXPECT_EQ(md.contentType, "application/vnd.debian.binary-package");
    EXPECT_EQ(md.etag, "mock-opaque-etag-1234");
    EXPECT_EQ(md.sha256Metadata, sha);
    EXPECT_TRUE(r2.objectExists(key));
    EXPECT_FALSE(r2.objectExists("giri-os/v1/stable/amd64/missing.deb"));

    // ListObjectsV2
    auto ls = r2.listObjects("giri-os/v1/stable/amd64/");
    ASSERT_TRUE(ls.ok) << ls.error;
    ASSERT_EQ(ls.keys.size(), 1u);
    EXPECT_EQ(ls.keys[0], key);

    // Duplicate/immutable overwrite refused!
    auto dup = r2.putObject(key, pkgFile.string(), sha);
    EXPECT_FALSE(dup.ok);
    EXPECT_TRUE(dup.alreadyExists);
    EXPECT_EQ(dup.errorCode, "IMMUTABLE_ARTIFACT_EXISTS");

    // Delete refused without BOTH config opt-in AND explicit maintenance flag!
    EXPECT_FALSE(r2.deleteObject(key, false).ok);
    EXPECT_FALSE(r2.deleteObject(key, true).ok);

    // With explicit maintenance authorization, delete succeeds
    auto delCfg = makeMockCfg(srv, usage);
    delCfg.allowMaintenanceDelete = true;
    girishell::CloudflareR2StorageBackend r2Maint(delCfg);
    EXPECT_FALSE(r2Maint.deleteObject(key, false).ok);
    EXPECT_TRUE(r2Maint.deleteObject(key, true).ok);
    EXPECT_FALSE(r2.objectExists(key));

    // Secret redaction
    const std::string scrubbed = girishell::R2UpdateSupport::redactSecrets(
        "err MOCK_PUB_KEY_ID MOCK_SECRET_SENTINEL_99887766 Signature=deadbeef1234, end",
        "MOCK_PUB_KEY_ID", "MOCK_SECRET_SENTINEL_99887766");
    EXPECT_EQ(scrubbed.find("MOCK_PUB_KEY_ID"), std::string::npos);
    EXPECT_EQ(scrubbed.find("MOCK_SECRET_SENTINEL_99887766"), std::string::npos);
    EXPECT_EQ(scrubbed.find("deadbeef1234"), std::string::npos);

    // Invalid credentials return 403 and do NOT leak secret
    auto badCredCfg = makeMockCfg(srv, usage, girishell::R2CredentialRole::ReadOnlyClient);
    girishell::CloudflareR2StorageBackend badAuth(badCredCfg);
    auto authFail = badAuth.fetchText(key);
    EXPECT_FALSE(authFail.ok);
    EXPECT_EQ(authFail.httpStatus, 403);
    EXPECT_EQ(authFail.error.find("MOCK_SECRET_SENTINEL_99887766"), std::string::npos);

    fs::remove_all(tmp);
}

TEST(R2MockBackendTest, RetryRateLimitTimeoutAndRangeResume) {
    MockR2Server srv;
    fs::path tmp = makeTmp("retry");
    fs::path usage = tmp / "usage.json";
    seedValidUsage(usage);

    const std::string fullBody = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
    const std::string key = "giri-os/v1/stable/amd64/pool/resume.deb";
    srv.objects["/giri-test-bucket/" + key] = {fullBody, "application/vnd.debian.binary-package", "et-res", ""};

    girishell::CloudflareR2StorageBackend r2(makeMockCfg(srv, usage));

    // 429 rate-limit + 503 transient failure retried -> succeeds on 3rd attempt
    srv.force429Remaining = 1;
    srv.force503Remaining = 1;
    auto txt = r2.fetchText(key);
    EXPECT_TRUE(txt.ok) << txt.error;
    EXPECT_EQ(txt.attempts, 3);
    EXPECT_EQ(txt.body, fullBody);

    // Exhaust retry limit (3 x 503 > maxRetries=2 => 3 attempts, fails cleanly)
    srv.force503Remaining = 5;
    auto exhausted = r2.fetchText(key);
    EXPECT_FALSE(exhausted.ok);
    EXPECT_EQ(exhausted.attempts, 3);
    EXPECT_EQ(exhausted.httpStatus, 503);
    srv.force503Remaining = 0;

    // Range-based resume (206 Partial Content) from pre-existing .part file
    fs::path dest = tmp / "dl" / "resume.deb";
    writeBin(dest.string() + ".part", fullBody.substr(0, 12));
    auto res206 = r2.fetchFileResumable(key, dest.string());
    ASSERT_TRUE(res206.ok) << res206.error;
    EXPECT_TRUE(res206.resumed);
    EXPECT_EQ(res206.httpStatus, 206);
    EXPECT_EQ(readBin(dest), fullBody);
    EXPECT_FALSE(fs::exists(dest.string() + ".part"));

    // Server ignores Range (returns 200) -> client restarts cleanly from byte 0
    fs::path dest2 = tmp / "dl" / "restart.deb";
    writeBin(dest2.string() + ".part", "STALE-PART");
    srv.forceIgnoreRangeOnce = true;
    auto resRestart = r2.fetchFileResumable(key, dest2.string());
    ASSERT_TRUE(resRestart.ok) << resRestart.error;
    EXPECT_EQ(readBin(dest2), fullBody);

    // Truncated body (Content-Length mismatch) recovered on retry
    fs::path dest3 = tmp / "dl" / "trunc.deb";
    srv.forceTruncateBodyOnce = true;
    auto resTrunc = r2.fetchFileResumable(key, dest3.string());
    ASSERT_TRUE(resTrunc.ok) << resTrunc.error;
    EXPECT_EQ(readBin(dest3), fullBody);

    // Timeout handling (mock sleeps longer than requestTimeoutSec=1)
    auto fastTimeoutCfg = makeMockCfg(srv, usage);
    fastTimeoutCfg.retry.requestTimeoutSec = 1;
    fastTimeoutCfg.retry.maxRetries = 0;
    girishell::CloudflareR2StorageBackend r2Slow(fastTimeoutCfg);
    srv.sleepMsOnGet = 2200;
    auto toRes = r2Slow.fetchText(key);
    srv.sleepMsOnGet = 0;
    EXPECT_FALSE(toRes.ok);

    fs::remove_all(tmp);
}

TEST(R2MockBackendTest, InterruptedMultipartUploadAndUsageFailSafe) {
    MockR2Server srv;
    fs::path tmp = makeTmp("mp");
    fs::path usage = tmp / "usage.json";
    fs::path missingUsage = tmp / "does-not-exist-usage.json";

    const std::string data = "PART_ONE_DATA_AAAABBBB" "PART_TWO_DATA_CCCCDDDD" "PART_THREE_EEEE";
    const std::string sha = girishell::R2UpdateSupport::sha256Hex(data);
    fs::path srcFile = tmp / "big.deb";
    writeBin(srcFile, data);
    fs::path resumeState = tmp / "big.upload.json";
    const std::string key = "giri-os/v1/stable/amd64/pool/big.deb";

    // Missing/unknown usage state MUST fail safely (usageBlocked=true)!
    auto noUsageCfg = makeMockCfg(srv, missingUsage);
    girishell::CloudflareR2StorageBackend r2NoUsage(noUsageCfg);
    auto blocked = r2NoUsage.putObject(key, srcFile.string(), sha);
    EXPECT_FALSE(blocked.ok);
    EXPECT_TRUE(blocked.usageBlocked);
    EXPECT_EQ(blocked.errorCode, "FREE_TIER_GUARD_BLOCKED");

    // Seed usage above ceiling -> upload blocked!
    seedValidUsage(usage, girishell::R2FreeTierCeilings::kMaxStorageBytes, 0, 0);
    girishell::CloudflareR2StorageBackend r2Full(makeMockCfg(srv, usage));
    auto fullRes = r2Full.putObject(key, srcFile.string(), sha);
    EXPECT_FALSE(fullRes.ok);
    EXPECT_TRUE(fullRes.usageBlocked);

    // Valid usage headroom -> simulate part 2 failure, verify resume state persisted, then resume cleanly!
    seedValidUsage(usage, 0, 0, 0);
    auto mpCfg = makeMockCfg(srv, usage);
    mpCfg.retry.maxRetries = 0;  // Fail immediately on dropped part 2
    girishell::CloudflareR2StorageBackend r2Mp(mpCfg);

    srv.failUploadPartOnce = 2;
    auto firstTry = r2Mp.putObjectMultipartResumable(key, srcFile.string(), sha, 22, resumeState.string());
    EXPECT_FALSE(firstTry.ok);
    EXPECT_TRUE(fs::exists(resumeState));
    const std::string savedUid = firstTry.uploadId;
    ASSERT_FALSE(savedUid.empty());

    // Resume from saved state -> skips already-uploaded part 1, completes upload, removes resume state!
    auto secondTry = r2Mp.putObjectMultipartResumable(key, srcFile.string(), sha, 22, resumeState.string());
    ASSERT_TRUE(secondTry.ok) << secondTry.error;
    EXPECT_EQ(secondTry.uploadId, savedUid);
    EXPECT_FALSE(fs::exists(resumeState));

    auto dl = r2Mp.fetchText(key);
    ASSERT_TRUE(dl.ok);
    EXPECT_EQ(dl.body, data);

    fs::remove_all(tmp);
}

TEST(R2MockBackendTest, ApprovalGateMissingArtifactsCorruptManifestAndBackendSwap) {
    fs::path tmp = makeTmp("pub");
    fs::path pubDir = tmp / "release";
    fs::create_directories(pubDir / "pool");
    writeBin(pubDir / "manifest.json", "{corrupt json");
    writeBin(pubDir / "manifest.json.asc", "bad-sig");
    fs::path fakeKeyring = tmp / "pubring.gpg";
    writeBin(fakeKeyring, "not-a-real-keyring");

    girishell::LocalDirectoryRepoBackend local(tmp.string());
    girishell::R2UsageSnapshot validUsage{"2026-12", 0, 0, 0, true};

    // Unapproved publish MUST be refused
    auto unapproved = girishell::R2UpdateSupport::publishApprovedRelease(
        local, pubDir.string(), fakeKeyring.string(), validUsage, false, true);
    EXPECT_FALSE(unapproved.ok);
    EXPECT_EQ(unapproved.errorCode, "APPROVAL_REQUIRED");

    // Corrupt manifest / invalid GPG signature rejected before upload
    auto badPlan = girishell::R2UpdateSupport::validateAndPlanReleasePublish(
        pubDir.string(), fakeKeyring.string(), validUsage, true);
    EXPECT_FALSE(badPlan.ok);

    // Drop-in backend swap through IUpdateStorageBackend&
    MockR2Server srv;
    const std::string pkgBody = "swap-test-package";
    const std::string pkgSha = girishell::R2UpdateSupport::sha256Hex(pkgBody);
    const std::string relPath = "pool/swap_0.1_amd64.deb";
    const std::string fullKey = "giri-os/v1/stable/amd64/" + relPath;
    srv.objects["/giri-test-bucket/" + fullKey] = {pkgBody, "application/vnd.debian.binary-package", "et-swap", pkgSha};
    writeBin(tmp / "mirror" / fullKey, pkgBody);

    girishell::SignedReleaseManifest m;
    m.channel = "stable";
    m.arch = "amd64";
    m.packages.push_back({"swap", "0.1", "amd64", relPath, pkgSha, pkgBody.size()});

    fs::path usage = tmp / "usage.json";
    seedValidUsage(usage);
    girishell::LocalDirectoryRepoBackend bLocal((tmp / "mirror").string());
    girishell::HttpSignedRepoBackend bHttp(srv.baseUrl() + "/giri-test-bucket", true);
    girishell::CloudflareR2StorageBackend bR2(makeMockCfg(srv, usage, girishell::R2CredentialRole::ReadOnlyClient));

    for (girishell::IUpdateStorageBackend* b : std::vector<girishell::IUpdateStorageBackend*>{&bLocal, &bHttp, &bR2}) {
        std::string outPath, err;
        EXPECT_TRUE(girishell::R2UpdateSupport::fetchAndVerifyPackage(
            *b, m, m.packages[0], (tmp / b->backendId()).string(), outPath, err))
            << "Backend failed: " << b->backendId() << " err=" << err;
        EXPECT_EQ(readBin(outPath), pkgBody);
    }

    fs::remove_all(tmp);
}

}  // namespace
