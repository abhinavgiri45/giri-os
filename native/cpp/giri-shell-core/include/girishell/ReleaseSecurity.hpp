#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace girishell {

enum class ReleaseVerifyError {
    Ok = 0,
    MissingOrSymlink,
    InvalidSignature,
    UntrustedKeyFingerprint,
    MalformedMetadata,
    ExpiredMetadata,
    ChannelMismatch,
    ArchMismatch,
    DowngradeRejected,
    HashMismatch,
    SizeMismatch,
    UnsafePath
};

struct ReleaseArtifactEntry {
    std::string name;
    std::string version;
    std::string arch;           // e.g. "amd64"
    std::string kind;           // "deb" | "iso" | "notes" | "sbom" | "metadata"
    std::string relativePath;   // safe relative path or asset filename
    std::string sha256Hex;      // 64 lowercase hex
    std::uint64_t sizeBytes = 0;
};

struct ReleaseMetadata {
    int schemaVersion = 1;
    std::string product;               // e.g. "giri-os"
    std::string channel;               // "stable" | "beta" | "preview"
    std::string arch;                  // "amd64"
    std::string version;               // e.g. "0.1.0-beta.1"
    std::uint64_t releaseSerial = 0;   // strictly monotonic anti-downgrade counter
    std::string issuedAtUtc;           // ISO-8601 UTC: YYYY-MM-DDTHH:MM:SSZ
    std::string expiresAtUtc;          // ISO-8601 UTC: YYYY-MM-DDTHH:MM:SSZ (mandatory!)
    std::string signerFingerprint40;   // full 40-hex uppercase OpenPGP fingerprint
    std::string releaseNotesPath;      // optional safe relative path
    std::vector<ReleaseArtifactEntry> artifacts;
};

struct ReleaseVerifyPolicy {
    std::string expectedChannel;                // "stable" | "beta" | "preview"
    std::string expectedArch{"amd64"};
    std::vector<std::string> trustedFingerprints40;  // pinned 40-hex uppercase OpenPGP fingerprints
    std::uint64_t minAcceptedSerial = 0;        // anti-downgrade floor (0 = accept >= 1)
    std::string nowUtc;                         // ISO-8601 UTC; empty => current wall clock
    bool allowExpiredForTesting = false;        // MUST stay false in production
};

struct ReleaseVerifyResult {
    bool ok = false;
    ReleaseVerifyError code = ReleaseVerifyError::MalformedMetadata;
    std::string verifiedFingerprint40;
    std::string message;
    ReleaseMetadata metadata;
};

// Pure C++20 release-signing metadata & verification policy engine.
// Production private signing keys NEVER exist in source, CI, VMs, or clients.
// Clients perform verification-only checks against pinned public keyrings.
class ReleaseSecurity {
public:
    static const char* errorName(ReleaseVerifyError code) noexcept;

    // Normalize legacy channel alias ("nightly" -> "preview") and validate strict allowlist.
    static bool normalizeChannel(const std::string& raw, std::string& outCanonical);

    // Strictly validate a full 40-hex OpenPGP v4 fingerprint (rejects 32-bit/64-bit short IDs).
    static bool isValidFingerprint40(const std::string& raw, std::string& outUpper40);

    // Strict ISO-8601 UTC timestamp parser: YYYY-MM-DDTHH:MM:SSZ -> epoch seconds.
    static bool parseUtcIso8601(const std::string& raw, std::int64_t& outEpochSec);

    // Fail-closed metadata expiry check. Malformed timestamps count as expired/invalid.
    static bool isMetadataExpired(const std::string& expiresAtUtc,
                                  const std::string& nowUtc,
                                  std::string& outReason);

    // Anti-downgrade check enforcing strictly non-decreasing release serial & channel/arch match.
    static ReleaseVerifyError checkChannelArchAndDowngrade(const ReleaseMetadata& meta,
                                                           const ReleaseVerifyPolicy& policy,
                                                           std::string& outMessage);

    // Parse release metadata JSON (schema_version=1).
    static bool parseReleaseMetadataJson(const std::string& json,
                                         ReleaseMetadata& outMeta,
                                         std::string& outError);

    // Parse gpgv --status-fd output for VALIDSIG <40-hex-fpr> (uses primary or subkey fingerprint).
    static bool extractValidSigFingerprintFromGpgStatus(const std::string& statusOutput,
                                                        std::string& outSigningFpr40,
                                                        std::string& outPrimaryFpr40);

    // Run `gpgv --status-fd 1 --keyring <keyring> <sig> <data>` and verify the signer matches
    // policy.trustedFingerprints40 (rejects untrusted keys even if present in keyring).
    static ReleaseVerifyError verifyDetachedSignatureWithPinnedKey(
        const std::string& dataPath,
        const std::string& ascSigPath,
        const std::string& keyringPath,
        const std::vector<std::string>& trustedFingerprints40,
        std::string& outVerifiedFpr40,
        std::string& outMessage);

    // Verify a single artifact's path safety, non-symlink status, exact byte size, and SHA-256.
    static ReleaseVerifyError verifyArtifactFile(const std::string& filePath,
                                                 const ReleaseArtifactEntry& entry,
                                                 std::string& outMessage);

    // Full end-to-end verification of a signed release metadata bundle (signature, pinned key,
    // parse, channel/arch separation, expiry, anti-downgrade).
    static ReleaseVerifyResult verifySignedReleaseMetadata(
        const std::string& metadataPath,
        const std::string& ascSigPath,
        const std::string& keyringPath,
        const ReleaseVerifyPolicy& policy);

    // Write SHA256SUMS-style verification line and check local release-bundle artifacts.
    static ReleaseVerifyResult verifySignedReleaseBundle(
        const std::string& releaseDir,
        const std::string& keyringPath,
        const ReleaseVerifyPolicy& policy);
};

}  // namespace girishell
