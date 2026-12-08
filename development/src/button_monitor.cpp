#include "datn/button_monitor.hpp"

#include <chrono>
#include <iomanip>
#include <sstream>
#include <stdexcept>

#include "datn/logger.hpp"

namespace datn {

ButtonMonitor::ButtonMonitor(const ButtonInterface& button,
                             StateManager& state_manager,
                             int poll_interval_ms,
                             int debounce_ms,
                             double hold_threshold_s,
                             ClockFn clock)
    : button_(button),
      state_manager_(state_manager),
      poll_interval_ms_(poll_interval_ms),
      debounce_s_(debounce_ms / 1000.0),
      hold_threshold_s_(hold_threshold_s),
      clock_(std::move(clock)) {
    if (poll_interval_ms_ <= 0) {
        throw std::invalid_argument("poll_interval_ms must be > 0");
    }
    if (debounce_ms < 0) {
        throw std::invalid_argument("debounce_ms must be >= 0");
    }
    if (hold_threshold_s_ <= 0.0) {
        throw std::invalid_argument("hold_threshold_s must be > 0");
    }
    raw_changed_at_ = clock_();
}

ButtonMonitor::~ButtonMonitor() {
    stop();
}

bool ButtonMonitor::debounced_pressed() const {
    std::lock_guard<std::mutex> lock(state_mutex_);
    return debounced_state_;
}

bool ButtonMonitor::is_running() const {
    return running_.load();
}

std::optional<EventType> ButtonMonitor::poll_once() {
    const double now = clock_();
    const bool raw_pressed = button_.is_pressed();
    constexpr double kEps = 1e-9;

    std::optional<EventType> emitted;
    double emitted_duration = 0.0;

    {
        std::lock_guard<std::mutex> lock(state_mutex_);
        if (raw_pressed != last_raw_state_) {
            last_raw_state_ = raw_pressed;
            raw_changed_at_ = now;
        }

        if (raw_pressed != debounced_state_) {
            if ((now - raw_changed_at_) + kEps >= debounce_s_) {
                debounced_state_ = raw_pressed;
                if (raw_pressed) {
                    press_started_at_ = now;
                    hold_emitted_ = false;
                    Logger::instance().debug("datn.button_monitor", "Button debounced -> PRESSED");
                } else {
                    if (press_started_at_.has_value() && !hold_emitted_) {
                        emitted = EventType::ButtonShortPress;
                        emitted_duration = now - *press_started_at_;
                    }
                    press_started_at_.reset();
                    hold_emitted_ = false;
                    Logger::instance().debug("datn.button_monitor", "Button debounced -> RELEASED");
                }
            }
        }

        if (debounced_state_ && !hold_emitted_ && press_started_at_.has_value()) {
            const double held_for = now - *press_started_at_;
            if (held_for + kEps >= hold_threshold_s_) {
                hold_emitted_ = true;
                emitted = EventType::ButtonHold;
                emitted_duration = held_for;
            }
        }
    }

    if (emitted.has_value()) {
        FsmEvent ev;
        ev.type = *emitted;
        ev.source = "button_monitor";
        ev.timestamp_s = now;
        ev.duration_s = emitted_duration;
        state_manager_.post_event(std::move(ev));

        std::ostringstream oss;
        oss << std::fixed << std::setprecision(2) << emitted_duration;
        if (*emitted == EventType::ButtonHold) {
            Logger::instance().info("datn.button_monitor",
                                    "Button hold detected (" + oss.str() + "s)");
        } else {
            Logger::instance().info("datn.button_monitor",
                                    "Button short press detected (" + oss.str() + "s)");
        }
    }

    return emitted;
}

void ButtonMonitor::start() {
    if (running_.exchange(true)) {
        return;
    }
    stop_requested_.store(false);
    worker_ = std::thread(&ButtonMonitor::run_loop, this);

    std::ostringstream oss;
    oss << "ButtonMonitor started (poll=" << poll_interval_ms_ << "ms, debounce="
        << static_cast<int>(debounce_s_ * 1000.0) << "ms, hold=" << std::fixed
        << std::setprecision(1) << hold_threshold_s_ << "s)";
    Logger::instance().info("datn.button_monitor", oss.str());
}

void ButtonMonitor::stop() {
    stop_requested_.store(true);
    stop_cv_.notify_all();
    if (worker_.joinable()) {
        worker_.join();
    }
    if (running_.exchange(false)) {
        Logger::instance().info("datn.button_monitor", "ButtonMonitor stopped");
    }
}

void ButtonMonitor::run_loop() {
    while (!stop_requested_.load()) {
        poll_once();
        std::unique_lock<std::mutex> lock(cv_mutex_);
        stop_cv_.wait_for(lock, std::chrono::milliseconds(poll_interval_ms_),
                          [this]() { return stop_requested_.load(); });
    }
}

}  // namespace datn
