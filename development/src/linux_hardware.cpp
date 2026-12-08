#include "datn/linux_hardware.hpp"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <fstream>
#include <poll.h>
#include <sstream>
#include <stdexcept>
#include <sys/stat.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>

#include "datn/logger.hpp"
#include "datn/posix_fs.hpp"

namespace datn {

namespace {

std::string trim_copy(const std::string& s) {
    const auto start = s.find_first_not_of(" \t\r\n");
    if (start == std::string::npos) return "";
    const auto end = s.find_last_not_of(" \t\r\n");
    return s.substr(start, end - start + 1);
}

std::string escape_wpa_quoted(const std::string& input) {
    std::string out;
    out.reserve(input.size() + 8);
    for (char c : input) {
        if (c == '\\' || c == '"') {
            out.push_back('\\');
        }
        if (c == '\r' || c == '\n') {
            continue;
        }
        out.push_back(c);
    }
    return out;
}

bool write_text_file(const std::string& path, const std::string& content, mode_t mode = 0644) {
    const int fd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, mode);
    if (fd < 0) return false;
    (void)::fchmod(fd, mode);
    std::size_t written = 0;
    while (written < content.size()) {
        const ssize_t n = ::write(fd, content.data() + written, content.size() - written);
        if (n < 0) {
            if (errno == EINTR) continue;
            ::close(fd);
            return false;
        }
        written += static_cast<std::size_t>(n);
    }
    ::close(fd);
    return true;
}

bool write_sysfs_string(const std::string& path, const std::string& val) {
    const int fd = ::open(path.c_str(), O_WRONLY | O_TRUNC);
    if (fd < 0) return false;
    const ssize_t n = ::write(fd, val.data(), val.size());
    const int saved = errno;
    ::close(fd);
    if (n < 0) {
        errno = saved;
        return false;
    }
    return true;
}

std::optional<std::string> read_sysfs_string(const std::string& path) {
    std::ifstream ifs(path);
    if (!ifs.is_open()) return std::nullopt;
    std::string line;
    std::getline(ifs, line);
    return trim_copy(line);
}

int default_speed_for_standard(const std::string& standard, int freq_mhz) {
    if (standard == "WiFi 6") return freq_mhz >= 5000 ? 600 : 287;
    if (standard == "WiFi 5") return 433;
    if (standard == "WiFi 4") return freq_mhz >= 5000 ? 150 : 144;
    return 54;
}

}  // namespace

CommandResult run_command_exec(const std::vector<std::string>& args,
                               const std::map<std::string, std::string>& extra_env,
                               int timeout_ms) {
    CommandResult res;
    if (args.empty()) {
        return res;
    }

    int pipefd[2] = {-1, -1};
    if (::pipe(pipefd) != 0) {
        return res;
    }

    const pid_t pid = ::fork();
    if (pid < 0) {
        ::close(pipefd[0]);
        ::close(pipefd[1]);
        return res;
    }

    if (pid == 0) {
        ::close(pipefd[0]);
        ::dup2(pipefd[1], STDOUT_FILENO);
        ::dup2(pipefd[1], STDERR_FILENO);
        ::close(pipefd[1]);

        for (const auto& [k, v] : extra_env) {
            ::setenv(k.c_str(), v.c_str(), 1);
        }

        std::vector<char*> argv;
        argv.reserve(args.size() + 1);
        for (const auto& a : args) {
            argv.push_back(const_cast<char*>(a.c_str()));
        }
        argv.push_back(nullptr);

        ::execvp(argv[0], argv.data());
        ::_exit(127);
    }

    ::close(pipefd[1]);
    const int flags = ::fcntl(pipefd[0], F_GETFL, 0);
    if (flags >= 0) {
        (void)::fcntl(pipefd[0], F_SETFL, flags | O_NONBLOCK);
    }

    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
    char buf[1024];
    bool timed_out = false;

    while (true) {
        const auto now = std::chrono::steady_clock::now();
        if (now >= deadline) {
            timed_out = true;
            break;
        }
        const int remain_ms = static_cast<int>(
            std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now).count());

        struct pollfd pfd {};
        pfd.fd = pipefd[0];
        pfd.events = POLLIN;
        const int pr = ::poll(&pfd, 1, std::max(1, std::min(remain_ms, 200)));
        if (pr > 0) {
            const ssize_t n = ::read(pipefd[0], buf, sizeof(buf));
            if (n > 0) {
                res.output.append(buf, static_cast<std::size_t>(n));
            } else if (n == 0) {
                break;
            } else if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) {
                break;
            }
        } else if (pr < 0 && errno != EINTR) {
            break;
        }
    }

    ::close(pipefd[0]);

    if (timed_out) {
        ::kill(pid, SIGKILL);
    }

    int status = 0;
    while (::waitpid(pid, &status, 0) < 0 && errno == EINTR) {
    }
    if (timed_out) {
        res.exit_code = -1;
    } else if (WIFEXITED(status)) {
        res.exit_code = WEXITSTATUS(status);
    } else {
        res.exit_code = -1;
    }
    return res;
}

