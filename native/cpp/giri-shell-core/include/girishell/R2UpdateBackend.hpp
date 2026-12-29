#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace girishell {

// Cloudflare R2 Standard free-tier conservative ceilings (hard stop before billing).
// Official Cloudflare R2 Standard free allowance (verified 2026-12-29):
//   - 10 GB-month storage
//   - 1,000,000 Class A operations / month (writes, lists, mutations)
//   - 10,000,000 Class B operations / month (reads, HEAD)
//   - $0.00 internet egress bandwidth
// Note: Cloudflare requires a valid payment method on file even for free tier
// and enforces NO hard spending cap (alerts do not halt billable overages).
// Standard overage storage pricing increases from $0.015 to $0.0185/GB-month
// starting 2027-01-01 (new subscriptions) / 2027-03-15 (existing).
struct R2FreeTierCeilings {
    static constexpr std::uint64_t kMaxStorageBytes = 8ULL * 1024ULL * 1024ULL * 1024ULL;  // 8 GiB (< 10 GB)
    static constexpr std::uint64_t kMaxClassAOps = 800000ULL;                               // 800k (< 1M)
    static constexpr std::uint64_t kMaxClassBOps = 8000000ULL;                              // 8M (< 10M)
};

enum class R2ConfigMode {
    Production = 0,
    TestLoopback
};

enum class R2CredentialRole {
    ReadOnlyClient = 0,
    Publisher
};

struct RetryPolicy {
    int maxRetries = 3;
    int baseBackoffMs = 200;
    int maxBackoffMs = 4000;
    int connectTimeoutSec = 10;
    int requestTimeoutSec = 60;
};

struct R2UsageSnapshot {
    std::string monthKey;  // YYYY-MM
    std::uint64_t storageBytes = 0;
    std::uint64_t classAOps = 0;
    std::uint64_t classBOps = 0;
    bool valid = false;    // false when state file was missing or unreadable (fail-safe!)
};

struct R2EnvConfig {
    std::string accountId;
    std::string bucket;
    std::string region{"auto"};
    std::string accessKeyId;          // Publisher / read-write key (NEVER shipped to OS clients)
    std::string secretAccessKey;      // Publisher / read-write secret (NEVER shipped to OS clients)
    std::string readAccessKeyId;      // Optional separate read-only key
    std::string readSecretAccessKey;  // Optional separate read-only secret
    std::string publicBaseUrl;        // Client-facing HTTPS endpoint (zero write secrets)
    std::string s3EndpointOverride;   // Optional explicit endpoint (e.g. loopback mock in tests)
    std::string usageStatePath;
    std::uint64_t safetyStorageBytes = R2FreeTierCeilings::kMaxStorageBytes;
    std::uint64_t safetyClassAOps = R2FreeTierCeilings::kMaxClassAOps;
    std::uint64_t safetyClassBOps = R2FreeTierCeilings::kMaxClassBOps;
    bool valid = false;
};

struct R2StorageConfig {
    R2ConfigMode mode = R2ConfigMode::Production;
    R2CredentialRole role = R2CredentialRole::ReadOnlyClient;
    std::string accountId;
    std::string bucket;
    std::string region{"auto"};
    std::string s3Endpoint;           // Empty => https://<accountId>.r2.cloudflarestorage.com
    std::string accessKeyId;
    std::string secretAccessKey;
    std::string usageStatePath;
    std::uint64_t safetyStorageBytes = R2FreeTierCeilings::kMaxStorageBytes;
    std::uint64_t safetyClassAOps = R2FreeTierCeilings::kMaxClassAOps;
    std::uint64_t safetyClassBOps = R2FreeTierCeilings::kMaxClassBOps;
    RetryPolicy retry;
    bool allowLoopbackHttp = false;       // Must ONLY be true when mode == TestLoopback
    bool allowOverwriteExisting = false;  // Immutable release paths by default
    bool allowMaintenanceDelete = false;  // Explicit opt-in required for DELETE
    bool allowUnverifiedEmptyUsage = false;  // Fail safe when usage state missing unless explicit
};

struct ManifestPackageEntry {
    std::string name;
    std::string version;
    std::string arch;
    std::string objectPath;  // relative to channel/arch root, e.g. pool/giri-os-native_0.1_amd64.deb
    std::string sha256Hex;
    std::uint64_t sizeBytes = 0;
};

struct SignedReleaseManifest {
    int schemaVersion = 1;
    std::string product;
    std::string channel;  // stable | beta | nightly
    std::string arch;     // amd64
    std::string version;
    std::string releaseDateUtc;
    std::string releaseNotesPath;
    std::vector<ManifestPackageEntry> packages;
};

