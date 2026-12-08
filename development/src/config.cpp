#include "datn/config.hpp"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <set>
#include <sstream>
#include <stdexcept>

#include "datn/json_utils.hpp"
#include "datn/logger.hpp"

namespace datn {

namespace {

std::string to_upper_str(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
        return static_cast<char>(std::toupper(c));
    });
    return s;
}

std::string to_lower_str(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return s;
}

}  // namespace

void AppConfig::validate() {
    platform_mode = to_lower_str(platform_mode);
    if (platform_mode != "mock" && platform_mode != "hardware") {
        throw std::invalid_argument("Invalid platform_mode: " + platform_mode);
    }

    log_level = to_upper_str(log_level);
    (void)parse_log_level(log_level);

    if (button_poll_interval_ms <= 0) {
        throw std::invalid_argument("button_poll_interval_ms must be > 0");
    }
    if (button_debounce_ms < 0) {
        throw std::invalid_argument("button_debounce_ms must be >= 0");
    }
    if (button_hold_threshold_s <= 0.0) {
        throw std::invalid_argument("button_hold_threshold_s must be > 0");
    }
    if (led_update_interval_ms <= 0) {
        throw std::invalid_argument("led_update_interval_ms must be > 0");
    }
    if (wifi_poll_interval_s <= 0.0) {
        throw std::invalid_argument("wifi_poll_interval_s must be > 0");
    }
    if (config_timeout_s <= 0.0) {
        throw std::invalid_argument("config_timeout_s must be > 0");
    }
    if (connect_timeout_s <= 0.0) {
        throw std::invalid_argument("connect_timeout_s must be > 0");
    }
    if (error_timeout_s <= 0.0) {
        throw std::invalid_argument("error_timeout_s must be > 0");
    }
    if (wifi_reconnect_attempts < 1) {
        throw std::invalid_argument("wifi_reconnect_attempts must be >= 1");
    }
    if (state_tick_interval_ms <= 0) {
        throw std::invalid_argument("state_tick_interval_ms must be > 0");
    }
    if (web_host.empty()) {
        throw std::invalid_argument("web_host must be non-empty");
    }
    if (web_port < 0 || web_port > 65535) {
        throw std::invalid_argument("web_port must be in range 0..65535");
    }
    if (web_static_dir.empty()) {
        throw std::invalid_argument("web_static_dir must be non-empty");
    }
    if (wifi_config_file.has_value() && wifi_config_file->empty()) {
        throw std::invalid_argument("wifi_config_file must be non-empty if specified");
    }
    if (gpio_button_num < 0 || gpio_led_green_num < 0 || gpio_led_red_num < 0) {
        throw std::invalid_argument("GPIO pin numbers must be >= 0");
    }
    if (wifi_interface.empty() || eth_interface.empty()) {
        throw std::invalid_argument("wifi_interface and eth_interface must be non-empty");
    }
    if (ap_ssid.empty() || ap_ssid.size() > 32) {
        throw std::invalid_argument("ap_ssid must be 1..32 bytes");
    }
}

