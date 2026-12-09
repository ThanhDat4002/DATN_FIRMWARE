# DATN Firmware — Thiết bị chuyển đổi WiFi sang Ethernet (Rockchip RV1106G2)

## 1. Phần cứng mục tiêu

| Thành phần | Linh kiện / Thông số | Giao tiếp / Chân kết nối |
|---|---|---|
| **SoC** | Rockchip **RV1106G2** (`128 MB DDR3L`, QFN-128) | `VDD_0V9` cố định `0.90 V`, CPU OPP `408–1200 MHz` |
| **Flash lưu trữ** | Winbond **W25N02KVZEIR** (`256 MB` SPI NAND) | `&sfc` (FSPI, 75 MHz, 4-bit RX), UBIFS |
| **WiFi 6 (2.4/5 GHz)** | **BL-M8800DS2** (`AIC8800D80`) | `&sdio` (`SDMMC1_M0`, 4-bit, `1.8 V`), `WL_PWR = GPIO3_C4` |
| **Ethernet 10/100** | **HR911105A** (RJ45 tích hợp biến áp) | `&gmac` + FEPHY nội bộ (`eth0`) |
| **Nút nhấn cấu hình** | `SW3` (Active LOW) | `GPIO3_A3` (`gpio99` qua sysfs) |
| **2 LED trạng thái** | `ETH_LED0` (Xanh) & `ETH_LED1` (Đỏ/Vàng) trên RJ45 | `GPIO3_A4` (`gpio100`) & `GPIO3_A5` (`gpio101`) |
| **Debug / Nạp firmware** | UART `J1` (`115200 8N1`) & USB-C `U4` (`SW2` MaskROM) | `UART2_M1` (`GPIO1_B2`/`B3`), `usbdrd_dwc3` |

---

## 2. Phần mềm dùng những gì? Ở đâu?

### 2.1. Ngăn xếp công nghệ (Tech Stack)

| Tầng | Công nghệ / Công cụ sử dụng | Vai trò trong hệ thống |
|---|---|---|
| **Bootloader & Kernel** | U-Boot + Linux **5.10.160** (tùy biến DTS & defconfig) | Khởi động SPI NAND, nạp Device Tree `rv1106g2-wifi2eth.dtb`, tắt NPU/ISP/Camera/BT và giảm `CMA=8M` để tối ưu RAM `128 MB` |
| **Hệ điều hành RootFS** | **Buildroot 2023.02.6** (`uClibc`, BusyBox, SysV init) | RootFS gọn nhẹ (~`12 MB` UBIFS), quản lý boot bằng `init.d`, giữ đăng nhập UART (`getty`) |
| **Driver WiFi** | `aic8800_bsp.ko` + `aic8800_fdrv.ko` (`radxa-pkg/aic8800`) | Tạo giao diện `wlan0` hỗ trợ cả chế độ trạm (**STA** 2.4/5 GHz) và phát điểm truy cập (**SoftAP**) |
| **Ứng dụng chính (`datn_app`)** | **C++17** thuần thư viện chuẩn + POSIX (0 thư viện ngoài, không `std::filesystem`, không Python) | Quản lý FSM 5 trạng thái, đọc nút `SW3`, điều khiển LED, giám sát WiFi, lưu cấu hình JSON + SHA-256, chạy Embedded HTTP Server |
| **Công cụ mạng Linux** | `iw`, `wpa_supplicant`, `wpa_cli`, `hostapd`, `udhcpc`, `iproute2`, `dnsmasq`, `iptables` | Quét WiFi, kết nối WPA2/WPA3 (kể cả mạng ẩn), phát SoftAP cấu hình tạm, cấp DHCP và NAT chia sẻ mạng |
| **Giao diện Web cấu hình** | HTML5 + CSS3 + JavaScript thuần (**100% cục bộ**, 0 CDN/Internet) | Trang cấu hình WiFi ưu tiên điện thoại tại `http://192.168.4.1`, hỗ trợ Captive Portal `302` |

### 2.2. Bản đồ thư mục & mã nguồn trong repository

