# TÀI LIỆU HƯỚNG DẪN VẬN HÀNH & BÁO CÁO KỸ THUẬT TOÀN DIỆN
## ĐỀ TÀI: HỆ THỐNG GIÁM SÁT SỨC KHỎE VÀ CẢNH BÁO TÉ NGÃ DỰA TRÊN CÔNG NGHỆ BLE & MQTT
**Chuyên ngành: Hệ Thống Nhúng & Internet of Things (IoT)**  
**Nền tảng phần cứng: ESP32 NodeMCU + Raspberry Pi (3B/4/5)**  
**Nền tảng phần mềm: C++ Qt Framework, Python Bleak/Flask, Mosquitto MQTT, FreeRTOS**

---

## 📑 MỤC LỤC
1. [GIỚI THIỆU TỔNG QUAN & MỤC TIÊU HỆ THỐNG](#1-giới-thiệu-tổng-quan--mục-tiêu-hệ-thống)
2. [KIẾN TRÚC HỆ THỐNG VÀ LUỒNG DỮ LIỆU ĐA TẦNG](#2-kiến-trúc-hệ-thống-và-luồng-dữ-liệu-đa-tầng)
3. [CHI TIẾT PHẦN CỨNG & SƠ ĐỒ ĐẤU NỐI MẠCH ĐIỆN](#3-chi-tiết-phần-cứng--sơ-đồ-đấu-nối-mạch-điện)
4. [NGUYÊN LÝ HOẠT ĐỘNG & CÁC THUẬT TOÁN CỐT LÕI](#4-nguyên-lý-hoạt-động--các-thuật-toán-cốt-lõi)
   - 4.1. Thuật toán phát hiện té ngã 3 pha (Finite State Machine - FSM)
   - 4.2. Bộ lọc trung bình động hàm mũ EMA cho tín hiệu gia tốc
   - 4.3. Thuật toán đo nhịp tim (BPM) và độ bão hòa Oxy trong máu (SpO2)
5. [QUY TRÌNH BIÊN DỊCH, NẠP CODE & TRIỂN KHAI TỪ ĐẦU](#5-quy-trình-biên-dịch-nạp-code--triển-khai-từ-đầu)
   - 5.1. Nạp Firmware cho khối thiết bị đeo ESP32
   - 5.2. Biên dịch chéo (Cross-compile) và Triển khai tự động lên Raspberry Pi
   - 5.3. Cấu hình các dịch vụ chạy ngầm tự khởi động (Systemd Services)
6. [HƯỚNG DẪN THAO TÁC TRÊN GIAO DIỆN QT DASHBOARD](#6-hướng-dẫn-thao-tác-trên-giao-diện-qt-dashboard)
7. [HƯỚNG DẪN THEO DÕI TỪ XA QUA WEB DASHBOARD & REST API](#7-hướng-dẫn-theo-dõi-từ-xa-qua-web-dashboard--rest-api)
8. [KỊCH BẢN KIỂM THỬ THỰC NGHIỆM (TEST CASES)](#8-kịch-bản-kiểm-thử-thực-nghiệm-test-cases)
9. [HƯỚNG DẪN BẢO TRÌ, KIỂM TRA LOG VÀ XỬ LÝ SỰ CỐ (TROUBLESHOOTING)](#9-hướng-dẫn-bảo-trì-kiểm-tra-log-và-xử-lý-sự-cố-troubleshooting)

---

## 1. GIỚI THIỆU TỔNG QUAN & MỤC TIÊU HỆ THỐNG

Hệ thống được thiết kế nhằm mục đích **giám sát các chỉ số sinh tồn (nhịp tim, nồng độ oxy máu SpO2) và tự động nhận diện các sự cố té ngã bất ngờ** ở người cao tuổi hoặc bệnh nhân trong bệnh viện và viện dưỡng lão.

### Các Mục Tiêu Kỹ Thuật Đạt Được:
1. **Thiết bị đeo gọn nhẹ (Wearable Edge Node)**: Dùng vi điều khiển ESP32 32-bit lõi kép, tiết kiệm năng lượng, xử lý thuật toán lọc nhiễu và nhận diện té ngã trực tiếp tại biên (Edge Computing).
2. **Giao tiếp không dây tầm gần tốc độ cao (BLE Low Energy)**: Truyền dữ liệu cảm biến dạng gói JSON liên tục tới Gateway mà không phụ thuộc vào hạ tầng mạng WiFi phức tạp.
3. **Cơ chế truyền thông thời gian thực (MQTT Broker)**: Raspberry Pi đóng vai trò Gateway trung tâm, phân phối dữ liệu với độ trễ dưới **50ms** qua chuẩn MQTT 3.1.1.
4. **Hiển thị trực quan hai nền tảng**:
   - Màn hình gắn liền với Raspberry Pi: Chạy ứng dụng đồ họa **Qt C++ Framework** mượt mà với tốc độ vẽ đồ thị sóng đạt 30 khung hình/giây.
   - Màn hình giám sát từ xa: Giao diện Web thời gian thực (Flask Server) hỗ trợ đa thiết bị (Smartphone, Tablet, PC).
5. **Cảnh báo và can thiệp hai chiều (Bi-directional Control)**: Hệ thống cho phép người dùng kích hoạt còi/LED từ giao diện để định vị bệnh nhân hoặc reset trạng thái cảnh báo sau khi xử lý xong sự cố.

---

## 2. KIẾN TRÚC HỆ THỐNG VÀ LUỒNG DỮ LIỆU ĐA TẦNG

Kiến trúc hệ thống được phân lớp thành 3 tầng chức năng độc lập nhưng phối hợp chặt chẽ:

```mermaid
flowchart TD
    subgraph TANG_1["TẦNG 1: THIẾT BỊ ĐEO BIÊN (ESP32 EDGE NODE)"]
        MPU[Cảm biến MPU-6050\nGia tốc 3 trục + Con quay] -->|I2C 100kHz| MCU[Vi điều khiển ESP32\nLọc EMA + FSM Té ngã]
        MAX[Cảm biến MAX30102\nQuang thể tích PPG] -->|I2C 100kHz| MCU
        MCU -->|GPIO 14| BUZZ[Còi Buzzer Chủ Động]
        MCU -->|GPIO 25 & 2| LEDS[LED Đỏ Ngoại & Blue Onboard]
    end

    subgraph TANG_2["TẦNG 2: TRUNG TÂM XỬ LÝ & GATEWAY (RASPBERRY PI)"]
        MCU -- "BLE GATT Notify (UUID: beb5...)" --> BRIDGE["ble_mqtt_bridge.py\n(Asyncio Bleak Client)"]
        BRIDGE -- "BLE GATT Write (UUID: cba1...)" --> MCU
        BRIDGE <-->|Localhost TCP:1883| MOSQ["Mosquitto MQTT Broker\nTopic: esp32/sensor/data\nTopic: esp32/command/control"]
        MOSQ <--> FLASK["Flask Server & SQLite DB\n(Port 5000 REST API)"]
    end

    subgraph TANG_3["TẦNG 3: ỨNG DỤNG HIỂN THỊ & NGƯỜI DÙNG"]
        MOSQ <-->|MQTT 3.1.1 Socket| QT["Qt Dashboard Application\n(Màn hình Desktop Pi)"]
        FLASK <-->|HTTP / JSON REST API| WEB["Web Dashboard Browser\n(Điện thoại / Laptop)"]
    end
```

### Bảng Quy Chuẩn Các Kênh Giao Tiếp (Topics & UUIDs):
| Giao Thức | Thành Phần / Topic | Định Dạng Dữ Liệu | Mục Đích |
| :--- | :--- | :--- | :--- |
| **BLE GATT** | Service: `4fafc201-1fb5-459e-8fcc-c5c9c331914b` | — | Dịch vụ BLE tổng của ESP32 |
| **BLE GATT** | Sensor Char: `beb5483e-36e1-4688-b7f5-ea07361b26a8` | JSON String | Notify dữ liệu cảm biến (Read/Notify) |
| **BLE GATT** | Command Char: `cba1d466-344c-4be3-ab3f-189f80dd7518` | JSON String | Ghi lệnh còi/LED/reset (Write) |
| **MQTT** | Topic `esp32/sensor/data` | JSON Payload | Bắn dữ liệu cảm biến lên Qt & Flask |
| **MQTT** | Topic `esp32/status` | `{"status":"online/offline"}` | Báo trạng thái sống của ESP32 |
| **MQTT** | Topic `esp32/command/control` | `{"command":"alert","value":true}` | Chuyển lệnh từ Qt xuống Bridge |
| **REST API** | `GET /api/latest` | JSON | Lấy mẫu dữ liệu mới nhất cho Web |
| **REST API** | `POST /api/command` | JSON Body | Gửi lệnh điều khiển còi từ Web |

---

## 3. CHI TIẾT PHẦN CỨNG & SƠ ĐỒ ĐẤU NỐI MẠCH ĐIỆN

### 3.1. Danh Sách Linh Kiện & Thông Số Kỹ Thuật:
1. **ESP32 NodeMCU (38 chân)**: Chip ESP-WROOM-32, CPU lõi kép Xtensa LX6 240MHz, 520KB SRAM, tích hợp Bluetooth 4.2 BR/EDR & BLE.
2. **Cảm biến MPU-6050 (GY-521)**: Cảm biến chuyển động 6 trục (3 trục gia tốc kế + 3 trục con quay hồi chuyển), độ phân giải 16-bit ADC, dải đo gia tốc cấu hình $\pm 4\text{ g}$, dải đo con quay cấu hình $\pm 500^\circ/\text{s}$.
3. **Cảm biến MAX30102**: Mô-đun đo nhịp tim và SpO2 quang học tích hợp thấu kính kính lọc bước sóng, gồm 2 LED (Đỏ 660nm và Hồng ngoại 880nm), bộ ADC 18-bit, giao tiếp I2C.
4. **Còi Báo Động (Active Buzzer 5V/3.3V)**: Tự dao động tần số ~2.5kHz khi cấp mức logic HIGH.
5. **Đèn LED Báo Động Kép**:
   - LED đỏ ngoài gắn qua chân GPIO 25 (mắc kèm điện trở hạn dòng $220\ \Omega$).
   - LED xanh dương Onboard gắn trực tiếp chân GPIO 2 của bo mạch ESP32.
6. **Raspberry Pi (3B/4/5)**: Hệ điều hành Raspberry Pi OS (Debian 11/12), Bluetooth Controller BCM43455, cổng Ethernet / WiFi.

### 3.2. Sơ Đồ Chân Đấu Dây Chi Tiết (Pinout Matrix):
```
                       ESP32 NodeMCU 38-PIN
                     +----------------------+
                     | [3V3]          [GND] | ---> Nguồn chung & GND
                     |                      |
   MPU6050 (SDA) ----| [GPIO 21]    [GPIO 2]| ---> LED Xanh Onboard
  MAX30102 (SDA) ----|                      |
                     |                      |
   MPU6050 (SCL) ----| [GPIO 22]   [GPIO 25]| ---> LED Đỏ Báo Động (qua trở 220R)
  MAX30102 (SCL) ----|                      |
                     |             [GPIO 14]| ---> Tín hiệu Còi Buzzer (IN)
                     +----------------------+
```

| Tên Thiết Bị Ngoại Vi | Chân Linh Kiện | Chân ESP32 | Chức Năng |
| :--- | :--- | :--- | :--- |
| **MPU-6050** | VCC | **3V3** | Cấp nguồn 3.3V |
| | GND | **GND** | Nối đất Mass |
| | SCL | **GPIO 22** | Chân xung đồng hồ I2C (Clock) |
| | SDA | **GPIO 21** | Chân dữ liệu I2C (Data) |
| **MAX30102** | VIN / VCC | **3V3** | Cấp nguồn 3.3V |
| | GND | **GND** | Nối đất Mass |
| | SCL | **GPIO 22** | Mắc song song chung đường SCL với MPU6050 |
| | SDA | **GPIO 21** | Mắc song song chung đường SDA với MPU6050 |
| **Còi Buzzer** | VCC / (+) | **3V3** hoặc **5V** | Nguồn dương |
| | GND / (-) | **GND** | Nối đất Mass |
| | IN / I/O | **GPIO 14** | Mức HIGH (3.3V) = Kêu, Mức LOW (0V) = Tắt |
| **LED Đỏ Ngoài** | Anode (+) | **GPIO 25** | Chân xuất tín hiệu (qua điện trở 220Ω) |
| | Cathode (-) | **GND** | Chân âm nối Mass |
| **LED Onboard** | Tích hợp | **GPIO 2** | LED màu xanh dương trên thân mạch ESP32 |

---

## 4. NGUYÊN LÝ HOẠT ĐỘNG & CÁC THUẬT TOÁN CỐT LÕI

### 4.1. Thuật Toán Phát Hiện Té Ngã 3 Pha (Finite State Machine - FSM)
Té ngã là một chuỗi biến cố động học diễn ra cực nhanh qua 3 giai đoạn vật lý:
1. **Giai đoạn rơi (Freefall)**: Cơ thể mất trọng tâm rơi xuống đất, gia tốc tổng hợp giảm mạnh về 0.
2. **Giai đoạn va chạm (Impact)**: Cơ thể chạm sàn, sinh ra một xung lực phản hồi cực lớn và sự biến đổi đột ngột về góc nghiêng cơ thể.
3. **Giai đoạn bất động (Post-fall Inactivity)**: Sau va chạm, người bệnh nằm im bất động trên sàn.

```mermaid
stateDiagram-v2
    [*] --> FALL_IDLE : Khởi động hệ thống
    FALL_IDLE --> FALL_FREEFALL : |A| < 0.65g (Gia tốc giảm đột ngột)
    
    FALL_FREEFALL --> FALL_IMPACT_WAIT : Duy trì rơi tự do >= 60ms
    FALL_FREEFALL --> FALL_IDLE : Nhiễu tức thời (< 60ms)
    
    FALL_IMPACT_WAIT --> FALL_ALARM : Trong cửa sổ 500ms:\n|A| > 1.8g VÀ Con quay > 1.2 rad/s
    FALL_IMPACT_WAIT --> FALL_IDLE : Hết 500ms không có va chạm (Cúi người/Ngồi xuống)
    
    FALL_ALARM --> FALL_IDLE : Nhận lệnh 'reset_alarm' từ Qt/Web\nHOẶC Hết thời gian giữ 8000ms
```

- **Công thức tính độ lớn vector gia tốc tổng hợp**:
  $$|A| = \frac{\sqrt{a_x^2 + a_y^2 + a_z^2}}{9.81} \quad (\text{đơn vị: } g)$$
- **Công thức tính vận tốc góc tổng hợp**:
  $$\omega = \sqrt{\omega_x^2 + \omega_y^2 + \omega_z^2} \quad (\text{đơn vị: rad/s})$$

### 4.2. Bộ Lọc Trung Bình Động Hàm Mũ (EMA Filter) Cho Gia Tốc
Để loại bỏ rung lắc tay thông thường và nhiễu cơ khí của cảm biến MEMS, tín hiệu thô được đưa qua bộ lọc EMA:
$$y[n] = \alpha \cdot x[n] + (1 - \alpha) \cdot y[n-1]$$
- Với hệ số $\alpha = 0.4$, bộ lọc cân bằng hoàn hảo giữa việc lọc sạch gai nhiễu cao tần mà không làm trễ pha của các cú va chạm ngã thực tế.

### 4.3. Thuật Toán Đo Nhịp Tim (BPM) & Nồng Độ Oxy Máu (SpO2)
- **Đo nhịp tim (BPM)**: Cảm biến MAX30102 thu nhận cường độ ánh sáng hồng ngoại (IR) phản xạ qua mao mạch máu theo thời gian (tín hiệu PPG). Thuật toán phát hiện đỉnh sóng tâm thu (`checkForBeat()`) để đo chu kỳ $\Delta t$ giữa 2 nhịp tim liên tiếp và tính ra BPM tức thời:
  $$\text{BPM} = \frac{60000}{\Delta t\ (\text{ms})}$$
- **Đo SpO2 (%)**: Dựa trên sự khác biệt về hệ số hấp thụ quang học giữa Hemoglobin ngậm oxy ($\text{HbO}_2$) và Hemoglobin khử ($\text{Hb}$) ở 2 bước sóng Đỏ ($660\text{nm}$) và Hồng ngoại ($880\text{nm}$):
  $$R = \frac{\text{AC}_{\text{red}} / \text{DC}_{\text{red}}}{\text{AC}_{\text{ir}} / \text{DC}_{\text{ir}}}$$
  $$\text{SpO}_2 = 110 - 25 \times R \quad (\%)$$

---

## 5. QUY TRÌNH BIÊN DỊCH, NẠP CODE & TRIỂN KHAI TỪ ĐẦU

### 5.1. Nạp Firmware Cho Khối ESP32 (Trên Máy Tính / Arduino IDE)
1. Cài đặt phần mềm **Arduino IDE** (phiên bản 1.8.x hoặc 2.x).
2. Vào `File` ➔ `Preferences` ➔ Thêm URL quản lý bo mạch ESP32:
   ```
   https://raw.githubusercontent.com/espressif/arduino-esp32/gh-pages/package_esp32_index.json
   ```
3. Vào `Tools` ➔ `Manage Libraries...` và cài đặt các thư viện sau:
   - `SparkFun MAX3010x Pulse and Proximity Sensor Library`
   - `ArduinoJson` (phiên bản 6.x)
4. Mở file mã nguồn: `/home/cuong/work/du_an_nhung/esp32_client.ino`.
5. Cắm ESP32 vào máy tính qua cáp Micro-USB/Type-C.
6. Vào menu `Tools`:
   - **Board**: Chọn `ESP32 Dev Module`
   - **Port**: Chọn đúng cổng COM của bo mạch (VD: `/dev/ttyUSB0` hoặc `COM3`)
7. Bấm nút **Upload** và chờ thanh tiến trình báo `Done uploading`.

### 5.2. Biên Dịch Chéo & Deploy Lên Raspberry Pi (Chỉ 1 Lệnh Duy Nhất)
Trên máy tính Ubuntu Linux, mở Terminal tại thư mục dự án và thực thi script triển khai:

```bash
cd /home/cuong/work/du_an_nhung
./deploy_to_pi.sh
```

**Script tự động thực hiện trọn vẹn 6 công đoạn**:
1. Cấu hình CMake nhận diện Toolchain ARM64 và thư viện Qt6 trên Raspberry Pi.
2. Biên dịch chéo mã nguồn C++ Qt thành file nhị phân chạy được trên Pi (`du_an_nhung`).
3. Tự động đồng bộ toàn bộ file nhị phân, server Python, và tài nguyên qua mạng SSH (`cuongpi@192.168.137.72`).
4. Dọn dẹp và tắt an toàn các tiến trình cũ.
5. Cấu hình MQTT Mosquitto Broker và cài đặt thư viện Python (`bleak`, `paho-mqtt`, `flask`).
6. Khởi chạy đồng bộ hệ thống và hiển thị trực tiếp ứng dụng lên màn hình Raspberry Pi (`DISPLAY=:0`).

### 5.3. Các Dịch Vụ Chạy Tự Động Trong Hệ Thống (Systemd Services)
Hệ thống đã được thiết lập các service ngầm để **tự khởi động mỗi khi bật nguồn Raspberry Pi**:
- `mosquitto.service`: Trạm trung chuyển MQTT nội bộ (Cổng 1883).
- `ble_mqtt_bridge.service`: Cầu nối BLE Bluetooth tự quét và giữ kết nối với ESP32.
- `flask_monitor.service`: Máy chủ REST API và Web Dashboard (Cổng 5000).

---

## 6. HƯỚNG DẪN THAO TÁC TRÊN GIAO DIỆN QT DASHBOARD

Giao diện Qt Dashboard được hiển thị trực tiếp trên màn hình kết nối với Raspberry Pi.

```
+-----------------------------------------------------------------------------------+
|               🏥 HỆ THỐNG GIÁM SÁT SỨC KHỎE & CẢNH BÁO TÉ NGÃ                     |
|  Trạng thái BLE: [🟢 ĐÃ KẾT NỐI]                  MQTT: [🟢 BROKER ONLINE:1883]   |
+--------------------------+--------------------------+-----------------------------+
|    ❤️ NHỊP TIM (BPM)     |    🫁 OXY TRONG MÁU      |     🏃 TỔNG GIA TỐC |A|      |
|         76 BPM           |         98.2 %           |            0.99 g           |
|  Trạng thái: Ổn định     |   Trạng thái: Tốt        |    Trạng thái: Bình thường  |
+--------------------------+--------------------------+-----------------------------+
| 📈 ĐỒ THỊ SÓNG THỜI GIAN THỰC (REAL-TIME PPG & ACCELERATION WAVEFORMS):           |
|   [======================== Đồ Thị Sóng Nhịp Tim & SpO2 ========================] |
|   [======================== Đồ Thị Gia Tốc 3 Trục (X, Y, Z) ====================] |
+-----------------------------------------------------------------------------------+
| 🚨 TRUNG TÂM ĐIỀU KHIỂN & CẢNH BÁO TÁC VỤ:                                        |
|   [ 🔔 BẬT/TẮT CÒI BUZZER ]    [ 💡 BẬT/TẮT ĐÈN LED ]    [ 🔄 RESET CẢNH BÁO ]    |
|   [ ⚙️ Cài Đặt Ngưỡng ]                                  [ 📁 Xuất Dữ Liệu CSV ]  |
+-----------------------------------------------------------------------------------+
```

### Các Thao Tác Cơ Bản & Nâng Cao:
1. **Quan sát thẻ chỉ số**:
   - **Thẻ Nhịp tim**: Hiển thị BPM tức thời. Khi nhịp tim $< 50$ hoặc $> 120\text{ BPM}$, viền thẻ sẽ đổi sang màu đỏ cảnh báo.
   - **Thẻ SpO2**: Hiển thị nồng độ Oxy. Nếu $\text{SpO2} < 94\%$, hệ thống kích hoạt trạng thái suy hô hấp.
   - **Thẻ Gia tốc tổng $|A|$**: Theo dõi chuyển động người bệnh.
2. **Thao tác Bật/Tắt Còi & LED thủ công**:
   - Bấm nút `🔔 Bật Còi` ➔ Còi trên người bệnh nhân kêu liên tục và nút chuyển thành màu đỏ (`🔔 Tắt Còi`).
   - Bấm lại nút để tắt còi.
   - Nút `💡 Bật LED` tương tự kích hoạt cụm LED báo động.
3. **Thao tác khi có sự cố Té Ngã xảy ra**:
   - Khi bệnh nhân bị ngã, còi và LED sẽ kêu nhịp ngắt quãng **Tít - Tít - Tít** liên tục và giao diện nhấp nháy đỏ `🚨 PHÁT HIỆN TÉ NGÃ!`.
   - Sau khi người nhà/bác sĩ đã đến kiểm tra và đỡ bệnh nhân, bấm nút **`🔄 Reset Cảnh Báo`** để hủy báo động, còi sẽ tắt ngay và hệ thống trở lại trạng thái bình thường.

---

## 7. HƯỚNG DẪN THEO DÕI TỪ XA QUA WEB DASHBOARD & REST API

Người dùng có thể sử dụng bất kỳ thiết bị nào (Smartphone, iPhone, Android, Laptop) kết nối chung mạng WiFi với Raspberry Pi để theo dõi bệnh nhân từ xa:

1. Mở trình duyệt Web (Google Chrome, Safari, Cốc Cốc,...).
2. Nhập địa chỉ IP của Raspberry Pi vào thanh địa chỉ:
   ```
   http://192.168.137.72:5000
   ```
3. **Các tính năng nổi bật trên Web Dashboard**:
   - **Thẻ Sinh Hiệu Live**: Tự động cập nhật không cần tải lại trang (AJAX Polling 1 giây/lần).
   - **Bảng Lịch Sử Đo (Data History)**: Lưu lại toàn bộ dữ liệu đo vào cơ sở dữ liệu SQLite (`sensordata.db`).
   - **Nút Điều Khiển Còi Từ Xa**: Bấm bật/tắt còi trực tiếp từ phòng làm việc của bác sĩ.

---

## 8. KỊCH BẢN KIỂM THỬ THỰC NGHIỆM (TEST CASES)

| STT | Kịch Bản Kiểm Thử | Thao Tác Thực Hiện | Kết Quả Mong Đợi Đạt Chuẩn |
| :---: | :--- | :--- | :--- |
| **TC1** | **Khởi động & Bắt tay Bluetooth** | Cấp nguồn ESP32 và bật Raspberry Pi | Đèn Bluetooth trên Pi hiện `🟢 ĐÃ KẾT NỐI`, log hiển thị `Kết nối BLE thành công! MTU=23` |
| **TC2** | **Đo Nhịp Tim & SpO2 tĩnh** | Đặt nhẹ ngón tay lên cảm biến MAX30102 trong 10s | Giao diện hiển thị nhịp tim (VD: 70-85 BPM), SpO2 (VD: 97-99%), đồ thị sóng PPG bắt đầu vẽ |
| **TC3** | **Thử nghiệm cử động bình thường** | Đi bộ, lắc tay, cúi người nhặt đồ vật | Không có cảnh báo té ngã giả, gia tốc $|A|$ dao động quanh $1.0\text{ g}$ |
| **TC4** | **Thử nghiệm Té Ngã Thực Tế** | Thả rơi cụm cảm biến từ độ cao 0.8m xuống nệm | 1. FSM chuyển `FREEFALL` ➔ `IMPACT_WAIT` ➔ `ALARM`<br>2. Còi Buzzer + LED kêu tít-tít-tít<br>3. Giao diện nhấp nháy đỏ `PHÁT HIỆN TÉ NGÃ` |
| **TC5** | **Điều khiển cưỡng bức từ xa** | Bấm nút `🔔 Bật Còi` trên Qt hoặc Web | Lệnh gửi tức thì qua MQTT xuống ESP32, còi và LED bật ngay lập tức sau $< 50\text{ms}$ |
| **TC6** | **Xóa cảnh báo (Reset Alarm)** | Bấm nút `🔄 Reset Cảnh Báo` | Còi tắt, LED tắt, FSM chuyển về `FALL_IDLE`, giao diện trở về màu xanh bình thường |

---

## 9. HƯỚNG DẪN BẢO TRÌ, KIỂM TRA LOG VÀ XỬ LÝ SỰ CỐ (TROUBLESHOOTING)

### 9.1. Lệnh Kiểm Tra Trạng Thái & Log Hệ Thống (SSH vào Pi):
Mở terminal trên Ubuntu hoặc phần mềm PuTTY, đăng nhập vào Raspberry Pi (`ssh cuongpi@192.168.137.72` - mật khẩu: `123456`):

```bash
# 1. Theo dõi log luồng dữ liệu Bluetooth BLE thời gian thực:
tail -f /home/cuongpi/du_an_nhung_app/ble_bridge.log

# 2. Theo dõi log của Web Server Flask:
tail -f /home/cuongpi/du_an_nhung_app/flask.log

# 3. Theo dõi log của giao diện đồ họa Qt:
tail -f /tmp/qt_app.log

# 4. Kiểm tra trạng thái dịch vụ hệ thống:
sudo systemctl status mosquitto
sudo systemctl status ble_mqtt_bridge
sudo systemctl status flask_monitor
```

### 9.2. Bảng Xử Lý Các Sự Cố Thường Gặp (FAQ):

#### ❓ Sự cố 1: Giao diện hiển thị `MẤT KẾT NỐI BLE`
* **Nguyên nhân**: ESP32 bị mất nguồn hoặc nằm ngoài bán kính phủ sóng Bluetooth (>10 mét).
* **Khắc phục**:
  1. Kiểm tra nguồn cấp ESP32 (đèn LED đỏ nguồn trên bo ESP32 phải sáng).
  2. Bấm nút **EN / RST** trên bo mạch ESP32 để khởi động lại.
  3. Cầu nối trên Pi sẽ tự động bắt lại trong 1 đến 2 giây.

#### ❓ Sự cố 2: Nhịp tim hiển thị `0 BPM` hoặc `Đang đo...`
* **Nguyên nhân**: Ngón tay chưa che kín mắt đọc quang học của cảm biến MAX30102 hoặc tay bị lạnh/ấn quá mạnh làm nghẽn mạch máu.
* **Khắc phục**: Đặt mặt ngón tay áp nhẹ nhàng, vừa vặn che phủ mặt kính cảm biến MAX30102 và giữ yên tĩnh trong 5-10 giây để thuật toán gom đủ 30 mẫu tính toán.

#### ❓ Sự cố 3: Raspberry Pi đổi địa chỉ IP mạng WiFi khác
* **Khắc phục**: Khi kết nối sang WiFi mới, kiểm tra IP mới của Pi (`hostname -I`), sau đó:
  1. Sửa biến `PI_IP="<IP_MỚI>"` trong file `deploy_to_pi.sh`.
  2. Sửa địa chỉ IP trong `mainwindow.cpp`.
  3. Chạy lại `./deploy_to_pi.sh` để cập nhật toàn diện.

---
*Tài liệu kỹ thuật được xây dựng và chuẩn hóa phục vụ công tác giảng dạy, nghiệm thu và đánh giá đề tài tốt nghiệp.*