std::vector<WiFiNetworkInfo> parse_iw_scan_output(const std::string& iw_output) {
    struct RawBss {
        std::string ssid;
        int freq_mhz = 2437;
        int signal_dbm = -90;
        bool secured = false;
        bool has_he = false;
        bool has_vht = false;
        bool has_ht = false;
        bool valid = false;
    };

    std::map<std::string, WiFiNetworkInfo> best_by_ssid;

    auto commit_bss = [&](const RawBss& b) {
        if (!b.valid || b.ssid.empty()) return;
        // Skip null-byte hidden SSIDs like "\x00\x00..."
        if (b.ssid.find("\\x00") != std::string::npos) return;

        WiFiNetworkInfo info;
        info.ssid = b.ssid;
        info.signal_dbm = b.signal_dbm;
        info.secured = b.secured;
        info.frequency_mhz = b.freq_mhz;
        info.band = b.freq_mhz >= 5000 ? "5GHz" : "2.4GHz";
        if (b.has_he) {
            info.wifi_standard = "WiFi 6";
        } else if (b.has_vht) {
            info.wifi_standard = "WiFi 5";
        } else if (b.has_ht) {
            info.wifi_standard = "WiFi 4";
        } else {
            info.wifi_standard = b.freq_mhz >= 5000 ? "WiFi 5" : "WiFi 4";
        }
        info.max_speed_mbps = default_speed_for_standard(info.wifi_standard, info.frequency_mhz);

        auto it = best_by_ssid.find(info.ssid);
        if (it == best_by_ssid.end() || info.signal_dbm > it->second.signal_dbm) {
            best_by_ssid[info.ssid] = info;
        }
    };

    std::istringstream iss(iw_output);
    std::string line;
    RawBss current;

    while (std::getline(iss, line)) {
        if (line.rfind("BSS ", 0) == 0) {
            commit_bss(current);
            current = RawBss{};
            current.valid = true;
            continue;
        }
        if (!current.valid) continue;

        const std::string t = trim_copy(line);
        if (t.rfind("freq:", 0) == 0) {
            try {
                current.freq_mhz = std::stoi(trim_copy(t.substr(5)));
            } catch (...) {
            }
        } else if (t.rfind("signal:", 0) == 0) {
            try {
                const double val = std::stod(trim_copy(t.substr(7)));
                current.signal_dbm = static_cast<int>(std::lround(val));
            } catch (...) {
            }
        } else if (t.rfind("SSID:", 0) == 0) {
            // Preserve spaces inside SSID; strip only the single space after "SSID:"
            std::string raw_ssid = t.substr(5);
            if (!raw_ssid.empty() && raw_ssid[0] == ' ') {
                raw_ssid.erase(0, 1);
            }
            while (!raw_ssid.empty() && (raw_ssid.back() == '\r' || raw_ssid.back() == '\n')) {
                raw_ssid.pop_back();
            }
            current.ssid = raw_ssid;
        } else if (t.rfind("RSN:", 0) == 0 || t.rfind("WPA:", 0) == 0) {
            current.secured = true;
        } else if (t.rfind("capability:", 0) == 0 && t.find("Privacy") != std::string::npos) {
            current.secured = true;
        } else if (t.find("HE capabilities:") != std::string::npos ||
                   t.find("HE Operation:") != std::string::npos) {
            current.has_he = true;
        } else if (t.find("VHT capabilities:") != std::string::npos) {
            current.has_vht = true;
        } else if (t.find("HT capabilities:") != std::string::npos) {
            current.has_ht = true;
        }
    }
    commit_bss(current);

    std::vector<WiFiNetworkInfo> result;
    result.reserve(best_by_ssid.size());
    for (auto& [_, net] : best_by_ssid) {
        result.push_back(std::move(net));
    }
    std::sort(result.begin(), result.end(), [](const WiFiNetworkInfo& a, const WiFiNetworkInfo& b) {
        if (a.signal_dbm != b.signal_dbm) return a.signal_dbm > b.signal_dbm;
        return a.ssid < b.ssid;
    });
    return result;
}

