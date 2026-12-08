#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <queue>
#include <string>
#include <thread>
#include <vector>

#include "datn/wifi_interface.hpp"

namespace datn {

enum class SystemState {
    Idle,
    Config,
    Connecting,
    Active,
    Error,
};

std::string to_string(SystemState state);
std::string to_vietnamese_label(SystemState state);

enum class EventType {
    ButtonShortPress,
    ButtonHold,
    WifiConfigReceived,
    ConfigTimeout,
    WifiConnected,
    WifiConnectFailed,
    ConnectTimeout,
    WifiLostProlonged,
    ErrorTimeout,
};

std::string to_string(EventType type);

struct FsmEvent {
    EventType type = EventType::ButtonShortPress;
    std::string source = "system";
    double timestamp_s = 0.0;
    std::optional<WiFiCredentials> credentials;
    std::optional<int> attempt_id;
    std::optional<std::string> reason;
    std::optional<double> duration_s;

    std::string safe_summary() const;
};

struct StateTransition {
    SystemState from_state = SystemState::Idle;
    SystemState to_state = SystemState::Idle;
    FsmEvent event;
    double timestamp_s = 0.0;
};

using ClockFn = std::function<double()>;
using StateHook = std::function<void(const StateTransition&)>;

double default_monotonic_clock_s();

class StateManager {
public:
    StateManager(double config_timeout_s = 300.0,
                 double connect_timeout_s = 30.0,
                 double error_timeout_s = 10.0,
                 int tick_interval_ms = 50,
                 ClockFn clock = default_monotonic_clock_s);
    ~StateManager();

    StateManager(const StateManager&) = delete;
    StateManager& operator=(const StateManager&) = delete;

    SystemState current_state() const;
    double state_entered_at() const;
    std::optional<std::string> last_error() const;
    std::optional<WiFiCredentials> pending_credentials() const;
    std::optional<WiFiCredentials> active_credentials() const;
    int connect_attempt_id() const;
    std::vector<StateTransition> transition_history() const;
    bool is_running() const;

    void register_on_enter(SystemState state, StateHook hook);
    void register_on_exit(SystemState state, StateHook hook);
    void add_transition_listener(StateHook listener);

    FsmEvent post_event(FsmEvent event);
    FsmEvent post_event(EventType type, const std::string& source = "system");

    std::optional<StateTransition> process_event(const FsmEvent& event);
    std::optional<StateTransition> check_timeouts();
    std::optional<StateTransition> step(int timeout_ms = 0);
    std::vector<StateTransition> drain_events();

    void start();
    void stop();

private:
    void run_loop();
    void invoke_hook(const StateHook& hook, const StateTransition& transition, const char* kind);

    double config_timeout_s_;
    double connect_timeout_s_;
    double error_timeout_s_;
    int tick_interval_ms_;
    ClockFn clock_;

    mutable std::recursive_mutex state_mutex_;
    SystemState state_ = SystemState::Idle;
    double state_entered_at_ = 0.0;
    std::optional<std::string> last_error_;
    std::optional<WiFiCredentials> pending_credentials_;
    std::optional<WiFiCredentials> active_credentials_;
    int connect_attempt_id_ = 0;
    std::vector<StateTransition> history_;
    std::map<SystemState, std::vector<StateHook>> on_enter_hooks_;
    std::map<SystemState, std::vector<StateHook>> on_exit_hooks_;
    std::vector<StateHook> transition_listeners_;

    std::mutex queue_mutex_;
    std::condition_variable queue_cv_;
    std::queue<FsmEvent> event_queue_;

    std::atomic<bool> running_{false};
    std::atomic<bool> stop_requested_{false};
    std::thread worker_;
};

}  // namespace datn
