#!/bin/bash
# ==============================================================================
# SCRIPT KHỞI CHẠY FLASK SERVER TRÊN RASPBERRY PI
# Cách dùng: chmod +x run.sh && ./run.sh
# ==============================================================================

set -eo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$SCRIPT_DIR"

echo "=================================================="
echo "  ESP32 Monitor - Raspberry Pi Server"
echo "=================================================="

# Dừng tiến trình server cũ đang chiếm cổng 5000 nếu có
pkill -f "python3 app.py" 2>/dev/null || true
fuser -k 5000/tcp 2>/dev/null || true
sleep 1

# Kiểm tra các thư viện Flask và Flask-CORS
if ! python3 -c "import flask, flask_cors" 2>/dev/null; then
    echo "[SETUP] Đang tự động cài đặt dependencies (flask, flask-cors)..."
    pip3 install -r requirements.txt --break-system-packages 2>/dev/null || pip3 install -r requirements.txt
fi

echo "[INFO] IP của Raspberry Pi:"
hostname -I | awk '{print "  → http://" $1 ":5000"}'
echo ""

# Chạy server
echo "[INFO] Đang khởi chạy Flask server..."
exec python3 app.py
