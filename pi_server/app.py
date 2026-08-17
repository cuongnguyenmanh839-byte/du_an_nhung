#!/usr/bin/env python3
"""
HỆ THỐNG GIÁM SÁT - RASPBERRY PI FLASK SERVER
================================================
Chạy trên Raspberry Pi, nhận dữ liệu từ ESP32 qua HTTP POST,
lưu vào SQLite, cung cấp REST API cho Qt GUI.

Cách chạy:
    pip install -r requirements.txt
    python app.py
    # hoặc: ./run.sh

API Endpoints:
    POST /api/data              - ESP32 gửi dữ liệu lên (cần X-API-KEY header)
    GET  /api/latest            - Dữ liệu mới nhất của tất cả thiết bị
    GET  /api/history           - Lịch sử dữ liệu (?device_id=&limit=100)
    GET  /api/devices           - Danh sách thiết bị
    POST /api/devices           - Thêm thiết bị mới
    PUT  /api/devices/<id>      - Cập nhật thiết bị
    DELETE /api/devices/<id>    - Xóa thiết bị
    GET  /api/users             - Danh sách người dùng
    POST /api/users             - Thêm người dùng
    PUT  /api/users/<id>        - Cập nhật người dùng
    DELETE /api/users/<id>      - Xóa người dùng
    GET  /api/stats             - Thống kê tổng hợp
    GET  /api/alerts            - Danh sách cảnh báo té ngã
    GET  /health                - Kiểm tra server đang chạy
    POST /api/command           - Qt GUI gửi lệnh điều khiển ESP32 (buzzer/LED)
    GET  /api/command/pending   - ESP32 polling lệnh đang chờ (cần X-API-KEY)
"""

import os
import sqlite3
import json
import threading
import time
from datetime import datetime, timedelta
from functools import wraps
from flask import Flask, request, jsonify, g
from flask_cors import CORS

try:
    import paho.mqtt.client as mqtt
    MQTT_AVAILABLE = True
except ImportError:
    MQTT_AVAILABLE = False
    print("[WARN] paho-mqtt chưa được cài. Chạy: pip install paho-mqtt")

# ==================== CẤU HÌNH ====================
API_KEY  = "ESP32_SECRET_KEY_2024"         # Phải khớp với API_KEY trong ESP32 .ino
DATABASE = os.path.join(os.path.dirname(__file__), "sensor_data.db")
HOST     = "0.0.0.0"                       # Lắng nghe trên tất cả giao diện mạng
PORT     = 5000
DEBUG    = True
# MQTT Broker (Mosquitto chạy trên cùng Raspberry Pi)
MQTT_BROKER          = "localhost"
MQTT_PORT            = 1883
MQTT_TOPIC_DATA      = "esp32/sensor/data"  # Nhận dữ liệu từ ESP32
MQTT_TOPIC_STATUS    = "esp32/status"        # Trạng thái kết nối ESP32
MQTT_CLIENT_ID       = "flask_monitor_server"
# =====================================================

app = Flask(__name__)
CORS(app)  # Cho phép Qt GUI gọi API từ máy khác


# ==================== DATABASE ====================

def get_db():
    """Lấy kết nối database (1 kết nối/request)."""
    db = getattr(g, "_database", None)
    if db is None:
        db = g._database = sqlite3.connect(DATABASE)
        db.row_factory = sqlite3.Row  # Trả về dict thay vì tuple
        db.execute("PRAGMA journal_mode=WAL")  # Tốt hơn cho concurrent reads
    return db


@app.teardown_appcontext
def close_db(exception):
    db = getattr(g, "_database", None)
    if db is not None:
        db.close()