std::map<std::string, std::string> parse_wpa_status_output(const std::string& wpa_output) {
    std::map<std::string, std::string> kv;
    std::istringstream iss(wpa_output);
    std::string line;
    while (std::getline(iss, line)) {
        const auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string k = trim_copy(line.substr(0, eq));
        const std::string v = trim_copy(line.substr(eq + 1));
        if (!k.empty()) kv[k] = v;
    }
    return kv;
}

void parse_iw_link_output(const std::string& iw_link_output, WiFiStatus& status) {
    if (iw_link_output.find("Not connected") != std::string::npos) {
        return;
    }
    std::istringstream iss(iw_link_output);
    std::string line;
    while (std::getline(iss, line)) {
        const std::string t = trim_copy(line);
        if (t.rfind("SSID:", 0) == 0) {
            std::string ssid = trim_copy(t.substr(5));
            if (!ssid.empty() && !status.ssid.has_value()) {
                status.ssid = ssid;
            }
        } else if (t.rfind("freq:", 0) == 0) {
            try {
                const int freq = std::stoi(trim_copy(t.substr(5)));
                status.frequency_mhz = freq;
                status.band = freq >= 5000 ? "5GHz" : "2.4GHz";
            } catch (...) {
            }
        } else if (t.rfind("signal:", 0) == 0) {
            try {
                status.signal_dbm = static_cast<int>(std::lround(std::stod(trim_copy(t.substr(7)))));
            } catch (...) {
            }
        } else if (t.rfind("tx bitrate:", 0) == 0) {
            try {
                const double mbps = std::stod(trim_copy(t.substr(11)));
                status.link_speed_mbps = static_cast<int>(std::lround(mbps));
            } catch (...) {
            }
        }
    }
}

std::optional<std::string> parse_ipv4_from_ip_addr(const std::string& ip_addr_output) {
    std::istringstream iss(ip_addr_output);
    std::string line;
    while (std::getline(iss, line)) {
        const std::string t = trim_copy(line);
        if (t.rfind("inet ", 0) == 0) {
            std::istringstream ls(t.substr(5));
            std::string cidr;
            if (ls >> cidr) {
                const auto slash = cidr.find('/');
                return slash == std::string::npos ? cidr : cidr.substr(0, slash);
            }
        }
    }
    return std::nullopt;
}

std::string build_wpa_supplicant_conf(const WiFiCredentials& credentials) {
    std::ostringstream oss;
    oss << "ctrl_interface=/var/run/wpa_supplicant\n"
        << "update_config=0\n"
        << "country=VN\n"
        << "network={\n"
        << "    ssid=\"" << escape_wpa_quoted(credentials.ssid) << "\"\n"
        << "    scan_ssid=1\n";
    if (credentials.password.empty()) {
        oss << "    key_mgmt=NONE\n";
    } else {
        oss << "    psk=\"" << escape_wpa_quoted(credentials.password) << "\"\n";
    }
    oss << "}\n";
    return oss.str();
}

