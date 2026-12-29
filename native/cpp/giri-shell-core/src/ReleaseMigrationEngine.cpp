#include "girishell/ReleaseMigrationEngine.hpp"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <queue>
#include <set>
#include <sstream>

namespace fs = std::filesystem;

namespace girishell {
namespace {

std::string trimWs(const std::string& s) {
    std::size_t a = 0;
    while (a < s.size() && std::isspace(static_cast<unsigned char>(s[a]))) {
        ++a;
    }
    std::size_t b = s.size();
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) {
        --b;
    }
    return s.substr(a, b - a);
}

std::string toLowerCopy(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return s;
}

std::string stripQuotesCopy(const std::string& s) {
    if (s.size() >= 2 && ((s.front() == '"' && s.back() == '"') || (s.front() == '\'' && s.back() == '\''))) {
        return s.substr(1, s.size() - 2);
    }
    return s;
}

bool containsToken(const std::string& hayLower, const char* needle) {
    return hayLower.find(needle) != std::string::npos;
}

bool isOfficialDebianHostInUri(const std::string& line) {
    static constexpr const char* kHosts[] = {
        "deb.debian.org",
        "security.debian.org",
        "archive.debian.org",
        "ftp.debian.org"
    };
    const std::string low = toLowerCopy(line);
    for (const char* host : kHosts) {
        const std::string h(host);
        if (low.find("https://" + h + "/") != std::string::npos ||
            low.find("https://" + h + " ") != std::string::npos ||
            low.find("http://" + h + "/") != std::string::npos ||
            low.find("http://" + h + " ") != std::string::npos) {
            return true;
        }
    }
    return false;
}

std::string replaceSuiteToken(const std::string& line, const std::string& srcSuite, const std::string& tgtSuite) {
    std::istringstream iss(line);
    std::vector<std::string> toks;
    std::string tok;
    while (iss >> tok) {
        if (tok == srcSuite) {
            tok = tgtSuite;
        } else if (tok == srcSuite + "-updates") {
            tok = tgtSuite + "-updates";
        } else if (tok == srcSuite + "-security") {
            tok = tgtSuite + "-security";
        } else if (tok == srcSuite + "-backports") {
            tok = tgtSuite + "-backports";
        }
        toks.push_back(std::move(tok));
    }
    std::ostringstream oss;
    for (std::size_t i = 0; i < toks.size(); ++i) {
        if (i > 0) oss << ' ';
        oss << toks[i];
    }
    return oss.str();
}

std::string upgradeOfficialHttpToHttps(const std::string& line) {
    std::string out = line;
    const std::string prefixes[] = {
        "http://deb.debian.org/",
        "http://security.debian.org/",
        "http://ftp.debian.org/"
    };
    const std::string replacements[] = {
        "https://deb.debian.org/",
        "https://security.debian.org/",
        "https://ftp.debian.org/"
    };
    for (std::size_t i = 0; i < 3; ++i) {
        const std::size_t pos = out.find(prefixes[i]);
        if (pos != std::string::npos) {
            out.replace(pos, prefixes[i].size(), replacements[i]);
        }
    }
    return out;
}

} // namespace

ReleaseRegistry::ReleaseRegistry() {
    // Only register verified real Debian releases. Never invent unreleased metadata.
    DebianReleaseInfo bookworm;
    bookworm.id = "debian-12";
    bookworm.codename = "bookworm";
    bookworm.version = "12";
    bookworm.giriCompatVersion = "0.1";
    bookworm.supportedSources = {};
    bookworm.supportedTargets = {"trixie"};
    bookworm.minFreeMiB = 8192;
    bookworm.minKernelVersion = "6.1";
    bookworm.bootRequirements = "UEFI or BIOS GRUB2 + initramfs-tools";
    bookworm.supportedArches = {"amd64"};
    bookworm.requiredAdapterId = "bookworm-to-trixie";
    bookworm.validationStatus = "validated-base-os";
    bookworm.supportStatus = ReleaseSupportStatus::CurrentStable;
    registerRelease(std::move(bookworm));

    DebianReleaseInfo trixie;
    trixie.id = "debian-13";
    trixie.codename = "trixie";
    trixie.version = "13";
    trixie.giriCompatVersion = "0.1+";
    trixie.supportedSources = {"bookworm"};
    trixie.supportedTargets = {};
    trixie.minFreeMiB = 12288;
    trixie.minKernelVersion = "6.12";
    trixie.bootRequirements = "UEFI or BIOS GRUB2 + initramfs-tools (64-bit time_t ABI transition)";
    trixie.supportedArches = {"amd64"};
    trixie.requiredAdapterId = "bookworm-to-trixie";
    trixie.knownBlockers = {
        "Full end-to-end live VM reboot migration awaits disposable VM disk capacity (>= 12 GiB free)"
    };
    trixie.validationStatus = "adapter-implemented-awaiting-full-vm-reboot-validation";
    trixie.supportStatus = ReleaseSupportStatus::TestingPendingValidation;
    registerRelease(std::move(trixie));
}

