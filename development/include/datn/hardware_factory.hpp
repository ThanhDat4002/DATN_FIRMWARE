#pragma once

#include <memory>
#include <string>

#include "datn/config.hpp"
#include "datn/hardware_interface.hpp"
#include "datn/wifi_interface.hpp"

namespace datn {

struct PlatformBundle {
    std::unique_ptr<HardwarePlatform> hardware;
    std::unique_ptr<WiFiInterface> wifi;
    std::unique_ptr<NetworkSharingInterface> network_sharing;
};

std::unique_ptr<HardwarePlatform> create_hardware_platform(const std::string& mode);
std::unique_ptr<HardwarePlatform> create_hardware_platform(const AppConfig& config);
PlatformBundle create_platform_bundle(const std::string& mode);
PlatformBundle create_platform_bundle(const AppConfig& config);

}  // namespace datn
