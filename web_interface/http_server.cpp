#include "web_interface/http_server.hpp"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstring>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <vector>

#include "datn/json_utils.hpp"
#include "datn/logger.hpp"
#include "datn/posix_fs.hpp"
#include "datn/validators.hpp"

namespace datn {

int signal_dbm_to_percent(int dbm) {
    if (dbm <= -100) return 0;
    if (dbm >= -50) return 100;
    return 2 * (dbm + 100);
}

namespace {

constexpr std::size_t kMaxHttpRequestBytes = 16 * 1024;

std::string to_lower_ascii(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return s;
}

std::string strip_query_string(const std::string& target) {
    const std::size_t q = target.find('?');
    return q == std::string::npos ? target : target.substr(0, q);
}

std::string mime_type_for_filename(const std::string& filename) {
    auto ends_with = [&](const std::string& suffix) {
        return filename.size() >= suffix.size() &&
               filename.compare(filename.size() - suffix.size(), suffix.size(), suffix) == 0;
    };
    if (ends_with(".html")) return "text/html; charset=utf-8";
    if (ends_with(".css")) return "text/css; charset=utf-8";
    if (ends_with(".js")) return "application/javascript; charset=utf-8";
    if (ends_with(".svg")) return "image/svg+xml";
    return "application/octet-stream";
}

bool send_all(int fd, const char* data, std::size_t len) {
    std::size_t sent_total = 0;
    while (sent_total < len) {
        const ssize_t n = ::send(fd, data + sent_total, len - sent_total, MSG_NOSIGNAL);
        if (n < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        if (n == 0) {
            return false;
        }
        sent_total += static_cast<std::size_t>(n);
    }
    return true;
}

std::string format_http_response(const HttpResponse& resp) {
    std::ostringstream oss;
    oss << "HTTP/1.1 " << resp.status_code << " " << resp.status_text << "\r\n"
        << "Content-Type: " << resp.content_type << "\r\n"
        << "Content-Length: " << resp.body.size() << "\r\n"
        << "X-Content-Type-Options: nosniff\r\n"
        << "X-Frame-Options: DENY\r\n"
        << "Content-Security-Policy: default-src 'self'; style-src 'self'; script-src 'self'; img-src 'self' data:\r\n";
    if (resp.location.has_value()) {
        oss << "Location: " << *resp.location << "\r\n";
    }
    if (resp.no_store) {
        oss << "Cache-Control: no-store\r\n";
    }
    oss << "Connection: close\r\n\r\n" << resp.body;
    return oss.str();
}

HttpResponse make_json_error(int code,
                             const std::string& status_text,
                             const std::string& error_msg,
                             const std::optional<std::string>& extra_state = std::nullopt) {
    HttpResponse resp;
    resp.status_code = code;
    resp.status_text = status_text;
    resp.content_type = "application/json; charset=utf-8";
    resp.no_store = true;
    std::ostringstream body;
    body << "{\"ok\":false,\"error\":" << json_quote(error_msg);
    if (extra_state.has_value()) {
        body << ",\"state\":" << json_quote(*extra_state);
    }
    body << "}";
    resp.body = body.str();
    return resp;
}

std::string json_opt_string(const std::optional<std::string>& opt) {
    return opt.has_value() ? json_quote(*opt) : "null";
}

std::string json_opt_int(const std::optional<int>& opt) {
    return opt.has_value() ? std::to_string(*opt) : "null";
}

}  // namespace

EmbeddedHttpServer::EmbeddedHttpServer(StateManager& state_manager,
                                       WiFiInterface& wifi,
                                       std::string host,
                                       int port,
                                       std::string static_dir,
                                       ClearConfigCallback clear_config_callback,
                                       SavedConfigProvider saved_config_provider,
                                       std::string captive_portal_host)
    : state_manager_(state_manager),
      wifi_(wifi),
      host_(std::move(host)),
      port_(port),
      static_dir_(std::move(static_dir)),
      clear_config_callback_(std::move(clear_config_callback)),
      saved_config_provider_(std::move(saved_config_provider)),
      captive_portal_host_(std::move(captive_portal_host)) {}

EmbeddedHttpServer::~EmbeddedHttpServer() {
    stop();
}

bool EmbeddedHttpServer::is_running() const {
    return running_.load();
}

std::optional<int> EmbeddedHttpServer::bound_port() const {
    std::lock_guard<std::mutex> lock(lifecycle_mutex_);
    if (!running_.load()) {
        return std::nullopt;
    }
    return bound_port_;
}

std::optional<std::string> EmbeddedHttpServer::bound_url() const {
    std::lock_guard<std::mutex> lock(lifecycle_mutex_);
    if (!running_.load() || !bound_port_.has_value()) {
        return std::nullopt;
    }
    return "http://" + host_ + ":" + std::to_string(*bound_port_);
}

void EmbeddedHttpServer::reset_submission_lock() {
    std::lock_guard<std::mutex> lock(submit_mutex_);
    submission_pending_ = false;
}

void EmbeddedHttpServer::start() {
    std::string url;
    {
        std::lock_guard<std::mutex> lock(lifecycle_mutex_);
        if (running_.load()) {
            return;
        }
        reset_submission_lock();

        const int fd = ::socket(AF_INET, SOCK_STREAM, 0);
        if (fd < 0) {
            throw std::runtime_error("Failed to create HTTP server socket");
        }

        int opt = 1;
        ::setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_port = htons(static_cast<uint16_t>(port_));
        if (::inet_pton(AF_INET, host_.c_str(), &addr.sin_addr) != 1) {
            ::close(fd);
            throw std::invalid_argument("Invalid HTTP bind IPv4 address: " + host_);
        }

        if (::bind(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0) {
            const int err = errno;
            ::close(fd);
            throw std::runtime_error("Failed to bind HTTP server on " + host_ + ":" +
                                     std::to_string(port_) + " (" + std::strerror(err) + ")");
        }

        if (::listen(fd, 16) < 0) {
            const int err = errno;
            ::close(fd);
            throw std::runtime_error(std::string("Failed to listen on HTTP socket: ") +
                                     std::strerror(err));
        }

        sockaddr_in actual{};
        socklen_t actual_len = sizeof(actual);
        if (::getsockname(fd, reinterpret_cast<sockaddr*>(&actual), &actual_len) == 0) {
            bound_port_ = static_cast<int>(ntohs(actual.sin_port));
        } else {
            bound_port_ = port_;
        }

        listen_fd_ = fd;
        stop_requested_.store(false);
        running_.store(true);
        accept_thread_ = std::thread(&EmbeddedHttpServer::accept_loop, this);
        url = "http://" + host_ + ":" + std::to_string(*bound_port_);
    }

    Logger::instance().info("datn.web", "Embedded C++ HTTP Configuration server STARTED at " + url);
}

void EmbeddedHttpServer::stop() {
    std::thread to_join;
    int fd_to_close = -1;
    bool was_running = false;

    {
        std::lock_guard<std::mutex> lock(lifecycle_mutex_);
        was_running = running_.exchange(false);
        stop_requested_.store(true);
        fd_to_close = listen_fd_;
        listen_fd_ = -1;
        bound_port_.reset();
        if (accept_thread_.joinable() && accept_thread_.get_id() != std::this_thread::get_id()) {
            to_join = std::move(accept_thread_);
        }
    }

    if (fd_to_close >= 0) {
        ::shutdown(fd_to_close, SHUT_RDWR);
        ::close(fd_to_close);
    }

    if (to_join.joinable()) {
        to_join.join();
    }

    reset_submission_lock();
    if (was_running) {
        Logger::instance().info("datn.web", "Embedded C++ HTTP Configuration server STOPPED");
    }
}

void EmbeddedHttpServer::accept_loop() {
    while (!stop_requested_.load()) {
        int fd = -1;
        {
            std::lock_guard<std::mutex> lock(lifecycle_mutex_);
            fd = listen_fd_;
        }
        if (fd < 0) {
            break;
        }

        pollfd pfd{};
        pfd.fd = fd;
        pfd.events = POLLIN;
        const int ready = ::poll(&pfd, 1, 50);
        if (ready <= 0) {
            continue;
        }
        if ((pfd.revents & (POLLERR | POLLHUP | POLLNVAL)) != 0) {
            break;
        }
        if ((pfd.revents & POLLIN) == 0) {
            continue;
        }

        sockaddr_in client_addr{};
        socklen_t client_len = sizeof(client_addr);
        const int client_fd =
            ::accept(fd, reinterpret_cast<sockaddr*>(&client_addr), &client_len);
        if (client_fd < 0) {
            continue;
        }

        // Handle each client request in a short-lived detached/synchronous step.
        // Because embedded config UI serves 1 user over local AP, handling directly
        // with tight socket timeouts avoids detached-thread use-after-free on stop().
        handle_client_socket(client_fd);
    }
}

void EmbeddedHttpServer::handle_client_socket(int client_fd) {
    timeval tv{};
    tv.tv_sec = 2;
    tv.tv_usec = 0;
    ::setsockopt(client_fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    ::setsockopt(client_fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

    std::string raw;
    raw.reserve(2048);
    std::size_t header_end = std::string::npos;
    std::size_t content_length = 0;

    char buf[1024];
    while (raw.size() < kMaxHttpRequestBytes) {
        const ssize_t n = ::recv(client_fd, buf, sizeof(buf), 0);
        if (n < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (n == 0) {
            break;
        }
        raw.append(buf, static_cast<std::size_t>(n));

        if (header_end == std::string::npos) {
            header_end = raw.find("\r\n\r\n");
            if (header_end != std::string::npos) {
                const std::string headers_part = raw.substr(0, header_end);
                std::istringstream hss(headers_part);
                std::string line;
                std::getline(hss, line);  // request line
                while (std::getline(hss, line)) {
                    const std::size_t colon = line.find(':');
                    if (colon == std::string::npos) continue;
                    const std::string key = to_lower_ascii(trim_whitespace(line.substr(0, colon)));
                    if (key == "content-length") {
                        try {
                            content_length =
                                static_cast<std::size_t>(std::stoul(trim_whitespace(line.substr(colon + 1))));
                        } catch (...) {
                            content_length = 0;
                        }
                    }
                }
            }
        }

        if (header_end != std::string::npos) {
            const std::size_t body_have = raw.size() - (header_end + 4);
            if (body_have >= content_length) {
                break;
            }
        }
    }

    if (header_end == std::string::npos) {
        ::close(client_fd);
        return;
    }

    const std::size_t first_eol = raw.find("\r\n");
    const std::string request_line = raw.substr(0, first_eol);
    std::istringstream rls(request_line);
    std::string method;
    std::string target;
    rls >> method >> target;

    std::string body;
    if (content_length > 0 && raw.size() >= header_end + 4) {
        body = raw.substr(header_end + 4, content_length);
    }

    HttpResponse resp = handle_request(method, target, body, /*invoke_after_send=*/false);
    const std::string wire = format_http_response(resp);
    (void)send_all(client_fd, wire.data(), wire.size());
    ::shutdown(client_fd, SHUT_WR);
    ::close(client_fd);

    // Dispatch FSM event ONLY AFTER HTTP response is flushed & closed to prevent races.
    if (resp.after_send) {
        resp.after_send();
    }
}

HttpResponse EmbeddedHttpServer::handle_request(const std::string& method,
                                                const std::string& raw_target,
                                                const std::string& body,
                                                bool invoke_after_send) {
    const std::string path = strip_query_string(raw_target);
    HttpResponse resp;

    if (method == "GET" && path == "/") {
        resp = handle_static_file("index.html");
    } else if (method == "GET" && path.rfind("/static/", 0) == 0) {
        resp = handle_static_file(path.substr(8));
    } else if (method == "GET" && path == "/api/status") {
        resp = handle_api_status();
    } else if (method == "GET" && path == "/api/scan") {
        resp = handle_api_scan();
    } else if (method == "POST" && path == "/api/connect") {
        resp = handle_api_connect(body);
    } else if (method == "POST" && path == "/api/disconnect") {
        resp = handle_api_disconnect();
    } else if (method == "GET" && path == "/api/saved-password") {
        resp = handle_api_saved_password();
    } else if (method == "POST" && path == "/api/clear-config") {
        resp = handle_api_clear_config();
    } else if ((method == "GET" || method == "HEAD") && path.rfind("/api/", 0) != 0 &&
               path != "/api" && path.rfind("/static/", 0) != 0) {
        // Captive Portal redirect for OS connectivity probes (/generate_204,
        // /hotspot-detect.html, /connecttest.txt, /ncsi.txt, etc.) and arbitrary URLs.
        resp = handle_captive_portal_redirect();
    } else {
        resp = make_json_error(404, "Not Found", "Đường dẫn không tồn tại.");
    }

    if (invoke_after_send && resp.after_send) {
        auto cb = std::move(resp.after_send);
        resp.after_send = nullptr;
        cb();
    }
    return resp;
}

HttpResponse EmbeddedHttpServer::handle_captive_portal_redirect() const {
    const std::string target_host =
        captive_portal_host_.empty() ? std::string("192.168.4.1") : captive_portal_host_;
    std::string portal_url = "http://" + target_host;
    if (port_ > 0 && port_ != 80) {
        portal_url += ":" + std::to_string(port_);
    }
    portal_url += "/";

    HttpResponse resp;
    resp.status_code = 302;
    resp.status_text = "Found";
    resp.content_type = "text/html; charset=utf-8";
    resp.no_store = true;
    resp.location = portal_url;
    resp.body = "<!DOCTYPE html><html><head><meta charset=\"utf-8\">"
                "<meta http-equiv=\"refresh\" content=\"0;url=" +
                portal_url + "\"></head><body><a href=\"" + portal_url +
                "\">Mở trang cấu hình WiFi</a></body></html>";
    return resp;
}

HttpResponse EmbeddedHttpServer::handle_static_file(const std::string& filename) const {
    if (filename.empty() || filename.find("..") != std::string::npos ||
        filename.find('/') != std::string::npos || filename.find('\\') != std::string::npos ||
        filename.find('\0') != std::string::npos) {
        return make_json_error(400, "Bad Request", "Đường dẫn tệp không hợp lệ.");
    }

    const std::string full_path = posix_fs::join_path(static_dir_, filename);
    std::ifstream ifs(full_path, std::ios::binary);
    if (!ifs.is_open()) {
        return make_json_error(404, "Not Found", "Không tìm thấy tài nguyên tĩnh.");
    }

    std::ostringstream ss;
    ss << ifs.rdbuf();

    HttpResponse resp;
    resp.status_code = 200;
    resp.status_text = "OK";
    resp.content_type = mime_type_for_filename(filename);
    resp.body = ss.str();
    resp.no_store = false;
    return resp;
}

HttpResponse EmbeddedHttpServer::handle_api_status() const {
    const SystemState st = state_manager_.current_state();
    const WiFiStatus wst = wifi_.get_status();
    const auto active_creds = state_manager_.active_credentials();
    const auto last_err = state_manager_.last_error();
    const auto saved_cfg =
        saved_config_provider_ ? saved_config_provider_() : std::optional<StoredWiFiConfig>{};

    std::optional<int> signal_pct;
    if (wst.signal_dbm.has_value()) {
        signal_pct = signal_dbm_to_percent(*wst.signal_dbm);
    }

    std::ostringstream body;
    body << "{\"ok\":true"
         << ",\"state\":" << json_quote(to_string(st))
         << ",\"state_label\":" << json_quote(to_vietnamese_label(st))
         << ",\"last_error\":" << json_opt_string(last_err)
         << ",\"active_ssid\":"
         << (active_creds.has_value() ? json_quote(active_creds->ssid) : "null")
         << ",\"saved_ssid\":"
         << (saved_cfg.has_value() ? json_quote(saved_cfg->ssid) : "null")
         << ",\"saved_updated_at\":"
         << (saved_cfg.has_value() ? json_quote(saved_cfg->updated_at) : "null")
         << ",\"has_saved_password\":"
         << ((saved_cfg.has_value() && !saved_cfg->password.empty()) ? "true" : "false")
         << ",\"wifi\":{"
         << "\"connected\":" << (wst.connected ? "true" : "false")
         << ",\"ssid\":" << json_opt_string(wst.ssid)
         << ",\"signal_dbm\":" << json_opt_int(wst.signal_dbm)
         << ",\"signal_percent\":" << json_opt_int(signal_pct)
         << ",\"ip_address\":" << json_opt_string(wst.ip_address)
         << ",\"band\":" << json_opt_string(wst.band)
         << ",\"frequency_mhz\":" << json_opt_int(wst.frequency_mhz)
         << ",\"link_speed_mbps\":" << json_opt_int(wst.link_speed_mbps)
         << ",\"ap_active\":" << (wst.ap_active ? "true" : "false")
         << "}"
         << ",\"can_clear_config\":" << (clear_config_callback_ ? "true" : "false")
         << "}";

    HttpResponse resp;
    resp.status_code = 200;
    resp.status_text = "OK";
    resp.body = body.str();
    resp.no_store = true;
    return resp;
}

HttpResponse EmbeddedHttpServer::handle_api_scan() {
    std::vector<WiFiNetworkInfo> networks;
    try {
        networks = wifi_.scan_networks();
    } catch (const std::exception& ex) {
        Logger::instance().error("datn.web", std::string("WiFi scan failed: ") + ex.what());
        return make_json_error(500, "Internal Server Error",
                               "Không thể quét danh sách mạng WiFi.");
    }

    const auto saved_cfg =
        saved_config_provider_ ? saved_config_provider_() : std::optional<StoredWiFiConfig>{};

    std::sort(networks.begin(), networks.end(),
              [](const WiFiNetworkInfo& a, const WiFiNetworkInfo& b) {
                  return a.signal_dbm > b.signal_dbm;
              });

    std::ostringstream body;
    body << "{\"ok\":true,\"networks\":[";
    for (std::size_t i = 0; i < networks.size(); ++i) {
        const auto& net = networks[i];
        const int pct = signal_dbm_to_percent(net.signal_dbm);
        const char* level = pct >= 70 ? "strong" : (pct >= 40 ? "medium" : "weak");
        const bool is_saved = saved_cfg.has_value() && saved_cfg->ssid == net.ssid;
        if (i > 0) body << ",";
        body << "{\"ssid\":" << json_quote(net.ssid)
             << ",\"signal_dbm\":" << net.signal_dbm
             << ",\"signal_percent\":" << pct
             << ",\"signal_level\":" << json_quote(level)
             << ",\"secured\":" << (net.secured ? "true" : "false")
             << ",\"band\":" << json_quote(net.band)
             << ",\"frequency_mhz\":" << net.frequency_mhz
             << ",\"max_speed_mbps\":" << net.max_speed_mbps
             << ",\"wifi_standard\":" << json_quote(net.wifi_standard)
             << ",\"is_saved\":" << (is_saved ? "true" : "false")
             << "}";
    }
    body << "]}";

    HttpResponse resp;
    resp.status_code = 200;
    resp.status_text = "OK";
    resp.body = body.str();
    resp.no_store = true;
    return resp;
}

HttpResponse EmbeddedHttpServer::handle_api_connect(const std::string& body) {
    const auto parsed = parse_flat_json_object(body);
    if (!parsed.has_value()) {
        return make_json_error(400, "Bad Request", "Dữ liệu yêu cầu JSON không hợp lệ.");
    }

    const std::string raw_ssid = json_get_string(*parsed, "ssid").value_or("");
    const std::string raw_password = json_get_string(*parsed, "password").value_or("");
    const std::optional<bool> secured = json_get_bool(*parsed, "secured");

    std::string clean_ssid;
    std::string clean_password;
    try {
        std::tie(clean_ssid, clean_password) =
            validate_wifi_credentials(raw_ssid, raw_password, secured);
    } catch (const ValidationError& ex) {
        return make_json_error(400, "Bad Request", ex.what());
    }

    {
        std::lock_guard<std::mutex> lock(submit_mutex_);
        const SystemState current = state_manager_.current_state();
        if (current != SystemState::Config) {
            return make_json_error(409, "Conflict", "Thiết bị hiện không ở chế độ cấu hình.",
                                   to_string(current));
        }
        if (submission_pending_) {
            return make_json_error(
                409, "Conflict",
                "Yêu cầu kết nối đang được xử lý, vui lòng không gửi trùng.");
        }
        submission_pending_ = true;
    }

    const WiFiCredentials creds{clean_ssid, clean_password};
    Logger::instance().info(
        "datn.web",
        "Web config accepted SSID '" + clean_ssid + "'; queuing WIFI_CONFIG_RECEIVED.");

    const std::string msg = "Đã nhận cấu hình cho mạng '" + clean_ssid +
                            "'. Thiết bị đang chuyển sang chế độ kết nối; điểm phát cấu hình sẽ tắt.";
    HttpResponse resp;
    resp.status_code = 202;
    resp.status_text = "Accepted";
    resp.no_store = true;
    resp.body = "{\"ok\":true,\"ssid\":" + json_quote(clean_ssid) +
                ",\"message\":" + json_quote(msg) + "}";
    resp.after_send = [this, creds]() {
        FsmEvent ev;
        ev.type = EventType::WifiConfigReceived;
        ev.source = "web_config";
        ev.credentials = creds;
        state_manager_.post_event(std::move(ev));
    };
    return resp;
}

HttpResponse EmbeddedHttpServer::handle_api_disconnect() {
    try {
        wifi_.disconnect();
    } catch (const std::exception& ex) {
        Logger::instance().error("datn.web",
                                 std::string("Failed to disconnect WiFi: ") + ex.what());
        return make_json_error(500, "Internal Server Error", "Không thể hủy kết nối WiFi.");
    }

    reset_submission_lock();
    Logger::instance().info("datn.web", "WiFi disconnect requested via local config UI.");

    HttpResponse resp;
    resp.status_code = 200;
    resp.status_text = "OK";
    resp.no_store = true;
    resp.body = "{\"ok\":true,\"message\":\"Đã hủy kết nối WiFi hiện tại.\"}";
    return resp;
}

HttpResponse EmbeddedHttpServer::handle_api_saved_password() const {
    if (state_manager_.current_state() != SystemState::Config) {
        return make_json_error(409, "Conflict", "Chỉ có thể xem mật khẩu khi ở chế độ cấu hình.");
    }
    if (!saved_config_provider_) {
        return make_json_error(404, "Not Found", "Chưa có cấu hình WiFi nào được lưu.");
    }

    const auto saved = saved_config_provider_();
    if (!saved.has_value()) {
        return make_json_error(404, "Not Found", "Chưa có cấu hình WiFi nào được lưu.");
    }

    // Never log the raw password (D-009).
    Logger::instance().info("datn.web",
                            "Saved password viewed via local config UI for SSID '" + saved->ssid +
                                "'.");

    HttpResponse resp;
    resp.status_code = 200;
    resp.status_text = "OK";
    resp.no_store = true;
    resp.body = "{\"ok\":true,\"ssid\":" + json_quote(saved->ssid) +
                ",\"password\":" + json_quote(saved->password) + "}";
    return resp;
}

HttpResponse EmbeddedHttpServer::handle_api_clear_config() {
    if (!clear_config_callback_) {
        return make_json_error(
            501, "Not Implemented",
            "Chức năng xóa cấu hình bền vững chưa được gắn vào máy chủ.");
    }

    bool cleared = false;
    try {
        cleared = clear_config_callback_();
    } catch (const std::exception& ex) {
        Logger::instance().error("datn.web",
                                 std::string("Error while clearing saved config: ") + ex.what());
        return make_json_error(500, "Internal Server Error",
                               "Không thể xóa cấu hình đã lưu.");
    }

    HttpResponse resp;
    resp.status_code = 200;
    resp.status_text = "OK";
    resp.no_store = true;
    const std::string msg =
        cleared ? "Đã xóa cấu hình WiFi đã lưu." : "Không có cấu hình nào để xóa.";
    resp.body = std::string("{\"ok\":") + (cleared ? "true" : "false") +
                ",\"message\":" + json_quote(msg) + "}";
    return resp;
}

}  // namespace datn
