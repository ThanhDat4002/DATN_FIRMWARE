#pragma once

#include <fstream>
#include <mutex>
#include <optional>
#include <string>

namespace datn {

enum class LogLevel {
    Debug = 0,
    Info = 1,
    Warn = 2,
    Error = 3,
};

LogLevel parse_log_level(const std::string& level_str);
std::string to_string(LogLevel level);

// Redacts sensitive key-value pairs (password, passwd, psk, passphrase, secret, token).
std::string redact_sensitive_text(const std::string& text);

class Logger {
public:
    static Logger& instance();

    void configure(LogLevel level, const std::optional<std::string>& log_file = std::nullopt);
    void set_max_file_size_bytes(std::size_t max_bytes);
    std::size_t max_file_size_bytes() const;
    void set_level(LogLevel level);
    LogLevel level() const;
    void set_console_enabled(bool enabled);

    void log(LogLevel level, const std::string& component, const std::string& message);
    void debug(const std::string& component, const std::string& message);
    void info(const std::string& component, const std::string& message);
    void warn(const std::string& component, const std::string& message);
    void error(const std::string& component, const std::string& message);

    void flush();

private:
    Logger() = default;
    void rotate_if_needed_locked(std::size_t incoming_bytes);

    mutable std::mutex mutex_;
    LogLevel level_ = LogLevel::Info;
    bool console_enabled_ = true;
    std::string log_file_path_;
    std::size_t max_file_size_bytes_ = 256 * 1024;
    std::size_t current_file_size_bytes_ = 0;
    std::ofstream file_stream_;
};

}  // namespace datn
