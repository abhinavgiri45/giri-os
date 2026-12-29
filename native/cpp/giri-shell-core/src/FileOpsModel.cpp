#include "girishell/FileOpsModel.hpp"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <string>
#include <system_error>

#if defined(__linux__) || defined(__unix__)
#  include <fcntl.h>
#  include <sys/stat.h>
#  include <unistd.h>
#  if defined(__linux__)
#    include <sys/syscall.h>
#    if !defined(RENAME_NOREPLACE)
#      define RENAME_NOREPLACE 1
#    endif
#  endif
#endif

namespace fs = std::filesystem;

namespace girishell {
namespace {

constexpr std::uint64_t kMaxTrashInfoBytes = 64ULL * 1024ULL;

std::string toLowerCopy(const std::string& s) {
    std::string out = s;
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return out;
}

bool lstatExists(const fs::path& p) {
#if defined(__linux__) || defined(__unix__)
    struct stat st {};
    return ::lstat(p.c_str(), &st) == 0;
#else
    std::error_code ec;
    return fs::exists(fs::symlink_status(p, ec));
#endif
}

bool isSymlinkNoFollow(const fs::path& p) {
#if defined(__linux__) || defined(__unix__)
    struct stat st {};
    return ::lstat(p.c_str(), &st) == 0 && S_ISLNK(st.st_mode);
#else
    std::error_code ec;
    return fs::is_symlink(p, ec);
#endif
}

bool hasParentSymlinkComponent(const fs::path& p) {
    fs::path acc;
    const fs::path parent = p.parent_path();
    for (const auto& part : parent) {
        acc /= part;
        if (acc.empty() || acc == "/" || acc == acc.root_path()) continue;
        if (isSymlinkNoFollow(acc)) return true;
    }
    return false;
}

bool hasDotDotSegment(const fs::path& p) {
    for (const auto& part : p) {
        if (part == "..") return true;
    }
    return false;
}

bool isSpecialNonCopyableFile(const fs::path& p) {
#if defined(__linux__) || defined(__unix__)
    struct stat st {};
    if (::lstat(p.c_str(), &st) != 0) return false;
    return S_ISFIFO(st.st_mode) || S_ISSOCK(st.st_mode) || S_ISBLK(st.st_mode) || S_ISCHR(st.st_mode);
#else
    (void)p;
    return false;
#endif
}

// Atomic no-overwrite rename (SEC-005): uses Linux renameat2(..., RENAME_NOREPLACE)
// so an existing destination (including a dangling symlink) is never silently replaced.
int renameNoReplace(const fs::path& src, const fs::path& dst, std::error_code& outEc) {
    outEc.clear();
#if defined(__linux__) && defined(SYS_renameat2)
    if (::syscall(SYS_renameat2, AT_FDCWD, src.c_str(), AT_FDCWD, dst.c_str(), RENAME_NOREPLACE) == 0) {
        return 0;
    }
    const int err = errno;
    if (err != ENOSYS && err != EINVAL) {
        outEc = std::error_code(err, std::system_category());
        return -1;
    }
#endif
    // Fallback where renameat2 is unavailable: fail closed if dst exists via lstat.
    if (lstatExists(dst)) {
        outEc = std::make_error_code(std::errc::file_exists);
        return -1;
    }
    fs::rename(src, dst, outEc);
    return outEc ? -1 : 0;
}

fs::path uniqueDestination(const fs::path& dir, const fs::path& baseName) {
    fs::path candidate = dir / baseName;
    if (!lstatExists(candidate)) {
        return candidate;
    }
    const std::string stem = baseName.stem().string();
    const std::string ext = baseName.extension().string();
    for (int i = 1; i <= 999; ++i) {
        fs::path next = dir / (stem + " (" + std::to_string(i) + ")" + ext);
        if (!lstatExists(next)) {
            return next;
        }
    }
    const auto ticks = std::chrono::steady_clock::now().time_since_epoch().count();
    return dir / (stem + " (" + std::to_string(ticks) + ")" + ext);
}

bool writeNewFileExclusive(const fs::path& target, const std::string& content, mode_t mode, std::string& outErr) {
#if defined(__linux__) || defined(__unix__)
    const fs::path parent = target.parent_path();
    const int dirFd = ::open(parent.empty() ? "." : parent.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (dirFd < 0) {
        outErr = "Unsafe or inaccessible parent directory";
        return false;
    }
    const std::string base = target.filename().string();
    const int fd = ::openat(dirFd, base.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, mode);
    const int openErr = errno;
    ::close(dirFd);
    if (fd < 0) {
        if (openErr == EEXIST) outErr = "A file or folder with that name already exists";
        else if (openErr == ELOOP) outErr = "Refusing to follow symlink destination";
        else outErr = "Permission denied or unable to create file";
        return false;
    }
    if (::fchmod(fd, mode) != 0) {
        ::close(fd);
        ::unlink(target.c_str());
        outErr = "Unable to set file permissions safely";
        return false;
    }
    const char* ptr = content.data();
    std::size_t rem = content.size();
    while (rem > 0) {
        const ssize_t wr = ::write(fd, ptr, rem);
        if (wr < 0) {
            if (errno == EINTR) continue;
            ::close(fd);
            ::unlink(target.c_str());
            outErr = "Failed writing file contents";
            return false;
        }
        if (wr == 0) {
            ::close(fd);
            ::unlink(target.c_str());
            outErr = "Short write creating file";
            return false;
        }
        ptr += wr;
        rem -= static_cast<std::size_t>(wr);
    }
    if (::fsync(fd) != 0 || ::close(fd) != 0) {
        ::unlink(target.c_str());
        outErr = "Failed syncing file contents";
        return false;
    }
    return true;
#else
    (void)mode;
    if (lstatExists(target)) {
        outErr = "A file or folder with that name already exists";
        return false;
    }
    std::ofstream ofs(target, std::ios::binary | std::ios::out);
    if (!ofs.is_open()) {
        outErr = "Permission denied or unable to create file";
        return false;
    }
    ofs.write(content.data(), static_cast<std::streamsize>(content.size()));
    ofs.close();
    return true;
#endif
}

bool readBoundedRegularFileNoFollow(const fs::path& p, std::uint64_t maxBytes, std::string& outData) {
    outData.clear();
#if defined(__linux__) || defined(__unix__)
    const int fd = ::open(p.c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) return false;
    struct stat st {};
    if (::fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || static_cast<std::uint64_t>(st.st_size) > maxBytes) {
        ::close(fd);
        return false;
    }
    outData.reserve(static_cast<std::size_t>(st.st_size));
    char buf[4096];
    for (;;) {
        const ssize_t n = ::read(fd, buf, sizeof(buf));
        if (n < 0) {
            if (errno == EINTR) continue;
            ::close(fd);
            outData.clear();
            return false;
        }
        if (n == 0) break;
        if (outData.size() + static_cast<std::size_t>(n) > maxBytes) {
            ::close(fd);
            outData.clear();
            return false;
        }
        outData.append(buf, static_cast<std::size_t>(n));
    }
    ::close(fd);
    return true;
#else
    (void)maxBytes;
    if (isSymlinkNoFollow(p)) return false;
    std::ifstream ifs(p, std::ios::binary);
    if (!ifs.is_open()) return false;
    std::ostringstream oss;
    oss << ifs.rdbuf();
    outData = oss.str();
    return true;
#endif
}

}  // namespace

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
    fs::path target = fs::path(parentDir) / name;
    if (isSymlinkNoFollow(fs::path(parentDir)) || hasParentSymlinkComponent(target)) {
        return {false, "Refusing to create folder through a symlinked parent"};
    }
    if (lstatExists(target)) {
        return {false, "A file or folder with that name already exists"};
    }
#if defined(__linux__) || defined(__unix__)
    const int dirFd = ::open(parentDir.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (dirFd < 0) {
        return {false, "Parent directory inaccessible or unsafe"};
    }
    const int rc = ::mkdirat(dirFd, name.c_str(), 0755);
    const int err = errno;
    ::close(dirFd);
    if (rc != 0) {
        return {false, std::error_code(err, std::system_category()).message()};
    }
    return {true, ""};
#else
    std::error_code ec;
    if (!fs::create_directory(target, ec) || ec) {
        return {false, ec ? ec.message() : "Failed to create folder"};
    }
    return {true, ""};
#endif
}

FileOpResult FileOpsModel::createEmptyFile(const std::string& parentDir, const std::string& name) {
    if (!isSafeEntryName(name)) {
        return {false, "Invalid file name"};
    }
    fs::path target = fs::path(parentDir) / name;
    std::string err;
    if (!writeNewFileExclusive(target, "", 0644, err)) {
        return {false, err};
    }
    return {true, ""};
}

FileOpResult FileOpsModel::renameEntry(const std::string& sourcePath, const std::string& newName) {
    if (!isSafeEntryName(newName)) {
        return {false, "Invalid new name"};
    }
    std::error_code ec;
    fs::path src(sourcePath);
    if (!lstatExists(src)) {
        return {false, "Source item does not exist"};
    }
    fs::path dst = src.parent_path() / newName;
    if (dst == src) {
        return {true, ""};
    }
    if (lstatExists(dst)) {
        return {false, "Target name already exists"};
    }
    if (renameNoReplace(src, dst, ec) != 0) {
        if (ec == std::errc::file_exists) {
            return {false, "Target name already exists"};
        }
        return {false, "Rename failed: " + ec.message()};
    }
    return {true, ""};
}

FileOpResult FileOpsModel::copyEntry(const std::string& sourcePath, const std::string& targetDir) {
    std::error_code ec;
    fs::path src(sourcePath);
    fs::path dstDir(targetDir);
    if (!lstatExists(src)) {
        return {false, "Source item does not exist"};
    }
    if (isSpecialNonCopyableFile(src)) {
        return {false, "Refusing to copy special FIFO/socket/device file"};
    }
    if (!fs::is_directory(dstDir, ec) || isSymlinkNoFollow(dstDir)) {
        return {false, "Destination folder does not exist or is a symlink"};
    }
    fs::path dst = uniqueDestination(dstDir, src.filename());
    if (fs::is_directory(src, ec) && !isSymlinkNoFollow(src)) {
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
    if (!lstatExists(src)) {
        return {false, "Source item does not exist"};
    }
    if (!fs::is_directory(dstDir, ec) || isSymlinkNoFollow(dstDir)) {
        return {false, "Destination folder does not exist or is a symlink"};
    }
    const fs::path srcParentCanon = fs::weakly_canonical(src.parent_path(), ec);
    const fs::path dstDirCanon = fs::weakly_canonical(dstDir, ec);
    if (!srcParentCanon.empty() && !dstDirCanon.empty() && srcParentCanon == dstDirCanon) {
        return {true, ""};
    }
    fs::path dst = uniqueDestination(dstDir, src.filename());
    if (fs::is_directory(src, ec) && !isSymlinkNoFollow(src)) {
        const fs::path srcCanon = fs::weakly_canonical(src, ec);
        if (!srcCanon.empty() && !dstDirCanon.empty() &&
            (dstDirCanon == srcCanon || dstDirCanon.string().rfind(srcCanon.string() + "/", 0) == 0)) {
            return {false, "Cannot move a folder into itself"};
        }
    }
    if (renameNoReplace(src, dst, ec) == 0) {
        return {true, ""};
    }
    if (ec == std::errc::file_exists) {
        return {false, "Destination entry already exists; refusing overwrite"};
    }
    if (ec != std::make_error_code(std::errc::cross_device_link)) {
        return {false, std::string("Move failed: ") + ec.message()};
    }
    // Cross-device move fallback (EXDEV only): copy then remove source ONLY on clean copy.
    auto cpRes = copyEntry(sourcePath, targetDir);
    if (!cpRes.ok) {
        return cpRes;
    }
    return removeEntryRecursive(sourcePath);
}

namespace {

std::string percentEncodeTrashPath(const std::string& raw) {
    static constexpr char kHex[] = "0123456789ABCDEF";
    std::string out;
    out.reserve(raw.size());
    for (unsigned char c : raw) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '/' || c == '-' || c == '_' || c == '.' || c == '~') {
            out.push_back(static_cast<char>(c));
        } else {
            out.push_back('%');
            out.push_back(kHex[(c >> 4) & 0x0F]);
            out.push_back(kHex[c & 0x0F]);
        }
    }
    return out;
}

int hexVal(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

std::string percentDecodeTrashPath(const std::string& enc) {
    std::string out;
    out.reserve(enc.size());
    for (std::size_t i = 0; i < enc.size(); ++i) {
        if (enc[i] == '%' && i + 2 < enc.size()) {
            const int hi = hexVal(enc[i + 1]);
            const int lo = hexVal(enc[i + 2]);
            if (hi >= 0 && lo >= 0) {
                const unsigned char ch = static_cast<unsigned char>((hi << 4) | lo);
                if (ch == '\0') {
                    return {};
                }
                out.push_back(static_cast<char>(ch));
                i += 2;
                continue;
            }
        }
        out.push_back(enc[i]);
    }
    return out;
}

std::string nowTrashIso() {
    std::time_t t = std::time(nullptr);
    std::tm tmBuf{};
#if defined(_WIN32)
    gmtime_s(&tmBuf, &t);
#else
    localtime_r(&t, &tmBuf);
#endif
    char buf[32]{};
    std::strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%S", &tmBuf);
    return std::string(buf);
}

bool parseTrashInfo(const fs::path& infoPath, std::string& outOriginal, std::string& outDate) {
    outOriginal.clear();
    outDate.clear();
    std::string raw;
    if (!readBoundedRegularFileNoFollow(infoPath, kMaxTrashInfoBytes, raw)) {
        return false;
    }
    std::istringstream iss(raw);
    std::string line;
    bool inHeader = false;
    while (std::getline(iss, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line == "[Trash Info]") {
            inHeader = true;
            continue;
        }
        if (!inHeader) {
            continue;
        }
        if (line.rfind("Path=", 0) == 0) {
            outOriginal = percentDecodeTrashPath(line.substr(5));
        } else if (line.rfind("DeletionDate=", 0) == 0) {
            outDate = line.substr(13);
        }
    }
    return !outOriginal.empty();
}

}  // namespace

std::string FileOpsModel::trashBaseDir(const std::string& overrideBase) {
    if (!overrideBase.empty()) {
        return overrideBase;
    }
    const char* xdgData = std::getenv("XDG_DATA_HOME");
    if (xdgData && xdgData[0] == '/') {
        return (fs::path(xdgData) / "Trash").string();
    }
    const char* home = std::getenv("HOME");
    if (home && home[0] != '\0') {
        return (fs::path(home) / ".local" / "share" / "Trash").string();
    }
    return {};
}

std::size_t FileOpsModel::trashItemCount(const std::string& overrideBase) {
    const std::string base = trashBaseDir(overrideBase);
    if (base.empty()) {
        return 0U;
    }
    std::error_code ec;
    const fs::path filesDir = fs::path(base) / "files";
    if (!fs::is_directory(filesDir, ec) || isSymlinkNoFollow(filesDir)) {
        return 0U;
    }
    std::size_t n = 0U;
    for (fs::directory_iterator it(filesDir, fs::directory_options::skip_permission_denied, ec), end;
         !ec && it != end; it.increment(ec)) {
        ++n;
    }
    return n;
}

FileOpResult FileOpsModel::moveToTrash(const std::string& sourcePath, const std::string& overrideBase) {
    const std::string base = trashBaseDir(overrideBase);
    if (base.empty()) {
        return {false, "Trash directory unavailable (HOME/XDG_DATA_HOME unset); original left untouched."};
    }
    std::error_code ec;
    const fs::path src(sourcePath);
    const fs::path normSrc = src.lexically_normal();
    if (src.empty() || normSrc == "/" || normSrc == normSrc.root_path()) {
        return {false, "Refusing to move filesystem root to Trash."};
    }
    if (!lstatExists(src)) {
        return {false, "Source item does not exist."};
    }
    const fs::path absSrc = fs::absolute(src, ec);
    if (ec) {
        return {false, "Unable to resolve source path; original left untouched."};
    }
    const fs::path basePath(base);
    const fs::path filesDir = basePath / "files";
    const fs::path infoDir = basePath / "info";
    if (isSymlinkNoFollow(basePath) || isSymlinkNoFollow(filesDir) || isSymlinkNoFollow(infoDir)) {
        return {false, "Unsafe symlink detected in Trash directory; original left untouched."};
    }
    fs::create_directories(filesDir, ec);
    if (ec) {
        return {false, "Cannot create Trash/files directory: " + ec.message() + ". Original left untouched."};
    }
    fs::create_directories(infoDir, ec);
    if (ec) {
        return {false, "Cannot create Trash/info directory: " + ec.message() + ". Original left untouched."};
    }
#if defined(__linux__) || defined(__unix__)
    (void)::chmod(basePath.c_str(), 0700);
    (void)::chmod(filesDir.c_str(), 0700);
    (void)::chmod(infoDir.c_str(), 0700);
#endif

    // Reserve a unique ID matching both files/<id> and info/<id>.trashinfo
    const fs::path origName = src.filename();
    const std::string stem = origName.stem().string();
    const std::string ext = origName.extension().string();
    std::string chosenId;
    for (int i = 0; i <= 9999; ++i) {
        const std::string cand = (i == 0) ? origName.string() : (stem + " (" + std::to_string(i) + ")" + ext);
        if (!lstatExists(filesDir / cand) && !lstatExists(infoDir / (cand + ".trashinfo"))) {
            chosenId = cand;
            break;
        }
    }
    if (chosenId.empty()) {
        return {false, "Unable to allocate unique Trash entry; original left untouched."};
    }

    const fs::path dstData = filesDir / chosenId;
    const fs::path dstInfo = infoDir / (chosenId + ".trashinfo");
    std::ostringstream meta;
    meta << "[Trash Info]\n"
         << "Path=" << percentEncodeTrashPath(absSrc.string()) << "\n"
         << "DeletionDate=" << nowTrashIso() << "\n";
    std::string writeErr;
    if (!writeNewFileExclusive(dstInfo, meta.str(), 0600, writeErr)) {
        return {false, "Cannot create Trash metadata (" + writeErr + "); original left untouched."};
    }

    if (renameNoReplace(src, dstData, ec) == 0) {
        return {true, ""};
    }
    if (ec != std::errc::cross_device_link) {
        std::error_code rmEc;
        fs::remove(dstInfo, rmEc);
        return {false, "Could not move item to Trash (" + ec.message() + "). Original item left untouched."};
    }

    if (isSpecialNonCopyableFile(src)) {
        std::error_code rmEc;
        fs::remove(dstInfo, rmEc);
        return {false, "Refusing to copy special device/FIFO to Trash; original left untouched."};
    }
    const bool isDir = fs::is_directory(src, ec) && !isSymlinkNoFollow(src);
    std::error_code cpEc;
    if (isDir) {
        fs::copy(src, dstData, fs::copy_options::recursive | fs::copy_options::copy_symlinks, cpEc);
    } else {
        fs::copy(src, dstData, fs::copy_options::copy_symlinks, cpEc);
    }
    if (cpEc || !lstatExists(dstData)) {
        std::error_code rmEc;
        fs::remove_all(dstData, rmEc);
        fs::remove(dstInfo, rmEc);
        return {false, "Could not move item to Trash (" + (cpEc ? cpEc.message() : "copy incomplete") + "). Original item left untouched."};
    }
    std::error_code rmSrcEc;
    fs::remove_all(src, rmSrcEc);
    if (rmSrcEc) {
        return {false, "Item copied to Trash, but original could not be removed (" + rmSrcEc.message() + "). Original left intact."};
    }
    return {true, ""};
}

std::vector<TrashEntry> FileOpsModel::listTrash(const std::string& overrideBase) {
    std::vector<TrashEntry> out;
    const std::string base = trashBaseDir(overrideBase);
    if (base.empty()) {
        return out;
    }
    std::error_code ec;
    const fs::path filesDir = fs::path(base) / "files";
    const fs::path infoDir = fs::path(base) / "info";
    if (!fs::is_directory(filesDir, ec) || isSymlinkNoFollow(filesDir)) {
        return out;
    }
    for (fs::directory_iterator it(filesDir, fs::directory_options::skip_permission_denied, ec), end;
         !ec && it != end; it.increment(ec)) {
        TrashEntry e;
        e.id = it->path().filename().string();
        e.filesPath = it->path().string();
        const fs::path infoPath = infoDir / (e.id + ".trashinfo");
        e.infoPath = infoPath.string();
        (void)parseTrashInfo(infoPath, e.originalPath, e.deletionDate);
        std::error_code sec;
        const auto st = fs::symlink_status(it->path(), sec);
        e.isDirectory = (!sec && fs::is_directory(st) && !fs::is_symlink(st));
        if (!e.isDirectory && !sec && fs::is_regular_file(st)) {
            e.sizeBytes = static_cast<std::uint64_t>(fs::file_size(it->path(), sec));
            if (sec) e.sizeBytes = 0;
        }
        out.push_back(std::move(e));
    }
    std::sort(out.begin(), out.end(), [](const TrashEntry& a, const TrashEntry& b) {
        return a.deletionDate > b.deletionDate;
    });
    return out;
}

FileOpResult FileOpsModel::restoreFromTrash(const std::string& trashId, const std::string& overrideBase) {
    if (!isSafeEntryName(trashId)) {
        return {false, "Invalid Trash item identifier."};
    }
    const std::string base = trashBaseDir(overrideBase);
    if (base.empty()) {
        return {false, "Trash directory unavailable."};
    }
    const fs::path basePath(base);
    const fs::path filesDir = basePath / "files";
    const fs::path infoDir = basePath / "info";
    if (isSymlinkNoFollow(basePath) || isSymlinkNoFollow(filesDir) || isSymlinkNoFollow(infoDir)) {
        return {false, "Unsafe symlink detected in Trash directory; restore refused."};
    }
    const fs::path src = filesDir / trashId;
    const fs::path infoPath = infoDir / (trashId + ".trashinfo");
    if (!lstatExists(src) || isSymlinkNoFollow(infoPath)) {
        return {false, "Trash item or metadata missing/unsafe."};
    }
    std::string origPath, delDate;
    if (!parseTrashInfo(infoPath, origPath, delDate) || origPath.empty() || origPath[0] != '/') {
        return {false, "Missing or invalid Trash metadata; cannot determine restore location safely."};
    }
    const fs::path orig(origPath);
    if (hasDotDotSegment(orig)) {
        return {false, "Refusing unsafe restore path containing traversal segment."};
    }
    const fs::path parent = orig.parent_path();
    if (parent.empty() || hasParentSymlinkComponent(orig)) {
        return {false, "Refusing restore through symlinked parent directory."};
    }
    std::error_code ec;
    fs::create_directories(parent, ec);
    if (ec) {
        return {false, "Cannot recreate original folder: " + ec.message()};
    }
    const fs::path dst = uniqueDestination(parent, orig.filename());
    if (renameNoReplace(src, dst, ec) != 0) {
        if (ec != std::errc::cross_device_link) {
            return {false, "Restore failed (" + ec.message() + "). Item kept in Trash."};
        }
        const bool isDir = fs::is_directory(src, ec) && !isSymlinkNoFollow(src);
        std::error_code cpEc;
        if (isDir) {
            fs::copy(src, dst, fs::copy_options::recursive | fs::copy_options::copy_symlinks, cpEc);
        } else {
            fs::copy(src, dst, fs::copy_options::copy_symlinks, cpEc);
        }
        if (cpEc) {
            std::error_code rmEc;
            fs::remove_all(dst, rmEc);
            return {false, "Restore failed: " + cpEc.message() + ". Item kept in Trash."};
        }
        std::error_code rmTrashEc;
        fs::remove_all(src, rmTrashEc);
        if (rmTrashEc) {
            return {false, "Restored copy created, but Trash entry could not be removed."};
        }
    }
    std::error_code rmInfoEc;
    if (!fs::remove(infoPath, rmInfoEc) && rmInfoEc) {
        return {false, "Item restored, but Trash metadata could not be removed (" + rmInfoEc.message() + ")."};
    }
    return {true, ""};
}

FileOpResult FileOpsModel::emptyTrash(const std::string& overrideBase) {
    const std::string base = trashBaseDir(overrideBase);
    if (base.empty()) {
        return {false, "Trash directory unavailable."};
    }
    const fs::path basePath(base);
    if (isSymlinkNoFollow(basePath)) {
        return {false, "Refusing to follow symlink Trash directory."};
    }
    std::error_code ec;
    for (const char* sub : {"files", "info"}) {
        const fs::path dir = basePath / sub;
        if (isSymlinkNoFollow(dir)) {
            return {false, "Refusing to follow symlink Trash subdirectory."};
        }
        if (!fs::is_directory(dir, ec)) {
            continue;
        }
#if defined(__linux__) || defined(__unix__)
        const int fd = ::open(dir.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        if (fd < 0) {
            return {false, "Refusing unsafe Trash subdirectory."};
        }
        ::close(fd);
#endif
        for (fs::directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec), end;
             !ec && it != end; it.increment(ec)) {
            std::error_code rmEc;
            fs::remove_all(it->path(), rmEc);
            if (rmEc) {
                return {false, "Failed clearing Trash entry \"" + it->path().filename().string() + "\": " + rmEc.message()};
            }
        }
    }
    return {true, ""};
}

FileOpResult FileOpsModel::removeEntryRecursive(const std::string& targetPath) {
    if (targetPath.empty()) {
        return {false, "Refusing to remove empty path"};
    }
    const fs::path target(targetPath);
    const fs::path norm = target.lexically_normal();
    if (norm.empty() || norm == "/" || norm == "/." || norm == "/.." || norm == target.root_path()) {
        return {false, "Refusing to remove filesystem root"};
    }
    if (!lstatExists(target)) {
        return {false, "Target item does not exist"};
    }
    std::error_code ec;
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

}  // namespace girishell