struct ObjectMetadata {
    bool exists = false;
    int httpStatus = 0;
    bool hasContentLength = false;
    std::uint64_t contentLength = 0;
    std::string etag;            // Transport ETag ONLY — never treat as SHA-256 integrity!
    std::string contentType;
    std::string lastModified;
    std::string sha256Metadata;  // Optional x-amz-meta-sha256 header
    std::string error;
};

struct FetchResult {
    bool ok = false;
    int httpStatus = 0;
    int attempts = 0;
    bool resumed = false;
    bool hasContentLength = false;
    std::uint64_t contentLength = 0;
    std::string etag;            // Transport ETag ONLY — never treat as SHA-256 integrity!
    std::string errorCode;
    std::string error;
    std::string body;
};

struct StorageOpResult {
    bool ok = false;
    int httpStatus = 0;
    int attempts = 0;
    std::uint64_t bytesTransferred = 0;
    bool usageBlocked = false;
    bool alreadyExists = false;
    std::string etag;
    std::string uploadId;
    std::string errorCode;
    std::string error;
};

struct ListObjectsResult {
    bool ok = false;
    int httpStatus = 0;
    bool truncated = false;
    std::vector<std::string> keys;
    std::string error;
};

struct PublishPlanReport {
    bool ok = false;
    bool usageBlocked = false;
    std::uint64_t totalBytes = 0;
    std::uint64_t estimatedClassAOps = 0;
    std::uint64_t estimatedClassBOps = 0;
    std::vector<std::string> uploadOrder;  // Packages/notes FIRST, signed manifest LAST
    std::vector<std::string> errors;
};

// Replaceable storage backend interface. Client Updater code depends ONLY on this
// abstraction, never on Cloudflare R2 SDKs or write credentials.
class IUpdateStorageBackend {
public:
    virtual ~IUpdateStorageBackend() = default;
    virtual std::string backendId() const = 0;
    virtual bool isConfigured() const noexcept = 0;
    virtual bool requiresWriteCredentials() const noexcept = 0;
    virtual FetchResult fetchText(const std::string& objectKey) = 0;
    virtual FetchResult fetchFileResumable(const std::string& objectKey, const std::string& destPath) = 0;
    virtual bool objectExists(const std::string& objectKey) = 0;

    // Extended object-storage operations with safe read-only defaults for drop-in backends.
    virtual ObjectMetadata headObject(const std::string& objectKey) {
        ObjectMetadata m;
        m.exists = objectExists(objectKey);
        m.httpStatus = m.exists ? 200 : 404;
        return m;
    }
    virtual StorageOpResult putObject(const std::string& objectKey,
                                      const std::string& localPath,
                                      const std::string& expectedSha256Hex,
                                      const std::string& contentType = {}) {
        (void)objectKey; (void)localPath; (void)expectedSha256Hex; (void)contentType;
        StorageOpResult r;
        r.httpStatus = 405;
        r.errorCode = "READ_ONLY_BACKEND";
        r.error = "Storage backend does not support authenticated uploads.";
        return r;
    }
    virtual StorageOpResult putObjectMultipartResumable(const std::string& objectKey,
                                                        const std::string& localPath,
                                                        const std::string& expectedSha256Hex,
                                                        std::size_t partSizeBytes,
                                                        const std::string& resumeStatePath,
                                                        const std::string& contentType = {}) {
        (void)objectKey; (void)localPath; (void)expectedSha256Hex;
        (void)partSizeBytes; (void)resumeStatePath; (void)contentType;
        StorageOpResult r;
        r.httpStatus = 405;
        r.errorCode = "READ_ONLY_BACKEND";
        r.error = "Storage backend does not support multipart uploads.";
        return r;
    }
    virtual ListObjectsResult listObjects(const std::string& prefix) {
        (void)prefix;
        ListObjectsResult r;
        r.httpStatus = 405;
        r.error = "Storage backend does not support object listing.";
        return r;
    }
    virtual StorageOpResult deleteObject(const std::string& objectKey, bool explicitMaintenanceAuthorized) {
        (void)objectKey; (void)explicitMaintenanceAuthorized;
        StorageOpResult r;
        r.httpStatus = 405;
        r.errorCode = "READ_ONLY_BACKEND";
        r.error = "Storage backend does not support object deletion.";
        return r;
    }
};

// HTTPS signed-repository client backend (compatible with Cloudflare R2 public bucket/domain
// or any interchangeable HTTP object mirror). Zero write secrets stored.
class HttpSignedRepoBackend final : public IUpdateStorageBackend {
public:
    explicit HttpSignedRepoBackend(const std::string& baseUrl,
                                   bool allowLoopbackHttp = false,
                                   std::string idLabel = "r2-https-signed-repo",
                                   const RetryPolicy& retry = {});