void ReleaseRegistry::registerRelease(DebianReleaseInfo info) {
    for (auto& existing : m_releases) {
        if (existing.codename == info.codename) {
            existing = std::move(info);
            return;
        }
    }
    m_releases.push_back(std::move(info));
}

const DebianReleaseInfo* ReleaseRegistry::findByCodename(const std::string& codename) const {
    const std::string key = toLowerCopy(trimWs(codename));
    for (const auto& r : m_releases) {
        if (r.codename == key || r.version == key || r.id == key) {
            return &r;
        }
    }
    return nullptr;
}

std::vector<DebianReleaseInfo> ReleaseRegistry::allReleases() const {
    return m_releases;
}

std::vector<std::string> ReleaseRegistry::findUpgradePath(const std::string& fromCodename,
                                                          const std::string& toCodename) const {
    const std::string src = toLowerCopy(trimWs(fromCodename));
    const std::string tgt = toLowerCopy(trimWs(toCodename));
    if (src.empty() || tgt.empty() || src == tgt) {
        return {};
    }
    std::queue<std::vector<std::string>> q;
    std::set<std::string> visited;
    q.push({src});
    visited.insert(src);

    while (!q.empty()) {
        std::vector<std::string> path = std::move(q.front());
        q.pop();
        const DebianReleaseInfo* cur = findByCodename(path.back());
        if (!cur) {
            continue;
        }
        for (const auto& next : cur->supportedTargets) {
            if (visited.count(next) != 0) {
                continue;
            }
            std::vector<std::string> nextPath = path;
            nextPath.push_back(next);
            if (next == tgt) {
                return nextPath;
            }
            visited.insert(next);
            q.push(std::move(nextPath));
        }
    }
    return {};
}

FutureOnboardingEvaluation ReleaseRegistry::evaluateFutureRelease(const FutureReleaseCandidate& cand) {
    FutureOnboardingEvaluation ev;
    if (cand.codename.empty()) {
        ev.missingGates.push_back("Official release codename not provided");
    }
    if (!cand.officialMetadataVerified) {
        ev.missingGates.push_back("Official Debian release metadata not yet verified");
    }
    if (!cand.adapterImplemented) {
        ev.missingGates.push_back("Dedicated migration adapter not yet implemented");
    }
    if (!cand.giriPackagesValidated) {
        ev.missingGates.push_back("Giri OS packages/repositories not validated against target release");
    }
    if (!cand.desktopValidated) {
        ev.missingGates.push_back("Desktop, installer, and hardware compatibility not validated");
    }
    if (!cand.bootValidated) {
        ev.missingGates.push_back("Kernel, initramfs, and BIOS/UEFI boot compatibility not validated");
    }
    if (!cand.rollbackValidated) {
        ev.missingGates.push_back("Automatic OS rollback and recovery not validated for target release");
    }
    ev.eligibleToExpose = ev.missingGates.empty();
    ev.explanation = ev.eligibleToExpose
        ? ("Release " + cand.codename + " has passed onboarding gates and may be exposed.")
        : ("Release " + (cand.codename.empty() ? std::string("(unknown)") : cand.codename) +
           " is not yet supported by Giri OS; keeping the current stable installation intact.");
    return ev;
}