std::string build_hostapd_conf(const std::string& iface, const std::string& ap_ssid) {
    std::ostringstream oss;
    oss << "interface=" << iface << "\n"
        << "driver=nl80211\n"
        << "ssid=" << ap_ssid << "\n"
        << "hw_mode=g\n"
        << "channel=6\n"
        << "ieee80211n=1\n"
        << "wmm_enabled=1\n"
        << "auth_algs=1\n"
        << "ignore_broadcast_ssid=0\n";
    return oss.str();
}

// ---------- LinuxSysfsButton ----------

LinuxSysfsButton::LinuxSysfsButton(std::string sysfs_root, int gpio_num, bool active_low)
    : value_path_(sysfs_root + "/gpio" + std::to_string(gpio_num) + "/value"),
      gpio_num_(gpio_num),
      active_low_(active_low) {}

bool LinuxSysfsButton::is_pressed() const {
    const auto val = read_sysfs_string(value_path_);
    if (!val.has_value() || val->empty()) {
        return false;
    }
    const bool high = ((*val)[0] != '0');
    return active_low_ ? !high : high;
}

// ---------- LinuxSysfsLeds ----------

LinuxSysfsLeds::LinuxSysfsLeds(std::string sysfs_root,
                               int green_gpio_num,
                               int red_gpio_num,
                               bool active_low)
    : green_value_path_(sysfs_root + "/gpio" + std::to_string(green_gpio_num) + "/value"),
      red_value_path_(sysfs_root + "/gpio" + std::to_string(red_gpio_num) + "/value"),
      active_low_(active_low),
      states_{{LedColor::Red, false}, {LedColor::Green, false}} {}

void LinuxSysfsLeds::set_led(LedColor color, bool on) {
    std::lock_guard<std::mutex> lock(mutex_);
    states_[color] = on;
    const bool level = active_low_ ? !on : on;
    const std::string& path = (color == LedColor::Green) ? green_value_path_ : red_value_path_;
    (void)write_sysfs_string(path, level ? "1" : "0");
}

bool LinuxSysfsLeds::get_led(LedColor color) const {
    std::lock_guard<std::mutex> lock(mutex_);
    return states_.at(color);
}

std::map<LedColor, bool> LinuxSysfsLeds::get_all_leds() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return states_;
}

// ---------- LinuxGpioPlatform ----------

LinuxGpioPlatform::LinuxGpioPlatform(const AppConfig& config)
    : LinuxGpioPlatform(config.gpio_sysfs_root,
                        config.gpio_button_num,
                        config.gpio_button_active_low,
                        config.gpio_led_green_num,
                        config.gpio_led_red_num,
                        config.gpio_led_active_low) {}

LinuxGpioPlatform::LinuxGpioPlatform(std::string sysfs_root,
                                     int button_gpio,
                                     bool button_active_low,
                                     int led_green_gpio,
                                     int led_red_gpio,
                                     bool led_active_low)
    : sysfs_root_(std::move(sysfs_root)),
      button_gpio_(button_gpio),
      button_active_low_(button_active_low),
      led_green_gpio_(led_green_gpio),
      led_red_gpio_(led_red_gpio),
      led_active_low_(led_active_low),
      button_(sysfs_root_, button_gpio_, button_active_low_),
      leds_(sysfs_root_, led_green_gpio_, led_red_gpio_, led_active_low_) {}

void LinuxGpioPlatform::export_and_configure(int gpio_num, const std::string& direction) {
    const std::string gpio_dir = sysfs_root_ + "/gpio" + std::to_string(gpio_num);
    if (!posix_fs::path_exists(gpio_dir)) {
        const std::string export_path = sysfs_root_ + "/export";
        if (!write_sysfs_string(export_path, std::to_string(gpio_num))) {
            Logger::instance().warn(
                "datn.linux_gpio",
                "Failed to export gpio" + std::to_string(gpio_num) + " via " + export_path);
        }
    }

    const std::string dir_path = gpio_dir + "/direction";
    if (!write_sysfs_string(dir_path, direction)) {
        Logger::instance().warn(
            "datn.linux_gpio",
            "Failed to set direction '" + direction + "' on " + dir_path);
    }
}