```text
DATN_FIRMWARE/
├── Makefile                                  # Biên dịch native PC hoặc cross-compile ARM uClibc (`make arm`)
├── development/                              # Ứng dụng lõi C++17 (datn_app)
│   ├── include/datn/                         # Header khai báo cấu trúc & interface
│   └── src/
│       ├── main.cpp                          # Điểm vào CLI, nạp cấu hình, chạy daemon hardware chờ SIGINT/SIGTERM
│       ├── application.cpp                   # Điều phối toàn bộ module và đăng ký hook FSM (on_enter/on_exit)
│       ├── fsm.cpp                           # StateManager — máy trạng thái 5 trạng thái (nơi duy nhất đổi state)
│       ├── button_monitor.cpp                # Luồng đọc nút SW3 (chu kỳ 50 ms, chống dội, phân biệt nhấn ngắn / giữ >= 3s)
│       ├── led_controller.cpp                # Luồng điều khiển 2 LED theo trạng thái (chu kỳ 200 ms + phản hồi tức thì)
│       ├── wifi_monitor.cpp                  # Luồng kiểm tra kết nối WiFi mỗi 5 s và tự kết nối lại khi mất mạng
│       ├── linux_hardware.cpp                # Giao tiếp phần cứng thật: sysfs GPIO, iw/wpa_supplicant/hostapd/udhcpc, gọi network_sharing.sh
│       ├── hardware_factory.cpp              # Chọn adapter phần cứng thật (`hardware`) hoặc mô phỏng (`mock` nếu có)
│       ├── config.cpp                        # Nạp và kiểm tra hợp lệ file cấu hình `/etc/datn/app_config.json`
│       ├── config_storage.cpp                # Lưu/đọc `/userdata/wifi_config.json` (SHA-256, ghi atomic, quyền 0600)
│       ├── logger.cpp                        # Ghi log đa luồng, tự che mật khẩu/PSK, xoay vòng file log tối đa 256 KiB
│       ├── validators.cpp                    # Kiểm tra SSID (1–32 byte UTF-8) và mật khẩu WiFi (rỗng hoặc 8–63 ký tự)
│       ├── sha256.cpp & json_utils.cpp       # Triển khai SHA-256 (FIPS 180-4) và parser/serializer JSON tự viết
│       └── (posix_fs.hpp)                    # Thao tác tệp/thư mục thuần POSIX (thay thế std::filesystem cho uClibc)
├── web_interface/                            # Web cấu hình nhúng (chỉ bật trong trạng thái CONFIG)
│   ├── http_server.{hpp,cpp}                 # Embedded HTTP/1.1 Server viết bằng POSIX socket (API + Captive Portal 302)
│   └── static/
│       ├── index.html                        # Giao diện 1 trang cấu hình WiFi cục bộ
│       ├── style.css                         # Giao diện mobile-first (không phụ thuộc Internet)
│       └── app.js                            # Gọi API `/api/status`, `/api/scan`, `/api/connect`, `/api/clear-config`
├── scripts/
│   ├── network_sharing.sh                    # Thiết lập DHCP + NAT `eth0 -> wlan0` và DHCP cho SoftAP `wlan0`
│   ├── t6_t7_target_diag.sh                  # Script chẩn đoán nhanh hệ thống trên bo mạch RV1106G2
│   └── run_pc_mock.sh                        # Script chạy nhanh bản mô phỏng trên PC (khi có mock_hardware)
└── embedded_linux/                           # Cấu hình hệ điều hành nhúng & đóng gói ảnh nạp SPI NAND
    ├── board/
    │   ├── rv1106g2-wifi2eth.dts             # Device Tree RV1106G2 (SDIO WiFi, GMAC Ethernet, SPI NAND, tắt SDMMC0, OPP <= 1200 MHz)
    │   ├── rv1106g2-wifi2eth.config          # Cấu hình Linux Kernel 5.10.160 (cfg80211, WPA2/WPA3, sysfs GPIO, tắt BT)
    │   ├── rv1106g2_wifi2eth_defconfig       # Cấu hình gói Buildroot (wpa_supplicant, hostapd, iw, dnsmasq, iptables, iperf3...)
    │   ├── BoardConfig-SPI_NAND-Buildroot-RV1106G2_WiFi2Eth.mk
    │   └── post-build.sh                     # Tắt service dnsmasq/dhcpcd mặc định để tránh xung đột với datn_app
    ├── rootfs_overlay/
    │   └── etc/
    │       ├── datn/app_config.json          # Cấu hình runtime trên mạch (GPIO 99/100/101, AP SSID/IP, timeout, đường dẫn)
    │       └── init.d/
    │           ├── S20mount_userdata         # Mount phân vùng UBIFS `/userdata` (`mtd5`) để lưu cấu hình bền vững
    │           ├── S45wifi_aic8800           # Nạp `aic8800_bsp.ko` & `aic8800_fdrv.ko` (`aicwf_dbg_level=1`), đợi `wlan0`
    │           └── S99datn                   # Khởi chạy daemon `/usr/bin/datn_app --mode hardware`
    ├── build_kernel_wifi.sh                  # Biên dịch Kernel + DTB + module `aic8800`
    ├── pack_overlay.sh                       # Đóng gói `datn_app`, `network_sharing.sh` và `web_interface/static/` vào overlay
    ├── pack_images.sh                        # Tạo `env.img`, `rootfs.img`, `userdata.img`, `oem.img` và `update.img`
    └── flash_spi_nand.sh                     # Script nạp toàn bộ `update.img` hoặc nạp nhanh riêng `rootfs.img` qua USB MaskROM
```