void BookwormToTrixieAdapter::evaluatePreflight(const DetectedOsRelease& os,
                                                const PreflightSnapshot& snap,
                                                MigrationPlan& plan) const {
    if (toLowerCopy(os.debianCodename) != "bookworm") {
        plan.blockers.push_back("Source release must be Debian 12 (bookworm); detected '" + os.debianCodename + "'.");
    }
    if (snap.cpuArch != "amd64") {
        plan.blockers.push_back("Unsupported CPU architecture '" + snap.cpuArch + "' (only amd64 is supported).");
    }
    const std::uint64_t required = minimumFreeMiB();
    plan.requiredFreeMiB = required;
    plan.actualFreeMiB = snap.freeMiB;
    plan.estimatedDownloadMiB = estimatedDownloadMiB();
    if (snap.freeMiB < required) {
        plan.blockers.push_back("Insufficient free space: " + std::to_string(snap.freeMiB) +
                                " MiB available; minimum " + std::to_string(required) +
                                " MiB required (includes OS snapshot headroom).");
    }
    if (!snap.dpkgClean) {
        plan.blockers.push_back("dpkg database is not clean; resolve interrupted package state before upgrading.");
    }
    if (!snap.aptLockClear) {
        plan.blockers.push_back("APT/dpkg lock is held by another process.");
    }
    if (!snap.snapshotBackendReady) {
        plan.blockers.push_back("Pre-upgrade recovery snapshot backend is unavailable or unverified.");
    }
    if (!snap.keyringsPresent) {
        plan.blockers.push_back("Debian archive signing keyrings are missing; refusing unauthenticated upgrade.");
    }
    if (!snap.bootPartitionHealthy) {
        plan.blockers.push_back("Boot/EFI partition health check failed; aborting to protect bootability.");
    }
    if (!snap.brokenPackages.empty()) {
        plan.blockers.push_back("Broken packages detected (" + std::to_string(snap.brokenPackages.size()) +
                                "). Fix broken dependencies before major migration.");
    }
    if (!snap.heldPackages.empty()) {
        plan.heldPackages = snap.heldPackages;
        plan.warnings.push_back("Held package(s) detected (" + std::to_string(snap.heldPackages.size()) +
                                "). Review holds because they can block the Debian 12 -> 13 transition.");
    }
    if (!snap.userBackupConfirmed) {
        plan.blockers.push_back("User confirmation of /home, accounts, and settings backup is required before starting.");
    }

    // Check configured repositories for insecure options and third-party compatibility
    const SourceTransitionResult tr = planSourceTransition(snap.configuredAptLines);
    for (const auto& rej : tr.rejectedLines) {
        plan.blockers.push_back("Unsafe APT source rejected: " + rej);
    }
    for (const auto& warn : tr.thirdPartyWarnings) {
        plan.incompatibleRepos.push_back(warn);
        plan.warnings.push_back(warn);
    }

    // Identify known deprecated/transitional packages present on the system
    const auto deps = deprecatedPackages();
    for (const auto& pkg : snap.installedPackages) {
        const std::string lowPkg = toLowerCopy(pkg);
        for (const auto& dep : deps) {
            if (lowPkg == dep) {
                plan.deprecatedPackages.push_back(pkg);
                plan.warnings.push_back("Package '" + pkg + "' may be removed, renamed, or replaced during Debian 13 (t64/obsolete transition).");
            }
        }
    }

    plan.steps = {
        "Verify APT/dpkg health, keyrings, locks, boot partition, and free disk space",
        "Create and SHA-256 verify OS-only recovery snapshot (excluding /home and account databases)",
        "Persist PREPARED -> SNAPSHOT_VERIFIED recovery metadata",
        "Transition official Debian HTTPS APT sources from bookworm to trixie",
        "Run authenticated apt-get update && apt-get upgrade --without-new-pkgs (stage 1)",
        "Run authenticated apt-get full-upgrade with --force-confdef --force-confold (stage 2)",
        "Rebuild initramfs for installed kernels and regenerate GRUB boot configuration",
        "Persist FIRST_BOOT_PENDING, reboot, and execute automated boot/service/session health check",
        "Finalize SUCCESS or automatically execute OS rollback on qualifying failure"
    };
    plan.postChecks = requiredPostChecks();
    plan.rollbackRequirements = rollbackRequirements();
    plan.releaseNotes = releaseNotes();
    plan.requiresSnapshot = true;
    plan.preservesUserData = true;
}