void LinuxGpioPlatform::initialize() {
    export_and_configure(button_gpio_, "in");
    export_and_configure(led_green_gpio_, "out");
    export_and_configure(led_red_gpio_, "out");
    leds_.all_off();
    Logger::instance().info("datn.linux_gpio", "Initialized " + describe());
}

void LinuxGpioPlatform::cleanup() {
    leds_.all_off();
    Logger::instance().info("datn.linux_gpio", "Cleaned up RV1106G2 Linux GPIO platform.");
}

std::string LinuxGpioPlatform::describe() const {
    return "LinuxGpioPlatform (RV1106G2 sysfs: btn=gpio" + std::to_string(button_gpio_) +
           (button_active_low_ ? "/active-low" : "/active-high") + ", green=gpio" +
           std::to_string(led_green_gpio_) + ", red=gpio" + std::to_string(led_red_gpio_) +
           (led_active_low_ ? "/active-low)" : "/active-high)");
}

// ---------- LinuxWiFiController ----------

LinuxWiFiController::LinuxWiFiController(const AppConfig& config)
    : LinuxWiFiController(config.wifi_interface,
                          config.ap_ssid,
                          config.ap_ip,
                          config.network_sharing_script) {}

LinuxWiFiController::LinuxWiFiController(std::string wifi_interface,
                                         std::string ap_ssid,
                                         std::string ap_ip,
                                         std::string network_sharing_script,
                                         std::string runtime_dir)
    : wifi_interface_(std::move(wifi_interface)),
      ap_ssid_(std::move(ap_ssid)),
      ap_ip_(std::move(ap_ip)),
      network_sharing_script_(std::move(network_sharing_script)),
      runtime_dir_(std::move(runtime_dir)) {}

void LinuxWiFiController::kill_pid_file(const std::string& pid_path) {
    std::ifstream ifs(pid_path);
    if (ifs.is_open()) {
        int pid = 0;
        if ((ifs >> pid) && pid > 1) {
            ::kill(pid, SIGTERM);
            std::this_thread::sleep_for(std::chrono::milliseconds(200));
            ::kill(pid, SIGKILL);
        }
    }
    (void)posix_fs::remove_file_noexcept(pid_path);
}

void LinuxWiFiController::stop_wpa_supplicant() {
    kill_pid_file(runtime_dir_ + "/wpa_supplicant.pid");
    (void)run_command_exec({"ip", "addr", "flush", "dev", wifi_interface_}, {}, 5000);
}

void LinuxWiFiController::stop_hostapd() {
    kill_pid_file(runtime_dir_ + "/hostapd.pid");
    if (!network_sharing_script_.empty()) {
        (void)run_command_exec(
            {network_sharing_script_, "ap-stop"},
            {{"DATN_WAN_IF", wifi_interface_}, {"DATN_AP_IP", ap_ip_}},
            8000);
    }
}

bool LinuxWiFiController::start_ap() {
    std::lock_guard<std::mutex> lock(mutex_);
    (void)posix_fs::create_directories_noexcept(runtime_dir_);

    // Pre-scan networks before switching interface to AP mode so Web UI has fresh list
    (void)run_command_exec({"ip", "link", "set", wifi_interface_, "up"}, {}, 5000);
    const auto pre_scan = run_command_exec({"iw", "dev", wifi_interface_, "scan"}, {}, 10000);
    if (pre_scan.exit_code == 0) {
        cached_scan_ = parse_iw_scan_output(pre_scan.output);
    }

    stop_wpa_supplicant();
    stop_hostapd();

    const std::string conf_path = runtime_dir_ + "/hostapd.conf";
    const std::string pid_path = runtime_dir_ + "/hostapd.pid";
    if (!write_text_file(conf_path, build_hostapd_conf(wifi_interface_, ap_ssid_), 0600)) {
        Logger::instance().error("datn.linux_wifi", "Failed to write hostapd.conf");
        return false;
    }

    const auto hp = run_command_exec({"hostapd", "-B", "-P", pid_path, conf_path}, {}, 10000);
    if (hp.exit_code != 0) {
        Logger::instance().error("datn.linux_wifi", "hostapd failed to start: " + hp.output);
        return false;
    }

    if (!network_sharing_script_.empty()) {
        const auto ap_net = run_command_exec(
            {network_sharing_script_, "ap-start"},
            {{"DATN_WAN_IF", wifi_interface_}, {"DATN_AP_IP", ap_ip_}},
            8000);
        if (ap_net.exit_code != 0) {
            Logger::instance().error("datn.linux_wifi",
                                     "Failed to start AP DHCP/IP: " + ap_net.output);
            stop_hostapd();
            return false;
        }
    }

    ap_active_ = true;
    Logger::instance().info("datn.linux_wifi",
                            "Temporary config AP started: ssid=" + ap_ssid_ + " ip=" + ap_ip_);
    return true;
}