    std::string backendId() const override { return m_idLabel; }
    bool isConfigured() const noexcept override { return !m_baseUrl.empty() && m_urlSafe; }
    bool requiresWriteCredentials() const noexcept override { return false; }

    FetchResult fetchText(const std::string& objectKey) override;
    FetchResult fetchFileResumable(const std::string& objectKey, const std::string& destPath) override;
    bool objectExists(const std::string& objectKey) override;
    ObjectMetadata headObject(const std::string& objectKey) override;

    const std::string& baseUrl() const noexcept { return m_baseUrl; }

private:
    std::string m_baseUrl;
    std::string m_idLabel;
    bool m_allowLoopbackHttp = false;
    bool m_urlSafe = false;
    RetryPolicy m_retry;
    std::string buildUrl(const std::string& objectKey) const;
};

// Authenticated Cloudflare R2 Standard S3-compatible backend (AWS SigV4, region="auto").
// Disabled safely whenever credentials or endpoint configuration are missing or invalid.
// Enforces immutable object paths, conservative free-tier ceilings, zero credential leaks,
// and explicit maintenance authorization for deletes.
class CloudflareR2StorageBackend final : public IUpdateStorageBackend {
public:
    explicit CloudflareR2StorageBackend(R2StorageConfig config);
    ~CloudflareR2StorageBackend() override;

    CloudflareR2StorageBackend(const CloudflareR2StorageBackend&) = delete;
    CloudflareR2StorageBackend& operator=(const CloudflareR2StorageBackend&) = delete;

    std::string backendId() const override { return "cloudflare-r2-s3"; }
    bool isConfigured() const noexcept override { return m_configured; }
    bool requiresWriteCredentials() const noexcept override { return m_cfg.role == R2CredentialRole::Publisher; }
    const std::string& configurationError() const noexcept { return m_configError; }
    const std::string& endpointUrl() const noexcept { return m_endpoint; }

    FetchResult fetchText(const std::string& objectKey) override;
    FetchResult fetchFileResumable(const std::string& objectKey, const std::string& destPath) override;
    bool objectExists(const std::string& objectKey) override;
    ObjectMetadata headObject(const std::string& objectKey) override;
    StorageOpResult putObject(const std::string& objectKey,
                              const std::string& localPath,
                              const std::string& expectedSha256Hex,
                              const std::string& contentType = {}) override;
    StorageOpResult putObjectMultipartResumable(const std::string& objectKey,
                                                const std::string& localPath,
                                                const std::string& expectedSha256Hex,
                                                std::size_t partSizeBytes,
                                                const std::string& resumeStatePath,
                                                const std::string& contentType = {}) override;
    ListObjectsResult listObjects(const std::string& prefix) override;
    StorageOpResult deleteObject(const std::string& objectKey, bool explicitMaintenanceAuthorized) override;

private:
    R2StorageConfig m_cfg;
    std::string m_endpoint;
    std::string m_hostHeader;
    std::string m_configError;
    bool m_configured = false;

    std::string buildCanonicalPath(const std::string& objectKey) const;
    std::string buildObjectUrl(const std::string& objectKey, const std::string& canonicalQuery = {}) const;
    std::string redact(const std::string& text) const;
    bool checkAndReserveUsage(std::uint64_t addBytes,
                              std::uint64_t addClassA,
                              std::uint64_t addClassB,
                              std::string& outReason) const;
    void recordUsageDelta(std::uint64_t addBytes,
                          std::uint64_t addClassA,
                          std::uint64_t addClassB) const;
    std::map<std::string, std::string> signRequest(const std::string& method,
                                                   const std::string& canonicalUri,
                                                   const std::string& canonicalQuery,
                                                   const std::string& payloadSha256Hex,
                                                   const std::map<std::string, std::string>& extraHeaders) const;
};

// Local filesystem mirror backend demonstrating drop-in backend replacement without R2.
class LocalDirectoryRepoBackend final : public IUpdateStorageBackend {
public:
    explicit LocalDirectoryRepoBackend(const std::string& rootDir);

    std::string backendId() const override { return "local-directory-mirror"; }
    bool isConfigured() const noexcept override { return !m_rootDir.empty(); }
    bool requiresWriteCredentials() const noexcept override { return false; }

    FetchResult fetchText(const std::string& objectKey) override;
    FetchResult fetchFileResumable(const std::string& objectKey, const std::string& destPath) override;
    bool objectExists(const std::string& objectKey) override;
    ObjectMetadata headObject(const std::string& objectKey) override;
    ListObjectsResult listObjects(const std::string& prefix) override;

private:
    std::string m_rootDir;
    bool resolveSafePath(const std::string& objectKey, std::string& outFull) const;
};