SourceTransitionResult BookwormToTrixieAdapter::planSourceTransition(
    const std::vector<std::string>& sourceLines) const {
    SourceTransitionResult res;
    res.ok = true;
    for (const auto& raw : sourceLines) {
        const std::string trimmed = trimWs(raw);
        if (trimmed.empty() || trimmed[0] == '#') {
            res.transformedLines.push_back(raw);
            continue;
        }
        std::string unsafeReason;
        if (!ReleaseMigrationEngine::isReleaseLineSafe(trimmed, unsafeReason)) {
            res.rejectedLines.push_back(trimmed + " (" + unsafeReason + ")");
            res.ok = false;
            continue;
        }
        if (isOfficialDebianHostInUri(trimmed)) {
            std::string updated = upgradeOfficialHttpToHttps(trimmed);
            updated = replaceSuiteToken(updated, "bookworm", "trixie");
            res.transformedLines.push_back(std::move(updated));
        } else if (toLowerCopy(trimmed).find("repo.girios.org") != std::string::npos) {
            res.transformedLines.push_back(replaceSuiteToken(trimmed, "bookworm", "trixie"));
        } else {
            // Preserve commented-out copy to avoid breaking migration via incompatible 3rd-party repos
            res.transformedLines.push_back("# [GIRI-MIGRATE-DISABLED-3RD-PARTY] " + trimmed);
            res.thirdPartyWarnings.push_back(
                "Third-party repository temporarily disabled during migration (re-enable manually after verifying Debian 13 support): " + trimmed);
        }
    }
    return res;
}

std::vector<std::string> BookwormToTrixieAdapter::deprecatedPackages() const {
    return {
        "policykit-1",
        "libssl1.1",
        "python3.11",
        "libglib2.0-0",
        "libgtk-3-0",
        "libcurl4",
        "neofetch",
        "isc-dhcp-client"
    };
}

std::vector<std::string> BookwormToTrixieAdapter::requiredPostChecks() const {
    return {
        "/etc/os-release reports trixie / 13",
        "dpkg --audit returns clean (zero half-configured/unpacked packages)",
        "At least one matching /boot/vmlinuz-* and /boot/initrd.img-* pair exists",
        "GRUB configuration (/boot/grub/grub.cfg) exists and is non-empty",
        "Critical services (systemd-journald, dbus, display-manager/lightdm) are healthy",
        "Giri OS desktop binaries pass --verify and /home user accounts remain intact"
    };
}

std::vector<std::string> BookwormToTrixieAdapter::rollbackRequirements() const {
    return {
        "Verified OS snapshot (Btrfs subvolume snapshot or ext4 OS-only archive with SHA-256 manifest)",
        "Snapshot excludes /home, /etc/passwd, /etc/shadow, /etc/group, and /etc/gshadow",
        "Persistent integrity-protected recovery-state.json survives reboot",
        "At least 4096 MiB free headroom above upgrade download/unpack requirements",
        "Zero dependency on network availability during rollback execution"
    };
}

std::vector<std::string> BookwormToTrixieAdapter::knownLimitations() const {
    return {
        "Real full-root Debian 12 -> 13 VM reboot migration requires a disposable VM clone with >= 12 GiB free",
        "ext4 fallback archive snapshot restores OS files without native Btrfs atomic root switching",
        "Third-party APT repositories are disabled during transition and require owner review post-upgrade",
        "64-bit time_t (t64) package renames may remove obsolete third-party .deb packages while preserving /home data"
    };
}

std::string BookwormToTrixieAdapter::releaseNotes() const {
    return "Giri OS on Debian 13 (Trixie): transitions official HTTPS Debian mirrors from bookworm to trixie "
           "with pre-upgrade OS-only recovery snapshot, preserves /home, accounts, and modified /etc conffiles "
           "(--force-confold), performs two-stage upgrade + initramfs/GRUB rebuild, and automatically rolls back "
           "on qualifying critical boot/service/dpkg failures. Optional third-party apps incompatible with Trixie "
           "are reported while keeping user data intact.";
}