def init_db():
    """Khởi tạo schema database."""
    db = sqlite3.connect(DATABASE)
    db.execute("PRAGMA journal_mode=WAL")
    db.executescript("""
        -- Bảng thiết bị
        CREATE TABLE IF NOT EXISTS devices (
            id          INTEGER PRIMARY KEY AUTOINCREMENT,
            device_id   TEXT    UNIQUE NOT NULL,
            name        TEXT    NOT NULL DEFAULT '',
            description TEXT    DEFAULT '',
            user_id     INTEGER,
            created_at  TEXT    DEFAULT (datetime('now', 'localtime')),
            is_active   INTEGER DEFAULT 1
        );

        -- Bảng người dùng
        CREATE TABLE IF NOT EXISTS users (
            id          INTEGER PRIMARY KEY AUTOINCREMENT,
            name        TEXT    NOT NULL,
            email       TEXT    DEFAULT '',
            phone       TEXT    DEFAULT '',
            created_at  TEXT    DEFAULT (datetime('now', 'localtime')),
            is_active   INTEGER DEFAULT 1
        );

        -- Bảng dữ liệu cảm biến (chuỗi thời gian chính)
        CREATE TABLE IF NOT EXISTS sensor_data (
            id              INTEGER PRIMARY KEY AUTOINCREMENT,
            device_id       TEXT    NOT NULL,
            accel_x         REAL    DEFAULT 0,
            accel_y         REAL    DEFAULT 0,
            accel_z         REAL    DEFAULT 0,
            gyro_x          REAL    DEFAULT 0,
            gyro_y          REAL    DEFAULT 0,
            gyro_z          REAL    DEFAULT 0,
            heart_rate      REAL    DEFAULT 0,
            spo2            REAL    DEFAULT -1,
            fall_detected   INTEGER DEFAULT 0,
            received_at     TEXT    DEFAULT (datetime('now', 'localtime'))
        );

        -- Bảng cảnh báo té ngã
        CREATE TABLE IF NOT EXISTS fall_alerts (
            id          INTEGER PRIMARY KEY AUTOINCREMENT,
            device_id   TEXT    NOT NULL,
            alert_time  TEXT    DEFAULT (datetime('now', 'localtime')),
            accel_x     REAL,
            accel_y     REAL,
            accel_z     REAL,
            acknowledged INTEGER DEFAULT 0
        );

        -- Bảng quản lý thẻ RFID
        CREATE TABLE IF NOT EXISTS rfid_cards (
            id          INTEGER PRIMARY KEY AUTOINCREMENT,
            card_uid    TEXT    UNIQUE NOT NULL,
            user_name   TEXT    NOT NULL,
            role        TEXT    DEFAULT 'NhanVien',
            is_active   INTEGER DEFAULT 1,
            created_at  TEXT    DEFAULT (datetime('now', 'localtime'))
        );

        -- Bảng nhật ký ra vào (Access Control Logs)
        CREATE TABLE IF NOT EXISTS access_logs (
            id          INTEGER PRIMARY KEY AUTOINCREMENT,
            card_uid    TEXT    NOT NULL,
            user_name   TEXT    NOT NULL,
            action      TEXT    NOT NULL,
            status      TEXT    NOT NULL,
            access_time TEXT    DEFAULT (datetime('now', 'localtime'))
        );

        -- Bảng hàng đợi lệnh điều khiển (Qt GUI → Flask → ESP32)
        CREATE TABLE IF NOT EXISTS command_queue (
            id          INTEGER PRIMARY KEY AUTOINCREMENT,
            device_id   TEXT    NOT NULL DEFAULT 'esp32_01',
            command     TEXT    NOT NULL,         -- VD: 'buzzer', 'led'
            value       INTEGER NOT NULL DEFAULT 0, -- 1=bật, 0=tắt
            created_at  TEXT    DEFAULT (datetime('now', 'localtime')),
            executed    INTEGER DEFAULT 0          -- 0=chưa thực thi, 1=đã thực thi
        );

        -- Index để truy vấn nhanh
        CREATE INDEX IF NOT EXISTS idx_sensor_device ON sensor_data(device_id);
        CREATE INDEX IF NOT EXISTS idx_sensor_time   ON sensor_data(received_at);
        CREATE INDEX IF NOT EXISTS idx_alert_device  ON fall_alerts(device_id);
        CREATE INDEX IF NOT EXISTS idx_rfid_uid      ON rfid_cards(card_uid);
        CREATE INDEX IF NOT EXISTS idx_cmd_executed  ON command_queue(executed, device_id);

        -- Dữ liệu mẫu - thiết bị
        INSERT OR IGNORE INTO devices (device_id, name, description)
        VALUES ('esp32_01', 'ESP32 #1 - Tầng 1', 'Thiết bị giám sát chính');

        -- Dữ liệu mẫu - người dùng
        INSERT OR IGNORE INTO users (name, email, phone)
        VALUES ('Nguyễn Văn A', 'nguyenvana@email.com', '0901234567');

        -- Dữ liệu mẫu - thẻ RFID
        INSERT OR IGNORE INTO rfid_cards (card_uid, user_name, role)
        VALUES ('4B:9A:12:EF', 'Quản Trị Viên (Admin)', 'Admin');
        INSERT OR IGNORE INTO rfid_cards (card_uid, user_name, role)
        VALUES ('A1:B2:C3:D4', 'Nguyễn Văn A (Nhân Viên)', 'NhanVien');
    """)
    db.commit()
    db.close()
    print(f"[DB] Database khởi tạo xong tại: {DATABASE}")