// Pure C++20 cryptographic/metadata/policy helpers for R2 & replaceable update backends.
class R2UpdateSupport {
public:
    static std::string sha256Hex(const std::string& data);
    static bool sha256FileHex(const std::string& path, std::string& outHex);
    static std::string hmacSha256Hex(const std::string& key, const std::string& msg);
    static std::string hmacSha256Raw(const std::string& key, const std::string& msg);

    static bool isSafeObjectKey(const std::string& key);
    static bool buildVersionedObjectKey(const std::string& channel,
                                        const std::string& arch,
                                        const std::string& relativePath,
                                        std::string& outKey);
    static bool isAllowedEndpointUrl(const std::string& url, bool allowLoopbackHttp);
    static std::string mimeTypeForObjectKey(const std::string& objectKey);
    static std::string redactSecrets(std::string text,
                                     const std::string& accessKeyId,
                                     const std::string& secretAccessKey);

    // Deterministic AWS Signature Version 4 header builder (AWS4-HMAC-SHA256, service="s3").
    static std::map<std::string, std::string> buildSigV4Headers(
        const std::string& method,
        const std::string& hostHeader,
        const std::string& canonicalUri,
        const std::string& canonicalQuery,
        const std::string& region,
        const std::string& accessKeyId,
        const std::string& secretAccessKey,
        const std::string& amzDateIso8601,
        const std::string& payloadSha256Hex,
        const std::map<std::string, std::string>& extraHeaders = {});

    // Strict local .env loader for publisher tooling ONLY.
    // Refuses symlinks and group/world-readable files. Never includes secret values in outError.
    static bool loadPublisherEnvFile(const std::string& envPath, R2EnvConfig& outCfg, std::string& outError);

    // Read-only client config loader (refuses publisher keys if read-only role requested).
    static R2StorageConfig makeStorageConfigFromEnv(const R2EnvConfig& env,
                                                    R2CredentialRole role,
                                                    R2ConfigMode mode = R2ConfigMode::Production);

    // Free-allowance cost-safety guard (atomic 0600 JSON state file).
    static R2UsageSnapshot loadUsage(const std::string& statePath);
    static bool saveUsageAtomic(const std::string& statePath, const R2UsageSnapshot& usage);
    static bool checkPublishAllowed(const R2UsageSnapshot& current,
                                    std::uint64_t addBytes,
                                    std::uint64_t addClassA,
                                    std::uint64_t addClassB,
                                    std::string& outReason,
                                    std::uint64_t maxStorageBytes = R2FreeTierCeilings::kMaxStorageBytes,
                                    std::uint64_t maxClassAOps = R2FreeTierCeilings::kMaxClassAOps,
                                    std::uint64_t maxClassBOps = R2FreeTierCeilings::kMaxClassBOps);

    // Manifest parsing & mandatory GPG detached signature verification.
    static bool parseManifestJson(const std::string& json, SignedReleaseManifest& outManifest, std::string& outError);
    static bool verifyDetachedSignature(const std::string& dataPath,
                                        const std::string& ascSigPath,
                                        const std::string& keyringPath,
                                        std::string& outError);

    // Controlled artifact publishing pipeline (packages first, signed manifest LAST).
    static PublishPlanReport validateAndPlanReleasePublish(const std::string& releaseDir,
                                                           const std::string& keyringPath,
                                                           const R2UsageSnapshot& currentUsage,
                                                           bool requireValidUsageState,
                                                           std::uint64_t maxStorageBytes = R2FreeTierCeilings::kMaxStorageBytes,
                                                           std::uint64_t maxClassAOps = R2FreeTierCeilings::kMaxClassAOps,
                                                           std::uint64_t maxClassBOps = R2FreeTierCeilings::kMaxClassBOps);
    static StorageOpResult publishApprovedRelease(IUpdateStorageBackend& backend,
                                                  const std::string& releaseDir,
                                                  const std::string& keyringPath,
                                                  const R2UsageSnapshot& currentUsage,
                                                  bool explicitOwnerApproved,
                                                  bool requireValidUsageState);

    // End-to-end client verification pipeline:
    // fetch manifest -> fetch .asc -> GPG verify -> fetch pkg (resumable + atomic .part) -> SHA-256 verify.
    static bool fetchAndVerifyManifest(IUpdateStorageBackend& backend,
                                       const std::string& channel,
                                       const std::string& arch,
                                       const std::string& keyringPath,
                                       const std::string& workDir,
                                       SignedReleaseManifest& outManifest,
                                       std::string& outError);

    static bool fetchAndVerifyPackage(IUpdateStorageBackend& backend,
                                      const SignedReleaseManifest& manifest,
                                      const ManifestPackageEntry& entry,
                                      const std::string& destDir,
                                      std::string& outLocalPath,
                                      std::string& outError);
};

}  // namespace girishell