ReleaseMigrationEngine::ReleaseMigrationEngine() {
    registerAdapter(std::make_shared<BookwormToTrixieAdapter>());
}

const char* ReleaseMigrationEngine::lifecycleName(MigrationLifecycle st) noexcept {
    switch (st) {
        case MigrationLifecycle::Detected: return "DETECTED";
        case MigrationLifecycle::CompatibilityCheck: return "COMPATIBILITY_CHECK";
        case MigrationLifecycle::Available: return "AVAILABLE";
        case MigrationLifecycle::Approved: return "APPROVED";
        case MigrationLifecycle::Preparing: return "PREPARING";
        case MigrationLifecycle::Upgrading: return "UPGRADING";
        case MigrationLifecycle::Verifying: return "VERIFYING";
        case MigrationLifecycle::Complete: return "COMPLETE";
        case MigrationLifecycle::Failed: return "FAILURE";
        case MigrationLifecycle::Recovering: return "RECOVERING";
        case MigrationLifecycle::RolledBack: return "ROLLED_BACK";
        case MigrationLifecycle::Blocked: return "BLOCKED";
    }
    return "UNKNOWN";
}

const char* ReleaseMigrationEngine::supportStatusName(ReleaseSupportStatus st) noexcept {
    switch (st) {
        case ReleaseSupportStatus::CurrentStable: return "current-stable";
        case ReleaseSupportStatus::Supported: return "supported";
        case ReleaseSupportStatus::TestingPendingValidation: return "pending-full-validation";
        case ReleaseSupportStatus::Deprecated: return "deprecated";
        case ReleaseSupportStatus::Unsupported: return "unsupported";
        case ReleaseSupportStatus::UnreleasedUnknown: return "unreleased-unknown";
    }
    return "unknown";
}

bool ReleaseMigrationEngine::isValidLifecycleTransition(MigrationLifecycle from, MigrationLifecycle to) noexcept {
    if (from == to) return true;
    switch (from) {
        case MigrationLifecycle::Detected:
            return to == MigrationLifecycle::CompatibilityCheck || to == MigrationLifecycle::Blocked;
        case MigrationLifecycle::CompatibilityCheck:
            return to == MigrationLifecycle::Available || to == MigrationLifecycle::Blocked;
        case MigrationLifecycle::Available:
            return to == MigrationLifecycle::Approved || to == MigrationLifecycle::Blocked;
        case MigrationLifecycle::Approved:
            return to == MigrationLifecycle::Preparing || to == MigrationLifecycle::Blocked || to == MigrationLifecycle::Failed;
        case MigrationLifecycle::Preparing:
            return to == MigrationLifecycle::Upgrading || to == MigrationLifecycle::Failed || to == MigrationLifecycle::Blocked;
        case MigrationLifecycle::Upgrading:
            return to == MigrationLifecycle::Verifying || to == MigrationLifecycle::Failed || to == MigrationLifecycle::Recovering;
        case MigrationLifecycle::Verifying:
            return to == MigrationLifecycle::Complete || to == MigrationLifecycle::Failed || to == MigrationLifecycle::Recovering;
        case MigrationLifecycle::Failed:
            return to == MigrationLifecycle::Recovering || to == MigrationLifecycle::Blocked;
        case MigrationLifecycle::Recovering:
            return to == MigrationLifecycle::RolledBack || to == MigrationLifecycle::Blocked;
        case MigrationLifecycle::Complete:
        case MigrationLifecycle::RolledBack:
        case MigrationLifecycle::Blocked:
            return to == MigrationLifecycle::Detected || to == MigrationLifecycle::CompatibilityCheck;
    }
    return false;
}

void ReleaseMigrationEngine::registerAdapter(std::shared_ptr<IReleaseMigrationAdapter> adapter) {
    if (!adapter) return;
    for (auto& existing : m_adapters) {
        if (existing->adapterId() == adapter->adapterId()) {
            existing = std::move(adapter);
            return;
        }
    }
    m_adapters.push_back(std::move(adapter));
}

