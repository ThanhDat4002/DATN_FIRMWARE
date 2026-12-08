#include "datn/logger.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <stdexcept>

#include "datn/posix_fs.hpp"

namespace datn {

namespace {

std::string to_upper_copy(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
        return static_cast<char>(std::toupper(c));
    });
    return s;
}

std::string to_lower_copy(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return s;
}

bool is_ident_char(char c) {
    return std::isalnum(static_cast<unsigned char>(c)) || c == '_';
}

std::string format_local_timestamp() {
    const auto now = std::chrono::system_clock::now();
    const std::time_t t = std::chrono::system_clock::to_time_t(now);
    std::tm local_tm{};
    localtime_r(&t, &local_tm);
    std::ostringstream oss;
    oss << std::put_time(&local_tm, "%Y-%m-%d %H:%M:%S");
    return oss.str();
}

}  // namespace

LogLevel parse_log_level(const std::string& level_str) {
    const std::string up = to_upper_copy(level_str);
    if (up == "DEBUG") return LogLevel::Debug;
    if (up == "INFO") return LogLevel::Info;
    if (up == "WARN" || up == "WARNING") return LogLevel::Warn;
    if (up == "ERROR" || up == "CRITICAL") return LogLevel::Error;
    throw std::invalid_argument("Unsupported log level: " + level_str);
}

std::string to_string(LogLevel level) {
    switch (level) {
        case LogLevel::Debug:
            return "DEBUG";
        case LogLevel::Info:
            return "INFO";
        case LogLevel::Warn:
            return "WARNING";
        case LogLevel::Error:
            return "ERROR";
    }
    return "INFO";
}

std::string redact_sensitive_text(const std::string& text) {
    static constexpr std::array<const char*, 6> kKeys = {
        "passphrase", "password", "passwd", "secret", "token", "psk",
    };

    const std::string lower = to_lower_copy(text);
    std::string out;
    out.reserve(text.size());

    std::size_t i = 0;
    while (i < text.size()) {
        bool matched = false;
        if (i == 0 || !is_ident_char(text[i - 1])) {
            for (const char* key_cstr : kKeys) {
                const std::string key(key_cstr);
                if (i + key.size() <= lower.size() &&
                    lower.compare(i, key.size(), key) == 0) {
                    std::size_t j = i + key.size();
                    while (j < text.size() && (text[j] == ' ' || text[j] == '\t')) {
                        ++j;
                    }
                    if (j < text.size() && (text[j] == '=' || text[j] == ':')) {
                        ++j;
                        while (j < text.size() && (text[j] == ' ' || text[j] == '\t')) {
                            ++j;
                        }
                        if (j < text.size()) {
                            out.append(text, i, j - i);
                            if (text[j] == '"' || text[j] == '\'') {
                                const char quote = text[j++];
                                while (j < text.size() && text[j] != quote) {
                                    if (text[j] == '\\' && j + 1 < text.size()) {
                                        j += 2;
                                    } else {
                                        ++j;
                                    }
                                }
                                if (j < text.size() && text[j] == quote) {
                                    ++j;
                                }
                            } else {
                                while (j < text.size() &&
                                       !std::isspace(static_cast<unsigned char>(text[j])) &&
                                       text[j] != ',' && text[j] != ';' && text[j] != ')' &&
                                       text[j] != '}') {
                                    ++j;
                                }
                            }
                            out.append("***REDACTED***");
                            i = j;
                            matched = true;
                            break;
                        }
                    }
                }
            }
        }
        if (!matched) {
            out.push_back(text[i]);
            ++i;
        }
    }
    return out;
}

Logger& Logger::instance() {
    static Logger logger;
    return logger;
}

void Logger::configure(LogLevel level, const std::optional<std::string>& log_file) {
    std::lock_guard<std::mutex> lock(mutex_);
    level_ = level;
    if (file_stream_.is_open()) {
        file_stream_.flush();
        file_stream_.close();
    }
    log_file_path_.clear();
    current_file_size_bytes_ = 0;
    if (log_file.has_value() && !log_file->empty()) {
        const std::string parent = posix_fs::parent_directory(*log_file);
        if (!parent.empty()) {
            posix_fs::create_directories(parent);
        }
        file_stream_.open(*log_file, std::ios::out | std::ios::app);
        if (!file_stream_.is_open()) {
            throw std::runtime_error("Failed to open log file: " + *log_file);
        }
        log_file_path_ = *log_file;
        current_file_size_bytes_ = posix_fs::file_size_bytes(log_file_path_);
    }
}

void Logger::set_max_file_size_bytes(std::size_t max_bytes) {
    std::lock_guard<std::mutex> lock(mutex_);
    max_file_size_bytes_ = max_bytes;
}

std::size_t Logger::max_file_size_bytes() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return max_file_size_bytes_;
}

void Logger::rotate_if_needed_locked(std::size_t incoming_bytes) {
    if (!file_stream_.is_open() || log_file_path_.empty() || max_file_size_bytes_ == 0) {
        return;
    }
    if (current_file_size_bytes_ == 0 ||
        current_file_size_bytes_ + incoming_bytes <= max_file_size_bytes_) {
        return;
    }
    file_stream_.flush();
    file_stream_.close();
    const std::string backup_path = log_file_path_ + ".1";
    (void)::rename(log_file_path_.c_str(), backup_path.c_str());
    file_stream_.open(log_file_path_, std::ios::out | std::ios::trunc);
    current_file_size_bytes_ = 0;
}

void Logger::set_level(LogLevel level) {
    std::lock_guard<std::mutex> lock(mutex_);
    level_ = level;
}

LogLevel Logger::level() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return level_;
}

void Logger::set_console_enabled(bool enabled) {
    std::lock_guard<std::mutex> lock(mutex_);
    console_enabled_ = enabled;
}

void Logger::log(LogLevel level, const std::string& component, const std::string& message) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (static_cast<int>(level) < static_cast<int>(level_)) {
        return;
    }

    const std::string safe_msg = redact_sensitive_text(message);
    std::ostringstream line;
    line << format_local_timestamp() << " | " << std::left << std::setw(8) << to_string(level)
         << " | " << component << " | " << safe_msg << "\n";
    const std::string formatted = line.str();

    if (console_enabled_) {
        std::cout << formatted << std::flush;
    }
    if (file_stream_.is_open()) {
        rotate_if_needed_locked(formatted.size());
        if (file_stream_.is_open()) {
            file_stream_ << formatted << std::flush;
            current_file_size_bytes_ += formatted.size();
        }
    }
}

void Logger::debug(const std::string& component, const std::string& message) {
    log(LogLevel::Debug, component, message);
}

void Logger::info(const std::string& component, const std::string& message) {
    log(LogLevel::Info, component, message);
}

void Logger::warn(const std::string& component, const std::string& message) {
    log(LogLevel::Warn, component, message);
}

void Logger::error(const std::string& component, const std::string& message) {
    log(LogLevel::Error, component, message);
}

void Logger::flush() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (console_enabled_) {
        std::cout.flush();
    }
    if (file_stream_.is_open()) {
        file_stream_.flush();
    }
}

}  // namespace datn
