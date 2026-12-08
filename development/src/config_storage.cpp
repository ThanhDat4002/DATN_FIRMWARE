#include "datn/config_storage.hpp"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <stdexcept>
#include <vector>

#include "datn/json_utils.hpp"
#include "datn/logger.hpp"
#include "datn/posix_fs.hpp"
#include "datn/sha256.hpp"
#include "datn/validators.hpp"

namespace datn {

namespace {

void fsync_directory(const std::string& dir) {
    const int dir_fd = ::open(dir.c_str(), O_RDONLY);
    if (dir_fd < 0) {
        return;
    }
    (void)::fsync(dir_fd);
    ::close(dir_fd);
}

}  // namespace

std::string default_utc_iso_now() {
    const auto now = std::chrono::system_clock::now();
    const std::time_t t = std::chrono::system_clock::to_time_t(now);
    std::tm utc_tm{};
    gmtime_r(&t, &utc_tm);
    std::ostringstream oss;
    oss << std::put_time(&utc_tm, "%Y-%m-%dT%H:%M:%SZ");
    return oss.str();
}

std::string compute_config_checksum(int schema_version,
                                    const std::string& ssid,
                                    const std::string& password,
                                    const std::string& updated_at) {
    // Canonical sorted-key JSON matching D-009 integrity verification.
    std::ostringstream canonical;
    canonical << "{\"password\":" << json_quote(password)
              << ",\"schema_version\":" << schema_version
              << ",\"ssid\":" << json_quote(ssid)
              << ",\"updated_at\":" << json_quote(updated_at) << "}";
    return sha256_hex(canonical.str());
}

FileConfigStorage::FileConfigStorage(std::string file_path, UtcTimestampFn utc_now)
    : file_path_(std::move(file_path)), utc_now_(std::move(utc_now)) {}

bool FileConfigStorage::exists() const {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    return posix_fs::is_regular_file(file_path_);
}

std::optional<StoredWiFiConfig> FileConfigStorage::load() const {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (!posix_fs::path_exists(file_path_)) {
        return std::nullopt;
    }

    std::ifstream ifs(file_path_, std::ios::binary);
    if (!ifs.is_open()) {
        Logger::instance().warn("datn.config_storage",
                                "Stored WiFi config at " + file_path_ +
                                    " cannot be opened; treating as unconfigured.");
        return std::nullopt;
    }

    std::ostringstream ss;
    ss << ifs.rdbuf();
    const std::string raw = ss.str();

    const auto parsed = parse_flat_json_object(raw);
    if (!parsed.has_value()) {
        Logger::instance().warn("datn.config_storage",
                                "Stored WiFi config at " + file_path_ +
                                    " is invalid JSON; treating as unconfigured.");
        return std::nullopt;
    }

    const auto schema_version = json_get_int(*parsed, "schema_version");
    const auto ssid = json_get_string(*parsed, "ssid");
    const auto password = json_get_string(*parsed, "password");
    const auto updated_at = json_get_string(*parsed, "updated_at");
    const auto checksum = json_get_string(*parsed, "checksum");

    if (!schema_version.has_value() || *schema_version != kConfigSchemaVersion ||
        !ssid.has_value() || !password.has_value() || !updated_at.has_value() ||
        trim_whitespace(*updated_at).empty() || !checksum.has_value() ||
        trim_whitespace(*checksum).empty()) {
        Logger::instance().warn("datn.config_storage",
                                "Stored WiFi config at " + file_path_ +
                                    " has missing/malformed fields; treating as unconfigured.");
        return std::nullopt;
    }

    const std::string expected = compute_config_checksum(
        static_cast<int>(*schema_version), *ssid, *password, *updated_at);
    if (!constant_time_equal(*checksum, expected)) {
        Logger::instance().warn("datn.config_storage",
                                "Stored WiFi config at " + file_path_ +
                                    " failed SHA-256 checksum; treating as unconfigured.");
        return std::nullopt;
    }

    try {
        auto [clean_ssid, clean_password] = validate_wifi_credentials(*ssid, *password);
        if (clean_ssid != *ssid) {
            Logger::instance().warn("datn.config_storage",
                                    "Stored WiFi config has non-canonical SSID; ignoring.");
            return std::nullopt;
        }
        return StoredWiFiConfig{
            clean_ssid,
            clean_password,
            *updated_at,
            *checksum,
            static_cast<int>(*schema_version),
        };
    } catch (const ValidationError&) {
        Logger::instance().warn("datn.config_storage",
                                "Stored WiFi config at " + file_path_ +
                                    " failed credential validation; treating as unconfigured.");
        return std::nullopt;
    }
}

void FileConfigStorage::write_temp_file(int fd, const std::string& payload) {
    std::size_t written = 0;
    while (written < payload.size()) {
        const ssize_t n = ::write(fd, payload.data() + written, payload.size() - written);
        if (n < 0) {
            if (errno == EINTR) continue;
            throw std::runtime_error(std::string("Write failed: ") + std::strerror(errno));
        }
        written += static_cast<std::size_t>(n);
    }
    if (::fsync(fd) != 0) {
        throw std::runtime_error(std::string("fsync failed: ") + std::strerror(errno));
    }
}

void FileConfigStorage::atomic_replace(const std::string& tmp_path,
                                       const std::string& target_path) {
    if (::rename(tmp_path.c_str(), target_path.c_str()) != 0) {
        throw std::runtime_error(std::string("Atomic rename failed: ") + std::strerror(errno));
    }
}

bool FileConfigStorage::save(const WiFiCredentials& credentials) {
    auto [clean_ssid, clean_password] =
        validate_wifi_credentials(credentials.ssid, credentials.password);

    std::lock_guard<std::recursive_mutex> lock(mutex_);
    const auto existing = load();
    if (existing.has_value() && existing->ssid == clean_ssid &&
        existing->password == clean_password) {
        Logger::instance().info("datn.config_storage",
                                "WiFi configuration unchanged for SSID '" + clean_ssid +
                                    "'; skipping Flash write.");
        return false;
    }

    const std::string updated_at = utc_now_();
    const std::string checksum =
        compute_config_checksum(kConfigSchemaVersion, clean_ssid, clean_password, updated_at);

    std::ostringstream payload;
    payload << "{\n"
            << "  \"schema_version\": " << kConfigSchemaVersion << ",\n"
            << "  \"ssid\": " << json_quote(clean_ssid) << ",\n"
            << "  \"password\": " << json_quote(clean_password) << ",\n"
            << "  \"updated_at\": " << json_quote(updated_at) << ",\n"
            << "  \"checksum\": " << json_quote(checksum) << "\n"
            << "}\n";
    const std::string payload_str = payload.str();

    const std::string raw_parent = posix_fs::parent_directory(file_path_);
    const std::string parent_dir = raw_parent.empty() ? "." : raw_parent;
    posix_fs::create_directories(parent_dir);

    const std::string tmpl =
        posix_fs::join_path(parent_dir, "." + posix_fs::base_filename(file_path_) + ".XXXXXX");
    std::vector<char> tmpl_buf(tmpl.begin(), tmpl.end());
    tmpl_buf.push_back('\0');

    const int tmp_fd = ::mkstemp(tmpl_buf.data());
    if (tmp_fd < 0) {
        throw std::runtime_error(std::string("mkstemp failed: ") + std::strerror(errno));
    }
    const std::string tmp_path(tmpl_buf.data());

    bool fd_open = true;
    try {
        (void)::fchmod(tmp_fd, 0600);
        write_temp_file(tmp_fd, payload_str);
        if (::close(tmp_fd) != 0) {
            fd_open = false;
            throw std::runtime_error(std::string("close failed: ") + std::strerror(errno));
        }
        fd_open = false;

        atomic_replace(tmp_path, file_path_);
        fsync_directory(parent_dir);
    } catch (...) {
        if (fd_open) {
            ::close(tmp_fd);
        }
        ::unlink(tmp_path.c_str());
        throw;
    }

    Logger::instance().info("datn.config_storage",
                            "Saved WiFi configuration for SSID '" + clean_ssid + "' to " +
                                file_path_ + ".");
    return true;
}

bool FileConfigStorage::clear() {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (!posix_fs::path_exists(file_path_)) {
        return false;
    }
    if (::unlink(file_path_.c_str()) != 0) {
        throw std::runtime_error(std::string("Failed to delete config file: ") +
                                 std::strerror(errno));
    }
    const std::string raw_parent = posix_fs::parent_directory(file_path_);
    const std::string parent_dir = raw_parent.empty() ? "." : raw_parent;
    fsync_directory(parent_dir);
    Logger::instance().info("datn.config_storage",
                            "Cleared stored WiFi configuration at " + file_path_ + ".");
    return true;
}

}  // namespace datn