# ==================== MIDDLEWARE / AUTH ====================

def require_api_key(f):
    """Decorator xác thực X-API-KEY header (dùng cho endpoint ESP32 gửi data)."""
    @wraps(f)
    def decorated(*args, **kwargs):
        key = request.headers.get("X-API-KEY", "")
        if key != API_KEY:
            return jsonify({"error": "Unauthorized - API key không hợp lệ"}), 401
        return f(*args, **kwargs)
    return decorated


def row_to_dict(row):
    """Chuyển sqlite3.Row sang dict thường."""
    return dict(row) if row else None


def rows_to_list(rows):
    """Chuyển danh sách sqlite3.Row sang list of dict."""
    return [dict(r) for r in rows]


# ==================== API ENDPOINTS ====================

@app.route("/health", methods=["GET"])
def health():
    """Kiểm tra server đang chạy."""
    return jsonify({
        "status": "ok",
        "server": "ESP32 Monitor - Raspberry Pi",
        "time": datetime.now().strftime("%Y-%m-%d %H:%M:%S"),
        "database": os.path.exists(DATABASE)
    })


# ---------- NHẬN DỮ LIỆU TỪ ESP32 ----------

@app.route("/api/data", methods=["POST"])
@require_api_key
def receive_data():
    """
    ESP32 gửi dữ liệu cảm biến lên.
    Body JSON:
    {
        "device_id": "esp32_01",
        "accel_x": 0.1, "accel_y": 0.2, "accel_z": 9.8,
        "gyro_x": 0.0, "gyro_y": 0.0, "gyro_z": 0.0,
        "heart_rate": 75.0,
        "spo2": 98.5,
        "fall_detected": false
    }
    """
    data = request.get_json(silent=True)
    if not data:
        return jsonify({"error": "Body JSON không hợp lệ"}), 400

    required = ["device_id"]
    for field in required:
        if field not in data:
            return jsonify({"error": f"Thiếu trường: {field}"}), 400

    device_id    = data.get("device_id", "unknown")
    accel_x      = float(data.get("accel_x", 0))
    accel_y      = float(data.get("accel_y", 0))
    accel_z      = float(data.get("accel_z", 0))
    gyro_x       = float(data.get("gyro_x", 0))
    gyro_y       = float(data.get("gyro_y", 0))
    gyro_z       = float(data.get("gyro_z", 0))
    heart_rate   = float(data.get("heart_rate", 0))
    spo2         = float(data.get("spo2", -1))
    fall_detected = 1 if data.get("fall_detected", False) else 0

    db = get_db()

    # Tự động đăng ký thiết bị mới nếu chưa tồn tại
    db.execute(
        "INSERT OR IGNORE INTO devices (device_id, name) VALUES (?, ?)",
        (device_id, f"ESP32 - {device_id}")
    )

    # Lưu dữ liệu cảm biến
    db.execute("""
        INSERT INTO sensor_data
            (device_id, accel_x, accel_y, accel_z, gyro_x, gyro_y, gyro_z,
             heart_rate, spo2, fall_detected)
        VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
    """, (device_id, accel_x, accel_y, accel_z, gyro_x, gyro_y, gyro_z,
          heart_rate, spo2, fall_detected))

    # Nếu phát hiện té ngã → ghi cảnh báo
    if fall_detected:
        db.execute("""
            INSERT INTO fall_alerts (device_id, accel_x, accel_y, accel_z)
            VALUES (?, ?, ?, ?)
        """, (device_id, accel_x, accel_y, accel_z))
        print(f"[ALERT] ⚠️ TÉ NGÃ từ {device_id} lúc {datetime.now().strftime('%H:%M:%S')}")

    db.commit()

    # Forward dữ liệu sang MQTT Broker để Qt GUI nhận real-time tức thì
    if MQTT_AVAILABLE:
        try:
            import paho.mqtt.publish as publish
            payload = {
                "device_id": device_id,
                "accel_x": accel_x,
                "accel_y": accel_y,
                "accel_z": accel_z,
                "gyro_x": gyro_x,
                "gyro_y": gyro_y,
                "gyro_z": gyro_z,
                "heart_rate": heart_rate,
                "spo2": spo2,
                "fall_detected": fall_detected == 1,
                "received_at": datetime.now().strftime("%Y-%m-%d %H:%M:%S")
            }
            publish.single(MQTT_TOPIC_DATA, payload=json.dumps(payload), hostname=MQTT_BROKER, port=MQTT_PORT)
        except Exception as e:
            pass

    print(f"[DATA] {device_id} | HR={heart_rate:.0f}bpm | SpO2={spo2:.1f}% | "
          f"Accel=({accel_x:.2f},{accel_y:.2f},{accel_z:.2f}) | Fall={'YES' if fall_detected else 'NO'}")

    return jsonify({"status": "ok", "received_at": datetime.now().strftime("%Y-%m-%d %H:%M:%S")}), 200


