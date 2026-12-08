#include "datn/json_utils.hpp"

#include <cctype>
#include <cmath>
#include <cstdlib>
#include <iomanip>
#include <sstream>

namespace datn {

std::string json_escape(const std::string& input) {
    std::ostringstream oss;
    for (unsigned char ch : input) {
        switch (ch) {
            case '"':
                oss << "\\\"";
                break;
            case '\\':
                oss << "\\\\";
                break;
            case '\b':
                oss << "\\b";
                break;
            case '\f':
                oss << "\\f";
                break;
            case '\n':
                oss << "\\n";
                break;
            case '\r':
                oss << "\\r";
                break;
            case '\t':
                oss << "\\t";
                break;
            default:
                if (ch < 0x20u) {
                    oss << "\\u00" << std::hex << std::setw(2) << std::setfill('0')
                        << static_cast<int>(ch) << std::dec;
                } else {
                    oss << static_cast<char>(ch);
                }
                break;
        }
    }
    return oss.str();
}

std::string json_quote(const std::string& input) {
    return "\"" + json_escape(input) + "\"";
}

namespace {

class FlatJsonParser {
public:
    explicit FlatJsonParser(const std::string& text) : s_(text) {}

    std::optional<JsonObject> parse() {
        skip_ws();
        if (pos_ >= s_.size() || s_[pos_] != '{') {
            return std::nullopt;
        }
        ++pos_;
        JsonObject obj;
        skip_ws();
        if (pos_ < s_.size() && s_[pos_] == '}') {
            ++pos_;
            skip_ws();
            return pos_ == s_.size() ? std::optional<JsonObject>(obj) : std::nullopt;
        }

        while (true) {
            skip_ws();
            auto key = parse_string();
            if (!key.has_value()) {
                return std::nullopt;
            }
            skip_ws();
            if (pos_ >= s_.size() || s_[pos_] != ':') {
                return std::nullopt;
            }
            ++pos_;
            skip_ws();
            auto val = parse_primitive();
            if (!val.has_value()) {
                return std::nullopt;
            }
            obj[*key] = *val;
            skip_ws();
            if (pos_ >= s_.size()) {
                return std::nullopt;
            }
            if (s_[pos_] == '}') {
                ++pos_;
                break;
            }
            if (s_[pos_] != ',') {
                return std::nullopt;
            }
            ++pos_;
        }

        skip_ws();
        if (pos_ != s_.size()) {
            return std::nullopt;
        }
        return obj;
    }

private:
    const std::string& s_;
    std::size_t pos_ = 0;

    void skip_ws() {
        while (pos_ < s_.size() &&
               (s_[pos_] == ' ' || s_[pos_] == '\t' || s_[pos_] == '\r' || s_[pos_] == '\n')) {
            ++pos_;
        }
    }

    static bool append_utf8(std::string& out, unsigned int cp) {
        if (cp <= 0x7Fu) {
            out.push_back(static_cast<char>(cp));
        } else if (cp <= 0x7FFu) {
            out.push_back(static_cast<char>(0xC0u | (cp >> 6)));
            out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
        } else if (cp <= 0xFFFFu) {
            out.push_back(static_cast<char>(0xE0u | (cp >> 12)));
            out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
            out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
        } else {
            return false;
        }
        return true;
    }

    std::optional<std::string> parse_string() {
        if (pos_ >= s_.size() || s_[pos_] != '"') {
            return std::nullopt;
        }
        ++pos_;
        std::string out;
        while (pos_ < s_.size()) {
            const unsigned char ch = static_cast<unsigned char>(s_[pos_++]);
            if (ch == '"') {
                return out;
            }
            if (ch < 0x20u) {
                return std::nullopt;
            }
            if (ch == '\\') {
                if (pos_ >= s_.size()) {
                    return std::nullopt;
                }
                const char esc = s_[pos_++];
                switch (esc) {
                    case '"':
                        out.push_back('"');
                        break;
                    case '\\':
                        out.push_back('\\');
                        break;
                    case '/':
                        out.push_back('/');
                        break;
                    case 'b':
                        out.push_back('\b');
                        break;
                    case 'f':
                        out.push_back('\f');
                        break;
                    case 'n':
                        out.push_back('\n');
                        break;
                    case 'r':
                        out.push_back('\r');
                        break;
                    case 't':
                        out.push_back('\t');
                        break;
                    case 'u': {
                        if (pos_ + 4 > s_.size()) {
                            return std::nullopt;
                        }
                        unsigned int cp = 0;
                        for (int i = 0; i < 4; ++i) {
                            const char h = s_[pos_++];
                            cp <<= 4;
                            if (h >= '0' && h <= '9') {
                                cp |= static_cast<unsigned int>(h - '0');
                            } else if (h >= 'a' && h <= 'f') {
                                cp |= static_cast<unsigned int>(10 + h - 'a');
                            } else if (h >= 'A' && h <= 'F') {
                                cp |= static_cast<unsigned int>(10 + h - 'A');
                            } else {
                                return std::nullopt;
                            }
                        }
                        if (!append_utf8(out, cp)) {
                            return std::nullopt;
                        }
                        break;
                    }
                    default:
                        return std::nullopt;
                }
            } else {
                out.push_back(static_cast<char>(ch));
            }
        }
        return std::nullopt;
    }

