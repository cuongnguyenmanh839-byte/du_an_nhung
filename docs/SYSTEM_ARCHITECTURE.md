# BÁO CÁO KIẾN TRÚC HỆ THỐNG VÀ QUY TRÌNH TRIỂN KHAI

---

## 5. Vai trò của ESP32

ESP32 là bộ điều khiển thiết bị và thu thập dữ liệu cảm biến trong hệ thống.

### ESP32 thực hiện:
* Đọc dữ liệu từ cảm biến MPU6050.
* Đọc dữ liệu từ cảm biến MAX30102.
* Đo nhịp tim.
* Thu thập dữ liệu SpO2.
* Phát hiện chuyển động bất thường và té ngã/va chạm.
* Điều khiển buzzer và LED cảnh báo khi phát hiện té ngã.
* Kết nối Wi-Fi.
* Gửi dữ liệu cảm biến đến Raspberry Pi thông qua HTTP POST/JSON.
* Nhận và thực hiện các lệnh điều khiển từ hệ thống khi được thiết kế kết nối hai chiều.

### Luồng hoạt động:

```
MPU6050 ──┐
          ├──> ESP32 ── Wi-Fi/HTTP ──> Raspberry Pi
MAX30102 ─┘          Bộ điều khiển       Xử lý + Qt GUI
```

---

## 6. Vai trò của máy Host Ubuntu

Máy Host Ubuntu là máy phát triển phần mềm, không phải máy vận hành hệ thống.

### Host thực hiện:
1. Viết code Qt/C++.
2. Thiết kế giao diện Qt.
3. Sửa lỗi chương trình.
4. Cấu hình CMake.
5. Biên dịch chéo từ kiến trúc x86_64 → ARM aarch64.
6. Tạo file thực thi dành cho Raspberry Pi.
7. Chép file sang Raspberry Pi bằng SCP.
8. Dừng chương trình cũ trên Raspberry Pi.
9. Cập nhật chương trình mới.
10. Khởi chạy lại chương trình trên Raspberry Pi.

---

## 7. Quy trình triển khai từ Host Ubuntu

```
Sửa code Qt/C++
       ↓
CMake cấu hình project
       ↓
Cross-compile bằng GCC ARM64
       ↓
Tạo file thực thi ARM aarch64
       ↓
SCP sang Raspberry Pi
       ↓
Dừng chương trình cũ trên Pi
       ↓
Cập nhật chương trình mới
       ↓
Khởi chạy chương trình trên Pi
       ↓
Raspberry Pi vận hành hệ thống
       ↓
ESP32 thu thập dữ liệu và điều khiển thiết bị
```

### Chi tiết các bước thực hiện lệnh trên máy Host (`deploy_to_pi.sh`):

1. **Bước 1: Cấu hình thư mục build ARM64 & CMake**
   ```bash
   BUILD_DIR="$(pwd)/build_arm64"
   mkdir -p "$BUILD_DIR" && cd "$BUILD_DIR"
   cmake .. -DCMAKE_BUILD_TYPE=Release -DCMAKE_SYSROOT=/home/cuong/Qt6Cross/rpi-sysroot
   ```
2. **Bước 2: Biên dịch Chéo bằng GCC ARM64**
   ```bash
   make -j$(nproc)
   ```
3. **Bước 3: Sao chép tệp thực thi ARM aarch64 sang Raspberry Pi (SCP)**
   ```bash
   scp du_an_nhung pi@192.168.137.22:/home/pi/du_an_nhung_app/du_an_nhung
   ```
4. **Bước 4: Dừng chương trình cũ & Khởi chạy chương trình mới trên Pi**
   ```bash
   ssh pi@192.168.137.22 "pkill -f du_an_nhung; chmod +x /home/pi/du_an_nhung_app/du_an_nhung; DISPLAY=:0 nohup /home/pi/du_an_nhung_app/du_an_nhung > /home/pi/du_an_nhung_app/app.log 2>&1 &"
   ```

---

## 8. Tóm tắt Kiến trúc Hệ thống

```
              MÁY HOST UBUNTU
          Phát triển + biên dịch
                    │
                    │ SCP
                    ▼
            RASPBERRY PI
       Bộ xử lý trung tâm + Qt
                    │
             Wi-Fi / giao tiếp
                    │
                    ▼
                  ESP32
          Bộ điều khiển thiết bị
              │          │
              ▼          ▼
           MPU6050    MAX30102
          Chuyển động  Nhịp tim
          / té ngã       SpO2
```
