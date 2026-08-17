#!/bin/bash
# ==============================================================================
# SCRIPT TỰ ĐỘNG CROSS-COMPILE & DEPLOY SANG RASPBERRY PI
# ==============================================================================
# Kiến trúc:
#   HOST UBUNTU (chạy script này) ──SCP──> RASPBERRY PI
#                                           ├─ Flask Server (pi_server/app.py)
#                                           └─ Qt GUI (du_an_nhung)
# Cách dùng:
#   ./deploy_to_pi.sh [PI_IP] [PI_USER] [QT_CROSS_PATH] [SYSROOT_PATH]
#
# Ví dụ:
#   ./deploy_to_pi.sh 192.168.137.66 cuongpi
# ==============================================================================

set -eo pipefail

# Xác định đường dẫn gốc của thư mục dự án
PROJECT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

PI_IP="${1:-192.168.137.66}"
PI_USER="${2:-cuongpi}"
PI_PASS="${3:-123456}"          # Mật khẩu sudo trên Pi
PI_PATH="/home/${PI_USER}/du_an_nhung_app"
QT_CROSS_PATH="${4:-/home/cuong/Qt6Cross/qt6/pi}"
SYSROOT_PATH="${5:-/home/cuong/Qt6Cross/rpi-sysroot}"

# Tự động phát hiện số nhân CPU để biên dịch nhanh nhất
JOBS=$(nproc 2>/dev/null || echo 4)

echo "=================================================================="
echo " 🚀 BẮT ĐẦU QUY TRÌNH CROSS-COMPILE & DEPLOY SANG RASPBERRY PI"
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
scp -C "${BUILD_DIR}/du_an_nhung" "${PI_USER}@${PI_IP}:${PI_PATH}/du_an_nhung"

echo "   → Copy Flask server: pi_server/"
scp -r -C "${PROJECT_DIR}/pi_server" "${PI_USER}@${PI_IP}:${PI_PATH}/"

echo "   ✅ Copy hoàn tất."

# ────────────────────────────────────────────────────────────────────
# BƯỚC 3: Dừng các tiến trình cũ
# ────────────────────────────────────────────────────────────────────
echo ""
echo "[4/6] 🛑 Dừng tiến trình cũ trên Raspberry Pi..."
ssh "${PI_USER}@${PI_IP}" bash <<'REMOTE_STOP'
    pkill -f "du_an_nhung"   2>/dev/null || true
    pkill -f "python3 app.py" 2>/dev/null || true
    # Giải phóng cổng 5000 nếu bị chiếm
    fuser -k 5000/tcp 2>/dev/null || true
    sleep 1
    echo "   Các tiến trình cũ đã dừng."
REMOTE_STOP

# ────────────────────────────────────────────────────────────────────
# BƯỚC 4: Cài dependencies Mosquitto MQTT & Flask (nếu cần)
# ────────────────────────────────────────────────────────────────────
echo ""
echo "[5/6] 🦟 🐍 Kiểm tra & cài Mosquitto MQTT broker và Python dependencies trên Pi..."
ssh "${PI_USER}@${PI_IP}" bash <<REMOTE_PIP
    set -e
    # Cài Mosquitto MQTT Broker nếu chưa có
    if ! command -v mosquitto >/dev/null 2>&1; then
        echo "   Đang cài đặt Mosquitto MQTT broker..."
        echo "${PI_PASS}" | sudo -S apt-get update -qq
        echo "${PI_PASS}" | sudo -S apt-get install -y mosquitto mosquitto-clients
        echo "   Khởi động Mosquitto service..."
        echo "${PI_PASS}" | sudo -S systemctl enable mosquitto
        echo "${PI_PASS}" | sudo -S systemctl start mosquitto
        echo "   ✅ Mosquitto đã được cài đặt và kích hoạt."
    else
        echo "   ✅ Mosquitto MQTT broker đã có sẵn."
    fi

    # Cài Python packages (flask, flask-cors, paho-mqtt)
    cd "${PI_PATH}/pi_server"
    if ! python3 -c "import flask, flask_cors, paho.mqtt" 2>/dev/null; then
        echo "   Đang cài flask, flask-cors, paho-mqtt..."
        pip3 install -r requirements.txt --break-system-packages 2>/dev/null \
            || pip3 install -r requirements.txt
        echo "   ✅ Python dependencies đã sẵn sàng."
    else
        echo "   ✅ Python dependencies đã có sẵn."
    fi
