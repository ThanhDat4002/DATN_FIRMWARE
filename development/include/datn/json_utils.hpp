#pragma once

#include <map>
#include <optional>
#include <string>
#include <variant>

namespace datn {

using JsonPrimitive = std::variant<std::nullptr_t, bool, long long, double, std::string>;
using JsonObject = std::map<std::string, JsonPrimitive>;

std::string json_escape(const std::string& input);
std::string json_quote(const std::string& input);

// Parses a flat JSON object (keys -> string/bool/number/null).
// Returns std::nullopt on malformed, truncated, or non-object JSON.
std::optional<JsonObject> parse_flat_json_object(const std::string& text);

// Helpers to extract typed values from a parsed JsonObject.
std::optional<std::string> json_get_string(const JsonObject& obj, const std::string& key);
std::optional<bool> json_get_bool(const JsonObject& obj, const std::string& key);
std::optional<long long> json_get_int(const JsonObject& obj, const std::string& key);
std::optional<double> json_get_double(const JsonObject& obj, const std::string& key);

}  // namespace datn
