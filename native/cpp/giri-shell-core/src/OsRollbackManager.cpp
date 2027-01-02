#include "girishell/OsRollbackManager.hpp"
#include "girishell/R2UpdateBackend.hpp"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <ctime>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <sys/stat.h>
#include <unistd.h>

namespace fs = std::filesystem;

namespace girishell {
namespace {

std::string utcNowCompact() {
    std::time_t now = std::time(nullptr);
    struct tm tmbuf {};
    gmtime_r(&now, &tmbuf);
    char buf[32];
    std::strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%SZ", &tmbuf);
    return std::string(buf);
}

bool isSafeSnapshotId(const std::string& id) {
    if (id.empty() || id.size() > 80 || id == "." || id == "..") return false;
    return std::all_of(id.begin(), id.end(), [](unsigned char c) {
        return std::isalnum(c) || c == '-' || c == '_' || c == '.';
    });
}

std::string normalizeRelPath(const std::string& rel) {
    std::string out = rel;
    while (!out.empty() && out.front() == '/') out.erase(out.begin());
    std::replace(out.begin(), out.end(), '\\', '/');
    return out;
}

bool hasTraversalSegment(const std::string& rel) {
    fs::path p(rel);
    for (const auto& part : p) {
        if (part == "..") return true;
    }
    return false;
}

bool isSymlinkNoFollow(const fs::path& p) {
    struct stat st {};
    if (::lstat(p.c_str(), &st) != 0) return false;
    return S_ISLNK(st.st_mode);
}

bool writeAllRetry(int fd, const char* data, std::size_t len) {
    std::size_t written = 0;
    while (written < len) {
        const ssize_t rc = ::write(fd, data + written, len - written);
        if (rc < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        if (rc == 0) return false;
        written += static_cast<std::size_t>(rc);
    }
    return true;
}

bool atomicWrite0600(const fs::path& target, const std::string& content, std::string& outError) {
    if (isSymlinkNoFollow(target)) {
        outError = "Refusing symlink metadata target.";
        return false;
    }
    std::error_code ec;
    if (target.has_parent_path()) {
        if (isSymlinkNoFollow(target.parent_path())) {
            outError = "Refusing symlink parent directory.";
            return false;
        }
        fs::create_directories(target.parent_path(), ec);
        if (ec) {
            outError = "Cannot create metadata directory: " + ec.message();
            return false;
        }
        (void)::chmod(target.parent_path().c_str(), 0700);
    }
    std::string tmpl = target.string() + ".tmp.XXXXXX";
    std::vector<char> buf(tmpl.begin(), tmpl.end());
    buf.push_back('\0');
    const int fd = ::mkstemp(buf.data());
    if (fd < 0) {
        outError = "mkstemp failed.";
        return false;
    }
    const bool okMode = (::fchmod(fd, 0600) == 0);
    const bool okWrite = okMode && writeAllRetry(fd, content.data(), content.size());
    const bool okSync = okWrite && (::fsync(fd) == 0);
    const bool okClose = (::close(fd) == 0);
    if (!okSync || !okClose) {
        ::unlink(buf.data());
        outError = "Failed writing metadata atomically.";
        return false;
    }
    if (::rename(buf.data(), target.c_str()) != 0) {
        ::unlink(buf.data());
        outError = "Failed renaming metadata file atomically.";
        return false;
    }
    return true;
}

bool sha256FileHex(const fs::path& file, std::string& outHex) {
    std::ifstream ifs(file, std::ios::binary);
    if (!ifs.is_open()) return false;
    std::ostringstream oss;
    oss << ifs.rdbuf();
    outHex = R2UpdateSupport::sha256Hex(oss.str());
    return true;
}

std::string serializeKv(const RecoveryMetadata& m, bool includeIntegrity) {
    std::ostringstream oss;
    oss << "schema_version=" << m.schemaVersion << "\n"
        << "state=" << OsRollbackManager::stateName(m.state) << "\n"
        << "source_codename=" << m.sourceCodename << "\n"
        << "target_codename=" << m.targetCodename << "\n"
        << "source_giri_version=" << m.sourceGiriVersion << "\n"
        << "snapshot_id=" << m.snapshotId << "\n"
        << "snapshot_backend=" << OsRollbackManager::backendName(m.backend) << "\n"
        << "snapshot_path=" << m.snapshotPath << "\n"
        << "snapshot_manifest_sha256=" << m.snapshotManifestSha256 << "\n"
        << "created_utc=" << m.createdUtc << "\n"
        << "updated_utc=" << m.updatedUtc << "\n"
        << "boot_attempts=" << m.bootAttempts << "\n"
        << "max_boot_attempts=" << m.maxBootAttempts << "\n"
        << "last_error=" << m.lastError << "\n"
        << "rollback_reason=" << m.rollbackReason << "\n"
        << "user_data_protected=" << (m.userDataProtected ? "true" : "false") << "\n";
    if (includeIntegrity) {
        oss << "integrity_sha256=" << m.integritySha256 << "\n";
    }
    return oss.str();
}

std::string sanitizeSingleLine(std::string s) {
    for (char& c : s) {
        if (c == '\n' || c == '\r') c = ' ';
    }
    return s;
}

bool copyRegularFileAtomic0644(const fs::path& src, const fs::path& dst, mode_t mode, std::string& outErr) {
    std::error_code ec;
    fs::create_directories(dst.parent_path(), ec);
    if (ec) {
        outErr = "mkdir failed: " + ec.message();
        return false;
    }
    if (isSymlinkNoFollow(src)) {
        outErr = "Refusing symlink source file.";
        return false;
    }
    std::ifstream ifs(src, std::ios::binary);
    if (!ifs.is_open()) {
        outErr = "Cannot open source file for snapshot/restore.";
        return false;
    }
    std::ostringstream oss;
    oss << ifs.rdbuf();
    const std::string data = oss.str();
    std::string tmpl = dst.string() + ".tmp.XXXXXX";
    std::vector<char> buf(tmpl.begin(), tmpl.end());
    buf.push_back('\0');
    const int fd = ::mkstemp(buf.data());
    if (fd < 0) {
        outErr = "mkstemp failed for target file.";
        return false;
    }
    const mode_t safeMode = mode & 07777;
    const bool ok = (::fchmod(fd, safeMode) == 0) &&
                    writeAllRetry(fd, data.data(), data.size()) &&
                    (::fsync(fd) == 0);
    const bool closed = (::close(fd) == 0);
    if (!ok || !closed) {
        ::unlink(buf.data());
        outErr = "Failed writing snapshot/restore file.";
        return false;
    }
    if (::rename(buf.data(), dst.c_str()) != 0) {
        ::unlink(buf.data());
        outErr = "Failed moving restored file into place.";
        return false;
    }
    return true;
}

} // namespace

const char* OsRollbackManager::stateName(RecoveryState st) noexcept {
    switch (st) {
        case RecoveryState::Idle: return "IDLE";
        case RecoveryState::Prepared: return "PREPARED";
        case RecoveryState::SnapshotVerified: return "SNAPSHOT_VERIFIED";
        case RecoveryState::UpgradeStarted: return "UPGRADE_STARTED";
        case RecoveryState::PackageConfiguration: return "PACKAGE_CONFIGURATION";
        case RecoveryState::InitramfsRebuilt: return "INITRAMFS_REBUILT";
        case RecoveryState::BootloaderUpdated: return "BOOTLOADER_UPDATED";
        case RecoveryState::RollbackPendingReboot:
            if (meta.bootAttempts >= meta.maxBootAttempts) {
                d.enterRecoveryRequired = true;
                d.nextState = RecoveryState::RecoveryRequired;
                d.reason = "Post-rollback boot verification exceeded max attempts (" + std::to_string(meta.bootAttempts) + ").";
                return d;
            }
            if (!health.isHealthy()) {
                d.nextState = RecoveryState::RollbackPendingReboot;
                d.reason = "Post-rollback health check incomplete; retry deferred until next boot.";
                return d;
            }
            d.markSuccess = true;
            d.nextState = RecoveryState::RollbackComplete;
            d.reason = "Post-rollback health verification passed on restored OS.";
            return d;
        case RecoveryState::FirstBootPending: return "FIRST_BOOT_PENDING";
        case RecoveryState::HealthCheck: return "HEALTH_CHECK";
        case RecoveryState::Success: return "SUCCESS";
        case RecoveryState::Failure: return "FAILURE";
        case RecoveryState::RollbackPending: return "ROLLBACK_PENDING";
        case RecoveryState::RollbackInProgress: return "ROLLBACK_IN_PROGRESS";
        case RecoveryState::RollbackVerification: return "ROLLBACK_VERIFICATION";
        case RecoveryState::RollbackPendingReboot: return "ROLLBACK_PENDING_REBOOT";
        case RecoveryState::RollbackComplete: return "ROLLBACK_COMPLETE";
        case RecoveryState::RecoveryRequired: return "RECOVERY_REQUIRED";
    }
    return "RECOVERY_REQUIRED";
}

bool OsRollbackManager::parseState(const std::string& raw, RecoveryState& out) noexcept {
    static const std::pair<const char*, RecoveryState> kMap[] = {
        {"IDLE", RecoveryState::Idle},
        {"PREPARED", RecoveryState::Prepared},
        {"SNAPSHOT_VERIFIED", RecoveryState::SnapshotVerified},
        {"UPGRADE_STARTED", RecoveryState::UpgradeStarted},
        {"PACKAGE_CONFIGURATION", RecoveryState::PackageConfiguration},
        {"INITRAMFS_REBUILT", RecoveryState::InitramfsRebuilt},
        {"BOOTLOADER_UPDATED", RecoveryState::BootloaderUpdated},
        {"FIRST_BOOT_PENDING", RecoveryState::FirstBootPending},
        {"HEALTH_CHECK", RecoveryState::HealthCheck},
        {"SUCCESS", RecoveryState::Success},
        {"FAILURE", RecoveryState::Failure},
        {"ROLLBACK_PENDING", RecoveryState::RollbackPending},
        {"ROLLBACK_IN_PROGRESS", RecoveryState::RollbackInProgress},
        {"ROLLBACK_VERIFICATION", RecoveryState::RollbackVerification},
        {"ROLLBACK_PENDING_REBOOT", RecoveryState::RollbackPendingReboot},
        {"ROLLBACK_COMPLETE", RecoveryState::RollbackComplete},
        {"RECOVERY_REQUIRED", RecoveryState::RecoveryRequired}
    };
    for (const auto& kv : kMap) {
        if (raw == kv.first) {
            out = kv.second;
            return true;
        }
    }
    return false;
}

const char* OsRollbackManager::backendName(SnapshotBackendKind kind) noexcept {
    switch (kind) {
        case SnapshotBackendKind::BtrfsSubvolume: return "btrfs-subvolume";
        case SnapshotBackendKind::Ext4OsArchive: return "ext4-os-archive";
        case SnapshotBackendKind::Unsupported: return "unsupported";
    }
    return "unsupported";
}

bool OsRollbackManager::parseBackend(const std::string& raw, SnapshotBackendKind& out) noexcept {
    if (raw == "btrfs-subvolume") { out = SnapshotBackendKind::BtrfsSubvolume; return true; }
    if (raw == "ext4-os-archive") { out = SnapshotBackendKind::Ext4OsArchive; return true; }
    if (raw == "unsupported") { out = SnapshotBackendKind::Unsupported; return true; }
    return false;
}

SnapshotBackendKind OsRollbackManager::probeFilesystemBackend(const std::string& fsType) {
    std::string low = fsType;
    std::transform(low.begin(), low.end(), low.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    if (low == "btrfs") return SnapshotBackendKind::BtrfsSubvolume;
    if (low == "ext4") return SnapshotBackendKind::Ext4OsArchive;
    return SnapshotBackendKind::Unsupported;
}

bool OsRollbackManager::isRollbackSupportedForBackend(SnapshotBackendKind kind) noexcept {
    // Only ext4 OS-archive rollback (transactional boot-recovery restore, NOT filesystem-atomic pivot)
    // is currently implemented and validated. Native Btrfs subvolume pivot is not yet implemented.
    return kind == SnapshotBackendKind::Ext4OsArchive;
}

bool OsRollbackManager::isProtectedUserDataPath(const std::string& relPath) {
    const std::string p = normalizeRelPath(relPath);
    if (p == "home" || p.rfind("home/", 0) == 0) return true;
    if (p == "root" || p.rfind("root/", 0) == 0) return true;
    if (p == "etc/passwd" || p == "etc/shadow" || p == "etc/group" ||
        p == "etc/gshadow" || p == "etc/subuid" || p == "etc/subgid") {
        return true;
    }
    if (p == "proc" || p.rfind("proc/", 0) == 0 ||
        p == "sys" || p.rfind("sys/", 0) == 0 ||
        p == "dev" || p.rfind("dev/", 0) == 0 ||
        p == "run" || p.rfind("run/", 0) == 0 ||
        p == "tmp" || p.rfind("tmp/", 0) == 0) {
        return true;
    }
    return false;
}

bool OsRollbackManager::evaluateSnapshotSpace(std::uint64_t freeMiB,
                                              std::uint64_t estimatedSnapshotMiB,
                                              std::uint64_t reserveMiB) {
    if (freeMiB < reserveMiB) return false;
    return (freeMiB - reserveMiB) >= estimatedSnapshotMiB;
}

std::string OsRollbackManager::computeIntegrityHash(const RecoveryMetadata& meta) {
    return R2UpdateSupport::sha256Hex(serializeKv(meta, false));
}

bool OsRollbackManager::saveMetadataAtomic(const std::string& statePath,
                                           RecoveryMetadata meta,
                                           std::string& outError) {
    meta.lastError = sanitizeSingleLine(meta.lastError);
    meta.rollbackReason = sanitizeSingleLine(meta.rollbackReason);
    if (meta.createdUtc.empty()) meta.createdUtc = utcNowCompact();
    meta.updatedUtc = utcNowCompact();
    meta.integritySha256 = computeIntegrityHash(meta);
    meta.metadataValid = true;
    return atomicWrite0600(fs::path(statePath), serializeKv(meta, true), outError);
}

RecoveryMetadata OsRollbackManager::loadMetadata(const std::string& statePath, bool& outCorrupt) {
    outCorrupt = false;
    RecoveryMetadata m;
    const fs::path p(statePath);
    std::error_code ec;
    if (!fs::exists(p, ec)) {
        return m;
    }
    if (isSymlinkNoFollow(p) || !fs::is_regular_file(p, ec)) {
        outCorrupt = true;
        m.state = RecoveryState::RecoveryRequired;
        m.lastError = "Recovery metadata is a symlink or non-regular file.";
        return m;
    }
    const auto sz = fs::file_size(p, ec);
    if (ec || sz > 65536U) {
        outCorrupt = true;
        m.state = RecoveryState::RecoveryRequired;
        m.lastError = "Recovery metadata size out of bounds.";
        return m;
    }
    std::ifstream ifs(p);
    if (!ifs.is_open()) {
        outCorrupt = true;
        m.state = RecoveryState::RecoveryRequired;
        m.lastError = "Unable to open recovery metadata.";
        return m;
    }
    std::map<std::string, std::string> kv;
    std::string line;
    while (std::getline(ifs, line)) {
        const std::size_t eq = line.find('=');
        if (eq == std::string::npos) {
            outCorrupt = true;
            break;
        }
        kv[line.substr(0, eq)] = line.substr(eq + 1);
    }
    if (outCorrupt || kv.count("state") == 0 || kv.count("integrity_sha256") == 0) {
        outCorrupt = true;
        m.state = RecoveryState::RecoveryRequired;
        m.lastError = "Recovery metadata malformed or missing integrity hash.";
        return m;
    }
    if (!parseState(kv["state"], m.state)) {
        outCorrupt = true;
        m.state = RecoveryState::RecoveryRequired;
        m.lastError = "Unknown recovery state value.";
        return m;
    }
    if (kv.count("snapshot_backend") != 0) {
        (void)parseBackend(kv["snapshot_backend"], m.backend);
    }
    try {
        if (kv.count("schema_version") != 0) m.schemaVersion = std::stoi(kv["schema_version"]);
        if (kv.count("boot_attempts") != 0) m.bootAttempts = std::stoi(kv["boot_attempts"]);
        if (kv.count("max_boot_attempts") != 0) m.maxBootAttempts = std::stoi(kv["max_boot_attempts"]);
    } catch (...) {
        outCorrupt = true;
        m.state = RecoveryState::RecoveryRequired;
        m.lastError = "Invalid numeric field in recovery metadata.";
        return m;
    }
    m.sourceCodename = kv["source_codename"];
    m.targetCodename = kv["target_codename"];
    m.sourceGiriVersion = kv["source_giri_version"];
    m.snapshotId = kv["snapshot_id"];
    m.snapshotPath = kv["snapshot_path"];
    m.snapshotManifestSha256 = kv["snapshot_manifest_sha256"];
    m.createdUtc = kv["created_utc"];
    m.updatedUtc = kv["updated_utc"];
    m.lastError = kv["last_error"];
    m.rollbackReason = kv["rollback_reason"];
    m.userDataProtected = (kv["user_data_protected"] != "false");
    m.integritySha256 = kv["integrity_sha256"];

    const std::string expected = computeIntegrityHash(m);
    if (expected != m.integritySha256) {
        outCorrupt = true;
        m.state = RecoveryState::RecoveryRequired;
        m.lastError = "Recovery metadata integrity checksum mismatch.";
        return m;
    }
    m.metadataValid = true;
    return m;
}

RollbackOpResult OsRollbackManager::createOsSnapshot(const std::string& rootPrefix,
                                                     const std::string& snapshotRoot,
                                                     const std::string& snapshotId,
                                                     SnapshotBackendKind backend,
                                                     const std::string& sourceCodename,
                                                     const std::string& targetCodename,
                                                     RecoveryMetadata& outMeta,
                                                     const std::vector<std::string>& osDirs) {
    RollbackOpResult res;
    if (!isSafeSnapshotId(snapshotId)) {
        res.error = "Invalid snapshot identifier.";
        return res;
    }
    if (backend == SnapshotBackendKind::Unsupported) {
        res.error = "Unsupported filesystem snapshot backend.";
        return res;
    }
    const fs::path root(rootPrefix);
    const fs::path snapRoot(snapshotRoot);
    if (isSymlinkNoFollow(snapRoot)) {
        res.error = "Refusing symlink snapshot root directory.";
        return res;
    }
    const fs::path snapDir = snapRoot / snapshotId;
    if (fs::exists(snapDir) || isSymlinkNoFollow(snapDir)) {
        res.error = "Snapshot ID already exists.";
        return res;
    }
    std::error_code ec;
    fs::create_directories(snapDir / "payload", ec);
    if (ec) {
        res.error = "Failed creating snapshot directory: " + ec.message();
        return res;
    }
    (void)::chmod(snapRoot.c_str(), 0700);
    (void)::chmod(snapDir.c_str(), 0700);

    std::ostringstream manifest;
    for (const auto& dirName : osDirs) {
        const std::string normDir = normalizeRelPath(dirName);
        if (hasTraversalSegment(normDir) || isProtectedUserDataPath(normDir)) {
            ++res.userDataPathsSkipped;
            continue;
        }
        const fs::path srcDir = root / normDir;
        if (!fs::exists(srcDir, ec) || !fs::is_directory(srcDir, ec) || isSymlinkNoFollow(srcDir)) {
            continue;
        }
        for (fs::recursive_directory_iterator it(srcDir, fs::directory_options::skip_permission_denied, ec), end;
             !ec && it != end; it.increment(ec)) {
            const fs::path rel = fs::relative(it->path(), root, ec);
            if (ec) continue;
            const std::string relStr = normalizeRelPath(rel.string());
            if (hasTraversalSegment(relStr) || isProtectedUserDataPath(relStr)) {
                ++res.userDataPathsSkipped;
                continue;
            }
            struct stat st {};
            if (::lstat(it->path().c_str(), &st) != 0) continue;
            if (!S_ISREG(st.st_mode)) continue; // skip sockets/FIFOs/devices/symlinks safely
            std::string fileHash;
            if (!sha256FileHex(it->path(), fileHash)) continue;
            const fs::path dstFile = snapDir / "payload" / rel;
            std::string cpErr;
            if (!copyRegularFileAtomic0644(it->path(), dstFile, st.st_mode, cpErr)) {
                res.error = "Snapshot copy failed for " + relStr + ": " + cpErr;
                fs::remove_all(snapDir, ec);
                return res;
            }
            manifest << fileHash << " " << static_cast<unsigned int>(st.st_mode & 07777) << " " << relStr << "\n";
            ++res.filesProcessed;
        }
    }

    const std::string manifestData = manifest.str();
    std::string wErr;
    if (!atomicWrite0600(snapDir / "manifest.sha256", manifestData, wErr)) {
        res.error = "Failed writing snapshot manifest: " + wErr;
        fs::remove_all(snapDir, ec);
        return res;
    }
    const std::string manifestHash = R2UpdateSupport::sha256Hex(manifestData);

    const RollbackOpResult verify = verifyOsSnapshot(snapDir.string(), manifestHash);
    if (!verify.ok) {
        res.error = "Snapshot verification failed immediately after creation: " + verify.error;
        fs::remove_all(snapDir, ec);
        return res;
    }

    outMeta = RecoveryMetadata{};
    outMeta.state = RecoveryState::SnapshotVerified;
    outMeta.sourceCodename = sourceCodename;
    outMeta.targetCodename = targetCodename;
    outMeta.snapshotId = snapshotId;
    outMeta.backend = backend;
    outMeta.snapshotPath = snapDir.string();
    outMeta.snapshotManifestSha256 = manifestHash;
    outMeta.createdUtc = utcNowCompact();
    outMeta.updatedUtc = outMeta.createdUtc;
    outMeta.userDataProtected = true;
    outMeta.integritySha256 = computeIntegrityHash(outMeta);
    outMeta.metadataValid = true;

    res.ok = true;
    res.resultingState = RecoveryState::SnapshotVerified;
    return res;
}

RollbackOpResult OsRollbackManager::verifyOsSnapshot(const std::string& snapshotDir,
                                                     const std::string& expectedManifestSha256) {
    RollbackOpResult res;
    const fs::path snapDir(snapshotDir);
    if (isSymlinkNoFollow(snapDir) || !fs::is_directory(snapDir)) {
        res.error = "Snapshot directory missing or symlink.";
        return res;
    }
    const fs::path manifestPath = snapDir / "manifest.sha256";
    if (isSymlinkNoFollow(manifestPath) || !fs::is_regular_file(manifestPath)) {
        res.error = "Snapshot manifest missing or symlink.";
        return res;
    }
    std::ifstream ifs(manifestPath, std::ios::binary);
    std::ostringstream oss;
    oss << ifs.rdbuf();
    const std::string manifestText = oss.str();
    const std::string actualManifestHash = R2UpdateSupport::sha256Hex(manifestText);
    if (expectedManifestSha256.empty() || actualManifestHash != expectedManifestSha256) {
        res.error = "Snapshot manifest SHA-256 mismatch (snapshot corrupted or tampered).";
        return res;
    }
    std::istringstream lines(manifestText);
    std::string line;
    while (std::getline(lines, line)) {
        if (line.empty()) continue;
        std::istringstream ls(line);
        std::string hashHex, modeStr, relStr;
        if (!(ls >> hashHex >> modeStr) || !std::getline(ls, relStr)) {
            res.error = "Malformed line in snapshot manifest.";
            return res;
        }
        relStr = normalizeRelPath(relStr.empty() ? "" : (relStr[0] == ' ' ? relStr.substr(1) : relStr));
        if (relStr.empty() || hasTraversalSegment(relStr) || isProtectedUserDataPath(relStr)) {
            res.error = "Unsafe path entry inside snapshot manifest.";
            return res;
        }
        const fs::path payloadFile = snapDir / "payload" / relStr;
        if (isSymlinkNoFollow(payloadFile) || !fs::is_regular_file(payloadFile)) {
            res.error = "Snapshot payload file missing or symlink: " + relStr;
            return res;
        }
        std::string gotHash;
        if (!sha256FileHex(payloadFile, gotHash) || gotHash != hashHex) {
            res.error = "Snapshot payload checksum mismatch: " + relStr;
            return res;
        }
        ++res.filesProcessed;
    }
    res.ok = true;
    res.resultingState = RecoveryState::SnapshotVerified;
    return res;
}

RollbackOpResult OsRollbackManager::restoreOsSnapshot(const std::string& rootPrefix,
                                                      const RecoveryMetadata& meta) {
    RollbackOpResult res;
    if (!meta.metadataValid || meta.snapshotPath.empty() || meta.snapshotManifestSha256.empty()) {
        res.error = "Recovery metadata invalid or missing snapshot reference.";
        res.resultingState = RecoveryState::RecoveryRequired;
        return res;
    }
    const RollbackOpResult verify = verifyOsSnapshot(meta.snapshotPath, meta.snapshotManifestSha256);
    if (!verify.ok) {
        res.error = "Refusing rollback from unverified snapshot: " + verify.error;
        res.resultingState = RecoveryState::RecoveryRequired;
        return res;
    }
    const fs::path snapDir(meta.snapshotPath);
    const fs::path root(rootPrefix);
    std::ifstream ifs(snapDir / "manifest.sha256");
    std::string line;
    while (std::getline(ifs, line)) {
        if (line.empty()) continue;
        std::istringstream ls(line);
        std::string hashHex, modeStr, relStr;
        if (!(ls >> hashHex >> modeStr) || !std::getline(ls, relStr)) {
            res.error = "Malformed manifest entry during restore.";
            res.resultingState = RecoveryState::RecoveryRequired;
            return res;
        }
        relStr = normalizeRelPath(relStr.empty() ? "" : (relStr[0] == ' ' ? relStr.substr(1) : relStr));
        if (relStr.empty() || hasTraversalSegment(relStr)) {
            res.error = "Unsafe traversal path refused during restore.";
            res.resultingState = RecoveryState::RecoveryRequired;
            return res;
        }
        if (isProtectedUserDataPath(relStr)) {
            ++res.userDataPathsSkipped;
            continue;
        }
        mode_t mode = 0644;
        try {
            mode = static_cast<mode_t>(std::stoul(modeStr));
        } catch (...) {
            mode = 0644;
        }
        const fs::path src = snapDir / "payload" / relStr;
        const fs::path dst = root / relStr;
        std::string cpErr;
        if (!copyRegularFileAtomic0644(src, dst, mode, cpErr)) {
            res.error = "Restore failed for " + relStr + ": " + cpErr;
            res.resultingState = RecoveryState::RecoveryRequired;
            return res;
        }
        std::string restoredHash;
        if (!sha256FileHex(dst, restoredHash) || restoredHash != hashHex) {
            res.error = "Post-restore checksum verification failed for " + relStr;
            res.resultingState = RecoveryState::RecoveryRequired;
            return res;
        }
        ++res.filesProcessed;
    }
    res.ok = true;
    res.resultingState = RecoveryState::RollbackComplete;
    return res;
}

RecoveryDecision OsRollbackManager::evaluateRecoveryAction(const RecoveryMetadata& meta,
                                                           const SystemHealthReport& health) {
    RecoveryDecision d;
    if (!meta.metadataValid && meta.state == RecoveryState::RecoveryRequired) {
        d.enterRecoveryRequired = true;
        d.nextState = RecoveryState::RecoveryRequired;
        d.reason = meta.lastError.empty() ? "Recovery metadata corrupted." : meta.lastError;
        return d;
    }
    switch (meta.state) {
        case RecoveryState::Idle:
        case RecoveryState::Prepared:
        case RecoveryState::SnapshotVerified:
        case RecoveryState::Success:
        case RecoveryState::RollbackComplete:
            d.nextState = meta.state;
            d.reason = "No interrupted upgrade requiring automatic rollback.";
            return d;
        case RecoveryState::RecoveryRequired:
            d.enterRecoveryRequired = true;
            d.nextState = RecoveryState::RecoveryRequired;
            d.reason = meta.lastError.empty() ? "Manual recovery required." : meta.lastError;
            return d;
        case RecoveryState::UpgradeStarted:
        case RecoveryState::PackageConfiguration:
        case RecoveryState::InitramfsRebuilt:
        case RecoveryState::BootloaderUpdated:
        case RecoveryState::Failure:
        case RecoveryState::RollbackPending:
        case RecoveryState::RollbackInProgress:
        case RecoveryState::RollbackVerification:
            if (meta.snapshotPath.empty() || meta.snapshotManifestSha256.empty()) {
                d.enterRecoveryRequired = true;
                d.nextState = RecoveryState::RecoveryRequired;
                d.reason = "Interrupted upgrade has no verified recovery snapshot.";
                return d;
            }
            d.triggerRollback = true;
            d.nextState = RecoveryState::RollbackPending;
            d.reason = "Detected interrupted or failed upgrade in state " + std::string(stateName(meta.state)) + ".";
            return d;
        case RecoveryState::RollbackPendingReboot:
            if (meta.bootAttempts >= meta.maxBootAttempts) {
                d.enterRecoveryRequired = true;
                d.nextState = RecoveryState::RecoveryRequired;
                d.reason = "Post-rollback boot verification exceeded max attempts (" + std::to_string(meta.bootAttempts) + ").";
                return d;
            }
            if (!health.isHealthy()) {
                d.nextState = RecoveryState::RollbackPendingReboot;
                d.reason = "Post-rollback health check incomplete; retry deferred until next boot.";
                return d;
            }
            d.markSuccess = true;
            d.nextState = RecoveryState::RollbackComplete;
            d.reason = "Post-rollback health verification passed on restored OS.";
            return d;
        case RecoveryState::FirstBootPending:
        case RecoveryState::HealthCheck:
            if (meta.bootAttempts >= meta.maxBootAttempts) {
                d.triggerRollback = true;
                d.nextState = RecoveryState::RollbackPending;
                d.reason = "Exceeded maximum post-upgrade boot attempts (" + std::to_string(meta.bootAttempts) + ").";
                return d;
            }
            if (!health.isHealthy()) {
                d.triggerRollback = true;
                d.nextState = RecoveryState::RollbackPending;
                d.reason = "Critical post-upgrade health check failed.";
                return d;
            }
            d.markSuccess = true;
            d.nextState = RecoveryState::Success;
            d.reason = health.optionalAppFailures.empty()
                ? "All critical post-upgrade health checks passed."
                : "All critical checks passed (optional application warning(s) did not trigger rollback).";
            return d;
    }
    d.enterRecoveryRequired = true;
    d.nextState = RecoveryState::RecoveryRequired;
    d.reason = "Unrecognized recovery state.";
    return d;
}

std::size_t OsRollbackManager::pruneOldSnapshots(const std::string& snapshotRoot,
                                                 const std::string& activeSnapshotId,
                                                 std::size_t keepNewest) {
    if (keepNewest < 1) keepNewest = 1;
    std::vector<std::pair<fs::file_time_type, fs::path>> entries;
    std::error_code ec;
    const fs::path root(snapshotRoot);
    if (!fs::is_directory(root, ec) || isSymlinkNoFollow(root)) return 0;
    for (const auto& ent : fs::directory_iterator(root, ec)) {
        if (ent.is_symlink() || !ent.is_directory()) continue;
        entries.push_back({ent.last_write_time(ec), ent.path()});
    }
    std::sort(entries.begin(), entries.end(), [](const auto& a, const auto& b) {
        return a.first > b.first;
    });
    std::size_t removed = 0;
    for (std::size_t i = keepNewest; i < entries.size(); ++i) {
        if (!activeSnapshotId.empty() && entries[i].second.filename().string() == activeSnapshotId) {
            continue;
        }
        fs::remove_all(entries[i].second, ec);
        if (!ec) ++removed;
    }
    return removed;
}

} // namespace girishell