REMOTE_PIP

# ────────────────────────────────────────────────────────────────────
# BƯỚC 5: Khởi chạy Flask Server + Qt GUI trên Pi
# ────────────────────────────────────────────────────────────────────
echo ""
echo "[6/6] 🚀 Khởi chạy Flask Server & Qt GUI trên Raspberry Pi..."
ssh "${PI_USER}@${PI_IP}" bash <<REMOTE_START
    set -e
    chmod +x "${PI_PATH}/du_an_nhung"

    # Khởi động / Restart Flask Server qua systemd (tự động khởi động khi Pi boot)
    echo "   → Restart Flask server (systemd service)..."
    echo "${PI_PASS}" | sudo -S systemctl restart flask_monitor 2>/dev/null || {
        # Nếu service chưa tồn tại, tạo mới
        echo "   Tạo systemd service lần đầu..."
        cat > /tmp/flask_monitor.service << 'SERVICE_EOF'
[Unit]
Description=ESP32 Monitor Flask Server
After=network.target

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
SERVICE_EOF
        echo "${PI_PASS}" | sudo -S cp /tmp/flask_monitor.service /etc/systemd/system/
        echo "${PI_PASS}" | sudo -S systemctl daemon-reload
        echo "${PI_PASS}" | sudo -S systemctl enable flask_monitor
        echo "${PI_PASS}" | sudo -S systemctl start flask_monitor
    }

    # Chờ Flask sẵn sàng
    echo "   Chờ Flask server..."
    for i in \$(seq 1 8); do
        sleep 1
        if python3 -c "import urllib.request; urllib.request.urlopen('http://127.0.0.1:5000/health')" 2>/dev/null; then
            echo "   ✅ Flask server sẵn sàng (sau \${i}s)!"
            break
        fi
        echo "   ... thử \${i}/8"
    done

    # Dừng instance cũ (chạy dưới user pi)
    echo "${PI_PASS}" | sudo -S pkill -9 -f du_an_nhung 2>/dev/null || true
    echo "${PI_PASS}" | sudo -S rm -f /tmp/du_an_nhung 2>/dev/null || true
    sleep 1

    # Copy binary sang /tmp để user pi có thể chạy
    cp "${PI_PATH}/du_an_nhung" /tmp/du_an_nhung
    chmod 777 /tmp/du_an_nhung

    # Chạy Qt GUI dưới user pi (owner của DISPLAY :0)
    echo "${PI_PASS}" | sudo -S -u pi bash -c "DISPLAY=:0 XAUTHORITY=/home/pi/.Xauthority LD_LIBRARY_PATH=/usr/local/qt6/lib QSG_RENDER_LOOP=basic QT_AUTO_SCREEN_SCALE_FACTOR=1 nohup /tmp/du_an_nhung > /tmp/qt_app.log 2>&1 &"
    sleep 3
    QT_PID=\$(pgrep -f du_an_nhung || echo "")
    if [ -n "\$QT_PID" ]; then
        echo "   Qt GUI PID: \$QT_PID | Log: /tmp/qt_app.log"
        echo "   ✅ Qt GUI đang hiển thị trên màn hình Raspberry Pi!"
    else
        echo "   ⚠️  Qt GUI chưa chạy, xem log:"
        tail -5 /tmp/qt_app.log 2>/dev/null
    fi
REMOTE_START

echo ""
echo "=================================================================="
echo " ✅ HOÀN TẤT DEPLOY THÀNH CÔNG SANG RASPBERRY PI!"
echo ""
echo "   📋 Kiểm tra logs:"
echo "   ssh ${PI_USER}@${PI_IP} 'tail -f ${PI_PATH}/flask.log'"
echo "   ssh ${PI_USER}@${PI_IP} 'tail -f ${PI_PATH}/qt_app.log'"
echo ""
echo "   🌐 Flask API: http://${PI_IP}:5000"
echo "   🔍 Health:    http://${PI_IP}:5000/health"
echo "=================================================================="