void LinuxWiFiController::stop_ap() {
    std::lock_guard<std::mutex> lock(mutex_);
    stop_hostapd();
    ap_active_ = false;
    Logger::instance().info("datn.linux_wifi", "Temporary config AP stopped.");
}

std::pair<bool, std::string> LinuxWiFiController::connect(const WiFiCredentials& credentials) {
    std::lock_guard<std::mutex> lock(mutex_);
    (void)posix_fs::create_directories_noexcept(runtime_dir_);

    stop_hostapd();
    ap_active_ = false;
    stop_wpa_supplicant();

    (void)run_command_exec({"ip", "link", "set", wifi_interface_, "up"}, {}, 5000);

    const std::string conf_path = runtime_dir_ + "/wpa_supplicant.conf";
    const std::string pid_path = runtime_dir_ + "/wpa_supplicant.pid";
    if (!write_text_file(conf_path, build_wpa_supplicant_conf(credentials), 0600)) {
        return {false, "Failed to write wpa_supplicant.conf"};
    }

    Logger::instance().info("datn.linux_wifi",
                            "Connecting to WiFi " + credentials.safe_summary() + " on " +
                                wifi_interface_);

    const auto sup = run_command_exec(
        {"wpa_supplicant", "-B", "-i", wifi_interface_, "-c", conf_path, "-P", pid_path},
        {},
        10000);
    if (sup.exit_code != 0) {
        return {false, "wpa_supplicant failed to start"};
    }

    bool associated = false;
    for (int i = 0; i < 30; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
        const auto st = run_command_exec({"wpa_cli", "-i", wifi_interface_, "status"}, {}, 3000);
        if (st.exit_code == 0) {
            const auto kv = parse_wpa_status_output(st.output);
            const auto it = kv.find("wpa_state");
            if (it != kv.end() && it->second == "COMPLETED") {
                associated = true;
                break;
            }
        }
    }

    if (!associated) {
        stop_wpa_supplicant();
        return {false, "WiFi association timed out or authentication failed"};
    }

    // Acquire IPv4 via udhcpc (BusyBox) with fallback to dhcpcd
    auto dhcp = run_command_exec({"udhcpc", "-i", wifi_interface_, "-n", "-q", "-t", "8"}, {}, 15000);
    if (dhcp.exit_code != 0) {
        dhcp = run_command_exec({"dhcpcd", "-1", wifi_interface_}, {}, 15000);
    }

    const auto ip_res = run_command_exec({"ip", "-4", "addr", "show", "dev", wifi_interface_}, {}, 5000);
    const auto ipv4 = parse_ipv4_from_ip_addr(ip_res.output);
    if (!ipv4.has_value()) {
        stop_wpa_supplicant();
        return {false, "Associated to WiFi but failed to obtain IPv4 via DHCP"};
    }

    last_credentials_ = credentials;
    Logger::instance().info("datn.linux_wifi",
                            "WiFi connected: ssid=" + credentials.ssid + " ip=" + *ipv4);
    return {true, "Connected (" + *ipv4 + ")"};
}

void LinuxWiFiController::disconnect() {
    std::lock_guard<std::mutex> lock(mutex_);
    stop_wpa_supplicant();
    Logger::instance().info("datn.linux_wifi", "WiFi disconnected on " + wifi_interface_);
}

