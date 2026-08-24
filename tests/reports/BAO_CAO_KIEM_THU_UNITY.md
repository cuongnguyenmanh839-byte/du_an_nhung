# BÁO CÁO KẾT QUẢ KIỂM THỬ TÍCH HỢP (UNIT TEST REPORT)
## DỰ ÁN: HỆ THỐNG GIÁM SÁT SỨC KHỎE & PHÁT HIỆN TÉ NGÃ (ESP32)

---

- **Học phần / Môn học:** Đồ án Hệ thống Nhúng & IoT
- **Công cụ kiểm thử:** Unity Test Framework (C/C++ Embedded)
- **Môi trường thực thi:** GCC Linux (Host Native) & ESP32 Arduino Core
- **Thời gian thực hiện:** 19/08/2026
- **Tình trạng kiểm thử:** **15 / 15 Test Cases ĐẠT (100% PASS)**

---

## 1. MỤC TIÊU VÀ PHẠM VI KIỂM THỬ

Báo cáo này trình bày chi tiết việc xây dựng các ca kiểm thử (Test Cases) sử dụng **Unity Test Framework** cho firmware thiết bị đeo ESP32, sử dụng kỹ thuật **Dữ liệu giả lập (Mock Data / Fake Vectors)** nhằm kiểm thử độc lập logic xử lý trước khi nạp thực tế vào phần cứng:

1. **Cảm biến 1 (MPU6050):** Kiểm tra tính toán tổng gia tốc, độ lớn vận tốc góc và thuật toán phát hiện ngã (va chạm mạnh $\ge 1.5g$, rơi tự do $\le 0.7g$, chống báo động giả khi đứng yên).
2. **Cảm biến 2 (MAX30102):** Kiểm tra nhận diện ngón tay (IR threshold), kiểm tra tính hợp lệ của dải nhịp tim (30 – 220 BPM) và thuật toán ước tính $SpO_2$ ($104 - 17 \times R$).
3. **Kết nối & Truyền thông (BLE / WiFi / JSON):** Kiểm tra cơ chế gửi nhận bản tin BLE khi có kết nối và khi mất kết nối, kiểm tra tính đúng đắn cấu trúc JSON payload và đánh giá cường độ sóng WiFi RSSI.

---

## 2. TỔNG HỢP KẾT QUẢ KIỂM THỬ

| Nhóm chức năng kiểm thử | Tổng số Test Case | Số ca ĐẠT (PASS) | Số ca LỖI (FAIL) | Tỷ lệ thành công |
| :--- | :---: | :---: | :---: | :---: |
| **Nhóm 1: Cảm biến MPU6050** | 5 | 5 | 0 | 100% |
| **Nhóm 2: Cảm biến MAX30102** | 6 | 6 | 0 | 100% |
| **Nhóm 3: Kết nối BLE / WiFi / JSON** | 4 | 4 | 0 | 100% |
| **TỔNG CỘNG** | **15** | **15** | **0** | **100%** |

---

## 3. DANH SÁCH CHI TIẾT CÁC TEST CASES

### 3.1. Nhóm 1: Kiểm thử Cảm biến 1 — MPU6050 (Gia tốc kế & Té ngã)