std::shared_ptr<IReleaseMigrationAdapter> ReleaseMigrationEngine::findAdapter(
    const std::string& sourceCodename,
    const std::string& targetCodename) const {
    const std::string src = toLowerCopy(trimWs(sourceCodename));
    const std::string tgt = toLowerCopy(trimWs(targetCodename));
    for (const auto& a : m_adapters) {
        if (toLowerCopy(a->sourceCodename()) == src && toLowerCopy(a->targetCodename()) == tgt) {
            return a;
        }
    }
    return nullptr;
}

std::vector<std::string> ReleaseMigrationEngine::registeredAdapterIds() const {
    std::vector<std::string> ids;
    for (const auto& a : m_adapters) {
        ids.push_back(a->adapterId());
    }
    return ids;
}

DetectedOsRelease ReleaseMigrationEngine::detectInstalledRelease(const std::string& rootPrefix,
                                                                 const std::string& fallbackArch) {
    DetectedOsRelease out;
    out.arch = fallbackArch;
    std::string prefix = rootPrefix;
    while (!prefix.empty() && prefix.back() == '/') {
        prefix.pop_back();
    }
    const std::string path = prefix + "/etc/os-release";
    std::ifstream ifs(path);
    if (!ifs.is_open()) {
        return out;
    }
    std::string line;
    std::string versionCodename;
    while (std::getline(ifs, line)) {
        const std::string t = trimWs(line);
        if (t.empty() || t[0] == '#') continue;
        const std::size_t eq = t.find('=');
        if (eq == std::string::npos) continue;
        const std::string k = trimWs(t.substr(0, eq));
        const std::string v = stripQuotesCopy(trimWs(t.substr(eq + 1)));
        if (k == "ID") out.id = v;
        else if (k == "NAME") out.name = v;
        else if (k == "VERSION") out.version = v;
        else if (k == "VERSION_ID") out.versionId = v;
        else if (k == "DEBIAN_CODENAME") out.debianCodename = toLowerCopy(v);
        else if (k == "VERSION_CODENAME") versionCodename = toLowerCopy(v);
    }
    auto isKnownDebianCodename = [](const std::string& c) {
        return c == "bullseye" || c == "bookworm" || c == "trixie" || c == "forky" || c == "sid";
    };
    if (out.debianCodename.empty() && isKnownDebianCodename(versionCodename)) {
        out.debianCodename = versionCodename;
    }
    if (out.debianCodename.empty()) {
        std::ifstream dvIfs(prefix + "/etc/debian_version");
        std::string dv;
        if (dvIfs.is_open() && std::getline(dvIfs, dv)) {
            dv = toLowerCopy(trimWs(dv));
            if (dv.rfind("11", 0) == 0 && (dv.size() == 2 || dv[2] == '.')) out.debianCodename = "bullseye";
            else if (dv.rfind("12", 0) == 0 && (dv.size() == 2 || dv[2] == '.')) out.debianCodename = "bookworm";
            else if (dv.rfind("13", 0) == 0 && (dv.size() == 2 || dv[2] == '.')) out.debianCodename = "trixie";
            else if (dv.rfind("14", 0) == 0 && (dv.size() == 2 || dv[2] == '.')) out.debianCodename = "forky";
            else if (isKnownDebianCodename(dv)) out.debianCodename = dv;
        }
    }
    if (out.debianCodename.empty()) {
        out.debianCodename = versionCodename;
    }
    out.valid = !out.debianCodename.empty();
    return out;
}

bool ReleaseMigrationEngine::isReleaseLineSafe(const std::string& line, std::string& outReason) {
    const std::string low = toLowerCopy(line);
    if (containsToken(low, "trusted=yes")) {
        outReason = "trusted=yes disables signature verification";
        return false;
    }
    if (containsToken(low, "allow-insecure=yes") || containsToken(low, "allow-insecure")) {
        outReason = "allow-insecure disables repository trust";
        return false;
    }
    if (containsToken(low, "check-valid-until=false")) {
        outReason = "check-valid-until=false bypasses freshness check";
        return false;
    }
    if (containsToken(low, "allow-unauthenticated")) {
        outReason = "allow-unauthenticated bypasses signature checks";
        return false;
    }
    if (containsToken(low, "`") || containsToken(low, "$(") || containsToken(low, ";")) {
        outReason = "shell metacharacters rejected in APT source line";
        return false;
    }
    return true;
}