bool LinuxWiFiController::is_connected() const {
    return get_status().connected;
}

bool LinuxWiFiController::reconnect() {
    std::optional<WiFiCredentials> creds;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        creds = last_credentials_;
    }
    if (!creds.has_value()) {
        return false;
    }
    return connect(*creds).first;
}

WiFiStatus LinuxWiFiController::get_status() const {
    std::lock_guard<std::mutex> lock(mutex_);
    WiFiStatus status;
    status.ap_active = ap_active_;
    if (ap_active_) {
        status.ip_address = ap_ip_;
        return status;
    }

    const auto wpa_res = run_command_exec({"wpa_cli", "-i", wifi_interface_, "status"}, {}, 3000);
    if (wpa_res.exit_code == 0) {
        const auto kv = parse_wpa_status_output(wpa_res.output);
        const auto state_it = kv.find("wpa_state");
        if (state_it != kv.end() && state_it->second == "COMPLETED") {
            status.connected = true;
            if (auto it = kv.find("ssid"); it != kv.end() && !it->second.empty()) {
                status.ssid = it->second;
            }
            if (auto it = kv.find("ip_address"); it != kv.end() && !it->second.empty()) {
                status.ip_address = it->second;
            }
        }
    }

    if (status.connected) {
        const auto link_res = run_command_exec({"iw", "dev", wifi_interface_, "link"}, {}, 3000);
        if (link_res.exit_code == 0) {
            parse_iw_link_output(link_res.output, status);
        }
        if (!status.ip_address.has_value()) {
            const auto ip_res =
                run_command_exec({"ip", "-4", "addr", "show", "dev", wifi_interface_}, {}, 3000);
            status.ip_address = parse_ipv4_from_ip_addr(ip_res.output);
        }
    }
    return status;
}

std::vector<WiFiNetworkInfo> LinuxWiFiController::scan_networks() {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<std::string> cmd = {"iw", "dev", wifi_interface_, "scan"};
    if (ap_active_) {
        cmd.push_back("ap-force");
    }
    const auto res = run_command_exec(cmd, {}, 12000);
    if (res.exit_code == 0) {
        auto parsed = parse_iw_scan_output(res.output);
        if (!parsed.empty()) {
            cached_scan_ = parsed;
            return parsed;
        }
    }
    return cached_scan_;
}

// ---------- LinuxNetworkSharing ----------

LinuxNetworkSharing::LinuxNetworkSharing(const AppConfig& config)
    : LinuxNetworkSharing(config.network_sharing_script,
                          config.wifi_interface,
                          config.eth_interface) {}

LinuxNetworkSharing::LinuxNetworkSharing(std::string script_path,
                                         std::string wan_interface,
                                         std::string lan_interface)
    : script_path_(std::move(script_path)),
      wan_interface_(std::move(wan_interface)),
      lan_interface_(std::move(lan_interface)) {}

bool LinuxNetworkSharing::enable_sharing() {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto res = run_command_exec(
        {script_path_, "start"},
        {{"DATN_WAN_IF", wan_interface_}, {"DATN_LAN_IF", lan_interface_}},
        10000);
    if (res.exit_code != 0) {
        Logger::instance().error("datn.linux_net",
                                 "network_sharing start failed: " + res.output);
        enabled_ = false;
        return false;
    }
    enabled_ = true;
    Logger::instance().info("datn.linux_net",
                            "Enabled Ethernet sharing (" + lan_interface_ + " -> " +
                                wan_interface_ + ")");
    return true;
}

void LinuxNetworkSharing::disable_sharing() {
    std::lock_guard<std::mutex> lock(mutex_);
    (void)run_command_exec(
        {script_path_, "stop"},
        {{"DATN_WAN_IF", wan_interface_}, {"DATN_LAN_IF", lan_interface_}},
        10000);
    enabled_ = false;
    Logger::instance().info("datn.linux_net", "Disabled Ethernet sharing.");
}

bool LinuxNetworkSharing::is_sharing_enabled() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return enabled_;
}

}  // namespace datn