### 2.3. Bố cục phân vùng SPI NAND (`W25N02KV` 256 MB) và quy hoạch mạng

- **Phân vùng Flash (`mtdparts=spi-nand0:...`):**
  `mtd0` `env` (`256 KB`) → `mtd1` `idblock` (`256 KB`) → `mtd2` `uboot` (`512 KB`) → `mtd3` `boot` (`4 MB`) → `mtd4` `oem` (`16 MB`) → `mtd5` `userdata` (`16 MB`, UBIFS lưu `/userdata/wifi_config.json`) → `mtd6` `rootfs` (`210 MB`, UBIFS).
- **Quy hoạch mạng:**
  - **Chế độ cấu hình (`CONFIG`):** `wlan0` phát SoftAP mở **`WiFi2Eth-Setup`**, IP tĩnh `192.168.4.1/24`, `dnsmasq` cấp DHCP `192.168.4.10–192.168.4.50` + DNS wildcard trỏ về `192.168.4.1`, Web Server lắng nghe cổng `80`.
  - **Chế độ hoạt động (`ACTIVE`):** `wlan0` kết nối WiFi router (nhận IP DHCP qua `udhcpc`); `eth0` đặt IP tĩnh `192.168.50.1/24`, `dnsmasq` cấp DHCP `192.168.50.10–192.168.50.100` (gateway & DNS = `192.168.50.1`), bật `ip_forward=1` và `iptables` NAT `MASQUERADE` (`eth0 ↔ wlan0`); **Web cổng `80` bị đóng hoàn toàn**.

---

## 3. Luồng hoạt động của hệ thống

### 3.1. Kiến trúc tổng thể & luồng tương tác

```mermaid
flowchart TB
    subgraph HW["Phần cứng RV1106G2"]
        BTN["Nút SW3 (gpio99)"]
        LED["2 LED RJ45 (gpio100/101)"]
        WIFI["BL-M8800DS2 (wlan0)"]
        ETH["HR911105A (eth0)"]
        NAND["SPI NAND (/userdata)"]
    end

    subgraph APP["Ứng dụng C++17 (/usr/bin/datn_app)"]
        BM["ButtonMonitor (50 ms)"]
        FSM["StateManager (FSM 5 trạng thái)"]
        LC["LedController (200 ms)"]
        WM["WiFiMonitor (5 s)"]
        CS["FileConfigStorage (SHA-256 + 0600)"]
        HTTP["EmbeddedHttpServer (:80, chỉ bật khi CONFIG)"]
        NET["LinuxWiFiController & LinuxNetworkSharing"]
    end

    subgraph OS["Công cụ mạng Linux"]
        AP["hostapd + dnsmasq AP (192.168.4.1)"]
        STA["iw + wpa_supplicant + udhcpc"]
        NAT["network_sharing.sh (dnsmasq LAN + iptables NAT)"]
    end

    BTN --> BM --> FSM
    FSM --> LC --> LED
    FSM <--> CS <--> NAND
    FSM --> HTTP
    HTTP -- "SSID + Password" --> FSM
    FSM --> NET
    WM <--> NET
    WM -- "WIFI_LOST_PROLONGED" --> FSM
    NET --> AP --> WIFI
    NET --> STA --> WIFI
    NET --> NAT --> ETH
```

