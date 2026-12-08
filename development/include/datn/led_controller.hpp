#pragma once

#include <atomic>
#include <condition_variable>
#include <map>
#include <mutex>
#include <optional>
#include <thread>

#include "datn/fsm.hpp"
#include "datn/hardware_interface.hpp"

namespace datn {

enum class LedMode {
    Off,
    Solid,
    Blink,
};

struct LedPattern {
    LedMode red = LedMode::Off;
    LedMode green = LedMode::Off;
};

LedPattern pattern_for_state(SystemState state);
bool resolve_led_output(LedMode mode, bool blink_phase_on);

class LedController {
public:
    LedController(LedInterface& leds,
                  const StateManager& state_manager,
                  int update_interval_ms = 200);
    ~LedController();

    LedController(const LedController&) = delete;
    LedController& operator=(const LedController&) = delete;

    bool is_running() const;
    void notify_state_change();
    std::map<LedColor, bool> update_once();

    void start();
    void stop();

private:
    void run_loop();

    LedInterface& leds_;
    const StateManager& state_manager_;
    int update_interval_ms_;

    std::mutex state_mutex_;
    std::optional<SystemState> last_state_;
    bool blink_phase_on_ = true;

    std::mutex wake_mutex_;
    std::condition_variable wake_cv_;
    bool wake_flag_ = false;

    std::atomic<bool> running_{false};
    std::atomic<bool> stop_requested_{false};
    std::thread worker_;
};

}  // namespace datn
