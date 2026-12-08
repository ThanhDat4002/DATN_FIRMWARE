#include "datn/hardware_factory.hpp"

#include <algorithm>
#include <cctype>
#include <stdexcept>

#include "datn/linux_hardware.hpp"
#ifdef DATN_ENABLE_MOCK
#include "mock_hardware/mock_gpio.hpp"
#include "mock_hardware/mock_wifi.hpp"
#endif

namespace datn {

namespace {

std::string normalize_mode(std::string mode) {
    std::transform(mode.begin(), mode.end(), mode.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return mode;
}

}  // namespace

std::unique_ptr<HardwarePlatform> create_hardware_platform(const AppConfig& config) {
    const std::string norm = normalize_mode(config.platform_mode);
    if (norm == "mock") {
#ifdef DATN_ENABLE_MOCK
        return std::make_unique<MockHardwarePlatform>();
#else
        throw std::invalid_argument(
            "Mock hardware mode is not built (mock_hardware/ absent); use --mode hardware");
#endif
    }
    if (norm == "hardware") {
        return std::make_unique<LinuxGpioPlatform>(config);
    }
    throw std::invalid_argument("Unsupported hardware platform mode: " + config.platform_mode);
}

std::unique_ptr<HardwarePlatform> create_hardware_platform(const std::string& mode) {
    AppConfig cfg;
    cfg.platform_mode = mode;
    return create_hardware_platform(cfg);
}

PlatformBundle create_platform_bundle(const AppConfig& config) {
    PlatformBundle bundle;
    bundle.hardware = create_hardware_platform(config);
    const std::string norm = normalize_mode(config.platform_mode);
    if (norm == "mock") {
#ifdef DATN_ENABLE_MOCK
        bundle.wifi = std::make_unique<MockWiFiController>();
        bundle.network_sharing = std::make_unique<MockNetworkSharing>();
        return bundle;
#else
        throw std::invalid_argument(
            "Mock platform bundle is not built (mock_hardware/ absent); use --mode hardware");
#endif
    }
    if (norm == "hardware") {
        bundle.wifi = std::make_unique<LinuxWiFiController>(config);
        bundle.network_sharing = std::make_unique<LinuxNetworkSharing>(config);
        return bundle;
    }
    throw std::invalid_argument("Unsupported platform bundle mode: " + config.platform_mode);
}

PlatformBundle create_platform_bundle(const std::string& mode) {
    AppConfig cfg;
    cfg.platform_mode = mode;
    return create_platform_bundle(cfg);
}

}  // namespace datn