| Test ID | Tên hàm Test Case | Mục tiêu kiểm thử | Dữ liệu giả lập (Mock Input) | Kết quả kỳ vọng | Kết quả thực tế | Trạng thái |
| :--- | :--- | :--- | :--- | :--- | :--- | :---: |
| **TC_MPU_01** | `test_mpu6050_total_acceleration_standing` | Đo gia tốc tĩnh khi đứng yên | $a_x=0.05g, a_y=0.02g, a_z=0.99g$ | Tổng $a \approx 1.0g \pm 0.05g$ | $a = 0.991g$ (xấp xỉ 1g) | **PASS** |
| **TC_MPU_02** | `test_mpu6050_total_acceleration_walking` | Kiểm tra vận động bình thường không vượt ngưỡng ngã | $a_x=0.35g, a_y=0.20g, a_z=1.10g$ | Tổng $a < 1.5g$ | $a = 1.17g < 1.5g$ | **PASS** |
| **TC_MPU_03** | `test_mpu6050_fall_detection_on_hard_impact` | Phát hiện va đập mạnh khi ngã | $a_x=1.2g, a_y=1.3g, a_z=1.4g$<br>($g_x=2.1, g_y=1.8, g_z=2.5$) | `detect_fall_event() == true` | Cảnh báo té ngã kích hoạt | **PASS** |
| **TC_MPU_04** | `test_mpu6050_fall_detection_on_free_fall` | Phát hiện rơi tự do kết hợp xoay người mất thăng bằng | $a_x=0.1g, a_y=0.1g, a_z=0.2g$<br>$\omega_{gyro} = 3.11\text{ rad/s} \ge 1.5$ | `detect_fall_event() == true` | Cảnh báo té ngã kích hoạt | **PASS** |
| **TC_MPU_05** | `test_mpu6050_no_false_alarm_when_standing` | Chống cảnh báo giả khi người dùng sinh hoạt tĩnh | Dữ liệu tư thế đứng yên (~1.0g, gyro tĩnh) | `detect_fall_event() == false` | Không có cảnh báo giả | **PASS** |

---

### 3.2. Nhóm 2: Kiểm thử Cảm biến 2 — MAX30102 (Nhịp tim & SpO2)

| Test ID | Tên hàm Test Case | Mục tiêu kiểm thử | Dữ liệu giả lập (Mock Input) | Kết quả kỳ vọng | Kết quả thực tế | Trạng thái |
| :--- | :--- | :--- | :--- | :--- | :--- | :---: |
| **TC_MAX_01** | `test_max30102_detect_finger_present` | Nhận diện có ngón tay đặt lên cảm biến quang học | $IR = 70,000$ (vượt ngưỡng 50,000) | `validate_max30102_finger() == true` | Xác nhận có ngón tay | **PASS** |
| **TC_MAX_02** | `test_max30102_detect_finger_removed` | Nhận diện rút ngón tay ra khỏi cảm biến | $IR = 1,500$ (< 50,000) | `validate_max30102_finger() == false` | Xác nhận không có ngón tay | **PASS** |
| **TC_MAX_03** | `test_max30102_normal_heart_rate_valid` | Kiểm tra nhịp tim người ở trạng thái bình thường | $\text{BPM} = 75.0$ | Nằm trong dải hợp lệ $[30, 220]$ | Hợp lệ, độ lệch $\le 1.0$ BPM | **PASS** |
| **TC_MAX_04** | `test_max30102_high_heart_rate_valid_range` | Kiểm tra nhịp tim cao sau vận động | $\text{BPM} = 145.0$ | Hợp lệ và phát hiện $\text{BPM} > 100$ | Nhận diện nhịp tim nhanh | **PASS** |
| **TC_MAX_05** | `test_max30102_invalid_heart_rate_out_of_range` | Lọc bỏ giá trị nhịp tim bất thường / nhiễu | $\text{BPM} = 0.0$ và $\text{BPM} = 350.0$ | `is_heart_rate_valid() == false` | Lọc bỏ chính xác giá trị sai | **PASS** |
| **TC_MAX_06** | `test_max30102_spo2_calculation_formula` | Kiểm tra công thức ước tính $SpO_2$ ($104 - 17 \times R$) | Tỷ lệ $R = 0.35$ (tương ứng $\text{SpO}_2 \approx 98\%$) | $\text{SpO}_2 \approx 98.0\% \pm 1.0\%$ | Tính toán $98.05\%$ chính xác | **PASS** |

---

### 3.3. Nhóm 3: Kiểm thử Kết nối BLE / WiFi & Đóng gói dữ liệu JSON

