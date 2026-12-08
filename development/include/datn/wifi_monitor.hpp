#pragma once

#include <atomic>
#include <condition_variable>
#include <mutex>
#include <optional>
#include <thread>

#include "datn/fsm.hpp"
#include "datn/wifi_interface.hpp"

namespace datn {

class WiFiMonitor {
public:
    WiFiMonitor(WiFiInterface& wifi,
                StateManager& state_manager,
                double poll_interval_s = 5.0,
                int reconnect_attempts = 3);
    ~WiFiMonitor();

    WiFiMonitor(const WiFiMonitor&) = delete;
    WiFiMonitor& operator=(const WiFiMonitor&) = delete;

    int consecutive_failures() const;
    bool is_running() const;

    // Returns std::nullopt when not ACTIVE, true when connected/recovered, false when still down.
    std::optional<bool> check_once();

    void start();
    void stop();

private:
    void run_loop();

    WiFiInterface& wifi_;
    StateManager& state_manager_;
    double poll_interval_s_;
    int reconnect_attempts_;

    mutable std::mutex state_mutex_;
    int consecutive_failures_ = 0;

    std::mutex cv_mutex_;
    std::condition_variable stop_cv_;
    std::atomic<bool> running_{false};
    std::atomic<bool> stop_requested_{false};
    std::thread worker_;
};

}  // namespace datn
