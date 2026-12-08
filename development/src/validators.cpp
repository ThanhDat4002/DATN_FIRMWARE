#include "datn/validators.hpp"

#include <cctype>

namespace datn {

namespace {

bool contains_control_chars(const std::string& value) {
    for (unsigned char ch : value) {
        if (ch < 32u || ch == 127u) {
            return true;
        }
    }
    return false;
}

bool is_valid_utf8(const std::string& s) {
    std::size_t i = 0;
    while (i < s.size()) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        if (c <= 0x7Fu) {
            ++i;
        } else if ((c & 0xE0u) == 0xC0u) {
            if (i + 1 >= s.size() || (static_cast<unsigned char>(s[i + 1]) & 0xC0u) != 0x80u ||
                c < 0xC2u) {
                return false;
            }
            i += 2;
        } else if ((c & 0xF0u) == 0xE0u) {
            if (i + 2 >= s.size() || (static_cast<unsigned char>(s[i + 1]) & 0xC0u) != 0x80u ||
                (static_cast<unsigned char>(s[i + 2]) & 0xC0u) != 0x80u) {
                return false;
            }
            i += 3;
        } else if ((c & 0xF8u) == 0xF0u) {
            if (i + 3 >= s.size() || (static_cast<unsigned char>(s[i + 1]) & 0xC0u) != 0x80u ||
                (static_cast<unsigned char>(s[i + 2]) & 0xC0u) != 0x80u ||
                (static_cast<unsigned char>(s[i + 3]) & 0xC0u) != 0x80u || c > 0xF4u) {
                return false;
            }
            i += 4;
        } else {
            return false;
        }
    }
    return true;
}

}  // namespace

std::string trim_whitespace(const std::string& value) {
    std::size_t start = 0;
    while (start < value.size() && std::isspace(static_cast<unsigned char>(value[start]))) {
        ++start;
    }
    std::size_t end = value.size();
    while (end > start && std::isspace(static_cast<unsigned char>(value[end - 1]))) {
        --end;
    }
    return value.substr(start, end - start);
}

std::pair<std::string, std::string> validate_wifi_credentials(
    const std::string& ssid,
    const std::string& password,
    std::optional<bool> secured) {
    if (!is_valid_utf8(ssid)) {
        throw ValidationError("Tên mạng WiFi (SSID) chứa dữ liệu UTF-8 không hợp lệ.");
    }

    const std::string clean_ssid = trim_whitespace(ssid);
    if (clean_ssid.empty()) {
        throw ValidationError("Vui lòng nhập hoặc chọn tên mạng WiFi (SSID).");
    }

    if (contains_control_chars(clean_ssid)) {
        throw ValidationError("Tên mạng WiFi (SSID) chứa ký tự không hợp lệ.");
    }

    if (clean_ssid.size() > kMaxSsidBytes) {
        throw ValidationError("Tên mạng WiFi (SSID) không được vượt quá 32 byte.");
    }

    if (!is_valid_utf8(password) || contains_control_chars(password)) {
        throw ValidationError("Mật khẩu WiFi chứa ký tự điều khiển không hợp lệ.");
    }

    if (secured.has_value() && *secured && password.empty()) {
        throw ValidationError("Mạng WiFi có bảo mật yêu cầu nhập mật khẩu (8–63 ký tự).");
    }

    if (!password.empty() &&
        (password.size() < kMinWpaPasswordLen || password.size() > kMaxWpaPasswordLen)) {
        throw ValidationError(
            "Mật khẩu WiFi phải có độ dài từ 8 đến 63 ký tự (hoặc để trống với mạng mở).");
    }

    return {clean_ssid, password};
}

}  // namespace datn
