#include "girishell/FileOpsModel.hpp"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>

namespace fs = std::filesystem;

namespace girishell {
namespace {

std::string toLowerCopy(const std::string& s) {
    std::string out = s;
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return out;
}

fs::path uniqueDestination(const fs::path& dir, const fs::path& baseName) {
    fs::path candidate = dir / baseName;
    std::error_code ec;
    if (!fs::exists(candidate, ec)) {
        return candidate;
    }
    const std::string stem = baseName.stem().string();
    const std::string ext = baseName.extension().string();
    for (int i = 1; i <= 999; ++i) {
        fs::path next = dir / (stem + " (" + std::to_string(i) + ")" + ext);
        if (!fs::exists(next, ec)) {
            return next;
        }
    }
    return candidate;
}

} // namespace

std::string FileOpsModel::humanReadableSize(std::uint64_t bytes) {
    static constexpr const char* kUnits[] = {"B", "KiB", "MiB", "GiB", "TiB"};
    double val = static_cast<double>(bytes);
    std::size_t idx = 0;
    while (val >= 1024.0 && idx < 4) {
        val /= 1024.0;
        ++idx;
    }
    std::ostringstream oss;
    if (idx == 0) {
        oss << bytes << " B";
    } else {
        oss << std::fixed << std::setprecision(val >= 10.0 ? 1 : 2) << val << " " << kUnits[idx];
    }
    return oss.str();
}

bool FileOpsModel::isSafeEntryName(const std::string& name) {
    if (name.empty() || name == "." || name == "..") {
        return false;
    }
    if (name.size() > 255) {
        return false;
    }
    for (unsigned char ch : name) {
        if (ch == '/' || ch == '\\' || ch == '\0') {
            return false;
        }
    }
    return true;
}

FileOpResult FileOpsModel::createDirectory(const std::string& parentDir, const std::string& name) {
    if (!isSafeEntryName(name)) {
        return {false, "Invalid folder name"};
    }
    std::error_code ec;
    fs::path target = fs::path(parentDir) / name;
    if (fs::exists(target, ec)) {
        return {false, "A file or folder with that name already exists"};
    }
    if (!fs::create_directory(target, ec) || ec) {
        return {false, ec ? ec.message() : "Failed to create folder"};
    }
    return {true, ""};
}

FileOpResult FileOpsModel::createEmptyFile(const std::string& parentDir, const std::string& name) {
    if (!isSafeEntryName(name)) {
        return {false, "Invalid file name"};
    }
    std::error_code ec;
    fs::path target = fs::path(parentDir) / name;
    if (fs::exists(target, ec)) {
        return {false, "A file or folder with that name already exists"};
    }
    std::ofstream ofs(target, std::ios::binary | std::ios::out);
    if (!ofs.is_open()) {
        return {false, "Permission denied or unable to create file"};
    }
    ofs.close();
    return {true, ""};
}

FileOpResult FileOpsModel::renameEntry(const std::string& sourcePath, const std::string& newName) {
    if (!isSafeEntryName(newName)) {
        return {false, "Invalid new name"};
    }
    std::error_code ec;
    fs::path src(sourcePath);
    if (!fs::exists(fs::symlink_status(src, ec))) {
        return {false, "Source item does not exist"};
    }
    fs::path dst = src.parent_path() / newName;
    if (dst == src) {
        return {true, ""};
    }
    if (fs::exists(fs::symlink_status(dst, ec))) {
        return {false, "Target name already exists"};
    }
    fs::rename(src, dst, ec);
    if (ec) {
        return {false, ec.message()};
    }
    return {true, ""};
}

FileOpResult FileOpsModel::copyEntry(const std::string& sourcePath, const std::string& targetDir) {
    std::error_code ec;
    fs::path src(sourcePath);
    fs::path dstDir(targetDir);
    if (!fs::exists(fs::symlink_status(src, ec))) {
        return {false, "Source item does not exist"};
    }
    if (!fs::is_directory(dstDir, ec)) {
        return {false, "Destination folder does not exist"};
    }
    fs::path dst = uniqueDestination(dstDir, src.filename());
    if (fs::is_directory(src, ec) && !fs::is_symlink(src, ec)) {
        const fs::path srcCanon = fs::weakly_canonical(src, ec);
        const fs::path dstCanon = fs::weakly_canonical(dstDir, ec);
        if (dstCanon == srcCanon || dstCanon.string().rfind(srcCanon.string() + "/", 0) == 0) {
            return {false, "Cannot copy a folder into itself"};
        }
        fs::copy(src, dst, fs::copy_options::recursive | fs::copy_options::copy_symlinks, ec);
    } else {
        fs::copy(src, dst, fs::copy_options::copy_symlinks, ec);
    }
    if (ec) {
        return {false, ec.message()};
    }
    return {true, ""};
}

FileOpResult FileOpsModel::moveEntry(const std::string& sourcePath, const std::string& targetDir) {
    std::error_code ec;
    fs::path src(sourcePath);
    fs::path dstDir(targetDir);
    if (!fs::exists(fs::symlink_status(src, ec))) {
        return {false, "Source item does not exist"};
    }
    if (!fs::is_directory(dstDir, ec)) {
        return {false, "Destination folder does not exist"};
    }
    if (src.parent_path() == dstDir) {
        return {true, ""};
    }
    fs::path dst = uniqueDestination(dstDir, src.filename());
    fs::rename(src, dst, ec);
    if (!ec) {
        return {true, ""};
    }
    // Cross-device move fallback: copy then remove source
    auto cpRes = copyEntry(sourcePath, targetDir);
    if (!cpRes.ok) {
        return cpRes;
    }
    return removeEntryRecursive(sourcePath);
}

FileOpResult FileOpsModel::removeEntryRecursive(const std::string& targetPath) {
    std::error_code ec;
    fs::path target(targetPath);
    if (target.empty() || target == "/" || target == target.root_path()) {
        return {false, "Refusing to remove filesystem root"};
    }
    if (!fs::exists(fs::symlink_status(target, ec))) {
        return {false, "Target item does not exist"};
    }
    fs::remove_all(target, ec);
    if (ec) {
        return {false, ec.message()};
    }
    return {true, ""};
}

std::vector<FileSearchHit> FileOpsModel::search(const std::string& rootDir,
                                                const std::string& query,
                                                bool includeHidden,
                                                std::size_t maxResults) {
    std::vector<FileSearchHit> hits;
    if (query.empty() || maxResults == 0) {
        return hits;
    }
    const std::string needle = toLowerCopy(query);
    std::error_code ec;
    if (!fs::is_directory(rootDir, ec)) {
        return hits;
    }
    const auto opts = fs::directory_options::skip_permission_denied;
    fs::recursive_directory_iterator it(rootDir, opts, ec);
    fs::recursive_directory_iterator end;
    while (!ec && it != end && hits.size() < maxResults) {
        const fs::path p = it->path();
        const std::string fname = p.filename().string();
        if (!includeHidden && !fname.empty() && fname[0] == '.') {
            if (it->is_directory(ec)) {
                it.disable_recursion_pending();
            }
            it.increment(ec);
            continue;
        }
        if (toLowerCopy(fname).find(needle) != std::string::npos) {
            std::error_code sec;
            const bool isDir = it->is_directory(sec);
            std::uint64_t sz = 0;
            if (!isDir) {
                sz = static_cast<std::uint64_t>(it->file_size(sec));
                if (sec) {
                    sz = 0;
                }
            }
            hits.push_back({p.string(), fname, isDir, sz});
        }
        if (it.depth() >= 5) {
            it.disable_recursion_pending();
        }
        it.increment(ec);
    }
    return hits;
}

} // namespace girishell
