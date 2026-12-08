#pragma once

#include <atomic>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

#include "datn/config_storage.hpp"
#include "datn/fsm.hpp"
#include "datn/web_server_interface.hpp"
#include "datn/wifi_interface.hpp"

namespace datn {

struct HttpResponse {
    int status_code = 200;
    std::string status_text = "OK";
    std::string content_type = "application/json; charset=utf-8";
    std::string body;
    bool no_store = true;
    std::optional<std::string> location;
    std::function<void()> after_send;
};

int signal_dbm_to_percent(int dbm);

class EmbeddedHttpServer : public WebServerInterface {
public:
    using ClearConfigCallback = std::function<bool()>;
    using SavedConfigProvider = std::function<std::optional<StoredWiFiConfig>()>;

    EmbeddedHttpServer(StateManager& state_manager,
                       WiFiInterface& wifi,
                       std::string host = "127.0.0.1",
                       int port = 8080,
                       std::string static_dir = "web_interface/static",
                       ClearConfigCallback clear_config_callback = nullptr,
                       SavedConfigProvider saved_config_provider = nullptr,
                       std::string captive_portal_host = "192.168.4.1");
    ~EmbeddedHttpServer() override;

    EmbeddedHttpServer(const EmbeddedHttpServer&) = delete;
    EmbeddedHttpServer& operator=(const EmbeddedHttpServer&) = delete;

    void start() override;
    void stop() override;
    bool is_running() const override;
    std::optional<std::string> bound_url() const override;
    std::optional<int> bound_port() const;

    // Direct request handler exposed for deterministic unit testing and socket serving.
    HttpResponse handle_request(const std::string& method,
                                const std::string& raw_target,
                                const std::string& body,
                                bool invoke_after_send = true);

    void reset_submission_lock();

private:
    void accept_loop();
    void handle_client_socket(int client_fd);

    HttpResponse handle_static_file(const std::string& filename) const;
    HttpResponse handle_api_status() const;
    HttpResponse handle_api_scan();
    HttpResponse handle_api_connect(const std::string& body);
    HttpResponse handle_api_disconnect();
    HttpResponse handle_api_saved_password() const;
    HttpResponse handle_api_clear_config();

    HttpResponse handle_captive_portal_redirect() const;

    StateManager& state_manager_;
    WiFiInterface& wifi_;
    std::string host_;
    int port_;
    std::string static_dir_;
    ClearConfigCallback clear_config_callback_;
    SavedConfigProvider saved_config_provider_;
    std::string captive_portal_host_;

    mutable std::mutex lifecycle_mutex_;
    int listen_fd_ = -1;
    std::optional<int> bound_port_;
    std::atomic<bool> running_{false};
    std::atomic<bool> stop_requested_{false};
    std::thread accept_thread_;

    std::mutex submit_mutex_;
    bool submission_pending_ = false;
};

}  // namespace datn
