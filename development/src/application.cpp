#include "datn/application.hpp"

#include <exception>

#include "datn/logger.hpp"

namespace datn {

Application::Application(AppConfig config,
                         HardwarePlatform& hardware,
                         WiFiInterface* wifi,
                         NetworkSharingInterface* network_sharing,
                         WebServerInterface* web_server,
                         ConfigStorageInterface* config_storage,
                         bool enable_fsm,
                         ClockFn clock)
    : config_(std::move(config)),
      hardware_(hardware),
      wifi_(wifi),
      network_sharing_(network_sharing),
      web_server_(web_server),
      config_storage_(config_storage),
      enable_fsm_(enable_fsm),
      state_manager_(config_.config_timeout_s,
                     config_.connect_timeout_s,
                     config_.error_timeout_s,
                     config_.state_tick_interval_ms,
                     clock),
      button_monitor_(hardware_.button(),
                      state_manager_,
                      config_.button_poll_interval_ms,
                      config_.button_debounce_ms,
                      config_.button_hold_threshold_s,
                      clock),
      led_controller_(hardware_.leds(), state_manager_, config_.led_update_interval_ms) {
    config_.validate();
    if (wifi_ != nullptr) {
        wifi_monitor_ = std::make_unique<WiFiMonitor>(
            *wifi_, state_manager_, config_.wifi_poll_interval_s, config_.wifi_reconnect_attempts);
    }
    register_fsm_hooks();
}

Application::~Application() {
    stop();
}

void Application::attach_web_server(WebServerInterface* web_server) {
    web_server_ = web_server;
}

void Application::register_fsm_hooks() {
    state_manager_.register_on_enter(
        SystemState::Config, [this](const StateTransition& tr) { on_enter_config(tr); });
    state_manager_.register_on_exit(
        SystemState::Config, [this](const StateTransition& tr) { on_exit_config(tr); });
    state_manager_.register_on_enter(
        SystemState::Connecting, [this](const StateTransition& tr) { on_enter_connecting(tr); });
    state_manager_.register_on_enter(
        SystemState::Active, [this](const StateTransition& tr) { on_enter_active(tr); });
    state_manager_.register_on_exit(
        SystemState::Active, [this](const StateTransition& tr) { on_exit_active(tr); });
    state_manager_.register_on_enter(
        SystemState::Idle, [this](const StateTransition& tr) { on_enter_idle(tr); });
    state_manager_.register_on_enter(
        SystemState::Error, [this](const StateTransition& tr) { on_enter_error(tr); });
    state_manager_.add_transition_listener(
        [this](const StateTransition&) { led_controller_.notify_state_change(); });
}

void Application::on_enter_config(const StateTransition&) {
    config_mode_active_.store(true);
    if (wifi_ != nullptr) {
        wifi_->disconnect();
        wifi_->start_ap();
    }
    if (web_server_ != nullptr) {
        web_server_->start();
    }
}

void Application::on_exit_config(const StateTransition&) {
    if (web_server_ != nullptr) {
        web_server_->stop();
    }
    if (wifi_ != nullptr) {
        wifi_->stop_ap();
    }
    config_mode_active_.store(false);
}

void Application::on_enter_connecting(const StateTransition&) {
    if (wifi_ == nullptr) {
        return;
    }
    const auto creds = state_manager_.pending_credentials();
    const int attempt_id = state_manager_.connect_attempt_id();
    if (!creds.has_value()) {
        return;
    }

    std::lock_guard<std::mutex> lock(connect_workers_mutex_);
    connect_workers_.emplace_back(&Application::run_wifi_connect, this, *creds, attempt_id);
}

void Application::run_wifi_connect(WiFiCredentials credentials, int attempt_id) {
    bool success = false;
    std::string reason;
    try {
        std::tie(success, reason) = wifi_->connect(credentials);
    } catch (const std::exception& ex) {
        Logger::instance().error("datn.app",
                                 "Unexpected error during WiFi connect attempt " +
                                     std::to_string(attempt_id) + ": " + ex.what());
        success = false;
        reason = ex.what();
    } catch (...) {
        success = false;
        reason = "Unknown error during WiFi connect";
    }

    if (!running_.load()) {
        return;
    }

    FsmEvent ev;
    ev.source = "wifi_connector";
    ev.attempt_id = attempt_id;
    if (success) {
        ev.type = EventType::WifiConnected;
    } else {
        ev.type = EventType::WifiConnectFailed;
        ev.reason = reason;
    }
    state_manager_.post_event(std::move(ev));
}

void Application::join_connect_workers() {
    std::vector<std::thread> to_join;
    {
        std::lock_guard<std::mutex> lock(connect_workers_mutex_);
        to_join.swap(connect_workers_);
    }
    for (auto& t : to_join) {
        if (t.joinable()) {
            t.join();
        }
    }
}

void Application::on_enter_active(const StateTransition&) {
    if (config_storage_ != nullptr) {
        const auto creds = state_manager_.active_credentials();
        if (creds.has_value()) {
            try {
                config_storage_->save(*creds);
            } catch (const std::exception& ex) {
                Logger::instance().error("datn.app",
                                         std::string("Failed to persist active WiFi config: ") +
                                             ex.what());
            }
        }
    }
    if (network_sharing_ != nullptr) {
        network_sharing_->enable_sharing();
    }
}

void Application::on_exit_active(const StateTransition&) {
    if (network_sharing_ != nullptr) {
        network_sharing_->disable_sharing();
    }
}

void Application::on_enter_idle(const StateTransition&) {
    config_mode_active_.store(false);
    if (web_server_ != nullptr) {
        web_server_->stop();
    }
    if (network_sharing_ != nullptr) {
        network_sharing_->disable_sharing();
    }
    if (wifi_ != nullptr) {
        wifi_->stop_ap();
    }
}

void Application::on_enter_error(const StateTransition&) {
    config_mode_active_.store(false);
    if (web_server_ != nullptr) {
        web_server_->stop();
    }
    if (network_sharing_ != nullptr) {
        network_sharing_->disable_sharing();
    }
}

void Application::start() {
    if (running_.exchange(true)) {
        Logger::instance().warn("datn.app", "Application::start() called while already running.");
        return;
    }

    Logger::instance().info("datn.app", "Starting WiFi-to-Ethernet application (C++17)...");
    Logger::instance().info("datn.app", "Platform adapter: " + hardware_.describe());
    hardware_.initialize();

    if (enable_fsm_) {
        state_manager_.start();
        led_controller_.start();
        button_monitor_.start();
        if (wifi_monitor_ != nullptr) {
            wifi_monitor_->start();
        }
        if (config_storage_ != nullptr) {
            const auto stored = config_storage_->load();
            if (stored.has_value()) {
                Logger::instance().info(
                    "datn.app",
                    "Boot auto-connect: loaded saved WiFi config for SSID '" + stored->ssid + "'.");
                FsmEvent ev;
                ev.type = EventType::WifiConfigReceived;
                ev.source = "boot_storage";
                ev.credentials = stored->to_credentials();
                state_manager_.post_event(std::move(ev));
            } else {
                Logger::instance().info("datn.app",
                                        "No valid saved WiFi config found; staying in IDLE.");
            }
        }
    }

    Logger::instance().info("datn.app",
                            "Application started successfully (state=" +
                                to_string(current_state()) + ", fsm_enabled=" +
                                (enable_fsm_ ? "true" : "false") + ").");
}

void Application::stop() {
    if (!running_.exchange(false)) {
        return;
    }

    Logger::instance().info("datn.app", "Stopping WiFi-to-Ethernet application...");
    button_monitor_.stop();
    if (wifi_monitor_ != nullptr) {
        wifi_monitor_->stop();
    }
    led_controller_.stop();
    state_manager_.stop();
    join_connect_workers();

    if (web_server_ != nullptr) {
        web_server_->stop();
    }
    if (network_sharing_ != nullptr) {
        network_sharing_->disable_sharing();
    }
    if (wifi_ != nullptr) {
        wifi_->stop_ap();
        wifi_->disconnect();
    }
    config_mode_active_.store(false);
    hardware_.cleanup();
    Logger::instance().info("datn.app", "Application stopped cleanly.");
}

FsmEvent Application::submit_wifi_config(const std::string& ssid,
                                         const std::string& password,
                                         const std::string& source) {
    FsmEvent ev;
    ev.type = EventType::WifiConfigReceived;
    ev.source = source;
    ev.credentials = WiFiCredentials{ssid, password};
    return state_manager_.post_event(std::move(ev));
}

bool Application::clear_saved_config() {
    if (config_storage_ == nullptr) {
        return false;
    }
    return config_storage_->clear();
}

std::optional<StoredWiFiConfig> Application::get_saved_config() const {
    if (config_storage_ == nullptr) {
        return std::nullopt;
    }
    return config_storage_->load();
}

bool Application::is_button_pressed() const {
    return hardware_.button().is_pressed();
}

void Application::set_led(LedColor color, bool on) {
    hardware_.leds().set_led(color, on);
}

bool Application::get_led(LedColor color) const {
    return hardware_.leds().get_led(color);
}

void Application::all_leds_off() {
    hardware_.leds().all_off();
}

SystemStatusSnapshot Application::get_status_snapshot() const {
    SystemStatusSnapshot snap;
    snap.running = running_.load();
    snap.state = current_state();
    snap.last_error = state_manager_.last_error();
    snap.config_mode_active = config_mode_active_.load();
    snap.platform_description = hardware_.describe();
    snap.button_pressed = hardware_.button().is_pressed();
    const auto leds = hardware_.leds().get_all_leds();
    if (auto it = leds.find(LedColor::Red); it != leds.end()) snap.red_led = it->second;
    if (auto it = leds.find(LedColor::Green); it != leds.end()) snap.green_led = it->second;
    if (wifi_ != nullptr) {
        snap.wifi = wifi_->get_status();
    }
    if (network_sharing_ != nullptr) {
        snap.ethernet_sharing = network_sharing_->is_sharing_enabled();
    }
    if (web_server_ != nullptr) {
        snap.web_server_running = web_server_->is_running();
        snap.web_server_url = web_server_->bound_url();
    }
    if (config_storage_ != nullptr) {
        snap.saved_config_exists = config_storage_->exists();
    }
    return snap;
}

}  // namespace datn