AppConfig AppConfig::from_json_file(const std::string& path) {
    std::ifstream ifs(path);
    if (!ifs.is_open()) {
        throw std::runtime_error("Cannot open configuration file: " + path);
    }
    std::ostringstream ss;
    ss << ifs.rdbuf();

    auto parsed = parse_flat_json_object(ss.str());
    if (!parsed.has_value()) {
        throw std::invalid_argument("Configuration JSON root must be a valid flat object.");
    }

    static const std::set<std::string> kKnownKeys = {
        "platform_mode",
        "log_level",
        "log_file",
        "button_poll_interval_ms",
        "button_debounce_ms",
        "button_hold_threshold_s",
        "led_update_interval_ms",
        "wifi_poll_interval_s",
        "config_timeout_s",
        "connect_timeout_s",
        "error_timeout_s",
        "wifi_reconnect_attempts",
        "state_tick_interval_ms",
        "web_host",
        "web_port",
        "web_static_dir",
        "wifi_config_file",
        "gpio_button_num",
        "gpio_button_active_low",
        "gpio_led_green_num",
        "gpio_led_red_num",
        "gpio_led_active_low",
        "gpio_sysfs_root",
        "wifi_interface",
        "eth_interface",
        "ap_ssid",
        "ap_ip",
        "network_sharing_script",
    };

    for (const auto& [key, _val] : *parsed) {
        if (kKnownKeys.find(key) == kKnownKeys.end()) {
            throw std::invalid_argument("Unknown configuration key: " + key);
        }
    }

    AppConfig cfg;
    if (auto v = json_get_string(*parsed, "platform_mode")) cfg.platform_mode = *v;
    if (auto v = json_get_string(*parsed, "log_level")) cfg.log_level = *v;
    if (auto v = json_get_string(*parsed, "log_file")) cfg.log_file = *v;
    if (auto v = json_get_int(*parsed, "button_poll_interval_ms")) {
        cfg.button_poll_interval_ms = static_cast<int>(*v);
    }
    if (auto v = json_get_int(*parsed, "button_debounce_ms")) {
        cfg.button_debounce_ms = static_cast<int>(*v);
    }
    if (auto v = json_get_double(*parsed, "button_hold_threshold_s")) {
        cfg.button_hold_threshold_s = *v;
    }
    if (auto v = json_get_int(*parsed, "led_update_interval_ms")) {
        cfg.led_update_interval_ms = static_cast<int>(*v);
    }
    if (auto v = json_get_double(*parsed, "wifi_poll_interval_s")) {
        cfg.wifi_poll_interval_s = *v;
    }
    if (auto v = json_get_double(*parsed, "config_timeout_s")) cfg.config_timeout_s = *v;
    if (auto v = json_get_double(*parsed, "connect_timeout_s")) cfg.connect_timeout_s = *v;
    if (auto v = json_get_double(*parsed, "error_timeout_s")) cfg.error_timeout_s = *v;
    if (auto v = json_get_int(*parsed, "wifi_reconnect_attempts")) {
        cfg.wifi_reconnect_attempts = static_cast<int>(*v);
    }
    if (auto v = json_get_int(*parsed, "state_tick_interval_ms")) {
        cfg.state_tick_interval_ms = static_cast<int>(*v);
    }
    if (auto v = json_get_string(*parsed, "web_host")) cfg.web_host = *v;
    if (auto v = json_get_int(*parsed, "web_port")) cfg.web_port = static_cast<int>(*v);
    if (auto v = json_get_string(*parsed, "web_static_dir")) cfg.web_static_dir = *v;
    if (auto v = json_get_string(*parsed, "wifi_config_file")) cfg.wifi_config_file = *v;
    if (auto v = json_get_int(*parsed, "gpio_button_num")) {
        cfg.gpio_button_num = static_cast<int>(*v);
    }
    if (auto v = json_get_bool(*parsed, "gpio_button_active_low")) {
        cfg.gpio_button_active_low = *v;
    }
    if (auto v = json_get_int(*parsed, "gpio_led_green_num")) {
        cfg.gpio_led_green_num = static_cast<int>(*v);
    }
    if (auto v = json_get_int(*parsed, "gpio_led_red_num")) {
        cfg.gpio_led_red_num = static_cast<int>(*v);
    }
    if (auto v = json_get_bool(*parsed, "gpio_led_active_low")) {
        cfg.gpio_led_active_low = *v;
    }
    if (auto v = json_get_string(*parsed, "gpio_sysfs_root")) cfg.gpio_sysfs_root = *v;
    if (auto v = json_get_string(*parsed, "wifi_interface")) cfg.wifi_interface = *v;
    if (auto v = json_get_string(*parsed, "eth_interface")) cfg.eth_interface = *v;
    if (auto v = json_get_string(*parsed, "ap_ssid")) cfg.ap_ssid = *v;
    if (auto v = json_get_string(*parsed, "ap_ip")) cfg.ap_ip = *v;
    if (auto v = json_get_string(*parsed, "network_sharing_script")) {
        cfg.network_sharing_script = *v;
    }

    cfg.validate();
    return cfg;
}

}  // namespace datn