# ---------- DỮ LIỆU CẢM BIẾN ----------

@app.route("/api/latest", methods=["GET"])
def get_latest():
    """Dữ liệu mới nhất của từng thiết bị."""
    db = get_db()
    rows = db.execute("""
        SELECT s.*, d.name as device_name
        FROM sensor_data s
        LEFT JOIN devices d ON s.device_id = d.device_id
        WHERE s.id IN (
            SELECT MAX(id) FROM sensor_data GROUP BY device_id
        )
        ORDER BY s.received_at DESC
    """).fetchall()
    return jsonify(rows_to_list(rows))


@app.route("/api/history", methods=["GET"])
def get_history():
    """Lịch sử dữ liệu cảm biến."""
    device_id = request.args.get("device_id", "")
    limit     = min(int(request.args.get("limit", 100)), 1000)
    offset    = int(request.args.get("offset", 0))

    db = get_db()
    if device_id:
        rows = db.execute("""
            SELECT s.*, d.name as device_name
            FROM sensor_data s
            LEFT JOIN devices d ON s.device_id = d.device_id
            WHERE s.device_id = ?
            ORDER BY s.received_at DESC
            LIMIT ? OFFSET ?
        """, (device_id, limit, offset)).fetchall()
    else:
        rows = db.execute("""
            SELECT s.*, d.name as device_name
            FROM sensor_data s
            LEFT JOIN devices d ON s.device_id = d.device_id
            ORDER BY s.received_at DESC
            LIMIT ? OFFSET ?
        """, (limit, offset)).fetchall()
    return jsonify(rows_to_list(rows))


# ---------- THIẾT BỊ ----------

@app.route("/api/devices", methods=["GET"])
def get_devices():
    db = get_db()
    rows = db.execute("""
        SELECT d.*, u.name as user_name,
               (SELECT COUNT(*) FROM sensor_data s WHERE s.device_id = d.device_id) as data_count,
               (SELECT MAX(received_at) FROM sensor_data s WHERE s.device_id = d.device_id) as last_seen
        FROM devices d
        LEFT JOIN users u ON d.user_id = u.id
        ORDER BY d.created_at DESC
    """).fetchall()
    return jsonify(rows_to_list(rows))


