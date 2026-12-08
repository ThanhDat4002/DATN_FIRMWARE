#pragma once

#include <cerrno>
#include <cstddef>
#include <cstring>
#include <stdexcept>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

namespace datn {
namespace posix_fs {

inline bool path_exists(const std::string& path) {
    if (path.empty()) return false;
    struct stat st {};
    return ::stat(path.c_str(), &st) == 0;
}

inline bool is_regular_file(const std::string& path) {
    if (path.empty()) return false;
    struct stat st {};
    if (::stat(path.c_str(), &st) != 0) return false;
    return S_ISREG(st.st_mode);
}

inline bool is_directory(const std::string& path) {
    if (path.empty()) return false;
    struct stat st {};
    if (::stat(path.c_str(), &st) != 0) return false;
    return S_ISDIR(st.st_mode);
}

inline std::size_t file_size_bytes(const std::string& path) {
    if (path.empty()) return 0;
    struct stat st {};
    if (::stat(path.c_str(), &st) != 0 || st.st_size < 0) return 0;
    return static_cast<std::size_t>(st.st_size);
}

inline std::string parent_directory(const std::string& path) {
    if (path.empty()) return "";
    std::size_t end = path.size();
    while (end > 1 && path[end - 1] == '/') {
        --end;
    }
    const auto slash = path.find_last_of('/', end - 1);
    if (slash == std::string::npos) return "";
    if (slash == 0) return "/";
    return path.substr(0, slash);
}

inline std::string base_filename(const std::string& path) {
    if (path.empty()) return "";
    std::size_t end = path.size();
    while (end > 1 && path[end - 1] == '/') {
        --end;
    }
    const auto slash = path.find_last_of('/', end - 1);
    if (slash == std::string::npos) return path.substr(0, end);
    return path.substr(slash + 1, end - slash - 1);
}

inline std::string join_path(const std::string& dir, const std::string& name) {
    if (dir.empty()) return name;
    if (name.empty()) return dir;
    if (dir.back() == '/') return dir + name;
    return dir + "/" + name;
}

inline bool create_directories_noexcept(const std::string& dir_path, mode_t mode = 0755) {
    if (dir_path.empty() || dir_path == "." || dir_path == "/") return true;
    if (is_directory(dir_path)) return true;

    std::string cur;
    std::size_t pos = 0;
    if (dir_path[0] == '/') {
        cur = "/";
        pos = 1;
    }

    while (pos < dir_path.size()) {
        const auto next = dir_path.find('/', pos);
        const std::string part = (next == std::string::npos)
                                     ? dir_path.substr(pos)
                                     : dir_path.substr(pos, next - pos);
        pos = (next == std::string::npos) ? dir_path.size() : next + 1;
        if (part.empty() || part == ".") continue;

        cur = (cur.empty() || cur == "/") ? (cur + part) : (cur + "/" + part);
        if (::mkdir(cur.c_str(), mode) != 0) {
            if (errno == EEXIST && is_directory(cur)) {
                continue;
            }
            return false;
        }
    }
    return true;
}

inline void create_directories(const std::string& dir_path, mode_t mode = 0755) {
    if (!create_directories_noexcept(dir_path, mode)) {
        throw std::runtime_error("Failed to create directory '" + dir_path +
                                 "': " + std::strerror(errno));
    }
}

inline bool remove_file_noexcept(const std::string& path) {
    if (path.empty()) return false;
    return ::unlink(path.c_str()) == 0;
}

}  // namespace posix_fs
}  // namespace datn
