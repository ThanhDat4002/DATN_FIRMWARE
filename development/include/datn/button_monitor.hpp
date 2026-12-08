#pragma once

#include <atomic>
#include <condition_variable>
#include <mutex>
#include <optional>
#include <thread>

#include "datn/fsm.hpp"
#include "datn/hardware_interface.hpp"

namespace datn {

class ButtonMonitor {
public:
    ButtonMonitor(const ButtonInterface& button,
                  StateManager& state_manager,
                  int poll_interval_ms = 50,
                  int debounce_ms = 50,
                  double hold_threshold_s = 3.0,
                  ClockFn clock = default_monotonic_clock_s);
    ~ButtonMonitor();

    ButtonMonitor(const ButtonMonitor&) = delete;
    ButtonMonitor& operator=(const ButtonMonitor&) = delete;

    bool debounced_pressed() const;
    bool is_running() const;

    std::optional<EventType> poll_once();

    void start();
    void stop();

private:
    void run_loop();

    const ButtonInterface& button_;
    StateManager& state_manager_;
    int poll_interval_ms_;
    double debounce_s_;
    double hold_threshold_s_;
    ClockFn clock_;

    mutable std::mutex state_mutex_;
    bool last_raw_state_ = false;
    double raw_changed_at_ = 0.0;
    bool debounced_state_ = false;
    std::optional<double> press_started_at_;
    bool hold_emitted_ = false;

    std::mutex cv_mutex_;
    std::condition_variable stop_cv_;
    std::atomic<bool> running_{false};
    std::atomic<bool> stop_requested_{false};
    std::thread worker_;
};

}  // namespace datn