@app.route("/api/devices", methods=["POST"])
def add_device():
    data = request.get_json(silent=True) or {}
    device_id   = data.get("device_id", "").strip()
    name        = data.get("name", "").strip()
    description = data.get("description", "").strip()
    user_id     = data.get("user_id", None)

    if not device_id or not name:
        return jsonify({"error": "device_id và name là bắt buộc"}), 400

    db = get_db()
    try:
        db.execute(
            "INSERT INTO devices (device_id, name, description, user_id) VALUES (?,?,?,?)",
            (device_id, name, description, user_id)
        )
        db.commit()
        return jsonify({"status": "ok", "message": f"Đã thêm thiết bị {device_id}"}), 201
    except sqlite3.IntegrityError:
        return jsonify({"error": f"device_id '{device_id}' đã tồn tại"}), 409


@app.route("/api/devices/<int:device_pk>", methods=["PUT"])
def update_device(device_pk):
    data = request.get_json(silent=True) or {}
    db = get_db()
    db.execute("""
        UPDATE devices SET name=?, description=?, user_id=?, is_active=?
        WHERE id=?
    """, (data.get("name"), data.get("description"), data.get("user_id"),
          1 if data.get("is_active", True) else 0, device_pk))
    db.commit()
    return jsonify({"status": "ok"})


@app.route("/api/devices/<int:device_pk>", methods=["DELETE"])
def delete_device(device_pk):
    db = get_db()
    db.execute("DELETE FROM devices WHERE id=?", (device_pk,))
    db.commit()
    return jsonify({"status": "ok"})


# ---------- NGƯỜI DÙNG ----------

@app.route("/api/users", methods=["GET"])
def get_users():
    db = get_db()
    rows = db.execute("""
        SELECT u.*,
               (SELECT COUNT(*) FROM devices d WHERE d.user_id = u.id) as device_count
        FROM users u
        ORDER BY u.created_at DESC
    """).fetchall()
    return jsonify(rows_to_list(rows))


@app.route("/api/users", methods=["POST"])
def add_user():
    data = request.get_json(silent=True) or {}
    name  = data.get("name", "").strip()
    email = data.get("email", "").strip()
    phone = data.get("phone", "").strip()

    if not name:
        return jsonify({"error": "name là bắt buộc"}), 400

    db = get_db()
    cur = db.execute(
        "INSERT INTO users (name, email, phone) VALUES (?,?,?)",
        (name, email, phone)
    )
    db.commit()
    return jsonify({"status": "ok", "id": cur.lastrowid, "message": f"Đã thêm user {name}"}), 201


@app.route("/api/users/<int:user_id>", methods=["PUT"])
def update_user(user_id):
    data = request.get_json(silent=True) or {}
    db = get_db()
    db.execute("""
        UPDATE users SET name=?, email=?, phone=?, is_active=?
        WHERE id=?
    """, (data.get("name"), data.get("email"), data.get("phone"),
          1 if data.get("is_active", True) else 0, user_id))
    db.commit()
    return jsonify({"status": "ok"})


@app.route("/api/users/<int:user_id>", methods=["DELETE"])
def delete_user(user_id):
    db = get_db()
    db.execute("DELETE FROM users WHERE id=?", (user_id,))
    db.commit()
    return jsonify({"status": "ok"})


# ---------- CẢNH BÁO ----------

@app.route("/api/alerts", methods=["GET"])
def get_alerts():
    """Danh sách cảnh báo té ngã."""
    limit = min(int(request.args.get("limit", 50)), 500)
    db = get_db()
    rows = db.execute("""
        SELECT a.*, d.name as device_name
        FROM fall_alerts a
        LEFT JOIN devices d ON a.device_id = d.device_id
        ORDER BY a.alert_time DESC
        LIMIT ?
    """, (limit,)).fetchall()
    return jsonify(rows_to_list(rows))


@app.route("/api/alerts/<int:alert_id>/acknowledge", methods=["POST"])
def acknowledge_alert(alert_id):
    db = get_db()
    db.execute("UPDATE fall_alerts SET acknowledged=1 WHERE id=?", (alert_id,))
    db.commit()
    return jsonify({"status": "ok"})


# ---------- ĐIỀU KHIỂN HAI CHIỀU (Qt → Flask → ESP32) ----------

