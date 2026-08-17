# TÀI LIỆU KIẾN TRÚC & QUY TRÌNH TRIỂN KHAI HỆ THỐNG GIÁM SÁT SỨC KHỎE & PHÁT HIỆN TÉ NGÃ

---

## 1. Tổng quan hệ thống

Hệ thống được thiết kế theo mô hình **Biên - Trung tâm (Edge-to-Central Architecture)** nhằm giám sát sức khỏe (nhịp tim, SpO2) và phát hiện sự cố té ngã/va chạm thời gian thực. 

- **Edge Node (ESP32):** Trực tiếp thu thập dữ liệu từ cảm biến MPU6050 và MAX30102, xử lý tín hiệu số, đánh giá thuật toán té ngã, phát cảnh báo còi/đèn tại chỗ và đóng gói dữ liệu JSON gửi về trung tâm qua Wi-Fi (HTTP POST).
- **Central Node (Raspberry Pi):** Nhận dữ liệu HTTP/JSON từ ESP32, lưu trữ dữ liệu, hiển thị giao diện đồ họa Qt GUI cho người dùng/bác sĩ giám sát.
- **Development Node (Host Ubuntu):** Máy vi tính phát triển phần mềm, thực hiện viết code C++/Qt, biên dịch chéo sang kiến trúc ARM64, truyền file thực thi sang Raspberry Pi và nạp code xuống ESP32.

---

## 2. Sơ đồ kiến trúc tổng thể

```text
              MÁY HOST UBUNTU (x86_64)
          Phát triển + Biên dịch chéo
                    │
                    │ SCP / SSH (Wi-Fi/LAN)
                    ▼
            RASPBERRY PI (ARM64)
       Bộ xử lý trung tâm + Qt GUI
                    │
                    │ HTTP POST / JSON (Wi-Fi 2.4GHz)
                    ▼
                  ESP32
         Bộ điều khiển thiết bị biên
              │          │
       (I2C)  ▼          ▼  (I2C)
           MPU6050    MAX30102
          Chuyển động  Nhịp tim
          / Té ngã       SpO2
              │
         (GPIO 25, 26)
              ▼
        Buzzer & LED Cảnh báo
```

---

## 3. Phần cứng & Sơ đồ nối dây (Pinout)

### 3.1. Danh sách thiết bị
1. **ESP32 DevKit V1 / ESP32-S3:** Vi điều khiển trung tâm tại thiết bị đeo.
2. **MPU6050 / MPU6500:** Cảm biến gia tốc 3 trục + con quay hồi chuyển 3 trục.
3. **MAX30102:** Cảm biến đo nhịp tim quang học (PPG) và lượng oxy trong máu (SpO2).
4. **Buzzer 5V & LED 5mm:** Cảnh báo âm thanh và ánh sáng tại chỗ.
5. **Raspberry Pi 4 / Pi 5 (ARM64):** Máy chủ nhận dữ liệu và hiển thị Qt GUI.

### 3.2. Sơ đồ kết nối chân trên ESP32
| Thiết bị | Chân thiết bị | Chân ESP32 | Ghi chú |
| :--- | :--- | :--- | :--- |
| **MPU6050** | VCC | 3.3V / 5V | Nguồn cảm biến |
| | GND | GND | Mát chung |
| | SDA | GPIO 21 | Chuẩn giao tiếp I2C |
| | SCL | GPIO 22 | Chuẩn giao tiếp I2C |
| **MAX30102** | VIN | 3.3V | Nguồn cấp |
| | GND | GND | Mát chung |
| | SDA | GPIO 21 | Chung bus I2C với MPU6050 |
| | SCL | GPIO 22 | Chung bus I2C với MPU6050 |
| **Buzzer** | VCC (+) | GPIO 25 | Phát âm thanh khi té ngã |
| | GND (-) | GND | |
| **LED Cảnh báo** | Anode (+) | GPIO 26 | Đèn báo sự cố |
| | Cathode (-) | GND (qua trở 220Ω) | |

---

## 4. Giao thức truyền thông & Cấu trúc dữ liệu JSON

ESP32 đóng gói dữ liệu cảm biến và gửi HTTP POST request đến Raspberry Pi với chu kỳ **2000 ms** (`SEND_INTERVAL`).

### 4.1. Thông số HTTP Request
- **URL Endpoint:** `http://192.168.137.66:5000/api/data`
- **Method:** `POST`
- **Headers:**
  - `Content-Type: application/json`
  - `X-API-KEY: ESP32_SECRET_KEY_2024`

