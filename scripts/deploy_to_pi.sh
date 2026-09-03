#!/bin/bash
# ==============================================================================
# SCRIPT TỰ ĐỘNG CROSS-COMPILE & DEPLOY TẤT CẢ SANG RASPBERRY PI
# ==============================================================================
# Kiến trúc luồng hệ thống:
#   ESP32 (BLE GATT) ──BLE Notify──> ble_mqtt_bridge.py (Pi Service)
#                                          │
#                                          ├──MQTT publish──> Mosquitto Broker (Pi)
#                                          │                         │
#                                          │                         ├─> Qt GUI (du_an_nhung)
#                                          │                         └─> Flask API (app.py)
#   Qt GUI ──MQTT cmd──> Mosquitto ──> ble_mqtt_bridge.py ──BLE Write──> ESP32 Buzzer/LED
# ==============================================================================

set -eo pipefail

# Xác định đường dẫn gốc của thư mục dự án
PROJECT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

PI_IP="${1:-192.168.137.67}"
PI_USER="${2:-cuongpi}"
PI_PASS="${3:-123456}"          # Mật khẩu sudo trên Pi
PI_PATH="/home/${PI_USER}/du_an_nhung_app"
QT_CROSS_PATH="${4:-/home/cuong/Qt6Cross/qt6/pi}"
SYSROOT_PATH="${5:-/home/cuong/Qt6Cross/rpi-sysroot}"

# Tự động phát hiện số nhân CPU để biên dịch nhanh nhất
JOBS=$(nproc 2>/dev/null || echo 4)

echo "=================================================================="
echo " 🚀 BẮT ĐẦU QUY TRÌNH CROSS-COMPILE & DEPLOY FULL SANG RASPBERRY PI"
echo "    Raspberry Pi: ${PI_USER}@${PI_IP}:${PI_PATH}"
echo "=================================================================="

# ────────────────────────────────────────────────────────────────────
# BƯỚC 1: Cross-compile Qt Application
# ────────────────────────────────────────────────────────────────────
BUILD_DIR="${PROJECT_DIR}/build_arm64"
mkdir -p "$BUILD_DIR"
cd "$BUILD_DIR"

echo ""
echo "[1/6] ⚙️  Cấu hình CMake Cross-compile ARM64 (Release mode)..."
cmake "$PROJECT_DIR" \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_PREFIX_PATH="$QT_CROSS_PATH" \
  -DCMAKE_TOOLCHAIN_FILE="${QT_CROSS_PATH}/lib/cmake/Qt6/qt.toolchain.cmake" \
  -DCMAKE_SYSROOT="$SYSROOT_PATH"

echo ""
echo "[2/6] 🔨 Biên dịch ứng dụng Qt ARM64 (sử dụng ${JOBS} luồng)..."
make -j"$JOBS"

if [ ! -f "${BUILD_DIR}/du_an_nhung" ]; then
    echo "❌ Không tìm thấy file thực thi '${BUILD_DIR}/du_an_nhung' sau khi biên dịch!"
    echo "   Kiểm tra lại lỗi CMake / GCC bên trên."
    exit 1
fi
echo "   ✅ Biên dịch thành công: ${BUILD_DIR}/du_an_nhung"

# ────────────────────────────────────────────────────────────────────
# BƯỚC 2: Tạo thư mục trên Pi & Copy files
# ────────────────────────────────────────────────────────────────────
echo ""
echo "[3/6] 📂 Tạo thư mục và copy files sang Raspberry Pi..."
ssh -q "${PI_USER}@${PI_IP}" "mkdir -p ${PI_PATH}/pi_server"

echo "   → Copy Qt binary: du_an_nhung"
# Không ghi đè executable đang chạy (sẽ bị "Text file busy").
# Upload sang tên tạm rồi rename atomic; tiến trình cũ vẫn dùng inode cũ
# cho tới khi bị dừng ở bước kế tiếp.
scp -C "${BUILD_DIR}/du_an_nhung" "${PI_USER}@${PI_IP}:${PI_PATH}/du_an_nhung.new"
ssh -q "${PI_USER}@${PI_IP}" \
    "chmod +x '${PI_PATH}/du_an_nhung.new' && mv -f '${PI_PATH}/du_an_nhung.new' '${PI_PATH}/du_an_nhung'"

echo "   → Copy toàn bộ pi_server (Flask + BLE-MQTT Bridge)..."
scp -r -C "${PROJECT_DIR}/pi_server/"* "${PI_USER}@${PI_IP}:${PI_PATH}/pi_server/"