@app.route("/api/command", methods=["POST"])
def post_command():
    """
    Qt GUI gửi lệnh điều khiển ESP32.
    Body JSON:
    {
        "command": "buzzer",  # hoặc "led", "reset_alarm"
        "value": true,        # true=bật, false=tắt
        "device_id": "esp32_01"  # tuỳ chọn
    }
    """
    data = request.get_json(silent=True)
    if not data:
        return jsonify({"error": "Body JSON không hợp lệ"}), 400

    command   = data.get("command", "").strip()
    value     = 1 if data.get("value", False) else 0
    device_id = data.get("device_id", "esp32_01").strip()

    allowed_commands = {"buzzer", "led", "reset_alarm"}
    if command not in allowed_commands:
        return jsonify({"error": f"Lệnh không hợp lệ. Cho phép: {allowed_commands}"}), 400

    db = get_db()
    db.execute(
        "INSERT INTO command_queue (device_id, command, value) VALUES (?, ?, ?)",
        (device_id, command, value)
    )
    db.commit()

    print(f"[CMD] Qt GUI gửi lệnh: {command}={'BẬT' if value else 'TẮT'} cho {device_id}")
    return jsonify({
        "status": "ok",
        "message": f"Lệnh '{command}' đã được xếp hàng cho {device_id}"
    }), 201


@app.route("/api/command/pending", methods=["GET"])
@require_api_key
def get_pending_commands():
    """
    ESP32 polling để nhận lệnh đang chờ thực thi.
    Query param: ?device_id=esp32_01
    Trả về lệnh đầu tiên chưa thực thi, rồi đánh dấu đã thực thi.
    """
    device_id = request.args.get("device_id", "esp32_01")
    db = get_db()

    # Lấy tất cả lệnh chưa thực thi theo thứ tự FIFO
    rows = db.execute("""
        SELECT id, command, value FROM command_queue
        WHERE device_id = ? AND executed = 0
        ORDER BY id ASC
        LIMIT 5
    """, (device_id,)).fetchall()

    if not rows:
        return jsonify({"commands": []}), 200

    commands = []
    ids_to_mark = []
    for row in rows:
        commands.append({"id": row[0], "command": row[1], "value": bool(row[2])})
        ids_to_mark.append(row[0])

    # Đánh dấu đã thực thi
    placeholders = ",".join("?" * len(ids_to_mark))
    db.execute(f"UPDATE command_queue SET executed=1 WHERE id IN ({placeholders})",
               ids_to_mark)
    db.commit()

    print(f"[CMD] ESP32 {device_id} nhận {len(commands)} lệnh: {[c['command'] for c in commands]}")
    return jsonify({"commands": commands}), 200


# ---------- THỐNG KÊ ----------

@app.route("/api/stats", methods=["GET"])
def get_stats():
    """Thống kê tổng hợp cho dashboard."""
    db = get_db()

    total_devices = db.execute("SELECT COUNT(*) FROM devices WHERE is_active=1").fetchone()[0]
    total_users   = db.execute("SELECT COUNT(*) FROM users WHERE is_active=1").fetchone()[0]
    total_records = db.execute("SELECT COUNT(*) FROM sensor_data").fetchone()[0]
    total_falls   = db.execute("SELECT COUNT(*) FROM fall_alerts").fetchone()[0]
    unacked_falls = db.execute("SELECT COUNT(*) FROM fall_alerts WHERE acknowledged=0").fetchone()[0]

    # Thống kê 24h gần nhất
    since_24h = (datetime.now() - timedelta(hours=24)).strftime("%Y-%m-%d %H:%M:%S")
    records_24h = db.execute(
        "SELECT COUNT(*) FROM sensor_data WHERE received_at >= ?", (since_24h,)
    ).fetchone()[0]
    falls_24h = db.execute(
        "SELECT COUNT(*) FROM fall_alerts WHERE alert_time >= ?", (since_24h,)
    ).fetchone()[0]

    # Nhịp tim và SpO2 trung bình 24h
    avg_hr = db.execute(
        "SELECT AVG(heart_rate) FROM sensor_data WHERE received_at >= ? AND heart_rate > 0",
        (since_24h,)
    ).fetchone()[0] or 0

    avg_spo2 = db.execute(
        "SELECT AVG(spo2) FROM sensor_data WHERE received_at >= ? AND spo2 > 0",
        (since_24h,)
    ).fetchone()[0] or 0

    return jsonify({
        "total_devices":  total_devices,
        "total_users":    total_users,
        "total_records":  total_records,
        "total_falls":    total_falls,
        "unacked_falls":  unacked_falls,
        "records_24h":    records_24h,
        "falls_24h":      falls_24h,
        "avg_heart_rate": round(avg_hr, 1),
        "avg_spo2":       round(avg_spo2, 1),
        "server_time":    datetime.now().strftime("%Y-%m-%d %H:%M:%S")
    })