    std::optional<JsonPrimitive> parse_primitive() {
        if (pos_ >= s_.size()) {
            return std::nullopt;
        }
        const char ch = s_[pos_];
        if (ch == '"') {
            auto str = parse_string();
            if (!str.has_value()) {
                return std::nullopt;
            }
            return JsonPrimitive(*str);
        }
        if (s_.compare(pos_, 4, "true") == 0) {
            pos_ += 4;
            return JsonPrimitive(true);
        }
        if (s_.compare(pos_, 5, "false") == 0) {
            pos_ += 5;
            return JsonPrimitive(false);
        }
        if (s_.compare(pos_, 4, "null") == 0) {
            pos_ += 4;
            return JsonPrimitive(nullptr);
        }
        if (ch == '-' || std::isdigit(static_cast<unsigned char>(ch))) {
            const std::size_t start = pos_;
            bool is_float = false;
            if (s_[pos_] == '-') {
                ++pos_;
            }
            if (pos_ >= s_.size() || !std::isdigit(static_cast<unsigned char>(s_[pos_]))) {
                return std::nullopt;
            }
            while (pos_ < s_.size() && std::isdigit(static_cast<unsigned char>(s_[pos_]))) {
                ++pos_;
            }
            if (pos_ < s_.size() && s_[pos_] == '.') {
                is_float = true;
                ++pos_;
                if (pos_ >= s_.size() || !std::isdigit(static_cast<unsigned char>(s_[pos_]))) {
                    return std::nullopt;
                }
                while (pos_ < s_.size() && std::isdigit(static_cast<unsigned char>(s_[pos_]))) {
                    ++pos_;
                }
            }
            if (pos_ < s_.size() && (s_[pos_] == 'e' || s_[pos_] == 'E')) {
                is_float = true;
                ++pos_;
                if (pos_ < s_.size() && (s_[pos_] == '+' || s_[pos_] == '-')) {
                    ++pos_;
                }
                if (pos_ >= s_.size() || !std::isdigit(static_cast<unsigned char>(s_[pos_]))) {
                    return std::nullopt;
                }
                while (pos_ < s_.size() && std::isdigit(static_cast<unsigned char>(s_[pos_]))) {
                    ++pos_;
                }
            }
            const std::string token = s_.substr(start, pos_ - start);
            try {
                if (is_float) {
                    const double val = std::stod(token);
                    if (!std::isfinite(val)) {
                        return std::nullopt;
                    }
                    return JsonPrimitive(val);
                }
                return JsonPrimitive(std::stoll(token));
            } catch (...) {
                return std::nullopt;
            }
        }
        return std::nullopt;
    }
};

}  // namespace

std::optional<JsonObject> parse_flat_json_object(const std::string& text) {
    FlatJsonParser parser(text);
    return parser.parse();
}

std::optional<std::string> json_get_string(const JsonObject& obj, const std::string& key) {
    auto it = obj.find(key);
    if (it == obj.end()) {
        return std::nullopt;
    }
    if (const auto* val = std::get_if<std::string>(&it->second)) {
        return *val;
    }
    return std::nullopt;
}

std::optional<bool> json_get_bool(const JsonObject& obj, const std::string& key) {
    auto it = obj.find(key);
    if (it == obj.end()) {
        return std::nullopt;
    }
    if (const auto* val = std::get_if<bool>(&it->second)) {
        return *val;
    }
    return std::nullopt;
}

std::optional<long long> json_get_int(const JsonObject& obj, const std::string& key) {
    auto it = obj.find(key);
    if (it == obj.end()) {
        return std::nullopt;
    }
    if (const auto* val = std::get_if<long long>(&it->second)) {
        return *val;
    }
    return std::nullopt;
}

std::optional<double> json_get_double(const JsonObject& obj, const std::string& key) {
    auto it = obj.find(key);
    if (it == obj.end()) {
        return std::nullopt;
    }
    if (const auto* d = std::get_if<double>(&it->second)) {
        return *d;
    }
    if (const auto* i = std::get_if<long long>(&it->second)) {
        return static_cast<double>(*i);
    }
    return std::nullopt;
}

}  // namespace datn
