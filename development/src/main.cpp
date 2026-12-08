#include <chrono>
#include <csignal>
#include <iostream>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>

#include "datn/application.hpp"
#include "datn/config.hpp"
#include "datn/config_storage.hpp"
#include "datn/hardware_factory.hpp"
#include "datn/logger.hpp"
#ifdef DATN_ENABLE_MOCK
#include "mock_hardware/mock_console.hpp"
#include "mock_hardware/mock_gpio.hpp"
#include "mock_hardware/mock_wifi.hpp"
#endif
#include "web_interface/http_server.hpp"

namespace {

volatile std::sig_atomic_t g_signal_received = 0;

void handle_signal(int signum) {
    g_signal_received = signum;
}

void print_usage(const char* prog) {
    std::cout
        << "Usage: " << prog << " [options]\n"
        << "Options:\n"
        << "  --config <path>            Optional JSON configuration file\n"
        << "  --mode mock|hardware       Platform mode (default: mock)\n"
        << "  --log-level <level>        DEBUG|INFO|WARNING|ERROR (default: INFO)\n"
        << "  --log-file <path>          Optional log file path\n"
        << "  --web-host <ipv4>          Bind host for embedded HTTP server (default: 127.0.0.1)\n"
        << "  --web-port <port>          Bind port for embedded HTTP server (default: 8080; 0=auto)\n"
        << "  --web-static-dir <dir>     Directory for static web UI files\n"
        << "  --no-web                   Disable embedded HTTP configuration server\n"
        << "  --wifi-config-file <path>  Path to persistent WiFi config file\n"
        << "  --check                    Initialize, print status snapshot, and exit\n"
        << "  --demo                     Run non-interactive T1 hardware mock demo and exit\n"
        << "  --fsm-demo                 Run non-interactive T2+T3 5-state FSM demo and exit\n"
        << "  --interactive              Run interactive PC mock console (default)\n"
        << "  -h, --help                 Show this help message\n";
}

}  // namespace