### 4.2. Cấu trúc JSON Payload
```json
{
  "device_id": "esp32_01",
  "accel_x": 0.15,
  "accel_y": 0.08,
  "accel_z": 9.81,
  "gyro_x": 0.01,
  "gyro_y": 0.02,
  "gyro_z": -0.01,
  "heart_rate": 75.0,
  "spo2": 98.2,
  "fall_detected": false
}
```

---

## 5. Vai trò của ESP32

ESP32 là bộ điều khiển thiết bị và thu thập dữ liệu cảm biến ở lớp biên (Edge Layer) của hệ thống.

### ESP32 thực hiện:
1. **Đọc dữ liệu từ cảm biến MPU6050:**
   - Kết nối trực tiếp bus I2C (địa chỉ `0x68` hoặc `0x69`), tốc độ `100 kHz`.
   - Cấu hình thanh ghi: Đánh thức thoát khỏi Sleep Mode (`PWR_MGMT_1` = `0x00`), cài đặt lọc dải thấp DLPF ~21Hz, dải đo gia tốc $\pm 8g$ ($4096\text{ LSB/g}$) và con quay $\pm 500^\circ/\text{s}$ ($65.5\text{ LSB/deg/s}$).
   - Quy đổi dữ liệu thô sang đơn vị gia tốc ($m/s^2$) và tốc độ góc ($rad/s$).

2. **Đọc dữ liệu từ cảm biến MAX30102:**
   - Giao tiếp I2C qua thư viện `MAX30105.h`.
   - Cấu hình công suất dòng phát LED Red/IR `0x1F` (~6.4mA) chống bão hòa tín hiệu.
   - Nhận diện ngón tay qua dải cường độ IR thô ($20.000 \le \text{IR} \le 250.000$).

3. **Đo nhịp tim (Heart Rate - BPM):**
   - Tách thành phần DC ($irDC = irDC \times 0.93 + irValue \times 0.07$) và AC ($irAC = irValue - irDC$).
   - Nhận diện đỉnh xung sóng mạch khi $irAC > 100.0$, tính khoảng thời gian giữa 2 nhịp tim $\Delta t$ ($300\text{ms} < \Delta t < 1500\text{ms}$).
   - Lọc trung bình trượt qua 4 mẫu gần nhất (`RATE_SIZE = 4`) để thu được nhịp tim ổn định.

4. **Thu thập & Ước tính SpO2 (%):**
   - Lưu trữ bộ đệm $100$ mẫu (`SPO2_BUFFER_SIZE = 100`) của kênh Red & IR.
   - Tính tỷ số $R = \frac{AC_{red} / DC_{red}}{AC_{ir} / DC_{ir}}$, suy ra $SpO2 \approx 104 - 17 \times R$ (dải hợp lệ $70\% - 100\%$).

5. **Phát hiện chuyển động bất thường và té ngã/va chạm:**
   - **Gia tốc tổng hợp:** $\text{accelMag} = \frac{\sqrt{a_x^2 + a_y^2 + a_z^2}}{9.81}$ ($g$).
   - **Tốc độ quay tổng hợp:** $\text{gyroMag} = \sqrt{g_x^2 + g_y^2 + g_z^2}$ ($rad/s$).
   - **Dấu hiệu va chạm mạnh (Impact):** $\text{accelMag} > 2.6g$ (`FALL_IMPACT_THRESHOLD_G`).
   - **Dấu hiệu rơi tự do + xoay người:** Gia tốc $\text{accelMag} < 0.6g$ kết hợp xoay góc $\text{gyroMag} > 2.5\text{ rad/s}$.
   - Duy trì cờ cảnh báo ngã `fallDetected` trong 5 giây (`FALL_ALARM_HOLD_TIME = 5000ms`).

6. **Điều khiển buzzer và LED cảnh báo khi phát hiện té ngã:**
   - Xuất tín hiệu `HIGH` ra GPIO 25 (Buzzer) và GPIO 26 (LED) ngay khi cờ `fallDetected == true`.

7. **Kết nối Wi-Fi & Gửi dữ liệu đến Raspberry Pi:**
   - Duy trì kết nối Wi-Fi Station (`WiFi.begin`). Tự động kết nối lại nếu bị rớt mạng.
   - Đóng gói JSON và gửi HTTP POST lên Raspberry Pi định kỳ mỗi $2000\text{ms}$.

8. **Nhận và thực hiện các lệnh điều khiển hai chiều:**
   - Nhận phản hồi HTTP Status Code (HTTP 200) và sẵn sàng mở rộng nhận lệnh điều khiển từ server Raspberry Pi.

---

## 6. Vai trò của máy Host Ubuntu

Máy Host Ubuntu là máy phát triển phần mềm, không phải máy vận hành hệ thống thực tế.