| Test ID | Tên hàm Test Case | Mục tiêu kiểm thử | Dữ liệu giả lập (Mock Input) | Kết quả kỳ vọng | Kết quả thực tế | Trạng thái |
| :--- | :--- | :--- | :--- | :--- | :--- | :---: |
| **TC_NET_01** | `test_ble_send_packet_when_connected` | Gửi gói tin BLE Notify khi trạng thái đang kết nối | `BLE.isConnected = true`, Chuỗi JSON | Gửi thành công, tăng biến đếm `packetsSent` | `packetsSent = 1, packetsFailed = 0` | **PASS** |
| **TC_NET_02** | `test_ble_send_packet_fails_when_disconnected` | Xử lý lỗi khi gửi gói tin BLE lúc bị mất kết nối | `BLE.isConnected = false`, Chuỗi JSON | Trả về `false`, tăng `packetsFailed` | `packetsSent = 0, packetsFailed = 1` | **PASS** |
| **TC_NET_03** | `test_json_payload_format_generation` | Kiểm tra định dạng JSON payload theo chuẩn thiết kế | $\text{id}=\text{"esp32_01"}, \text{bpm}=78.5, \text{spo2}=98.2$ | Chuỗi JSON chứa đầy đủ key cần thiết | Đúng định dạng JSON hợp lệ | **PASS** |
| **TC_NET_04** | `test_wifi_signal_strength_check` | Đánh giá chất lượng sóng WiFi RSSI | $\text{RSSI}_1 = -60\text{dBm}, \text{RSSI}_2 = -88\text{dBm}$ | $\text{RSSI}_1$: Tốt, $\text{RSSI}_2$: Yếu | Phân loại đúng cường độ sóng | **PASS** |

---

## 4. NHẬT KÝ THỰC THI KIỂM THỬ (RAW UNITY TEST OUTPUT)

```text
=========================================================
     RUNNING UNITY UNIT TESTS FOR ESP32 HEALTH PROJECT    
=========================================================

--- [TEST GROUP 1]: Cảm biến 1 (MPU6050 - Gia tốc & Té ngã) ---
test_sensor_unity.c:325:test_mpu6050_total_acceleration_standing:PASS
test_sensor_unity.c:326:test_mpu6050_total_acceleration_walking:PASS
test_sensor_unity.c:327:test_mpu6050_fall_detection_on_hard_impact:PASS
test_sensor_unity.c:328:test_mpu6050_fall_detection_on_free_fall:PASS
test_sensor_unity.c:329:test_mpu6050_no_false_alarm_when_standing:PASS

--- [TEST GROUP 2]: Cảm biến 2 (MAX30102 - Nhịp tim & SpO2) ---
test_sensor_unity.c:333:test_max30102_detect_finger_present:PASS
test_sensor_unity.c:334:test_max30102_detect_finger_removed:PASS
test_sensor_unity.c:335:test_max30102_normal_heart_rate_valid:PASS
test_sensor_unity.c:336:test_max30102_high_heart_rate_valid_range:PASS
test_sensor_unity.c:337:test_max30102_invalid_heart_rate_out_of_range:PASS
test_sensor_unity.c:338:test_max30102_spo2_calculation_formula:PASS

--- [TEST GROUP 3]: Kết nối BLE / WiFi & Đóng gói JSON ---
test_sensor_unity.c:342:test_ble_send_packet_when_connected:PASS
test_sensor_unity.c:343:test_ble_send_packet_fails_when_disconnected:PASS
test_sensor_unity.c:344:test_json_payload_format_generation:PASS
test_sensor_unity.c:345:test_wifi_signal_strength_check:PASS

-----------------------
15 Tests 0 Failures 0 Ignored 
OK
```

---

## 5. HƯỚNG DẪN TÁI HIỆN VÀ CHẠY TEST

1. **Chạy trực tiếp trên máy tính (Linux / Terminal / VS Code):**
   ```bash
   chmod +x run_tests.sh
   ./run_tests.sh
   ```
2. **Chạy trực tiếp trên phần cứng ESP32:**
   * Mở file [test_esp32_unity.ino](file:///home/cuong/work/du_an_nhung/test_esp32_unity.ino) bằng Arduino IDE.
   * Chọn Board **ESP32 Dev Module** và cổng COM tương ứng.
   * Nhấn **Upload** và mở **Serial Monitor** (Tốc độ **115200 baud**) để xem kết quả trực tiếp từ ESP32.

---
*Báo cáo được khởi tạo tự động phục vụ đánh giá chất lượng mã nguồn dự án nhúng ESP32.*
