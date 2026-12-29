#pragma once

#include <string>
#include <vector>

namespace girishell {

enum class PackageSourceKind {
    DebianApt = 0,
    FlatpakFlathub = 1
};

struct StoreAppEntry {
    std::string id;               // APT package name or Flatpak reverse-DNS app id
    std::string title;
    std::string category;
    std::string summary;
    std::string publisher;
    std::string license;
    std::string version;
    std::string downloadSize;
    std::string installedSize;
    PackageSourceKind source{PackageSourceKind::DebianApt};
    bool installed{false};
};

struct StoreHistoryEntry {
    std::string timestampUtc;
    std::string action;           // install | remove | update
    std::string source;           // apt | flatpak
    std::string appId;
    bool ok{false};
    std::string detail;
};

// Shared pure C++20 helpers for Giri Store (ordinary apps: Flatpak/Flathub + Debian APT).
// Strictly separate from Giri Updater (OS repository & release upgrades).
// Never constructs shell strings or performs unvalidated package operations.
class StoreModel {
public:
    static const char* sourceBadge(PackageSourceKind src) noexcept;
    static bool isValidDebianPackageName(const std::string& pkg);
    static bool isValidFlatpakAppId(const std::string& appId);

    // Parses `flatpak remote-ls --app --columns=application,name,description,version,origin`
    // (tab-separated output) safely without executing external commands.
    static std::vector<StoreAppEntry> parseFlatpakListOutput(const std::string& tsv, bool installedFlag);

    // Shared lock path coordinating Giri Store and Giri Updater transactions.
    static std::string sharedUserLockPath();

    // Atomic 0600 symlink-safe history persistence under ~/.config/giri/store-history.json
    static std::string defaultHistoryPath(const std::string& configDir = {});
    static std::vector<StoreHistoryEntry> loadHistory(const std::string& path);
    static bool appendHistoryAtomic(const std::string& path, const StoreHistoryEntry& entry, std::size_t maxEntries = 100);
};

}  // namespace girishell
