# DATN — Thiết bị chuyển đổi WiFi sang Ethernet (Rockchip RV1106G2)

> Tài liệu ngữ cảnh, tiến độ, kế hoạch và quyết định kỹ thuật chính thức nằm tại:
> `PROJECT_CONTEXT.md`, `PROGRESS.md`, `TASKS.md`, `DECISIONS.md`.

## Kiến trúc & công nghệ (C++17, 0 dependency ngoài — `D-004`, `D-013`, `D-014`)

- **Ngôn ngữ & build:** C++17 thuần thư viện chuẩn + POSIX, biên dịch bằng `Makefile` (`g++` trên PC; cross-compile cho **RV1106G2** bằng `make CXX=<cross-g++>` ở `T5`).
- **Tài nguyên gọn nhẹ:** Xuất 1 file thực thi duy nhất `build/datn_app` (~509 KB), tối ưu cho **RV1106G2** (128 MB DDR3L tích hợp, SPI NAND 256 MB).

### Cấu trúc mã nguồn (`T1`–`T4` bản C++17)

- `Makefile`: Build ứng dụng (`make`), chạy bộ kiểm thử (`make test`), dọn thư mục build (`make clean`).
- `development/include/datn/` & `development/src/`:
  - `config.{hpp,cpp}`: Cấu hình ứng dụng (`AppConfig`), chu kỳ tham khảo `D-007`, timeout FSM, cấu hình HTTP server và tệp lưu cấu hình WiFi.
  - `logger.{hpp,cpp}`: Logging đa luồng kèm bộ lọc tự động ẩn dữ liệu nhạy cảm (`password`, `psk`, `secret`, `token`, ...) theo `D-009`.
  - `validators.{hpp,cpp}`: Kiểm tra dữ liệu đầu vào SSID (không rỗng, tối đa 32 byte UTF-8, không ký tự điều khiển) và mật khẩu (8–63 ký tự hoặc rỗng với mạng mở).
  - `sha256.{hpp,cpp}` & `json_utils.{hpp,cpp}`: SHA-256 chuẩn FIPS 180-4 và parser/serializer JSON gọn nhẹ (0 dependency ngoài).
  - `hardware_interface.hpp`, `wifi_interface.hpp`, `web_server_interface.hpp`: Giao diện trừu tượng tách biệt hoàn toàn logic nghiệp vụ khỏi GPIO/WiFi thật.
  - `fsm.{hpp,cpp}`: FSM 5 trạng thái (`IDLE`, `CONFIG`, `CONNECTING`, `ACTIVE`, `ERROR`) và `StateManager` — nơi duy nhất thay đổi trạng thái (`D-006`).
  - `button_monitor.{hpp,cpp}`, `led_controller.{hpp,cpp}`, `wifi_monitor.{hpp,cpp}`: Luồng giám sát nút (`50 ms`, khử rung, nhấn ngắn/nhấn giữ), điều khiển 2 LED (`200 ms`, đủ 5 mẫu + phản hồi tức thì) và giám sát WiFi (`5 s`, thử kết nối lại tạm thời `CN-10`).
  - `config_storage.{hpp,cpp}`: `FileConfigStorage` lưu 1 cấu hình WiFi duy nhất với SHA-256 checksum, bỏ qua ghi nếu không đổi, ghi tệp tạm + `fsync` + `rename` atomic + quyền `0600`, phát hiện file hỏng về `IDLE`, tự kết nối lại khi khởi động (`CN-07`), xóa cấu hình (`CN-12`).
  - `application.{hpp,cpp}`, `hardware_factory.{hpp,cpp}`, `main.cpp`: Điều phối ứng dụng, factory adapter và CLI entry point.
- `web_interface/`:
  - `http_server.{hpp,cpp}`: Embedded HTTP/1.1 Server viết bằng POSIX socket trong C++17, **chỉ chạy khi ở trạng thái `CONFIG`** và đóng socket ngay khi rời `CONFIG`.
  - `static/index.html`, `static/style.css`, `static/app.js`: Giao diện 1 trang responsive ưu tiên điện thoại, 100% cục bộ không dùng CDN/Internet (`D-008`).
- `mock_hardware/`: `mock_gpio.{hpp,cpp}`, `mock_wifi.{hpp,cpp}`, `mock_console.{hpp,cpp}` — mô phỏng nút nhấn, 2 LED, WiFi STA/AP và chia sẻ mạng Ethernet trên PC.
- `scripts/run_pc_mock.sh`: Tự động build nếu cần và khởi chạy `./build/datn_app --mode mock`.
- `tests/`: Bộ kiểm thử tự động C++17 (`test_t1.cpp`, `test_t2.cpp`, `test_t3.cpp`, `test_t4.cpp`).

## Hướng dẫn biên dịch & chạy trên PC (không cần phần cứng thật)

1. **Biên dịch ứng dụng và chạy toàn bộ kiểm thử tự động:**
   ```bash
   make
   make test
   ```

2. **Chạy chế độ tương tác kèm Web cấu hình nội bộ & lưu cấu hình bền vững:**
   ```bash
   ./scripts/run_pc_mock.sh --interactive --web-port 8080 --wifi-config-file .runtime/wifi_config.json
   ```
   - Khi mới khởi động chưa có cấu hình → ở `IDLE` (**HTTP server tắt**).
   - Gõ `hold` (hoặc `press` giữ 3 giây) để vào `CONFIG` → mở `http://127.0.0.1:8080` trên trình duyệt.
   - Sau khi gửi cấu hình hợp lệ, thiết bị chuyển `CONFIG → CONNECTING → ACTIVE`, lưu cấu hình an toàn và **tự đóng HTTP server**.
   - Khởi động lại lệnh trên → thiết bị tự nạp cấu hình và tự kết nối lại (`CN-07`) mà không ghi lại Flash nếu cấu hình không đổi.

3. **Chạy các chế độ kiểm tra & demo tự động:**
   ```bash
   ./scripts/run_pc_mock.sh --check      # Kiểm tra nhanh khởi tạo
   ./scripts/run_pc_mock.sh --demo       # Demo nút nhấn & LED mức thấp (T1)
   ./scripts/run_pc_mock.sh --fsm-demo   # Demo 5 trạng thái FSM + bật/tắt HTTP server (T2+T3)
   ```

## Lưu ý phạm vi

- Giai đoạn `T1`–`T4` bản C++17 được biên dịch và kiểm chứng trên **PC Mock** (`Ubuntu 24.04`, `g++ 13.3.0`). Cross-compile và tích hợp SDK/Buildroot **RV1106G2** (profile 128 MB DDR3L) thuộc **`T5`**, bring-up PCB thật thuộc **`T6`**.
