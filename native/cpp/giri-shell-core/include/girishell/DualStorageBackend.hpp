#pragma once

#include "girishell/R2UpdateBackend.hpp"
#include "girishell/ReleaseSecurity.hpp"

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace girishell {

// Official GitHub Releases individual asset limit (docs.github.com, verified 2026-12-30):
//   "Each file included in a release must be under 2 GiB."
// Up to 1,000 assets per release; no documented hard cap on total cumulative release size
// or bandwidth (subject to GitHub Acceptable Use & API rate limits).
struct GitHubReleasesLimits {
    static constexpr std::uint64_t kMaxAssetBytes = 2ULL * 1024ULL * 1024ULL * 1024ULL;  // 2 GiB (strictly <)
    static constexpr std::size_t kMaxAssetsPerRelease = 1000;
};

// Official Backblaze B2 Cloud Storage pay-as-you-go / free-tier reference (backblaze.com,
// verified 2026-12-30):
//   - First 10 GB storage free; no credit card required for free tier.
//   - Beyond 10 GB: $6.95/TB/month (~$0.00695/GB/month, billed hourly by byte-hour).
//   - Egress: free up to 3x average monthly stored data; $0.01/GB overage (free to
//     Bandwidth Alliance partner CDNs such as Cloudflare/Fastly/bunny.net/Vultr).
//   - Standard API Class A/B/C calls mostly free.
//   - Data region is PERMANENT/IMMUTABLE after account/bucket creation.
// Conservative default client/publisher ceilings halt uploads before exceeding free tier.
struct BackblazeB2Ceilings {
    static constexpr std::uint64_t kMaxFreeStorageBytes = 8ULL * 1024ULL * 1024ULL * 1024ULL;  // 8 GiB (< 10 GB)
    static constexpr double kMaxEgressMultiplier = 2.5;                                        // < 3x free egress
};

// Dual private release-distribution priority (owner-approved 2026-12-30):
//   PRIMARY:   Backblaze B2 private bucket (`giri-os-releases`, `us-west-004`, SSE-B2, Object Lock OFF).
//   SECONDARY: Separate private GitHub repository (`abhinavgiri45/giri-os-private-releases`)
//              for emergency fallback only. Never use public `abhinavgiri45/giri-os` Releases
//              for private beta distribution.
enum class UpdateStorageBackendKind {
    BackblazeB2 = 0,      // PRIMARY default backend
    GitHubReleases,       // SECONDARY emergency fallback (separate private repo, < 2 GiB/asset)
    Invalid               // Unrecognized GIRI_UPDATE_STORAGE_BACKEND value (fail closed)
};

enum class DualPublishMode {
    Both = 0,             // Default: B2 FIRST, then private GitHub secondary
    PrimaryOnly,          // Backblaze B2 only
    SecondaryOnly         // Emergency private GitHub fallback only
};

struct DestinationPublishStatus {
    std::string backendId;
    bool attempted = false;
    bool ok = false;
    bool verifiedSize = false;
    bool verifiedSha256 = false;
    int httpStatus = 0;
    std::string errorCode;
    std::string error;
    std::string locationRef;  // Non-secret logical prefix/tag only (never signed URL query!)
};

struct DualPublishReport {
    DualPublishMode mode = DualPublishMode::Both;
    DestinationPublishStatus primaryB2;
    DestinationPublishStatus secondaryGitHub;
    bool allRequestedSucceeded = false;
    bool partialSuccess = false;  // True if one succeeded and the other failed (NOT a complete dual release!)
};

struct DestinationHealth {
    std::string backendId;
    bool configured = false;
    bool reachable = false;
    int httpStatus = 0;
    std::string errorCode;
    std::string error;
};

struct DualHealthReport {
    DestinationHealth primaryB2;
    DestinationHealth secondaryGitHub;
};

struct GitHubReleaseAsset {
    std::string name;
    std::uint64_t sizeBytes = 0;
    std::string downloadUrl;
    std::string contentType;
};

struct GitHubReleaseInfo {
    std::string tagName;
    std::string name;
    std::string body;         // release notes markdown
    std::string channel;      // "stable" | "beta" | "preview"
    bool draft = false;
    bool prerelease = false;
    std::string publishedAtUtc;
    std::vector<GitHubReleaseAsset> assets;
};

struct GitHubReleasesConfig {
    R2ConfigMode mode = R2ConfigMode::Production;
    std::string owner;               // e.g. "abhinavgiri45"
    std::string repo;                // e.g. "giri-os"
    std::string apiBaseUrl{"https://api.github.com"};
    std::string readOnlyToken;       // Optional; never written to logs/argv
    RetryPolicy retry;
    bool allowLoopbackHttp = false;  // ONLY true when mode == TestLoopback
};

// Primary default backend: GitHub Releases.
// Fully functional with zero Backblaze B2 configuration or billing.
// Enforces < 2 GiB individual asset limit, strict HTTPS allowlist (no untrusted redirects),
// retry/backoff, resumable .part downloads, and clear HTTP error messages.
class GitHubReleasesStorageBackend final : public IUpdateStorageBackend {
public:
    explicit GitHubReleasesStorageBackend(GitHubReleasesConfig config);
    ~GitHubReleasesStorageBackend() override;

    GitHubReleasesStorageBackend(const GitHubReleasesStorageBackend&) = delete;
    GitHubReleasesStorageBackend& operator=(const GitHubReleasesStorageBackend&) = delete;

    std::string backendId() const override { return "github-releases"; }
    bool isConfigured() const noexcept override { return m_configured; }
    bool requiresWriteCredentials() const noexcept override { return false; }
    const std::string& configurationError() const noexcept { return m_configError; }

    // Fetch and parse releases list for the configured repository.
    bool fetchReleases(std::vector<GitHubReleaseInfo>& outReleases,
                       int& outHttpStatus,
                       std::string& outError);

    // Resolve latest non-draft release matching channel ("stable" | "beta" | "preview").
    bool resolveLatestForChannel(const std::string& channel,
                                 GitHubReleaseInfo& outRelease,
                                 int& outHttpStatus,
                                 std::string& outError);

    // Retrieve release notes body for a channel.
    bool fetchReleaseNotes(const std::string& channel,
                           std::string& outNotes,
                           std::string& outError);

    // Validate asset size against official GitHub < 2 GiB limit.
    static bool isAssetSizeAllowed(std::uint64_t sizeBytes) noexcept {
        return sizeBytes > 0 && sizeBytes < GitHubReleasesLimits::kMaxAssetBytes;
    }

    // Strict allowlist for GitHub API & release-asset download URLs.
    static bool isAllowedGitHubUrl(const std::string& url, bool allowLoopbackHttp);

    // Pure JSON parser for GitHub Releases API array (unit-testable offline).
    static bool parseReleasesJsonArray(const std::string& json,
                                       std::vector<GitHubReleaseInfo>& outReleases,
                                       std::string& outError);

    // Select release matching canonical channel ("stable" | "beta" | "preview").
    static std::string classifyReleaseChannel(const std::string& tagName, bool prerelease);

    // IUpdateStorageBackend interface: objectKey format "<channel>/<assetName>"
    // or "<tag>/<assetName>".
    FetchResult fetchText(const std::string& objectKey) override;
    FetchResult fetchFileResumable(const std::string& objectKey, const std::string& destPath) override;
    bool objectExists(const std::string& objectKey) override;
    ObjectMetadata headObject(const std::string& objectKey) override;
    ListObjectsResult listObjects(const std::string& prefix) override;

private:
    GitHubReleasesConfig m_cfg;
    bool m_configured = false;
    std::string m_configError;
    std::vector<GitHubReleaseInfo> m_cachedReleases;
    bool m_hasCache = false;

    bool findAssetUrl(const std::string& objectKey,
                      GitHubReleaseAsset& outAsset,
                      int& outHttpStatus,
                      std::string& outError);
    std::string redact(const std::string& s) const;
};

// Dedicated GitHub App authentication helpers for the secondary private fallback repo.
// SECURITY: The GitHub App PEM private key and installation tokens are PUBLISHER-ONLY
// (GitHub Actions secret `GIRI_GITHUB_FALLBACK_PRIVATE_KEY` -> short-lived installation token).
// Client OS updaters and ISOs must NEVER receive the App private key or installation tokens.
class GitHubAppAuth {
public:
    static constexpr const char* kAppName = "Giri OS Private Release Publisher";
    static constexpr const char* kPublicSourceRepo = "abhinavgiri45/giri-os";
    static constexpr const char* kDefaultFallbackRepo = "abhinavgiri45/giri-os-private-releases";
    static constexpr std::int64_t kMaxJwtLifetimeSec = 600;  // GitHub App maximum: 10 minutes
    static constexpr std::int64_t kClockSkewBackdateSec = 60;

    // Validate `owner/repo` syntax and refuse the public source repo as a private fallback target.
    static bool validatePrivateFallbackRepo(const std::string& repo, std::string& outError);

    // Validate GitHub App publisher configuration (numeric IDs, separate fallback repo, PEM header).
    // Never includes PEM content in outError.
    static bool validateAppConfig(const std::string& appId,
                                  const std::string& installationId,
                                  const std::string& repository,
                                  const std::string& pemPrivateKey,
                                  std::string& outError);

    // Build deterministic RS256 JWT payload JSON (enforces iat <= exp and exp - iat <= 600).
    static bool buildJwtPayloadJson(const std::string& appId,
                                    std::int64_t issuedAtEpochSec,
                                    std::int64_t expiresAtEpochSec,
                                    std::string& outJson,
                                    std::string& outError);

    // Fail-closed expiry check for installation access token `expires_at` UTC timestamp.
    static bool isInstallationTokenExpired(const std::string& expiresAtUtc,
                                           const std::string& nowUtc,
                                           std::string& outReason);

    // Redact an installation token or PEM block from operator-visible text/logs.
    static std::string redactToken(std::string text, const std::string& token);
};

struct BackblazeB2Config {
    R2ConfigMode mode = R2ConfigMode::Production;
    R2CredentialRole role = R2CredentialRole::ReadOnlyClient;
    std::string bucketName;         // GIRI_B2_BUCKET (no invented default!)
    std::string region;             // GIRI_B2_REGION (permanent per bucket; e.g. us-west-004)
    std::string endpoint;           // GIRI_B2_ENDPOINT (e.g. https://s3.<region>.backblazeb2.com)
    std::string keyId;              // GIRI_B2_KEY_ID (bucket-restricted app key ONLY)
    std::string applicationKey;     // GIRI_B2_APPLICATION_KEY (never in repo/client/logs)
    std::string usageStatePath;
    std::uint64_t safetyStorageBytes = BackblazeB2Ceilings::kMaxFreeStorageBytes;
    std::uint64_t monthlyEgressBytes = 0;  // tracked client-side for fail-safe guard
    std::uint64_t avgStoredBytes = 0;
    RetryPolicy retry;
    bool allowLoopbackHttp = false;       // ONLY true when mode == TestLoopback
    bool allowOverwriteExisting = false;  // immutable release paths by default
    bool allowMaintenanceDelete = false;  // explicit opt-in required
    bool allowUnverifiedEmptyUsage = false;
    bool enableSseB2 = true;              // Request SSE-B2 (AES256) on production uploads
};

struct B2EnvVars {
    std::string backendSelector;  // GIRI_UPDATE_STORAGE_BACKEND
    std::string bucketName;       // GIRI_B2_BUCKET
    std::string region;           // GIRI_B2_REGION
    std::string endpoint;         // GIRI_B2_ENDPOINT
    std::string keyId;            // GIRI_B2_KEY_ID
    std::string applicationKey;   // GIRI_B2_APPLICATION_KEY
    bool configured = false;
};

struct GitHubFallbackEnvVars {
    std::string appId;            // GIRI_GITHUB_FALLBACK_APP_ID (Repository Variable)
    std::string installationId;   // GIRI_GITHUB_FALLBACK_INSTALLATION_ID (Repository Variable)
    std::string repository;       // GIRI_GITHUB_FALLBACK_REPOSITORY (Repository Variable)
    std::string privateKeyPem;    // GIRI_GITHUB_FALLBACK_PRIVATE_KEY (Repository Secret — publisher only!)
    bool configured = false;
};

// PRIMARY Backblaze B2 S3-compatible backend (bucket: giri-os-releases, us-west-004, SSE-B2).
// Reuses R2UpdateSupport SigV4, SHA-256, safe-key, and secret-redaction helpers.
// Publisher keys must NEVER be embedded in ISOs, installed systems, or client updaters.
class BackblazeB2StorageBackend final : public IUpdateStorageBackend {
public:
    explicit BackblazeB2StorageBackend(BackblazeB2Config config);
    ~BackblazeB2StorageBackend() override;

    BackblazeB2StorageBackend(const BackblazeB2StorageBackend&) = delete;
    BackblazeB2StorageBackend& operator=(const BackblazeB2StorageBackend&) = delete;

    std::string backendId() const override { return "backblaze-b2"; }
    bool isConfigured() const noexcept override { return m_configured; }
    bool requiresWriteCredentials() const noexcept override { return m_cfg.role == R2CredentialRole::Publisher; }
    const std::string& configurationError() const noexcept { return m_configError; }
    const std::string& endpointUrl() const noexcept { return m_endpoint; }

    // Validate that endpoint matches Backblaze S3 convention https://s3.<region>.backblazeb2.com
    // (or loopback http in TestLoopback mode).
    static bool validateEndpointForRegion(const std::string& endpoint,
                                          const std::string& region,
                                          bool allowLoopbackHttp,
                                          std::string& outError);

    // Check conservative no-surprise-cost storage + 3x egress ceilings.
    static bool checkB2CostGuard(std::uint64_t currentStoredBytes,
                                 std::uint64_t addStoredBytes,
                                 std::uint64_t monthlyEgressBytes,
                                 std::uint64_t maxFreeStorageBytes,
                                 std::string& outReason);

    // Safely abort an incomplete multipart upload to avoid orphaned billable storage.
    StorageOpResult abortMultipartUpload(const std::string& objectKey,
                                         const std::string& uploadId,
                                         const std::string& resumeStatePath = {});

    // Post-upload HEAD verification: confirms object exists, exact byte size matches,
    // and x-amz-meta-sha256 matches when returned by the endpoint.
    bool verifyUploadedObject(const std::string& objectKey,
                              std::uint64_t expectedSizeBytes,
                              const std::string& expectedSha256Hex,
                              std::string& outError);

    // Strip query string from URLs (never log presigned B2 signatures/credentials).
    static std::string stripUrlQueryForLog(const std::string& url);

    // IUpdateStorageBackend interface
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
    BackblazeB2Config m_cfg;
    std::string m_endpoint;
    std::string m_hostHeader;
    std::string m_configError;
    bool m_configured = false;

    std::string buildCanonicalPath(const std::string& objectKey) const;
    std::string buildObjectUrl(const std::string& objectKey, const std::string& canonicalQuery = {}) const;
    std::string redact(const std::string& s) const;
    std::map<std::string, std::string> signRequest(const std::string& method,
                                                   const std::string& canonicalUri,
                                                   const std::string& canonicalQuery,
                                                   const std::string& payloadSha256Hex,
                                                   const std::map<std::string, std::string>& extraHeaders) const;
};

struct ArtifactFetchDecision {
    bool ok = false;
    std::string selectedBackendId;
    std::string errorCode;
    std::string error;
    std::string localPath;
    std::string verifiedFingerprint40;
    bool usedFallback = false;
};

// Explicit, safe backend-selection and fallback policy.
// - PRIMARY backend (default): Backblaze B2 ("backblaze-b2").
// - SECONDARY emergency fallback: Separate private GitHub repository ("github").
// - Oversized artifacts (>= 2 GiB): B2 ONLY when configured; otherwise explicit refusal.
// - Never silently redirects to an untrusted mirror or public source repo.
// - ALWAYS enforces signed metadata + SHA-256 verification regardless of backend.
class UpdateStorageSelector {
public:
    static constexpr const char* kEnvBackendSelector = "GIRI_UPDATE_STORAGE_BACKEND";
    // Canonical Backblaze B2 Variables & Secrets (exact owner contract — no aliases!)
    static constexpr const char* kEnvB2Bucket = "GIRI_B2_BUCKET";
    static constexpr const char* kEnvB2Region = "GIRI_B2_REGION";
    static constexpr const char* kEnvB2Endpoint = "GIRI_B2_ENDPOINT";
    static constexpr const char* kEnvB2KeyId = "GIRI_B2_KEY_ID";
    static constexpr const char* kEnvB2AppKey = "GIRI_B2_APPLICATION_KEY";
    // Canonical Private GitHub Fallback Variables & Secret (exact owner contract — no aliases!)
    static constexpr const char* kEnvGhFallbackAppId = "GIRI_GITHUB_FALLBACK_APP_ID";
    static constexpr const char* kEnvGhFallbackInstallationId = "GIRI_GITHUB_FALLBACK_INSTALLATION_ID";
    static constexpr const char* kEnvGhFallbackRepo = "GIRI_GITHUB_FALLBACK_REPOSITORY";
    static constexpr const char* kEnvGhFallbackPrivateKey = "GIRI_GITHUB_FALLBACK_PRIVATE_KEY";

    // Parse GIRI_UPDATE_STORAGE_BACKEND ("", "backblaze-b2", "b2" -> BackblazeB2 [PRIMARY];
    // "github", "github-releases" -> GitHubReleases [SECONDARY]; else Invalid).
    static UpdateStorageBackendKind parseBackendKind(const std::string& raw);
    static const char* backendKindName(UpdateStorageBackendKind kind) noexcept;
    static DualPublishMode parsePublishMode(const std::string& raw, bool& outValid);

    // Read canonical env vars from explicit map (unit-testable offline).
    static B2EnvVars loadConfigFromMap(const std::map<std::string, std::string>& envMap);
    static GitHubFallbackEnvVars loadFallbackConfigFromMap(const std::map<std::string, std::string>& envMap);

    // Independent health checks for primary B2 and secondary private GitHub.
    // A failure in one backend never corrupts or masks the other's status.
    static DualHealthReport checkDualHealth(IUpdateStorageBackend* b2Backend,
                                            IUpdateStorageBackend* githubBackend,
                                            const std::string& probeKey);

    // Compute aggregate dual-publish status without ever reporting partial success as complete.
    static void finalizeDualPublishReport(DualPublishReport& report);

    // Choose backend safely for a specific artifact size.
    static IUpdateStorageBackend* selectBackendForArtifact(
        UpdateStorageBackendKind configuredKind,
        std::uint64_t expectedArtifactBytes,
        IUpdateStorageBackend* githubBackend,
        IUpdateStorageBackend* b2Backend,
        std::string& outErrorCode,
        std::string& outError);

    // Fetch, verify exact size + SHA-256, and enforce B2-primary -> private GitHub fallback.
    // Never silently falls back to an untrusted mirror, and never bypasses signature/hash checks.
    static ArtifactFetchDecision fetchVerifiedArtifact(
        UpdateStorageBackendKind configuredKind,
        const ReleaseVerifyResult& verifiedRelease,
        const ReleaseArtifactEntry& artifact,
        const std::string& objectKey,
        const std::string& destDir,
        IUpdateStorageBackend* githubBackend,
        IUpdateStorageBackend* b2Backend);
};

}  // namespace girishell
