#pragma once

#include <optional>
#include <string>

namespace datn {

struct AppConfig {
    std::string platform_mode = "mock";
    std::string log_level = "INFO";
    std::optional<std::string> log_file;
    int button_poll_interval_ms = 50;
    int button_debounce_ms = 50;
    double button_hold_threshold_s = 3.0;
    int led_update_interval_ms = 200;
    double wifi_poll_interval_s = 5.0;
    double config_timeout_s = 300.0;
    double connect_timeout_s = 30.0;
    double error_timeout_s = 10.0;
    int wifi_reconnect_attempts = 3;
    int state_tick_interval_ms = 50;
    std::string web_host = "127.0.0.1";
    int web_port = 8080;
    std::string web_static_dir = "web_interface/static";
    std::optional<std::string> wifi_config_file;

    // Target RV1106G2 Linux hardware configuration (D-010, verified PCB pinout)
    int gpio_button_num = 99;        // GPIO3_A3 (SW3, Active LOW)
    bool gpio_button_active_low = true;
    int gpio_led_green_num = 100;    // GPIO3_A4 (ETH_LED0, Active HIGH)
    int gpio_led_red_num = 101;      // GPIO3_A5 (ETH_LED1, Active HIGH)
    bool gpio_led_active_low = false;
    std::string gpio_sysfs_root = "/sys/class/gpio";
    std::string wifi_interface = "wlan0";
    std::string eth_interface = "eth0";
    std::string ap_ssid = "WiFi2Eth-Setup";
    std::string ap_ip = "192.168.4.1";
    std::string network_sharing_script = "/usr/bin/network_sharing.sh";

    void validate();
    static AppConfig from_json_file(const std::string& path);
};

}  // namespace datn
