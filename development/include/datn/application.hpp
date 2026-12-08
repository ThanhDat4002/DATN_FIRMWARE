#pragma once

#include <atomic>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "datn/button_monitor.hpp"
#include "datn/config.hpp"
#include "datn/config_storage.hpp"
#include "datn/fsm.hpp"
#include "datn/hardware_interface.hpp"
#include "datn/led_controller.hpp"
#include "datn/web_server_interface.hpp"
#include "datn/wifi_interface.hpp"
#include "datn/wifi_monitor.hpp"

namespace datn {

struct SystemStatusSnapshot {
    bool running = false;
    SystemState state = SystemState::Idle;
    std::optional<std::string> last_error;
    bool config_mode_active = false;
    std::string platform_description;
    bool button_pressed = false;
    bool red_led = false;
    bool green_led = false;
    std::optional<WiFiStatus> wifi;
    std::optional<bool> ethernet_sharing;
    std::optional<bool> web_server_running;
    std::optional<std::string> web_server_url;
    std::optional<bool> saved_config_exists;
};

class Application {
public:
    Application(AppConfig config,
                HardwarePlatform& hardware,
                WiFiInterface* wifi = nullptr,
                NetworkSharingInterface* network_sharing = nullptr,
                WebServerInterface* web_server = nullptr,
                ConfigStorageInterface* config_storage = nullptr,
                bool enable_fsm = true,
                ClockFn clock = default_monotonic_clock_s);
    ~Application();

    Application(const Application&) = delete;
    Application& operator=(const Application&) = delete;

    const AppConfig& config() const { return config_; }
    HardwarePlatform& hardware() { return hardware_; }
    StateManager& state_manager() { return state_manager_; }
    const StateManager& state_manager() const { return state_manager_; }
    ButtonMonitor& button_monitor() { return button_monitor_; }
    LedController& led_controller() { return led_controller_; }
    WiFiMonitor* wifi_monitor() { return wifi_monitor_.get(); }

    void attach_web_server(WebServerInterface* web_server);

    SystemState current_state() const { return state_manager_.current_state(); }
    bool config_mode_active() const { return config_mode_active_.load(); }
    bool is_running() const { return running_.load(); }

    void start();
    void stop();

    FsmEvent submit_wifi_config(const std::string& ssid,
                                const std::string& password = "",
                                const std::string& source = "user");
    bool clear_saved_config();
    std::optional<StoredWiFiConfig> get_saved_config() const;

    bool is_button_pressed() const;
    void set_led(LedColor color, bool on);
    bool get_led(LedColor color) const;
    void all_leds_off();

    SystemStatusSnapshot get_status_snapshot() const;

private:
    void register_fsm_hooks();
    void on_enter_config(const StateTransition& transition);
    void on_exit_config(const StateTransition& transition);
    void on_enter_connecting(const StateTransition& transition);
    void on_enter_active(const StateTransition& transition);
    void on_exit_active(const StateTransition& transition);
    void on_enter_idle(const StateTransition& transition);
    void on_enter_error(const StateTransition& transition);
    void run_wifi_connect(WiFiCredentials credentials, int attempt_id);
    void join_connect_workers();

    AppConfig config_;
    HardwarePlatform& hardware_;
    WiFiInterface* wifi_;
    NetworkSharingInterface* network_sharing_;
    WebServerInterface* web_server_;
    ConfigStorageInterface* config_storage_;
    bool enable_fsm_;

    std::atomic<bool> running_{false};
    std::atomic<bool> config_mode_active_{false};

    StateManager state_manager_;
    ButtonMonitor button_monitor_;
    LedController led_controller_;
    std::unique_ptr<WiFiMonitor> wifi_monitor_;

    std::mutex connect_workers_mutex_;
    std::vector<std::thread> connect_workers_;
};

}  // namespace datn