### Host thực hiện:
1. **Viết code Qt/C++:** Phát triển ứng dụng trung tâm chạy trên Raspberry Pi.
2. **Thiết kế giao diện Qt:** Xây dựng Qt GUI (QML / Qt Widgets) hiển thị nhịp tim, SpO2, trạng thái té ngã và biểu đồ thời gian thực.
3. **Sửa lỗi chương trình:** Debug, tối ưu hiệu năng và xử lý ngoại lệ mã nguồn.
4. **Cấu hình CMake:** Quản lý file `CMakeLists.txt`, cấu hình thư viện liên kết (Qt, Network, JSON parser).
5. **Biên dịch chéo từ kiến trúc x86_64 ➔ ARM aarch64:** Sử dụng bộ biên dịch chéo `aarch64-linux-gnu-gcc/g++` để chuyển đổi mã C++/Qt chạy được trên hệ điều hành 64-bit của Raspberry Pi.
6. **Tạo file thực thi dành cho Raspberry Pi:** Đóng gói file nhị phân binary `aarch64`.
7. **Chép file sang Raspberry Pi bằng SCP:** Truyền file qua mạng LAN/Wi-Fi an toàn.
8. **Dừng chương trình cũ trên Raspberry Pi:** Sử dụng lệnh SSH từ xa (`pkill` / `systemctl stop`).
9. **Cập nhật chương trình mới:** Ghi đè file binary mới lên Raspberry Pi.
10. **Khởi chạy lại chương trình trên Raspberry Pi:** Gửi lệnh SSH khởi chạy dịch vụ mới.

---

## 7. Quy trình triển khai từ Host Ubuntu

### 7.1. Sơ đồ tiến trình triển khai

```text
Sửa code Qt/C++ trên Host Ubuntu
       ↓
CMake cấu hình project
       ↓
Cross-compile bằng GCC ARM64 (aarch64)
       ↓
Tạo file thực thi ARM aarch64
       ↓
SCP sang Raspberry Pi
       ↓
Dừng chương trình cũ trên Pi (SSH)
       ↓
Cập nhật chương trình mới
       ↓
Khởi chạy chương trình trên Pi
       ↓
Raspberry Pi vận hành hệ thống
       ↓
ESP32 thu thập dữ liệu và điều khiển thiết bị
```

### 7.2. Tóm lại kiến trúc vận hành hệ thống:

```text
              MÁY HOST UBUNTU
          Phát triển + biên dịch
                    │
                    │ SCP
                    ▼
            RASPBERRY PI
       Bộ xử lý trung tâm + Qt GUI
                    │
             Wi-Fi / giao tiếp
                    │
                    │ HTTP POST / JSON
                    ▼
                  ESP32
          Bộ điều khiển thiết bị
              │          │
              ▼          ▼
           MPU6050    MAX30102
          Chuyển động  Nhịp tim
          / té ngã       SpO2
```

---

## 8. Cấu trúc Mã nguồn Ứng dụng Qt GUI & Biên dịch chéo

Toàn bộ dự án Qt C++ đã được khởi tạo sẵn sàng cho việc biên dịch và triển khai:

1. **[CMakeLists.txt](file:///home/cuong/Nhung/CMakeLists.txt):** Cấu hình build hệ thống Qt C++ (yêu cầu `Qt5::Widgets` / `Qt6::Widgets` và `Network`).
2. **[toolchain-arm64.cmake](file:///home/cuong/Nhung/toolchain-arm64.cmake):** Cấu hình Toolchain biên dịch chéo cho Raspberry Pi (`aarch64-linux-gnu`).
3. **[main.cpp](file:///home/cuong/Nhung/main.cpp):** Hàm khởi chạy ứng dụng Qt.
4. **[mainwindow.h](file:///home/cuong/Nhung/mainwindow.h) & [mainwindow.cpp](file:///home/cuong/Nhung/mainwindow.cpp):** Giao diện Qt GUI hiện đại tích hợp HTTP Server cổng 5000, nhận payload JSON từ ESP32, hiển thị chỉ số nhịp tim, SpO2, gia tốc, con quay, bảng nhật ký thời gian thực và nhấp nháy banner đỏ cảnh báo té ngã.
5. **[deploy.sh](file:///home/cuong/Nhung/deploy.sh):** Script tự động hóa biên dịch chéo, SCP và SSH khởi chạy trên Raspberry Pi.
6. **[esp32_client.ino](file:///home/cuong/Nhung/esp32_client.ino):** Firmware cho vi điều khiển ESP32.

### Lệnh chạy triển khai tự động trên Host Ubuntu:
```bash
./deploy.sh
```