MigrationPlan ReleaseMigrationEngine::buildMigrationPlan(const DetectedOsRelease& os,
                                                         const std::string& targetCodename,
                                                         const PreflightSnapshot& snap) const {
    MigrationPlan plan;
    plan.sourceCodename = toLowerCopy(trimWs(os.debianCodename));
    plan.targetCodename = toLowerCopy(trimWs(targetCodename));
    plan.actualFreeMiB = snap.freeMiB;
    plan.lifecycle = MigrationLifecycle::CompatibilityCheck;

    if (!os.valid || plan.sourceCodename.empty()) {
        plan.blockers.push_back("Could not detect installed Debian base codename from /etc/os-release.");
        plan.lifecycle = MigrationLifecycle::Blocked;
        plan.summary = "Blocked: installed release could not be detected.";
        return plan;
    }
    if (plan.targetCodename == plan.sourceCodename) {
        plan.blockers.push_back("System is already running Debian '" + plan.sourceCodename + "'.");
        plan.lifecycle = MigrationLifecycle::Blocked;
        plan.summary = "No major migration needed: already on target release.";
        return plan;
    }

    const DebianReleaseInfo* tgtInfo = m_registry.findByCodename(plan.targetCodename);
    if (!tgtInfo) {
        plan.blockers.push_back("Target release '" + plan.targetCodename +
                                "' is not registered or supported by Giri OS.");
        plan.lifecycle = MigrationLifecycle::Blocked;
        plan.summary = "Blocked: unsupported or unreleased target Debian version.";
        return plan;
    }
    if (tgtInfo->supportStatus == ReleaseSupportStatus::Unsupported ||
        tgtInfo->supportStatus == ReleaseSupportStatus::UnreleasedUnknown) {
        plan.blockers.push_back("Target release '" + tgtInfo->codename + "' is not approved for installation.");
        plan.lifecycle = MigrationLifecycle::Blocked;
        plan.summary = "Blocked: target Debian release has not passed Giri OS validation gates.";
        return plan;
    }

    plan.migrationPath = m_registry.findUpgradePath(plan.sourceCodename, tgtInfo->codename);
    if (plan.migrationPath.size() < 2) {
        plan.blockers.push_back("No supported upgrade path from '" + plan.sourceCodename +
                                "' to '" + tgtInfo->codename + "' (downgrades and skipped hops are prohibited).");
        plan.lifecycle = MigrationLifecycle::Blocked;
        plan.summary = "Blocked: unsupported migration path.";
        return plan;
    }

    const std::string nextHop = plan.migrationPath[1];
    auto adapter = findAdapter(plan.sourceCodename, nextHop);
    if (!adapter) {
        plan.blockers.push_back("No migration adapter registered for '" + plan.sourceCodename + " -> " + nextHop + "'.");
        plan.lifecycle = MigrationLifecycle::Blocked;
        plan.summary = "Blocked: missing migration adapter.";
        return plan;
    }

    plan.adapterId = adapter->adapterId();
    adapter->evaluatePreflight(os, snap, plan);
    if (plan.migrationPath.size() > 2) {
        plan.warnings.push_back("Multi-hop upgrade required: first migrate to '" + nextHop +
                                "' before continuing to '" + tgtInfo->codename + "'.");
    }

    if (plan.blockers.empty()) {
        plan.ok = true;
        plan.installable = (tgtInfo->supportStatus == ReleaseSupportStatus::Supported ||
                            tgtInfo->supportStatus == ReleaseSupportStatus::TestingPendingValidation);
        plan.lifecycle = MigrationLifecycle::Available;
        plan.summary = "Migration plan ready: " + plan.sourceCodename + " -> " + nextHop +
                       " (verified OS snapshot required before executing).";
    } else {
        plan.ok = false;
        plan.installable = false;
        plan.lifecycle = MigrationLifecycle::Blocked;
        plan.summary = "Blocked: " + plan.blockers.front();
    }
    return plan;
}

} // namespace girishell