echo "   ✅ Copy hoàn tất."

# ────────────────────────────────────────────────────────────────────
# BƯỚC 3: Dừng các tiến trình cũ
# ────────────────────────────────────────────────────────────────────
echo ""
echo "[4/6] 🛑 Dừng tiến trình cũ trên Raspberry Pi..."
ssh "${PI_USER}@${PI_IP}" bash <<'REMOTE_STOP'
    pkill -x "du_an_nhung"         2>/dev/null || true
    pkill -f "python3 app.py"      2>/dev/null || true
    pkill -f "ble_mqtt_bridge.py"  2>/dev/null || true
    fuser -k 5000/tcp              2>/dev/null || true
    sleep 1
    echo "   Các tiến trình cũ đã dừng."
REMOTE_STOP

# ────────────────────────────────────────────────────────────────────
# BƯỚC 4: Cài dependencies Mosquitto, Bluetooth & Python
# ────────────────────────────────────────────────────────────────────
echo ""
echo "[5/6] 🦟 🐍 Kiểm tra & cài Mosquitto MQTT broker, Bluetooth & Python libraries..."
ssh "${PI_USER}@${PI_IP}" bash <<REMOTE_PIP
    set -e
    # Cài Mosquitto MQTT Broker nếu chưa có
    if ! command -v mosquitto >/dev/null 2>&1; then
        echo "   Đang cài đặt Mosquitto MQTT broker..."
        echo "${PI_PASS}" | sudo -S apt-get update -qq
        echo "${PI_PASS}" | sudo -S apt-get install -y mosquitto mosquitto-clients bluez bluetooth
    fi

    # Cấu hình Mosquitto cho phép kết nối local không cần auth
    echo "${PI_PASS}" | sudo -S systemctl enable mosquitto
    echo "${PI_PASS}" | sudo -S systemctl restart mosquitto
    echo "${PI_PASS}" | sudo -S systemctl enable bluetooth
    echo "${PI_PASS}" | sudo -S systemctl start bluetooth
    echo "   ✅ Mosquitto MQTT broker & Bluetooth daemon đã sẵn sàng."

    # Cài Python packages (flask, flask-cors, paho-mqtt, bleak)
    cd "${PI_PATH}/pi_server"
    echo "   Kiểm tra Python dependencies (flask, paho-mqtt, bleak)..."
    pip3 install -r requirements.txt --break-system-packages 2>/dev/null \
        || pip3 install -r requirements.txt 2>/dev/null \
        || true
    echo "   ✅ Python dependencies đã sẵn sàng."
REMOTE_PIP

# ────────────────────────────────────────────────────────────────────
# BƯỚC 5: Khởi chạy Services (Flask + BLE Bridge) & Qt GUI trên Pi
# ────────────────────────────────────────────────────────────────────
echo ""
echo "[6/6] 🚀 Khởi chạy Flask Server, BLE-MQTT Bridge & Qt GUI trên Raspberry Pi..."
ssh "${PI_USER}@${PI_IP}" bash <<REMOTE_START
    set -e
    chmod +x "${PI_PATH}/du_an_nhung"

    # 1. Cấu hình & Chạy Flask Server Service
    echo "   → Khởi động Flask server..."
    cat > /tmp/flask_monitor.service << 'SERVICE_FLASK'
[Unit]
Description=ESP32 Monitor Flask Server
After=network.target mosquitto.service

[Service]
Type=simple
User=${PI_USER}
WorkingDirectory=${PI_PATH}/pi_server
ExecStart=/usr/bin/python3 ${PI_PATH}/pi_server/app.py
Restart=always
RestartSec=3
StandardOutput=append:${PI_PATH}/flask.log
StandardError=append:${PI_PATH}/flask.log

[Install]
WantedBy=multi-user.target
SERVICE_FLASK
    echo "${PI_PASS}" | sudo -S cp /tmp/flask_monitor.service /etc/systemd/system/
    echo "${PI_PASS}" | sudo -S systemctl daemon-reload
    echo "${PI_PASS}" | sudo -S systemctl enable flask_monitor
    echo "${PI_PASS}" | sudo -S systemctl restart flask_monitor

    # 2. Cấu hình & Chạy BLE-to-MQTT Bridge Service
    echo "   → Khởi động BLE-to-MQTT Bridge (bắt sóng ESP32)..."
    cat > /tmp/ble_mqtt_bridge.service << 'SERVICE_BLE'
