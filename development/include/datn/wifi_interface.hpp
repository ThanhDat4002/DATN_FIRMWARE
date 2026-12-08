#pragma once

#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace datn {

struct WiFiCredentials {
    std::string ssid;
    std::string password;

    bool operator==(const WiFiCredentials& other) const {
        return ssid == other.ssid && password == other.password;
    }

    bool operator!=(const WiFiCredentials& other) const {
        return !(*this == other);
    }

    // Safe summary that never exposes the raw password.
    std::string safe_summary() const {
        const std::string masked = password.empty() ? "<empty>" : "***REDACTED***";
        return "WiFiCredentials(ssid='" + ssid + "', password=" + masked + ")";
    }
};

struct WiFiNetworkInfo {
    std::string ssid;
    int signal_dbm = -70;
    bool secured = true;
    std::string band = "2.4GHz";
    int frequency_mhz = 2437;
    int max_speed_mbps = 144;
    std::string wifi_standard = "WiFi 4";
};

struct WiFiStatus {
    bool connected = false;
    std::optional<std::string> ssid;
    std::optional<int> signal_dbm;
    std::optional<std::string> ip_address;
    bool ap_active = false;
    std::optional<std::string> band;
    std::optional<int> frequency_mhz;
    std::optional<int> link_speed_mbps;
};

class WiFiInterface {
public:
    virtual ~WiFiInterface() = default;
    virtual bool start_ap() = 0;
    virtual void stop_ap() = 0;
    virtual std::pair<bool, std::string> connect(const WiFiCredentials& credentials) = 0;
    virtual void disconnect() = 0;
    virtual bool is_connected() const = 0;
    virtual bool reconnect() = 0;
    virtual WiFiStatus get_status() const = 0;
    virtual std::vector<WiFiNetworkInfo> scan_networks() = 0;
};

class NetworkSharingInterface {
public:
    virtual ~NetworkSharingInterface() = default;
    virtual bool enable_sharing() = 0;
    virtual void disable_sharing() = 0;
    virtual bool is_sharing_enabled() const = 0;
};

}  // namespace datn
