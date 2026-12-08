#include "datn/wifi_monitor.hpp"

#include <chrono>
#include <iomanip>
#include <sstream>
#include <stdexcept>

#include "datn/logger.hpp"

namespace datn {

WiFiMonitor::WiFiMonitor(WiFiInterface& wifi,
                         StateManager& state_manager,
                         double poll_interval_s,
                         int reconnect_attempts)
    : wifi_(wifi),
      state_manager_(state_manager),
      poll_interval_s_(poll_interval_s),
      reconnect_attempts_(reconnect_attempts) {
    if (poll_interval_s_ <= 0.0) {
        throw std::invalid_argument("poll_interval_s must be > 0");
    }
    if (reconnect_attempts_ < 1) {
        throw std::invalid_argument("reconnect_attempts must be >= 1");
    }
}

WiFiMonitor::~WiFiMonitor() {
    stop();
}

int WiFiMonitor::consecutive_failures() const {
    std::lock_guard<std::mutex> lock(state_mutex_);
    return consecutive_failures_;
}

bool WiFiMonitor::is_running() const {
    return running_.load();
}

std::optional<bool> WiFiMonitor::check_once() {
    if (state_manager_.current_state() != SystemState::Active) {
        std::lock_guard<std::mutex> lock(state_mutex_);
        consecutive_failures_ = 0;
        return std::nullopt;
    }

    if (wifi_.is_connected()) {
        std::lock_guard<std::mutex> lock(state_mutex_);
        if (consecutive_failures_ > 0) {
            Logger::instance().info("datn.wifi_monitor", "WiFi link restored.");
        }
        consecutive_failures_ = 0;
        return true;
    }

    int failures = 0;
    {
        std::lock_guard<std::mutex> lock(state_mutex_);
        ++consecutive_failures_;
        failures = consecutive_failures_;
    }

    Logger::instance().warn("datn.wifi_monitor",
                            "WiFi link down in ACTIVE state (check " + std::to_string(failures) +
                                "/" + std::to_string(reconnect_attempts_) + ").");

    if (failures < reconnect_attempts_) {
        if (wifi_.reconnect()) {
            Logger::instance().info("datn.wifi_monitor", "WiFi temporary reconnect succeeded.");
            std::lock_guard<std::mutex> lock(state_mutex_);
            consecutive_failures_ = 0;
            return true;
        }
        return false;
    }

    Logger::instance().error("datn.wifi_monitor",
                             "WiFi link lost for " + std::to_string(failures) +
                                 " consecutive checks; posting WIFI_LOST_PROLONGED.");
    {
        std::lock_guard<std::mutex> lock(state_mutex_);
        consecutive_failures_ = 0;
    }

    FsmEvent ev;
    ev.type = EventType::WifiLostProlonged;
    ev.source = "wifi_monitor";
    ev.reason = "Prolonged WiFi disconnection";
    state_manager_.post_event(std::move(ev));
    return false;
}

void WiFiMonitor::start() {
    if (running_.exchange(true)) {
        return;
    }
    stop_requested_.store(false);
    worker_ = std::thread(&WiFiMonitor::run_loop, this);

    std::ostringstream oss;
    oss << "WiFiMonitor started (interval=" << std::fixed << std::setprecision(1)
        << poll_interval_s_ << "s, reconnect_attempts=" << reconnect_attempts_ << ")";
    Logger::instance().info("datn.wifi_monitor", oss.str());
}

void WiFiMonitor::stop() {
    stop_requested_.store(true);
    stop_cv_.notify_all();
    if (worker_.joinable()) {
        worker_.join();
    }
    if (running_.exchange(false)) {
        Logger::instance().info("datn.wifi_monitor", "WiFiMonitor stopped");
    }
}

void WiFiMonitor::run_loop() {
    const auto sleep_dur =
        std::chrono::milliseconds(static_cast<int>(poll_interval_s_ * 1000.0));
    while (!stop_requested_.load()) {
        check_once();
        std::unique_lock<std::mutex> lock(cv_mutex_);
        stop_cv_.wait_for(lock, sleep_dur, [this]() { return stop_requested_.load(); });
    }
}

}  // namespace datn