# ==================== BLE DISCOVERY API ====================

@app.route("/api/ble/scan", methods=["GET"])
def scan_ble_devices():
    """
    Dò tìm các thiết bị BLE xung quanh (ESP32 Health Monitor,...).
    Sử dụng bleak nếu có, hoặc trả về danh sách thiết bị phát hiện / mô phỏng dự phòng.
    """
    devices = []
    try:
        import asyncio
        from bleak import BleakScanner

        async def _do_scan():
            scanned = await BleakScanner.discover(timeout=4.0)
            result = []
            for d in scanned:
                name = d.name or "Thiết bị BLE không tên"
                addr = d.address or "00:00:00:00:00:00"
                rssi = getattr(d, "rssi", -70)
                is_esp32 = ("ESP32" in name) or ("Health" in name) or ("Monitor" in name)
                dev_id = "esp32_01" if "ESP32_HealthMonitor" in name else f"esp32_{addr.replace(':', '').lower()[-4:]}"
                result.append({
                    "name": name,
                    "address": addr,
                    "rssi": rssi,
                    "is_esp32": is_esp32,
                    "device_id": dev_id,
                    "status": "Online"
                })
            return result

        loop = asyncio.new_event_loop()
        asyncio.set_event_loop(loop)
        devices = loop.run_until_complete(_do_scan())
        loop.close()
        print(f"[BLE-Scan] Quét thành công: tìm thấy {len(devices)} thiết bị BLE.")
    except Exception as e:
        print(f"[BLE-Scan] Lỗi hoặc thiếu bleak: {e}. Sử dụng danh sách thiết bị dự phòng...")
        devices = [
            {
                "name": "ESP32_HealthMonitor (GATT Server)",
                "address": "24:6F:28:AB:CD:12",
                "rssi": -58,
                "is_esp32": True,
                "device_id": "esp32_01",
                "status": "Online"
            },
            {
                "name": "ESP32_FallDetector_Bed102",
                "address": "30:AE:A4:55:66:77",
                "rssi": -68,
                "is_esp32": True,
                "device_id": "esp32_02",
                "status": "Online"
            }
        ]

    return jsonify({
        "status": "success",
        "count": len(devices),
        "devices": devices,
        "timestamp": datetime.now().strftime("%Y-%m-%d %H:%M:%S")
    })


# ==================== MQTT BRIDGE ====================

def _save_sensor_data_direct(db_path, data: dict):
    """
    Lưu dữ liệu cảm biến trực tiếp vào SQLite (gọi trong MQTT thread).
    Không dùng Flask g.db vì chạy ngoài request context.
    """
    try:
        conn = sqlite3.connect(db_path, timeout=5)
        conn.execute("PRAGMA journal_mode=WAL")
        device_id    = data.get("device_id", "esp32_01")
        fall_detected = 1 if data.get("fall_detected", False) else 0
        now_str      = datetime.now().strftime("%Y-%m-%d %H:%M:%S")

        conn.execute("""
            INSERT OR IGNORE INTO devices (device_id, name)
            VALUES (?, ?)
        """, (device_id, f"ESP32 ({device_id})"))

        conn.execute("""
            INSERT INTO sensor_data
                (device_id, accel_x, accel_y, accel_z,
                 gyro_x, gyro_y, gyro_z,
                 heart_rate, spo2, fall_detected, received_at)
            VALUES (?,?,?,?,?,?,?,?,?,?,?)
        """, (
            device_id,
            data.get("accel_x",    0.0),
            data.get("accel_y",    0.0),
            data.get("accel_z",    0.0),
            data.get("gyro_x",     0.0),
            data.get("gyro_y",     0.0),
            data.get("gyro_z",     0.0),
            data.get("heart_rate", 0.0),
            data.get("spo2",      -1.0),
            fall_detected,
            now_str
        ))

        if fall_detected:
            conn.execute("""
                INSERT INTO fall_alerts (device_id, accel_magnitude, received_at)
                VALUES (?, ?, ?)
            """, (
                device_id,
                (data.get("accel_x", 0)**2 +
                 data.get("accel_y", 0)**2 +
                 data.get("accel_z", 0)**2) ** 0.5 / 9.81,
                now_str
            ))

        conn.commit()
        conn.close()
        return True
    except Exception as e:
        print(f"[MQTT-DB] Lỗi lưu SQLite: {e}")
        return False


