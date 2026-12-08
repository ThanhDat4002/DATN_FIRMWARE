#include "datn/led_controller.hpp"

#include <chrono>
#include <stdexcept>

#include "datn/logger.hpp"

namespace datn {

LedPattern pattern_for_state(SystemState state) {
    switch (state) {
        case SystemState::Idle:
            return LedPattern{LedMode::Solid, LedMode::Off};
        case SystemState::Config:
            return LedPattern{LedMode::Blink, LedMode::Off};
        case SystemState::Connecting:
            return LedPattern{LedMode::Off, LedMode::Blink};
        case SystemState::Active:
            return LedPattern{LedMode::Off, LedMode::Solid};
        case SystemState::Error:
            return LedPattern{LedMode::Blink, LedMode::Blink};
    }
    return LedPattern{LedMode::Solid, LedMode::Off};
}

bool resolve_led_output(LedMode mode, bool blink_phase_on) {
    if (mode == LedMode::Solid) return true;
    if (mode == LedMode::Blink) return blink_phase_on;
    return false;
}

LedController::LedController(LedInterface& leds,
                             const StateManager& state_manager,
                             int update_interval_ms)
    : leds_(leds), state_manager_(state_manager), update_interval_ms_(update_interval_ms) {
    if (update_interval_ms_ <= 0) {
        throw std::invalid_argument("update_interval_ms must be > 0");
    }
}

LedController::~LedController() {
    stop();
}

bool LedController::is_running() const {
    return running_.load();
}

void LedController::notify_state_change() {
    {
        std::lock_guard<std::mutex> lock(wake_mutex_);
        wake_flag_ = true;
    }
    wake_cv_.notify_one();
}

std::map<LedColor, bool> LedController::update_once() {
    bool red_on = false;
    bool green_on = false;

    {
        std::lock_guard<std::mutex> lock(state_mutex_);
        const SystemState current = state_manager_.current_state();
        if (!last_state_.has_value() || *last_state_ != current) {
            last_state_ = current;
            blink_phase_on_ = true;
        } else {
            blink_phase_on_ = !blink_phase_on_;
        }

        const LedPattern pat = pattern_for_state(current);
        red_on = resolve_led_output(pat.red, blink_phase_on_);
        green_on = resolve_led_output(pat.green, blink_phase_on_);
    }

    leds_.set_led(LedColor::Red, red_on);
    leds_.set_led(LedColor::Green, green_on);
    return {{LedColor::Red, red_on}, {LedColor::Green, green_on}};
}

void LedController::start() {
    if (running_.exchange(true)) {
        return;
    }
    stop_requested_.store(false);
    {
        std::lock_guard<std::mutex> lock(wake_mutex_);
        wake_flag_ = false;
    }
    worker_ = std::thread(&LedController::run_loop, this);
    Logger::instance().info(
        "datn.led_controller",
        "LedController started (interval=" + std::to_string(update_interval_ms_) + "ms)");
}

void LedController::stop() {
    stop_requested_.store(true);
    notify_state_change();
    if (worker_.joinable()) {
        worker_.join();
    }
    if (running_.exchange(false)) {
        Logger::instance().info("datn.led_controller", "LedController stopped");
    }
}

void LedController::run_loop() {
    while (!stop_requested_.load()) {
        update_once();
        std::unique_lock<std::mutex> lock(wake_mutex_);
        wake_cv_.wait_for(lock, std::chrono::milliseconds(update_interval_ms_),
                          [this]() { return stop_requested_.load() || wake_flag_; });
        wake_flag_ = false;
    }
}

}  // namespace datn