### 3.2. Luồng khởi động khi cấp nguồn (~15 giây tới khi có mạng)

1. **U-Boot & Linux Kernel (`0–5 s`):** Nạp `boot.img` (`zImage` + `rv1106g2-wifi2eth.dtb`), gắn phân vùng `ubi0:rootfs` trên `/`.
2. **`S20mount_userdata`:** Gắn phân vùng `mtd5` (`/dev/ubi1_0`) lên `/userdata` để đọc/ghi cấu hình bền vững.
3. **`S45wifi_aic8800`:** Đặt `dmesg -n 4`, nạp `aic8800_bsp.ko` + `aic8800_fdrv.ko aicwf_dbg_level=1`, chờ tối đa `10 s` cho `wlan0` sẵn sàng.
4. **`S99datn` (`~6 s`):** Khởi chạy `datn_app --config /etc/datn/app_config.json --mode hardware`:
   - Export `gpio99/100/101`, khởi động các luồng `StateManager`, `LedController`, `ButtonMonitor`, `WiFiMonitor`.
   - Kiểm tra `/userdata/wifi_config.json` (xác thực checksum SHA-256):
     - **Chưa có cấu hình hoặc file hỏng:** Ở lại trạng thái **`IDLE`**, chờ người dùng nhấn giữ `SW3`.
     - **Có cấu hình hợp lệ:** Tự phát sự kiện `WIFI_CONFIG_RECEIVED` → **`CONNECTING`** → kết nối WiFi → **`ACTIVE`** (~giây thứ **15** sau khi bật nguồn) và bật chia sẻ Ethernet `eth0` mà không cần cấu hình lại.

### 3.3. Máy trạng thái FSM (5 trạng thái)

Mọi thay đổi trạng thái đều đi qua duy nhất `StateManager` (`development/src/fsm.cpp`):

```mermaid
stateDiagram-v2
    [*] --> IDLE
    IDLE --> CONFIG : BUTTON_HOLD (>= 3s)
    IDLE --> CONNECTING : WIFI_CONFIG_RECEIVED (tự nạp lúc boot)
    CONFIG --> CONNECTING : WIFI_CONFIG_RECEIVED (từ Web UI)
    CONFIG --> IDLE : CONFIG_TIMEOUT (300s)
    CONNECTING --> ACTIVE : WIFI_CONNECTED
    CONNECTING --> ERROR : WIFI_CONNECT_FAILED / CONNECT_TIMEOUT (30s)
    ACTIVE --> CONFIG : BUTTON_HOLD (>= 3s, đổi WiFi)
    ACTIVE --> IDLE : WIFI_LOST_PROLONGED (mất WiFi kéo dài)
    ERROR --> IDLE : ERROR_TIMEOUT (10s)
    ERROR --> CONFIG : BUTTON_HOLD (>= 3s)
```

| Trạng thái | Hành vi hệ thống | LED Xanh (`ETH_LED0`) | LED Đỏ (`ETH_LED1`) |
|---|---|---|---|
| **`IDLE`** | Tắt AP, tắt Web `:80`, tắt chia sẻ `eth0`, chờ nút `SW3` | Tắt | Sáng liên tục |
| **`CONFIG`** | Ngắt WiFi cũ, quét sẵn 2.4/5 GHz, phát AP `WiFi2Eth-Setup` (`192.168.4.1`) + bật Web `:80` | Nhấp nháy chậm (`1 Hz`) | Tắt |
| **`CONNECTING`** | Tắt Web `:80` & AP, chạy `wpa_supplicant` + `udhcpc` trên `wlan0` (timeout `30 s`) | Nhấp nháy nhanh (`5 Hz`) | Tắt |
| **`ACTIVE`** | Lưu `/userdata/wifi_config.json` (`0600`, bỏ qua nếu không đổi), bật DHCP + NAT `eth0 → wlan0`, `WiFiMonitor` giám sát mỗi `5 s` | Sáng liên tục | Tắt |
| **`ERROR`** | Tắt Web/AP/NAT, giữ báo lỗi `10 s` rồi tự về `IDLE` (không ghi đè cấu hình cũ) | Tắt | Nhấp nháy nhanh (`5 Hz`) |