[Unit]
Description=ESP32 BLE to MQTT Bridge Service
After=network.target mosquitto.service bluetooth.target

[Service]
Type=simple
User=${PI_USER}
WorkingDirectory=${PI_PATH}/pi_server
ExecStart=/usr/bin/python3 ${PI_PATH}/pi_server/ble_mqtt_bridge.py
Restart=always
RestartSec=3
StandardOutput=append:${PI_PATH}/ble_bridge.log
StandardError=append:${PI_PATH}/ble_bridge.log

[Install]
WantedBy=multi-user.target
SERVICE_BLE
    echo "${PI_PASS}" | sudo -S cp /tmp/ble_mqtt_bridge.service /etc/systemd/system/
    echo "${PI_PASS}" | sudo -S systemctl daemon-reload
    echo "${PI_PASS}" | sudo -S systemctl enable ble_mqtt_bridge
    echo "${PI_PASS}" | sudo -S systemctl restart ble_mqtt_bridge

    # Chờ Flask sẵn sàng
    echo "   Kiểm tra Flask server..."
    for i in \$(seq 1 6); do
        sleep 1
        if python3 -c "import urllib.request; urllib.request.urlopen('http://127.0.0.1:5000/health')" 2>/dev/null; then
            echo "   ✅ Flask server sẵn sàng!"
            break
        fi
    done

    # 3. Dừng Qt GUI cũ và khởi chạy bản mới
    echo "${PI_PASS}" | sudo -S pkill -9 -x du_an_nhung 2>/dev/null || true
    echo "${PI_PASS}" | sudo -S rm -f /tmp/du_an_nhung 2>/dev/null || true
    sleep 1

    # Copy binary sang /tmp để user pi hoặc cuongpi có thể chạy
    cp "${PI_PATH}/du_an_nhung" /tmp/du_an_nhung
    chmod 777 /tmp/du_an_nhung

    # Chạy Qt GUI hiển thị trên DISPLAY :0
    echo "${PI_PASS}" | sudo -S -u pi bash -c "DISPLAY=:0 XAUTHORITY=/home/pi/.Xauthority LD_LIBRARY_PATH=/usr/local/qt6/lib QSG_RENDER_LOOP=basic QT_AUTO_SCREEN_SCALE_FACTOR=1 nohup /tmp/du_an_nhung > /tmp/qt_app.log 2>&1 &" 2>/dev/null || \
    echo "${PI_PASS}" | sudo -S -u ${PI_USER} bash -c "DISPLAY=:0 XAUTHORITY=/home/${PI_USER}/.Xauthority LD_LIBRARY_PATH=/usr/local/qt6/lib QSG_RENDER_LOOP=basic QT_AUTO_SCREEN_SCALE_FACTOR=1 nohup /tmp/du_an_nhung > /tmp/qt_app.log 2>&1 &"

    sleep 2
    QT_PID=\$(pgrep -f du_an_nhung || echo "")
    if [ -n "\$QT_PID" ]; then
        echo "   ✅ Qt GUI đang hiển thị trên màn hình Raspberry Pi (PID: \$QT_PID)"
    else
        echo "   ⚠️  Qt GUI chưa chạy, kiểm tra log: /tmp/qt_app.log"
    fi
REMOTE_START

echo ""
echo "=================================================================="
echo " 🎉 HOÀN TẤT TRIỂN KHAI TOÀN BỘ HỆ THỐNG LÊN RASPBERRY PI!"
echo "=================================================================="
echo " 📡 Luồng hoạt động tự động:"
echo "    1. Mosquitto MQTT Broker : Đang chạy cổng 1883"
echo "    2. BLE-to-MQTT Bridge    : Đang quét & kết nối ESP32 (Bluetooth)"
echo "    3. Flask REST API Server : http://${PI_IP}:5000"
echo "    4. Qt Dashboard GUI      : Đang hiển thị trên màn hình Pi"
echo ""
echo " 📋 Lệnh kiểm tra Logs thời gian thực trên Pi:"
echo "    • BLE Bridge log : ssh ${PI_USER}@${PI_IP} 'tail -f ${PI_PATH}/ble_bridge.log'"
echo "    • Flask log      : ssh ${PI_USER}@${PI_IP} 'tail -f ${PI_PATH}/flask.log'"
echo "    • Qt GUI log     : ssh ${PI_USER}@${PI_IP} 'tail -f /tmp/qt_app.log'"
echo "=================================================================="
