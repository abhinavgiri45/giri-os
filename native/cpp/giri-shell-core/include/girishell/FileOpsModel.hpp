#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace girishell {

struct FileOpResult {
    bool ok = false;
    std::string error;
};

struct FileSearchHit {
    std::string path;
    std::string name;
    bool isDirectory = false;
    std::uint64_t sizeBytes = 0;
};

struct TrashEntry {
    std::string id;            // File/folder name inside Trash/files/
    std::string filesPath;     // Absolute path inside Trash/files/
    std::string infoPath;      // Absolute path inside Trash/info/<id>.trashinfo
    std::string originalPath;  // Decoded original path (empty if missing/corrupt)
    std::string deletionDate;  // ISO timestamp from .trashinfo
    bool isDirectory = false;
    std::uint64_t sizeBytes = 0;
};

class FileOpsModel {
public:
    static std::string humanReadableSize(std::uint64_t bytes);
    static bool isSafeEntryName(const std::string& name);

    static FileOpResult createDirectory(const std::string& parentDir, const std::string& name);
    static FileOpResult createEmptyFile(const std::string& parentDir, const std::string& name);
    static FileOpResult renameEntry(const std::string& sourcePath, const std::string& newName);
    static FileOpResult copyEntry(const std::string& sourcePath, const std::string& targetDir);
    static FileOpResult moveEntry(const std::string& sourcePath, const std::string& targetDir);
    static FileOpResult removeEntryRecursive(const std::string& targetPath);

    // FreeDesktop Trash Spec 1.0 (zero silent fallback to permanent deletion).
    static std::string trashBaseDir(const std::string& overrideBase = {});
    static std::size_t trashItemCount(const std::string& overrideBase = {});
    static FileOpResult moveToTrash(const std::string& sourcePath, const std::string& overrideBase = {});
    static std::vector<TrashEntry> listTrash(const std::string& overrideBase = {});
    static FileOpResult restoreFromTrash(const std::string& trashId, const std::string& overrideBase = {});
    static FileOpResult emptyTrash(const std::string& overrideBase = {});

    static std::vector<FileSearchHit> search(const std::string& rootDir,
                                             const std::string& query,
                                             bool includeHidden = false,
                                             std::size_t maxResults = 200);
};

} // namespace girishell
