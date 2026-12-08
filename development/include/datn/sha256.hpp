#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace datn {

// Standard FIPS 180-4 SHA-256 returning a 64-character lowercase hex digest.
std::string sha256_hex(const std::string& data);
std::string sha256_hex(const std::uint8_t* data, std::size_t len);

// Constant-time string comparison for integrity checksum verification.
bool constant_time_equal(const std::string& a, const std::string& b);

}  // namespace datn