### 3.4. Luồng người dùng cấu hình lần đầu hoặc đổi mạng WiFi

1. **Nhấn giữ nút `SW3` ≥ 3 giây** (từ `IDLE`, `ACTIVE` hay `ERROR`; nhấn ngắn `< 3s` bị bỏ qua).
2. Thiết bị tự quét các mạng 2.4 GHz & 5 GHz xung quanh, bật SoftAP **`WiFi2Eth-Setup`** và mở Web Server tại **`http://192.168.4.1`** (Captive Portal tự động chuyển hướng trình duyệt điện thoại/laptop về trang cấu hình).
3. Người dùng chọn mạng WiFi từ danh sách (hoặc chọn **Khác...** cho mạng ẩn `scan_ssid=1`), nhập mật khẩu và nhấn **Kết nối**.
   - Nếu chọn **Xóa cấu hình WiFi đã lưu**, API `/api/clear-config` sẽ xóa `/userdata/wifi_config.json` để lần khởi động sau thiết bị ở `IDLE`.
4. `datn_app` tắt ngay Web `:80` và AP, chuyển `wlan0` sang chế độ STA để kết nối router:
   - **Thành công:** Lưu cấu hình (ghi file tạm + `fsync` + `rename` atomic + `chmod 0600` + SHA-256), chạy `/usr/bin/network_sharing.sh start` để cấp DHCP `192.168.50.x` và NAT Internet cho thiết bị cắm cổng RJ45.
   - **Thất bại (sai mật khẩu / quá 30 s):** Chuyển `ERROR` trong `10 s` rồi về `IDLE`.

### 3.5. Luồng giám sát & tự phục hồi khi mất WiFi (`WiFiMonitor`)

- Khi ở trạng thái **`ACTIVE`**, `WiFiMonitor` kiểm tra trạng thái liên kết `wlan0` mỗi **5 giây**.
- Nếu phát hiện mất kết nối tạm thời: tự động thử kết nối lại tối đa **3 lần** (`wifi_reconnect_attempts = 3`):
  - Nếu kết nối lại thành công → tiếp tục duy trì **`ACTIVE`** liền mạch.
  - Nếu hết số lần thử vẫn mất mạng → phát sự kiện `WIFI_LOST_PROLONGED` để tắt chia sẻ `eth0` và đưa hệ thống về **`IDLE`** an toàn.



## 4. Kết quả đã kiểm chứng thực tế trên bo mạch RV1106G2

- **Khởi động & tự kết nối lại (`reboot` / nạp `--rootfs-only`):** Linux + `datn_app` sẵn sàng ở giây thứ **`6 s`**, tự đọc `/userdata/wifi_config.json` vào `ACTIVE` và bật NAT `eth0 → wlan0` ở giây thứ **`15 s`** (đạt mục tiêu `< 60 s`).
- **Ổn định hệ thống:** 0 lỗi `cpufreq` (5 mức `408–1200 MHz`), RAM sử dụng chỉ **`12–17 MB`** (`89–94 MB` available trên `128 MB DDR3L`), nhiệt độ SoC **`52.3–54.1 °C`**.
- **Toàn bộ luồng cấu hình & chia sẻ mạng thật:** Nhấn giữ `SW3` (`3.02 s`) → `WiFi2Eth-Setup` (`192.168.4.1`) → kết nối WiFi (`6 s`) → đóng cổng `:80` → cấp DHCP `eth0` (`192.168.50.46`) cho laptop, `tracepath` qua đúng `192.168.50.1 → 192.168.16.1 → Internet`, `ping 8.8.8.8` `0% loss` (`avg 24.5 ms`), `curl https://www.google.com` trả `HTTP/2 200`, không rò rỉ mật khẩu trong `/var/log/datn_app.log`, tự phục hồi mất WiFi tạm thời trong **`3 s`**.
