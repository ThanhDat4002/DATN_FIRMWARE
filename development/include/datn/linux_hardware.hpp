#pragma once

#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "datn/config.hpp"
#include "datn/hardware_interface.hpp"
#include "datn/wifi_interface.hpp"

namespace datn {

struct CommandResult {
    int exit_code = -1;
    std::string output;
};

// Executes an external command directly via fork/execvp (no shell interpretation).
CommandResult run_command_exec(const std::vector<std::string>& args,
                               const std::map<std::string, std::string>& extra_env = {},
                               int timeout_ms = 15000);

// Pure parsers for Linux wireless/network tool output (unit-testable on PC).
std::vector<WiFiNetworkInfo> parse_iw_scan_output(const std::string& iw_output);
std::map<std::string, std::string> parse_wpa_status_output(const std::string& wpa_output);
void parse_iw_link_output(const std::string& iw_link_output, WiFiStatus& status);
std::optional<std::string> parse_ipv4_from_ip_addr(const std::string& ip_addr_output);
std::string build_wpa_supplicant_conf(const WiFiCredentials& credentials);
std::string build_hostapd_conf(const std::string& iface, const std::string& ap_ssid);

class LinuxSysfsButton : public ButtonInterface {
public:
    LinuxSysfsButton(std::string sysfs_root, int gpio_num, bool active_low);
    bool is_pressed() const override;
    int gpio_num() const { return gpio_num_; }
    bool active_low() const { return active_low_; }

private:
    std::string value_path_;
    int gpio_num_;
    bool active_low_;
};

class LinuxSysfsLeds : public LedInterface {
public:
    LinuxSysfsLeds(std::string sysfs_root,
                   int green_gpio_num,
                   int red_gpio_num,
                   bool active_low);

    void set_led(LedColor color, bool on) override;
    bool get_led(LedColor color) const override;
    std::map<LedColor, bool> get_all_leds() const override;

private:
    std::string green_value_path_;
    std::string red_value_path_;
    bool active_low_;
    mutable std::mutex mutex_;
    std::map<LedColor, bool> states_;
};

class LinuxGpioPlatform : public HardwarePlatform {
public:
    explicit LinuxGpioPlatform(const AppConfig& config);
    LinuxGpioPlatform(std::string sysfs_root,
                      int button_gpio,
                      bool button_active_low,
                      int led_green_gpio,
                      int led_red_gpio,
                      bool led_active_low);

    ButtonInterface& button() override { return button_; }
    const ButtonInterface& button() const override { return button_; }
    LedInterface& leds() override { return leds_; }
    const LedInterface& leds() const override { return leds_; }

    void initialize() override;
    void cleanup() override;
    std::string describe() const override;

private:
    void export_and_configure(int gpio_num, const std::string& direction);

    std::string sysfs_root_;
    int button_gpio_;
    bool button_active_low_;
    int led_green_gpio_;
    int led_red_gpio_;
    bool led_active_low_;
    LinuxSysfsButton button_;
    LinuxSysfsLeds leds_;
};

class LinuxWiFiController : public WiFiInterface {
public:
    explicit LinuxWiFiController(const AppConfig& config);
    LinuxWiFiController(std::string wifi_interface,
                        std::string ap_ssid,
                        std::string ap_ip,
                        std::string network_sharing_script,
                        std::string runtime_dir = "/var/run/datn");

    bool start_ap() override;
    void stop_ap() override;
    std::pair<bool, std::string> connect(const WiFiCredentials& credentials) override;
    void disconnect() override;
    bool is_connected() const override;
    bool reconnect() override;
    WiFiStatus get_status() const override;
    std::vector<WiFiNetworkInfo> scan_networks() override;

private:
    void kill_pid_file(const std::string& pid_path);
    void stop_wpa_supplicant();
    void stop_hostapd();

    std::string wifi_interface_;
    std::string ap_ssid_;
    std::string ap_ip_;
    std::string network_sharing_script_;
    std::string runtime_dir_;

    mutable std::mutex mutex_;
    bool ap_active_ = false;
    std::optional<WiFiCredentials> last_credentials_;
    std::vector<WiFiNetworkInfo> cached_scan_;
};

class LinuxNetworkSharing : public NetworkSharingInterface {
public:
    explicit LinuxNetworkSharing(const AppConfig& config);
    LinuxNetworkSharing(std::string script_path,
                        std::string wan_interface,
                        std::string lan_interface);

    bool enable_sharing() override;
    void disable_sharing() override;
    bool is_sharing_enabled() const override;

private:
    std::string script_path_;
    std::string wan_interface_;
    std::string lan_interface_;
    mutable std::mutex mutex_;
    bool enabled_ = false;
};

}  // namespace datn
