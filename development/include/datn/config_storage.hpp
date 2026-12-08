#pragma once

#include <functional>
#include <mutex>
#include <optional>
#include <string>

#include "datn/wifi_interface.hpp"

namespace datn {

constexpr int kConfigSchemaVersion = 1;

struct StoredWiFiConfig {
    std::string ssid;
    std::string password;
    std::string updated_at;
    std::string checksum;
    int schema_version = kConfigSchemaVersion;

    WiFiCredentials to_credentials() const { return WiFiCredentials{ssid, password}; }

    std::string safe_summary() const {
        const std::string masked = password.empty() ? "<empty>" : "***REDACTED***";
        const std::string short_sum =
            checksum.size() >= 12 ? checksum.substr(0, 12) + "..." : checksum;
        return "StoredWiFiConfig(ssid='" + ssid + "', password=" + masked +
               ", updated_at='" + updated_at + "', checksum=" + short_sum + ")";
    }
};

std::string compute_config_checksum(int schema_version,
                                    const std::string& ssid,
                                    const std::string& password,
                                    const std::string& updated_at);

std::string default_utc_iso_now();

class ConfigStorageInterface {
public:
    virtual ~ConfigStorageInterface() = default;
    virtual std::optional<StoredWiFiConfig> load() const = 0;
    // Returns true if written, false if skipped because unchanged.
    virtual bool save(const WiFiCredentials& credentials) = 0;
    virtual bool clear() = 0;
    virtual bool exists() const = 0;
};

class FileConfigStorage : public ConfigStorageInterface {
public:
    using UtcTimestampFn = std::function<std::string()>;

    explicit FileConfigStorage(std::string file_path,
                               UtcTimestampFn utc_now = default_utc_iso_now);

    const std::string& file_path() const { return file_path_; }

    std::optional<StoredWiFiConfig> load() const override;
    bool save(const WiFiCredentials& credentials) override;
    bool clear() override;
    bool exists() const override;

protected:
    // Protected virtual seams for deterministic fault-injection testing.
    virtual void write_temp_file(int fd, const std::string& payload);
    virtual void atomic_replace(const std::string& tmp_path, const std::string& target_path);

private:
    std::string file_path_;
    UtcTimestampFn utc_now_;
    mutable std::recursive_mutex mutex_;
};

}  // namespace datn
