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

    static std::vector<FileSearchHit> search(const std::string& rootDir,
                                             const std::string& query,
                                             bool includeHidden = false,
                                             std::size_t maxResults = 200);
};

} // namespace girishell
