#include "datn/fsm.hpp"

#include <exception>
#include <stdexcept>

#include "datn/logger.hpp"
#include "datn/validators.hpp"

namespace datn {

double default_monotonic_clock_s() {
    using clock = std::chrono::steady_clock;
    return std::chrono::duration<double>(clock::now().time_since_epoch()).count();
}

std::string to_string(SystemState state) {
    switch (state) {
        case SystemState::Idle:
            return "IDLE";
        case SystemState::Config:
            return "CONFIG";
        case SystemState::Connecting:
            return "CONNECTING";
        case SystemState::Active:
            return "ACTIVE";
        case SystemState::Error:
            return "ERROR";
    }
    return "IDLE";
}

std::string to_vietnamese_label(SystemState state) {
    switch (state) {
        case SystemState::Idle:
            return "Chờ";
        case SystemState::Config:
            return "Đang cấu hình";
        case SystemState::Connecting:
            return "Đang kết nối";
        case SystemState::Active:
            return "Đang hoạt động";
        case SystemState::Error:
            return "Lỗi kết nối";
    }
    return "Chờ";
}

std::string to_string(EventType type) {
    switch (type) {
        case EventType::ButtonShortPress:
            return "BUTTON_SHORT_PRESS";
        case EventType::ButtonHold:
            return "BUTTON_HOLD";
        case EventType::WifiConfigReceived:
            return "WIFI_CONFIG_RECEIVED";
        case EventType::ConfigTimeout:
            return "CONFIG_TIMEOUT";
        case EventType::WifiConnected:
            return "WIFI_CONNECTED";
        case EventType::WifiConnectFailed:
            return "WIFI_CONNECT_FAILED";
        case EventType::ConnectTimeout:
            return "CONNECT_TIMEOUT";
        case EventType::WifiLostProlonged:
            return "WIFI_LOST_PROLONGED";
        case EventType::ErrorTimeout:
            return "ERROR_TIMEOUT";
    }
    return "UNKNOWN";
}

std::string FsmEvent::safe_summary() const {
    std::string out = "FsmEvent(type=" + to_string(type) + ", source='" + source + "'";
    if (credentials.has_value()) {
        out += ", credentials=" + credentials->safe_summary();
    }
    if (attempt_id.has_value()) {
        out += ", attempt_id=" + std::to_string(*attempt_id);
    }
    if (reason.has_value()) {
        out += ", reason='" + *reason + "'";
    }
    out += ")";
    return out;
}

namespace {

std::optional<SystemState> lookup_transition(SystemState from, EventType event) {
    switch (from) {
        case SystemState::Idle:
            if (event == EventType::ButtonHold) return SystemState::Config;
            if (event == EventType::WifiConfigReceived) return SystemState::Connecting;
            return std::nullopt;
        case SystemState::Config:
            if (event == EventType::WifiConfigReceived) return SystemState::Connecting;
            if (event == EventType::ConfigTimeout) return SystemState::Idle;
            return std::nullopt;
        case SystemState::Connecting:
            if (event == EventType::WifiConnected) return SystemState::Active;
            if (event == EventType::WifiConnectFailed) return SystemState::Error;
            if (event == EventType::ConnectTimeout) return SystemState::Error;
            return std::nullopt;
        case SystemState::Active:
            if (event == EventType::WifiLostProlonged) return SystemState::Idle;
            if (event == EventType::ButtonHold) return SystemState::Config;
            return std::nullopt;
        case SystemState::Error:
            if (event == EventType::ErrorTimeout) return SystemState::Idle;
            if (event == EventType::ButtonHold) return SystemState::Config;
            return std::nullopt;
    }
    return std::nullopt;
}

}  // namespace

StateManager::StateManager(double config_timeout_s,
                           double connect_timeout_s,
                           double error_timeout_s,
                           int tick_interval_ms,
                           ClockFn clock)
    : config_timeout_s_(config_timeout_s),
      connect_timeout_s_(connect_timeout_s),
      error_timeout_s_(error_timeout_s),
      tick_interval_ms_(tick_interval_ms),
      clock_(std::move(clock)) {
    if (config_timeout_s_ <= 0.0 || connect_timeout_s_ <= 0.0 || error_timeout_s_ <= 0.0) {
        throw std::invalid_argument("All FSM timeouts must be > 0");
    }
    if (tick_interval_ms_ <= 0) {
        throw std::invalid_argument("tick_interval_ms must be > 0");
    }
    state_entered_at_ = clock_();
}

StateManager::~StateManager() {
    stop();
}

SystemState StateManager::current_state() const {
    std::lock_guard<std::recursive_mutex> lock(state_mutex_);
    return state_;
}

double StateManager::state_entered_at() const {
    std::lock_guard<std::recursive_mutex> lock(state_mutex_);
    return state_entered_at_;
}

std::optional<std::string> StateManager::last_error() const {
    std::lock_guard<std::recursive_mutex> lock(state_mutex_);
    return last_error_;
}

std::optional<WiFiCredentials> StateManager::pending_credentials() const {
    std::lock_guard<std::recursive_mutex> lock(state_mutex_);
    return pending_credentials_;
}

std::optional<WiFiCredentials> StateManager::active_credentials() const {
    std::lock_guard<std::recursive_mutex> lock(state_mutex_);
    return active_credentials_;
}

int StateManager::connect_attempt_id() const {
    std::lock_guard<std::recursive_mutex> lock(state_mutex_);
    return connect_attempt_id_;
}

std::vector<StateTransition> StateManager::transition_history() const {
    std::lock_guard<std::recursive_mutex> lock(state_mutex_);
    return history_;
}

bool StateManager::is_running() const {
    return running_.load();
}

void StateManager::register_on_enter(SystemState state, StateHook hook) {
    std::lock_guard<std::recursive_mutex> lock(state_mutex_);
    on_enter_hooks_[state].push_back(std::move(hook));
}

void StateManager::register_on_exit(SystemState state, StateHook hook) {
    std::lock_guard<std::recursive_mutex> lock(state_mutex_);
    on_exit_hooks_[state].push_back(std::move(hook));
}

void StateManager::add_transition_listener(StateHook listener) {
    std::lock_guard<std::recursive_mutex> lock(state_mutex_);
    transition_listeners_.push_back(std::move(listener));
}

FsmEvent StateManager::post_event(FsmEvent event) {
    if (event.timestamp_s == 0.0) {
        event.timestamp_s = clock_();
    }
    {
        std::lock_guard<std::mutex> lock(queue_mutex_);
        event_queue_.push(event);
    }
    queue_cv_.notify_one();
    Logger::instance().debug("datn.fsm", "Queued event: " + event.safe_summary());
    return event;
}

FsmEvent StateManager::post_event(EventType type, const std::string& source) {
    FsmEvent event;
    event.type = type;
    event.source = source;
    event.timestamp_s = clock_();
    return post_event(std::move(event));
}

std::optional<StateTransition> StateManager::process_event(const FsmEvent& event) {
    StateTransition transition;
    std::vector<StateHook> exit_hooks;
    std::vector<StateHook> enter_hooks;
    std::vector<StateHook> listeners;

    {
        std::lock_guard<std::recursive_mutex> lock(state_mutex_);
        const SystemState current = state_;
        const auto target_opt = lookup_transition(current, event.type);
        if (!target_opt.has_value()) {
            Logger::instance().debug("datn.fsm",
                                     "Ignored event " + to_string(event.type) + " in state " +
                                         to_string(current) + " (source=" + event.source + ")");
            return std::nullopt;
        }
        const SystemState target = *target_opt;

        if (event.type == EventType::WifiConnected || event.type == EventType::WifiConnectFailed) {
            if (event.attempt_id.has_value() && *event.attempt_id != connect_attempt_id_) {
                Logger::instance().debug(
                    "datn.fsm",
                    "Ignored stale " + to_string(event.type) + " for attempt_id=" +
                        std::to_string(*event.attempt_id) + " (current=" +
                        std::to_string(connect_attempt_id_) + ")");
                return std::nullopt;
            }
        }

        if (event.type == EventType::WifiConfigReceived) {
            if (!event.credentials.has_value()) {
                Logger::instance().warn("datn.fsm",
                                        "Rejected WIFI_CONFIG_RECEIVED without credentials (source=" +
                                            event.source + ")");
                return std::nullopt;
            }
            const std::string clean_ssid = trim_whitespace(event.credentials->ssid);
            if (clean_ssid.empty()) {
                Logger::instance().warn("datn.fsm",
                                        "Rejected WIFI_CONFIG_RECEIVED with empty SSID (source=" +
                                            event.source + ")");
                return std::nullopt;
            }
            pending_credentials_ = WiFiCredentials{clean_ssid, event.credentials->password};
            last_error_.reset();
        }

        const double now = clock_();
        state_ = target;
        state_entered_at_ = now;

        if (target == SystemState::Connecting) {
            ++connect_attempt_id_;
        } else if (target == SystemState::Active) {
            active_credentials_ = pending_credentials_;
            last_error_.reset();
        } else if (target == SystemState::Error) {
            if (event.reason.has_value() && !trim_whitespace(*event.reason).empty()) {
                last_error_ = *event.reason;
            } else if (event.type == EventType::ConnectTimeout) {
                last_error_ = "WiFi connection timed out";
            } else {
                last_error_ = "WiFi connection failed";
            }
        } else if (target == SystemState::Config) {
            last_error_.reset();
        }

        transition = StateTransition{current, target, event, now};
        history_.push_back(transition);

        if (auto it = on_exit_hooks_.find(current); it != on_exit_hooks_.end()) {
            exit_hooks = it->second;
        }
        if (auto it = on_enter_hooks_.find(target); it != on_enter_hooks_.end()) {
            enter_hooks = it->second;
        }
        listeners = transition_listeners_;
    }

    Logger::instance().info("datn.fsm",
                            "State transition: " + to_string(transition.from_state) + " -> " +
                                to_string(transition.to_state) +
                                " (event=" + to_string(event.type) +
                                ", source=" + event.source + ")");

    for (const auto& hook : exit_hooks) {
        invoke_hook(hook, transition, "on_exit");
    }
    for (const auto& hook : enter_hooks) {
        invoke_hook(hook, transition, "on_enter");
    }
    for (const auto& listener : listeners) {
        invoke_hook(listener, transition, "listener");
    }

    return transition;
}

void StateManager::invoke_hook(const StateHook& hook,
                               const StateTransition& transition,
                               const char* kind) {
    if (!hook) return;
    try {
        hook(transition);
    } catch (const std::exception& ex) {
        Logger::instance().error("datn.fsm",
                                 std::string("Error in FSM ") + kind + " hook during " +
                                     to_string(transition.from_state) + " -> " +
                                     to_string(transition.to_state) + ": " + ex.what());
    } catch (...) {
        Logger::instance().error("datn.fsm",
                                 std::string("Unknown error in FSM ") + kind + " hook.");
    }
}

std::optional<StateTransition> StateManager::check_timeouts() {
    std::optional<FsmEvent> timeout_event;
    {
        std::lock_guard<std::recursive_mutex> lock(state_mutex_);
        const double now = clock_();
        const double elapsed = now - state_entered_at_;
        constexpr double kEps = 1e-9;

        if (state_ == SystemState::Config && elapsed + kEps >= config_timeout_s_) {
            FsmEvent ev;
            ev.type = EventType::ConfigTimeout;
            ev.source = "state_timeout";
            ev.timestamp_s = now;
            timeout_event = std::move(ev);
        } else if (state_ == SystemState::Connecting && elapsed + kEps >= connect_timeout_s_) {
            FsmEvent ev;
            ev.type = EventType::ConnectTimeout;
            ev.source = "state_timeout";
            ev.reason = "WiFi connection timed out";
            ev.timestamp_s = now;
            timeout_event = std::move(ev);
        } else if (state_ == SystemState::Error && elapsed + kEps >= error_timeout_s_) {
            FsmEvent ev;
            ev.type = EventType::ErrorTimeout;
            ev.source = "state_timeout";
            ev.timestamp_s = now;
            timeout_event = std::move(ev);
        }
    }

    if (timeout_event.has_value()) {
        return process_event(*timeout_event);
    }
    return std::nullopt;
}

std::optional<StateTransition> StateManager::step(int timeout_ms) {
    std::optional<FsmEvent> event;
    {
        std::unique_lock<std::mutex> lock(queue_mutex_);
        if (event_queue_.empty() && timeout_ms > 0 && !stop_requested_.load()) {
            queue_cv_.wait_for(lock, std::chrono::milliseconds(timeout_ms), [this]() {
                return !event_queue_.empty() || stop_requested_.load();
            });
        }
        if (!event_queue_.empty()) {
            event = std::move(event_queue_.front());
            event_queue_.pop();
        }
    }

    std::optional<StateTransition> transition;
    if (event.has_value()) {
        transition = process_event(*event);
    }
    auto timeout_transition = check_timeouts();
    return timeout_transition.has_value() ? timeout_transition : transition;
}

std::vector<StateTransition> StateManager::drain_events() {
    std::vector<StateTransition> transitions;
    while (true) {
        std::optional<FsmEvent> event;
        {
            std::lock_guard<std::mutex> lock(queue_mutex_);
            if (event_queue_.empty()) {
                break;
            }
            event = std::move(event_queue_.front());
            event_queue_.pop();
        }
        if (auto tr = process_event(*event)) {
            transitions.push_back(std::move(*tr));
        }
    }
    if (auto tr = check_timeouts()) {
        transitions.push_back(std::move(*tr));
    }
    return transitions;
}

void StateManager::start() {
    if (running_.exchange(true)) {
        return;
    }
    stop_requested_.store(false);
    worker_ = std::thread(&StateManager::run_loop, this);
    Logger::instance().info("datn.fsm",
                            "StateManager thread started (initial state=" +
                                to_string(current_state()) + ")");
}

void StateManager::stop() {
    stop_requested_.store(true);
    queue_cv_.notify_all();
    if (worker_.joinable()) {
        worker_.join();
    }
    if (running_.exchange(false)) {
        Logger::instance().info("datn.fsm",
                                "StateManager thread stopped (final state=" +
                                    to_string(current_state()) + ")");
    }
}

void StateManager::run_loop() {
    while (!stop_requested_.load()) {
        step(tick_interval_ms_);
    }
}

}  // namespace datn
