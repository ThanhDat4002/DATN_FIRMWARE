#pragma once

#include <optional>
#include <stdexcept>
#include <string>
#include <utility>

namespace datn {

constexpr std::size_t kMaxSsidBytes = 32;
constexpr std::size_t kMinWpaPasswordLen = 8;
constexpr std::size_t kMaxWpaPasswordLen = 63;

class ValidationError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// Validates SSID (non-empty, <= 32 UTF-8 bytes, no control chars) and password
// (empty for open network or 8..63 chars, no control chars).
// Never includes the raw password in error messages.
std::pair<std::string, std::string> validate_wifi_credentials(
    const std::string& ssid,
    const std::string& password,
    std::optional<bool> secured = std::nullopt);

std::string trim_whitespace(const std::string& value);

}  // namespace datn
