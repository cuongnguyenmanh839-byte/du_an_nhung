#!/bin/bash
# ==============================================================================
# SCRIPT CÀI ĐẶT & CẤU HÌNH MOSQUITTO MQTT BROKER TRÊN RASPBERRY PI
# Chạy script này trên Raspberry Pi (không phải máy Host Ubuntu):
#   chmod +x install_mosquitto.sh && ./install_mosquitto.sh
# ==============================================================================

set -euo pipefail

BROKER_PORT=1883
CONF_FILE="/etc/mosquitto/mosquitto.conf"
SERVICE="mosquitto"

echo "======================================================="
echo "  🦟 Cài đặt Mosquitto MQTT Broker"
echo "  Port: ${BROKER_PORT}"
echo "======================================================="

# ── Bước 1: Cài gói ──────────────────────────────────────────────────
echo ""
echo "[1/4] 📦 Cài đặt mosquitto & mosquitto-clients..."
sudo apt-get update -qq
sudo apt-get install -y mosquitto mosquitto-clients

# ── Bước 2: Cấu hình broker ──────────────────────────────────────────
echo ""
echo "[2/4] ⚙️  Cấu hình Mosquitto (cho phép kết nối không cần xác thực)..."

sudo tee "$CONF_FILE" > /dev/null <<'EOF'
# Mosquitto configuration for ESP32 Monitor System
# Cho phép kết nối local không cần xác thực (phù hợp LAN nội bộ)

pid_file /run/mosquitto/mosquitto.pid

persistence true
persistence_location /var/lib/mosquitto/

log_dest file /var/log/mosquitto/mosquitto.log
log_type error
log_type warning
log_type notice
log_type information

# Listener cho tất cả interface mạng (ESP32 + Qt kết nối được)
listener 1883 0.0.0.0
allow_anonymous true

# Kết nối tối đa
max_connections 50
EOF

echo "   ✅ Cấu hình ghi tại: $CONF_FILE"

# ── Bước 3: Enable & restart service ─────────────────────────────────
echo ""
echo "[3/4] 🚀 Khởi động và enable Mosquitto service..."
sudo systemctl enable "$SERVICE"
sudo systemctl restart "$SERVICE"
sleep 2

# ── Bước 4: Kiểm tra ─────────────────────────────────────────────────
echo ""
echo "[4/4] 🧪 Kiểm tra broker đang lắng nghe..."

if sudo systemctl is-active --quiet "$SERVICE"; then
    echo "   ✅ Mosquitto đang chạy!"
    echo ""
    echo "   Thử test publish/subscribe:"
    echo "   → Terminal 1: mosquitto_sub -t 'esp32/#' -v"
    echo "   → Terminal 2: mosquitto_pub -t 'esp32/test' -m 'hello'"
else
    echo "   ❌ Mosquitto chưa chạy, kiểm tra log:"
    sudo journalctl -u mosquitto --no-pager -n 20
    exit 1
fi

# Hiển thị IP của Pi để cấu hình ESP32
PI_IP=$(hostname -I | awk '{print $1}')
echo ""
echo "======================================================="
echo "  ✅ CÀI ĐẶT XONG!"
echo ""
echo "  MQTT Broker đang chạy tại:"
echo "  → mqtt://${PI_IP}:1883"
echo ""
echo "  Cập nhật ESP32 esp32_client.ino:"
echo "  const char* MQTT_BROKER = \"${PI_IP}\";"
echo "======================================================="