int main(int argc, char* argv[]) {
    std::optional<std::string> config_file;
    std::optional<std::string> mode_override;
    std::optional<std::string> log_level_override;
    std::optional<std::string> log_file_override;
    std::optional<std::string> web_host_override;
    std::optional<int> web_port_override;
    std::optional<std::string> web_static_override;
    std::optional<std::string> wifi_config_override;
    bool no_web = false;
    bool run_check = false;
    bool run_demo = false;
    bool run_fsm_demo_flag = false;

    auto require_value = [&](int& idx, const std::string& flag) -> std::string {
        if (idx + 1 >= argc) {
            throw std::invalid_argument("Missing value for argument: " + flag);
        }
        return std::string(argv[++idx]);
    };

    try {
        for (int i = 1; i < argc; ++i) {
            const std::string arg = argv[i];
            if (arg == "-h" || arg == "--help") {
                print_usage(argv[0]);
                return 0;
            } else if (arg == "--config") {
                config_file = require_value(i, arg);
            } else if (arg == "--mode") {
                mode_override = require_value(i, arg);
            } else if (arg == "--log-level") {
                log_level_override = require_value(i, arg);
            } else if (arg == "--log-file") {
                log_file_override = require_value(i, arg);
            } else if (arg == "--web-host") {
                web_host_override = require_value(i, arg);
            } else if (arg == "--web-port") {
                web_port_override = std::stoi(require_value(i, arg));
            } else if (arg == "--web-static-dir") {
                web_static_override = require_value(i, arg);
            } else if (arg == "--wifi-config-file") {
                wifi_config_override = require_value(i, arg);
            } else if (arg == "--no-web") {
                no_web = true;
            } else if (arg == "--check") {
                run_check = true;
            } else if (arg == "--demo") {
                run_demo = true;
            } else if (arg == "--fsm-demo") {
                run_fsm_demo_flag = true;
            } else if (arg == "--interactive") {
                // Default run mode.
            } else {
                throw std::invalid_argument("Unknown argument: " + arg);
            }
        }

        datn::AppConfig config =
            config_file.has_value() ? datn::AppConfig::from_json_file(*config_file) : datn::AppConfig{};
        if (mode_override.has_value()) config.platform_mode = *mode_override;
        if (log_level_override.has_value()) config.log_level = *log_level_override;
        if (log_file_override.has_value()) config.log_file = *log_file_override;
        if (web_host_override.has_value()) config.web_host = *web_host_override;
        if (web_port_override.has_value()) config.web_port = *web_port_override;
        if (web_static_override.has_value()) config.web_static_dir = *web_static_override;
        if (wifi_config_override.has_value()) config.wifi_config_file = *wifi_config_override;
        config.validate();

        datn::Logger::instance().configure(datn::parse_log_level(config.log_level), config.log_file);

        datn::PlatformBundle bundle;
        try {
            bundle = datn::create_platform_bundle(config);
        } catch (const std::exception& ex) {
            datn::Logger::instance().error("datn.main",
                                           std::string("Failed to create hardware platform: ") +
                                               ex.what());
            return 1;
        }

        const bool enable_fsm = !run_demo;
        std::unique_ptr<datn::FileConfigStorage> storage;
        if (enable_fsm) {
            std::optional<std::string> storage_path = config.wifi_config_file;
            if (!storage_path.has_value() && !run_fsm_demo_flag && !run_check) {
                storage_path = ".runtime/wifi_config.json";
            }
            if (storage_path.has_value()) {
                storage = std::make_unique<datn::FileConfigStorage>(*storage_path);
            }
        }

        datn::Application app(config,
                              *bundle.hardware,
                              bundle.wifi.get(),
                              bundle.network_sharing.get(),
                              nullptr,
                              storage.get(),
                              enable_fsm);

        std::unique_ptr<datn::EmbeddedHttpServer> web_server;
        if (enable_fsm && !no_web) {
            const int web_port =
                (run_fsm_demo_flag && !web_port_override.has_value()) ? 0 : config.web_port;
            datn::EmbeddedHttpServer::ClearConfigCallback clear_cb;
            datn::EmbeddedHttpServer::SavedConfigProvider saved_provider;
            if (storage != nullptr) {
                clear_cb = [&app]() { return app.clear_saved_config(); };
                saved_provider = [&app]() { return app.get_saved_config(); };
            }
            web_server = std::make_unique<datn::EmbeddedHttpServer>(
                app.state_manager(),
                *bundle.wifi,
                config.web_host,
                web_port,
                config.web_static_dir,
                std::move(clear_cb),
                std::move(saved_provider),
                config.ap_ip);
            app.attach_web_server(web_server.get());
        }

        std::signal(SIGINT, handle_signal);
        std::signal(SIGTERM, handle_signal);

        app.start();

        if (run_check) {
#ifdef DATN_ENABLE_MOCK
            std::cout << "STATUS: " << datn::format_app_status(app) << "\n";
#else
            std::cout << "STATUS: state=" << datn::to_string(app.current_state())
                      << " mode=" << config.platform_mode << "\n";
#endif
        } else if (config.platform_mode == "mock") {
#ifdef DATN_ENABLE_MOCK
            auto* mock_hw = dynamic_cast<datn::MockHardwarePlatform*>(bundle.hardware.get());
            auto* mock_wifi = dynamic_cast<datn::MockWiFiController*>(bundle.wifi.get());
            if (mock_hw != nullptr && mock_wifi != nullptr) {
                if (run_demo) {
                    datn::run_mock_demo(app, *mock_hw);
                } else if (run_fsm_demo_flag) {
                    datn::run_fsm_demo(app, *mock_hw, *mock_wifi);
                } else {
                    datn::run_mock_console(app, *mock_hw, mock_wifi);
                }
            }
#else
            std::cerr << "Mock mode is not enabled in this build; use --mode hardware.\n";
            app.stop();
            return 2;
#endif
        } else if (config.platform_mode == "hardware") {
            datn::Logger::instance().info(
                "datn.main", "Running in RV1106G2 hardware daemon mode (waiting for SIGINT/SIGTERM).");
            while (!g_signal_received) {
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
            }
            datn::Logger::instance().info("datn.main", "Shutdown signal received; stopping daemon.");
        }

        app.stop();
        return 0;
    } catch (const std::invalid_argument& ex) {
        std::cerr << "Configuration error: " << ex.what() << "\n";
        return 2;
    } catch (const std::exception& ex) {
        std::cerr << "Fatal error: " << ex.what() << "\n";
        return 1;
    }
}