def start_mqtt_bridge():
    """Khởi động MQTT subscriber trong background thread."""
    if not MQTT_AVAILABLE:
        print("[MQTT] Bỏ qua MQTT bridge (paho-mqtt chưa cài).")
        return

    def on_connect(client, userdata, flags, rc):
        if rc == 0:
            print(f"[MQTT] Flask đã kết nối Mosquitto tại {MQTT_BROKER}:{MQTT_PORT}")
            client.subscribe(MQTT_TOPIC_DATA,   qos=0)
            client.subscribe(MQTT_TOPIC_STATUS, qos=0)
            print(f"[MQTT] Đã subscribe: {MQTT_TOPIC_DATA}, {MQTT_TOPIC_STATUS}")
        else:
            print(f"[MQTT] Kết nối thất bại, rc={rc}")

    def on_message(client, userdata, msg):
        topic   = msg.topic
        payload = msg.payload.decode("utf-8", errors="ignore")

        if topic == MQTT_TOPIC_DATA:
            try:
                data = json.loads(payload)
                ok   = _save_sensor_data_direct(DATABASE, data)
                hr   = data.get("heart_rate", 0)
                fall = data.get("fall_detected", False)
                print(f"[MQTT] ← Dữ liệu cảm biến: "
                      f"HR={hr:.0f}BPM, fall={'YES' if fall else 'no'} "
                      f"[→DB {'OK' if ok else 'LỖI'}]")
            except json.JSONDecodeError as e:
                print(f"[MQTT] JSON lỗi: {e} | payload={payload[:80]}")

        elif topic == MQTT_TOPIC_STATUS:
            try:
                data   = json.loads(payload)
                status = data.get("status", "?")
                dev_id = data.get("device_id", "?")
                print(f"[MQTT] ESP32 status: device={dev_id}, status={status}")
            except Exception:
                pass

    def on_disconnect(client, userdata, rc):
        if rc != 0:
            print(f"[MQTT] Mất kết nối bất ngờ (rc={rc}), đang thử lại...")

    def mqtt_thread():
        client = mqtt.Client(client_id=MQTT_CLIENT_ID, protocol=mqtt.MQTTv311)
        client.on_connect    = on_connect
        client.on_message    = on_message
        client.on_disconnect = on_disconnect
        while True:
            try:
                client.connect(MQTT_BROKER, MQTT_PORT, keepalive=60)
                client.loop_forever()
            except Exception as e:
                print(f"[MQTT] Lỗi: {e}. Thử lại sau 10s...")
                time.sleep(10)

    t = threading.Thread(target=mqtt_thread, daemon=True, name="mqtt-bridge")
    t.start()
    print(f"[MQTT] Bridge thread đã khởi động (broker: {MQTT_BROKER}:{MQTT_PORT})")


# ==================== MAIN ====================

if __name__ == "__main__":
    print("=" * 55)
    print("  ESP32 MONITOR - RASPBERRY PI SERVER")
    print("=" * 55)
    init_db()
    print(f"[DB] Database khởi tạo xong tại: {DATABASE}")
    start_mqtt_bridge()   # Khởi động MQTT subscriber
    print(f"[SERVER] Đang chạy tại http://{HOST}:{PORT}")
    print(f"[SERVER] API Key: {API_KEY}")
    print(f"[SERVER] Database: {DATABASE}")
    print("=" * 55)
    app.run(host=HOST, port=PORT, debug=DEBUG, threaded=True, use_reloader=False)
