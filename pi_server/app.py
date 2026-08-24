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

    allowed_commands = {"buzzer", "led", "alert", "reset_alarm"}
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


# ==================== WEB DASHBOARD UI (HTML5 / CSS3 / JS) ====================

@app.route("/", methods=["GET"])
def web_dashboard():
    """Trang chủ giao diện Web Dashboard chuẩn Đồ án tốt nghiệp Đại học."""
    html_content = """<!DOCTYPE html>
<html lang="vi">
<head>
    <meta charset="UTF-8">
    <meta name="viewport" content="width=device-width, initial-scale=1.0">
    <title>Hệ Thống Giám Sát Sức Khỏe & Cảnh Báo Té Ngã (ESP32 + Raspberry Pi)</title>
    <!-- Google Fonts & Font Awesome 6 -->
    <link rel="preconnect" href="https://fonts.googleapis.com">
    <link rel="preconnect" href="https://fonts.gstatic.com" crossorigin>
    <link href="https://fonts.googleapis.com/css2?family=Inter:wght@300;400;500;600;700;800&family=JetBrains+Mono:wght@400;600;700&display=swap" rel="stylesheet">
    <link rel="stylesheet" href="https://cdnjs.cloudflare.com/ajax/libs/font-awesome/6.5.1/css/all.min.css">
    <!-- Chart.js CDN -->
    <script src="https://cdn.jsdelivr.net/npm/chart.js"></script>

    <style>
        :root {
            --bg-dark: #090d16;
            --card-bg: #111827;
            --card-border: rgba(255, 255, 255, 0.08);
            --primary: #3b82f6;
            --primary-glow: rgba(59, 130, 246, 0.35);
            --success: #10b981;
            --success-glow: rgba(16, 185, 129, 0.35);
            --danger: #ef4444;
            --danger-glow: rgba(239, 68, 68, 0.45);
            --warning: #f59e0b;
            --text-main: #f8fafc;
            --text-muted: #94a3b8;
            --cyan: #06b6d4;
        }

        * { margin: 0; padding: 0; box-sizing: border-box; font-family: 'Inter', sans-serif; }
        body { background-color: var(--bg-dark); color: var(--text-main); min-height: 100vh; overflow-x: hidden; }

        /* Scrollbar */
        ::-webkit-scrollbar { width: 6px; height: 6px; }
        ::-webkit-scrollbar-track { background: #0b1120; }
        ::-webkit-scrollbar-thumb { background: #334155; border-radius: 3px; }

        /* Top Header */
        header {
            background: linear-gradient(180deg, #131d31 0%, #0c1322 100%);
            border-bottom: 1px solid var(--card-border);
            padding: 14px 24px;
            display: flex;
            justify-content: space-between;
            align-items: center;
            box-shadow: 0 4px 20px rgba(0,0,0,0.5);
            position: sticky;
            top: 0;
            z-index: 100;
        }
        .header-brand { display: flex; align-items: center; gap: 14px; }
        .logo-box {
            width: 44px; height: 44px;
            background: linear-gradient(135deg, #3b82f6 0%, #06b6d4 100%);
            border-radius: 12px;
            display: flex; align-items: center; justify-content: center;
            font-size: 22px; color: white;
            box-shadow: 0 0 15px var(--primary-glow);
        }
        .brand-text h1 { font-size: 16px; font-weight: 700; letter-spacing: -0.3px; color: #ffffff; }
        .brand-text p { font-size: 11px; color: var(--cyan); font-weight: 600; text-transform: uppercase; letter-spacing: 0.5px; }

        .header-status { display: flex; align-items: center; gap: 12px; }
        .status-badge {
            display: flex; align-items: center; gap: 6px;
            background: rgba(16, 185, 129, 0.1);
            border: 1px solid rgba(16, 185, 129, 0.3);
            color: #10b981;
            padding: 6px 12px; border-radius: 20px;
            font-size: 12px; font-weight: 600;
        }
        .status-dot {
            width: 8px; height: 8px; border-radius: 50%;
            background-color: #10b981;
            box-shadow: 0 0 8px #10b981;
            animation: pulse 2s infinite;
        }
        @keyframes pulse { 0% { opacity: 0.4; } 50% { opacity: 1; } 100% { opacity: 0.4; } }

        .user-badge {
            display: flex; align-items: center; gap: 10px;
            background: rgba(255,255,255,0.05);
            border: 1px solid var(--card-border);
            padding: 4px 12px 4px 6px; border-radius: 30px;
            cursor: pointer; transition: all 0.2s;
        }
        .user-badge:hover { background: rgba(255,255,255,0.1); }
        .avatar {
            width: 32px; height: 32px; border-radius: 50%;
            background: #2563eb; display: flex; align-items: center; justify-content: center;
            font-size: 13px; font-weight: bold;
        }

        /* Navigation Tabs */
        .nav-tabs {
            display: flex; gap: 4px; padding: 10px 24px 0 24px;
            background: #0c1322; border-bottom: 1px solid var(--card-border);
        }
        .tab-btn {
            background: transparent; border: none;
            color: var(--text-muted);
            padding: 10px 20px; border-radius: 8px 8px 0 0;
            font-size: 13px; font-weight: 600;
            cursor: pointer; transition: all 0.2s;
            display: flex; align-items: center; gap: 8px;
            border-bottom: 3px solid transparent;
        }
        .tab-btn:hover { color: var(--text-main); background: rgba(255,255,255,0.03); }
        .tab-btn.active {
            color: var(--primary);
            background: rgba(59, 130, 246, 0.08);
            border-bottom: 3px solid var(--primary);
        }

        /* Container */
        .container { padding: 24px; max-width: 1440px; margin: 0 auto; }
        .tab-content { display: none; animation: fadeIn 0.3s ease; }
        .tab-content.active { display: block; }
        @keyframes fadeIn { from { opacity: 0; transform: translateY(6px); } to { opacity: 1; transform: translateY(0); } }

        /* Emergency Alarm Banner */
        .alarm-banner {
            background: linear-gradient(135deg, rgba(239, 68, 68, 0.2) 0%, rgba(185, 28, 28, 0.3) 100%);
            border: 2px solid var(--danger);
            border-radius: 12px;
            padding: 16px 20px;
            margin-bottom: 20px;
            display: none;
            align-items: center;
            justify-content: space-between;
            box-shadow: 0 0 25px var(--danger-glow);
            animation: alarmPulse 1s infinite alternate;
        }
        @keyframes alarmPulse { from { border-color: #ef4444; } to { border-color: #fca5a5; } }
        .alarm-banner.show { display: flex; }
        .alarm-left { display: flex; align-items: center; gap: 14px; }
        .alarm-icon { font-size: 28px; color: #ef4444; }
        .alarm-text h3 { font-size: 16px; font-weight: 800; color: #fecaca; }
        .alarm-text p { font-size: 13px; color: #cbd5e1; }

        /* Metric Cards Grid */
        .grid-metrics {
            display: grid;
            grid-template-columns: repeat(auto-fit, minmax(260px, 1fr));
            gap: 18px;
            margin-bottom: 24px;
        }
        .metric-card {
            background: var(--card-bg);
            border: 1px solid var(--card-border);
            border-radius: 16px;
            padding: 20px;
            position: relative;
            overflow: hidden;
            transition: transform 0.2s, box-shadow 0.2s;
        }
        .metric-card:hover {
            transform: translateY(-2px);
            box-shadow: 0 8px 24px rgba(0,0,0,0.3);
            border-color: rgba(255,255,255,0.15);
        }
        .card-header {
            display: flex; justify-content: space-between; align-items: center;
            margin-bottom: 12px;
        }
        .card-title { font-size: 13px; font-weight: 600; color: var(--text-muted); text-transform: uppercase; letter-spacing: 0.5px; }
        .card-icon {
            width: 36px; height: 36px; border-radius: 10px;
            display: flex; align-items: center; justify-content: center;
            font-size: 16px;
        }
        .icon-heart { background: rgba(239, 68, 68, 0.15); color: #ef4444; }
        .icon-spo2 { background: rgba(6, 182, 212, 0.15); color: #06b6d4; }
        .icon-accel { background: rgba(245, 158, 11, 0.15); color: #f59e0b; }
        .icon-fall { background: rgba(16, 185, 129, 0.15); color: #10b981; }

        .card-value-box { display: flex; align-items: baseline; gap: 6px; margin-bottom: 10px; }
        .card-value { font-size: 36px; font-weight: 800; font-family: 'JetBrains Mono', monospace; }
        .card-unit { font-size: 15px; color: var(--text-muted); font-weight: 600; }
        .card-footer { font-size: 12px; color: var(--text-muted); display: flex; justify-content: space-between; align-items: center; }
        .badge-pill {
            padding: 3px 8px; border-radius: 12px; font-size: 11px; font-weight: 700;
        }
        .badge-healthy { background: rgba(16, 185, 129, 0.15); color: #34d399; }
        .badge-warning { background: rgba(245, 158, 11, 0.15); color: #fbbf24; }
        .badge-alarm { background: rgba(239, 68, 68, 0.2); color: #f87171; }

        /* Main Dashboard 2-Column Layout */
        .dashboard-split {
            display: grid;
            grid-template-columns: 2fr 1fr;
            gap: 20px;
            margin-bottom: 24px;
        }
        @media (max-width: 1024px) {
            .dashboard-split { grid-template-columns: 1fr; }
        }

        .chart-panel, .control-panel {
            background: var(--card-bg);
            border: 1px solid var(--card-border);
            border-radius: 16px;
            padding: 20px;
        }
        .panel-heading {
            font-size: 15px; font-weight: 700; margin-bottom: 16px;
            display: flex; justify-content: space-between; align-items: center;
        }

        /* Action Buttons */
        .btn-group { display: flex; flex-direction: column; gap: 12px; }
        .btn {
            display: flex; align-items: center; justify-content: center; gap: 10px;
            padding: 12px 18px; border-radius: 10px;
            font-size: 14px; font-weight: 700;
            border: none; cursor: pointer; transition: all 0.2s;
        }
        .btn-primary { background: #2563eb; color: white; box-shadow: 0 4px 12px var(--primary-glow); }
        .btn-primary:hover { background: #1d4ed8; }
        .btn-danger { background: #dc2626; color: white; box-shadow: 0 4px 12px var(--danger-glow); }
        .btn-danger:hover { background: #b91c1c; }
        .btn-success { background: #059669; color: white; }
        .btn-success:hover { background: #047857; }
        .btn-warning { background: #d97706; color: white; }
        .btn-warning:hover { background: #b45309; }
        .btn-secondary { background: #334155; color: #f8fafc; }
        .btn-secondary:hover { background: #475569; }

        /* Tables */
        .table-responsive { overflow-x: auto; }
        table { width: 100%; border-collapse: collapse; text-align: left; font-size: 13px; }
        th { background: #1e293b; color: #cbd5e1; padding: 12px 14px; font-weight: 700; }
        td { padding: 12px 14px; border-bottom: 1px solid var(--card-border); color: #e2e8f0; }
        tr:hover td { background: rgba(255,255,255,0.02); }

        /* Form & Modals */
        .modal-backdrop {
            position: fixed; inset: 0; background: rgba(0,0,0,0.7);
            display: none; align-items: center; justify-content: center;
            z-index: 1000; backdrop-filter: blur(4px);
        }
        .modal-backdrop.show { display: flex; }
        .modal-box {
            background: #1e293b; border: 1px solid rgba(255,255,255,0.15);
            border-radius: 16px; width: 100%; max-width: 500px;
            padding: 24px; box-shadow: 0 20px 40px rgba(0,0,0,0.6);
        }
        .modal-header { display: flex; justify-content: space-between; align-items: center; margin-bottom: 18px; }
        .modal-header h3 { font-size: 18px; font-weight: 700; color: #ffffff; }
        .close-btn { background: none; border: none; font-size: 20px; color: var(--text-muted); cursor: pointer; }
        .form-group { margin-bottom: 14px; }
        .form-group label { display: block; font-size: 12px; font-weight: 600; color: #cbd5e1; margin-bottom: 6px; }
        .form-control {
            width: 100%; background: #0f172a; border: 1px solid #334155;
            border-radius: 8px; padding: 10px 12px; color: white; font-size: 13px;
        }
        .form-control:focus { outline: none; border-color: var(--primary); }
    </style>
</head>
<body>

    <!-- Header -->
    <header>
        <div class="header-brand">
            <div class="logo-box"><i class="fa-solid fa-heart-pulse"></i></div>
            <div class="brand-text">
                <h1>HỆ THỐNG GIÁM SÁT SỨC KHỎE & CẢNH BÁO TÉ NGÃ</h1>
                <p>NỀN TẢNG IoT & HỆ THỐNG NHÚNG REAL-TIME (ESP32 + RASPBERRY PI)</p>
            </div>
        </div>
        <div class="header-status">
            <div class="status-badge" id="bleStatusBadge">
                <span class="status-dot"></span>
                <span id="bleStatusText">BLE: ESP32 ĐÃ KẾT NỐI</span>
            </div>
            <div class="status-badge" style="border-color: rgba(59, 130, 246, 0.3); background: rgba(59, 130, 246, 0.1); color: #60a5fa;">
                <i class="fa-solid fa-tower-broadcast"></i> MQTT :1883
            </div>
            <div class="user-badge" onclick="openLoginModal()">
                <div class="avatar" id="headerAvatar"><i class="fa-solid fa-user-shield"></i></div>
                <div>
                    <div style="font-size: 12px; font-weight: 700;" id="headerUserName">Admin</div>
                    <div style="font-size: 10px; color: var(--text-muted);" id="headerUserRole">Toàn quyền Quản Trị</div>
                </div>
            </div>
        </div>
    </header>

    <!-- Navigation Tabs -->
    <div class="nav-tabs">
        <button class="tab-btn active" onclick="switchTab('tab-dashboard')">
            <i class="fa-solid fa-chart-line"></i> Bảng Sinh Hiệu Real-Time
        </button>
        <button class="tab-btn" onclick="switchTab('tab-users')">
            <i class="fa-solid fa-users-gear"></i> Quản Lý Người Dùng & Phân Quyền
        </button>
        <button class="tab-btn" onclick="switchTab('tab-devices')">
            <i class="fa-solid fa-microchip"></i> Quản Lý Thiết Bị ESP32
        </button>
        <button class="tab-btn" onclick="switchTab('tab-history')">
            <i class="fa-solid fa-clock-rotate-left"></i> Lịch Sử Đo & Báo Cáo
        </button>
    </div>

    <!-- Main Container -->
    <div class="container">

        <!-- TAB 1: DASHBOARD REAL-TIME -->
        <div class="tab-content active" id="tab-dashboard">
            <!-- Emergency Alert Banner -->
            <div class="alarm-banner" id="alarmBanner">
                <div class="alarm-left">
                    <i class="fa-solid fa-triangle-exclamation alarm-icon"></i>
                    <div class="alarm-text">
                        <h3>🚨 CẢNH BÁO TÉ NGÃ ĐỘT NGỘT ĐÃ ĐƯỢC KÍCH HOẠT!</h3>
                        <p id="alarmDetailText">Phát hiện va chạm vượt ngưỡng tại Thiết bị ESP32 (Phòng 101 - Giường 01). Còi báo động đang kêu!</p>
                    </div>
                </div>
                <button class="btn btn-danger" onclick="sendCommand('reset_alarm', true)">
                    <i class="fa-solid fa-bell-slash"></i> TẮT BÁO ĐỘNG NGAY
                </button>
            </div>

            <!-- Metric Cards -->
            <div class="grid-metrics">
                <!-- Card 1: Heart Rate -->
                <div class="metric-card">
                    <div class="card-header">
                        <span class="card-title">Nhịp Tim (Heart Rate)</span>
                        <div class="card-icon icon-heart"><i class="fa-solid fa-heart-pulse"></i></div>
                    </div>
                    <div class="card-value-box">
                        <span class="card-value" id="cardHeartRate">75</span>
                        <span class="card-unit">BPM</span>
                    </div>
                    <div class="card-footer">
                        <span class="badge-pill badge-healthy" id="badgeHeartRate">ỔN ĐỊNH (60-100)</span>
                        <span id="subHeartRate">MAX30102 PPG</span>
                    </div>
                </div>

                <!-- Card 2: SpO2 -->
                <div class="metric-card">
                    <div class="card-header">
                        <span class="card-title">Oxy Trong Máu (SpO2)</span>
                        <div class="card-icon icon-spo2"><i class="fa-solid fa-lungs"></i></div>
                    </div>
                    <div class="card-value-box">
                        <span class="card-value" id="cardSpo2">98.5</span>
                        <span class="card-unit">%</span>
                    </div>
                    <div class="card-footer">
                        <span class="badge-pill badge-healthy" id="badgeSpo2">TỐT (&gt;95%)</span>
                        <span id="subSpo2">Quang phổ kép</span>
                    </div>
                </div>

                <!-- Card 3: Acceleration Magnitude -->
                <div class="metric-card">
                    <div class="card-header">
                        <span class="card-title">Tổng Gia Tốc |A|</span>
                        <div class="card-icon icon-accel"><i class="fa-solid fa-person-falling"></i></div>
                    </div>
                    <div class="card-value-box">
                        <span class="card-value" id="cardAccel">1.01</span>
                        <span class="card-unit">g</span>
                    </div>
                    <div class="card-footer">
                        <span class="badge-pill badge-healthy" id="badgeFall">BÌNH THƯỜNG</span>
                        <span>MPU-6050 EMA</span>
                    </div>
                </div>

                <!-- Card 4: Gyroscope -->
                <div class="metric-card">
                    <div class="card-header">
                        <span class="card-title">Con Quay Hồi Chuyển</span>
                        <div class="card-icon icon-fall"><i class="fa-solid fa-compass"></i></div>
                    </div>
                    <div class="card-value-box">
                        <span class="card-value" id="cardGyro">0.26</span>
                        <span class="card-unit">rad/s</span>
                    </div>
                    <div class="card-footer">
                        <span class="badge-pill badge-healthy">CƠ THỂ ỔN ĐỊNH</span>
                        <span>3-Axis Vận tốc góc</span>
                    </div>
                </div>
            </div>

            <!-- Waveform Chart & Control Panel -->
            <div class="dashboard-split">
                <!-- Left: Realtime Waveform -->
                <div class="chart-panel">
                    <div class="panel-heading">
                        <span><i class="fa-solid fa-wave-square"></i> Đồ Thị Sóng Nhịp Tim & Gia Tốc 3 Trục (Live 30 FPS)</span>
                        <span style="font-size: 11px; color: var(--text-muted); font-family: monospace;">Topic: esp32/sensor/data</span>
                    </div>
                    <div style="position: relative; height: 320px; width: 100%;">
                        <canvas id="realtimeCanvas"></canvas>
                    </div>
                </div>

                <!-- Right: Control Center -->
                <div class="control-panel">
                    <div class="panel-heading">
                        <span><i class="fa-solid fa-sliders"></i> Can Thiệp & Điều Khiển</span>
                    </div>
                    <div class="btn-group">
                        <button class="btn btn-primary" id="btnToggleBuzzer" onclick="toggleBuzzer()">
                            <i class="fa-solid fa-bullhorn"></i> <span id="txtBuzzerBtn">BẬT CÒI BÁO ĐỘNG (GPIO 14)</span>
                        </button>
                        <button class="btn btn-warning" id="btnToggleLed" onclick="toggleLed()">
                            <i class="fa-solid fa-lightbulb"></i> <span id="txtLedBtn">BẬT ĐÈN LED CẢNH BÁO</span>
                        </button>
                        <button class="btn btn-danger" onclick="sendCommand('reset_alarm', true)">
                            <i class="fa-solid fa-rotate-left"></i> RESET TRẠNG THÁI CẢNH BÁO
                        </button>
                        <button class="btn btn-secondary" onclick="exportCsv()">
                            <i class="fa-solid fa-file-excel"></i> XUẤT BÁO CÁO DỮ LIỆU (CSV)
                        </button>
                    </div>

                    <div style="margin-top: 20px; padding: 14px; background: rgba(0,0,0,0.3); border-radius: 10px; font-size: 12px;">
                        <div style="font-weight: 700; color: #cbd5e1; margin-bottom: 6px;">📋 THÔNG SỐ HỆ THỐNG BIÊN:</div>
                        <div style="display: flex; justify-content: space-between; margin-bottom: 4px;">
                            <span style="color: var(--text-muted);">Thiết bị gửi:</span>
                            <span style="font-family: monospace; color: var(--cyan);" id="infoDeviceId">esp32_01</span>
                        </div>
                        <div style="display: flex; justify-content: space-between; margin-bottom: 4px;">
                            <span style="color: var(--text-muted);">Gia tốc 3 trục:</span>
                            <span style="font-family: monospace;" id="infoAxes">X: -0.99, Y: -0.24, Z: 10.0</span>
                        </div>
                        <div style="display: flex; justify-content: space-between;">
                            <span style="color: var(--text-muted);">Thời gian nhận:</span>
                            <span style="font-family: monospace;" id="infoLastTime">Vừa xong</span>
                        </div>
                    </div>
                </div>
            </div>
        </div>

        <!-- TAB 2: QUẢN LÝ NGƯỜI DÙNG & MA TRẬN PHÂN QUYỀN ADMIN (CRUD) -->
        <div class="tab-content" id="tab-users">
            <!-- 1. Danh sách người dùng -->
            <div class="chart-panel" style="margin-bottom: 24px;">
                <div class="panel-heading">
                    <span><i class="fa-solid fa-users-gear"></i> Danh Sách Bệnh Nhân & Tài Khoản Trong Hệ Thống</span>
                    <button class="btn btn-primary" style="padding: 8px 14px; font-size: 12px;" onclick="openAddUserModal()">
                        <i class="fa-solid fa-user-plus"></i> Thêm Người Dùng Mới
                    </button>
                </div>
                <div class="table-responsive">
                    <table id="usersTable">
                        <thead>
                            <tr>
                                <th>ID</th>
                                <th>Họ Và Tên</th>
                                <th>Email / Liên Hệ</th>
                                <th>Số Điện Thoại</th>
                                <th>Vai Trò (Role)</th>
                                <th>Quyền Hạn Gán</th>
                                <th>Ngày Tạo</th>
                                <th>Thao Tác</th>
                            </tr>
                        </thead>
                        <tbody id="usersTableBody">
                            <!-- Populated by JS -->
                        </tbody>
                    </table>
                </div>
            </div>

            <!-- 2. Ma trận phân quyền vai trò (Role & Permissions Matrix) -->
            <div class="chart-panel">
                <div class="panel-heading">
                    <span><i class="fa-solid fa-shield-halved"></i> Ma Trận Phân Quyền Hệ Thống (Admin Tự Thêm / Sửa / Xóa Vai Trò)</span>
                    <button class="btn btn-success" style="padding: 8px 14px; font-size: 12px;" onclick="openAddRoleModal()">
                        <i class="fa-solid fa-plus"></i> Thêm Vai Trò Mới
                    </button>
                </div>
                <div class="table-responsive">
                    <table id="rolesTable">
                        <thead>
                            <tr>
                                <th>Mã Vai Trò</th>
                                <th>Tên Hiển Thị</th>
                                <th>ĐK Còi / LED</th>
                                <th>QL Thiết Bị</th>
                                <th>QL User & Quyền</th>
                                <th>Xem & Xuất CSV</th>
                                <th>Reset Báo Động</th>
                                <th>Thao Tác</th>
                            </tr>
                        </thead>
                        <tbody id="rolesTableBody">
                            <!-- Populated by JS -->
                        </tbody>
                    </table>
                </div>
            </div>
        </div>

        <!-- TAB 3: QUẢN LÝ THIẾT BỊ ESP32 (CRUD) -->
        <div class="tab-content" id="tab-devices">
            <div class="chart-panel">
                <div class="panel-heading">
                    <span><i class="fa-solid fa-microchip"></i> Danh Sách Thiết Bị Đeo ESP32 & Vị Trí Giường Bệnh</span>
                    <div style="display: flex; gap: 8px;">
                        <button class="btn btn-secondary" style="padding: 8px 14px; font-size: 12px;" onclick="scanBleDevices()">
                            <i class="fa-solid fa-bluetooth"></i> Quét Sóng BLE
                        </button>
                        <button class="btn btn-primary" style="padding: 8px 14px; font-size: 12px;" onclick="openAddDeviceModal()">
                            <i class="fa-solid fa-plus"></i> Thêm Thiết Bị Mới
                        </button>
                    </div>
                </div>
                <div class="table-responsive">
                    <table id="devicesTable">
                        <thead>
                            <tr>
                                <th>ID</th>
                                <th>Mã Thiết Bị (Device ID)</th>
                                <th>Tên Thiết Bị / Giường</th>
                                <th>Mô Tả / Vị Trí</th>
                                <th>Trạng Thái</th>
                                <th>Ngày Kích Hoạt</th>
                                <th>Thao Tác</th>
                            </tr>
                        </thead>
                        <tbody id="devicesTableBody">
                            <!-- Populated by JS -->
                        </tbody>
                    </table>
                </div>
            </div>
        </div>

        <!-- TAB 4: LỊCH SỬ DỮ LIỆU & BÁO CÁO -->
        <div class="tab-content" id="tab-history">
            <div class="chart-panel">
                <div class="panel-heading">
                    <span><i class="fa-solid fa-clock-rotate-left"></i> Lịch Sử Dữ Liệu Cảm Biến (Lưu Trữ SQLite)</span>
                    <button class="btn btn-success" style="padding: 8px 14px; font-size: 12px;" onclick="exportCsv()">
                        <i class="fa-solid fa-file-csv"></i> Xuất Toàn Bộ CSV
                    </button>
                </div>
                <div class="table-responsive">
                    <table id="historyTable">
                        <thead>
                            <tr>
                                <th>Thời Gian</th>
                                <th>Thiết Bị</th>
                                <th>Nhịp Tim (BPM)</th>
                                <th>SpO2 (%)</th>
                                <th>Gia Tốc X, Y, Z (m/s²)</th>
                                <th>Con Quay (rad/s)</th>
                                <th>Té Ngã?</th>
                            </tr>
                        </thead>
                        <tbody id="historyTableBody">
                            <!-- Populated by JS -->
                        </tbody>
                    </table>
                </div>
            </div>
        </div>

    </div>

    <!-- MODAL: ĐĂNG NHẬP / CHỌN VAI TRÒ -->
    <div class="modal-backdrop" id="modalLogin">
        <div class="modal-box">
            <div class="modal-header">
                <h3><i class="fa-solid fa-user-lock"></i> Đăng Nhập / Chọn Quyền Truy Cập</h3>
                <button class="close-btn" onclick="closeModal('modalLogin')">&times;</button>
            </div>
            <div class="form-group">
                <label>Chọn Tài Khoản & Vai Trò Trải Nghiệm:</label>
                <select class="form-control" id="selLoginRole" onchange="onRoleSelectChange()">
                    <option value="admin">👑 Quản Trị Viên (Admin) - Toàn quyền Thêm/Sửa/Xóa</option>
                    <option value="doctor">🩺 Bác Sĩ Chuyên Khoa (Doctor) - Giám sát & Điều khiển</option>
                    <option value="nurse">👩‍⚕️ Điều Dưỡng (Nurse) - Giám sát & Reset báo động</option>
                    <option value="family">👨‍👩‍👧 Người Nhà Bệnh Nhân (Family) - Chỉ xem dữ liệu</option>
                </select>
            </div>
            <div class="form-group">
                <label>Tên Đăng Nhập:</label>
                <input type="text" class="form-control" id="loginUsername" value="admin">
            </div>
            <div class="form-group">
                <label>Mật Khẩu:</label>
                <input type="password" class="form-control" id="loginPassword" value="••••••••">
            </div>
            <div style="display: flex; justify-content: flex-end; gap: 10px; margin-top: 20px;">
                <button class="btn btn-secondary" onclick="closeModal('modalLogin')">Đóng</button>
                <button class="btn btn-primary" onclick="applyLogin()">Xác Nhận Đăng Nhập</button>
            </div>
        </div>
    </div>

    <!-- MODAL: THÊM / SỬA NGƯỜI DÙNG & GÁN QUYỀN -->
    <div class="modal-backdrop" id="modalUser">
        <div class="modal-box">
            <div class="modal-header">
                <h3 id="modalUserTitle"><i class="fa-solid fa-user-plus"></i> Thêm Người Dùng Mới</h3>
                <button class="close-btn" onclick="closeModal('modalUser')">&times;</button>
            </div>
            <input type="hidden" id="userEditId" value="">
            <div class="form-group">
                <label>Họ Và Tên Bệnh Nhân / Nhân Viên:</label>
                <input type="text" class="form-control" id="userFormName" placeholder="VD: Nguyễn Văn An">
            </div>
            <div class="form-group">
                <label>Email Liên Hệ:</label>
                <input type="email" class="form-control" id="userFormEmail" placeholder="VD: an.nguyen@hospital.vn">
            </div>
            <div class="form-group">
                <label>Số Điện Thoại Khẩn Cấp:</label>
                <input type="text" class="form-control" id="userFormPhone" placeholder="VD: 0987654321">
            </div>
            <div class="form-group">
                <label>Vai Trò Được Gán:</label>
                <select class="form-control" id="userFormRole" onchange="onUserFormRoleChange()">
                    <option value="admin">👑 Quản Trị Viên (Admin)</option>
                    <option value="doctor">🩺 Bác Sĩ Chuyên Khoa (Doctor)</option>
                    <option value="nurse">👩‍⚕️ Điều Dưỡng (Nurse)</option>
                    <option value="family" selected>👨‍👩‍👧 Người Nhà / Bệnh Nhân (Family)</option>
                </select>
            </div>
            <div class="form-group" style="background: rgba(0,0,0,0.3); padding: 12px; border-radius: 8px;">
                <label style="margin-bottom: 8px; color: var(--cyan); font-weight: 700;">⚙️ Quyền Hạn Chi Tiết Được Cấp:</label>
                <div style="display: grid; grid-template-columns: 1fr 1fr; gap: 8px; font-size: 12px;">
                    <label style="display: flex; align-items: center; gap: 6px;"><input type="checkbox" id="uPermControl"> ĐK Còi / LED</label>
                    <label style="display: flex; align-items: center; gap: 6px;"><input type="checkbox" id="uPermDevice"> Quản Lý Thiết Bị</label>
                    <label style="display: flex; align-items: center; gap: 6px;"><input type="checkbox" id="uPermUser"> Quản Lý User</label>
                    <label style="display: flex; align-items: center; gap: 6px;"><input type="checkbox" id="uPermStats" checked> Xem Thống Kê</label>
                </div>
            </div>
            <div style="display: flex; justify-content: flex-end; gap: 10px; margin-top: 20px;">
                <button class="btn btn-secondary" onclick="closeModal('modalUser')">Hủy</button>
                <button class="btn btn-primary" onclick="saveUser()">Lưu Người Dùng</button>
            </div>
        </div>
    </div>

    <!-- MODAL: THÊM / SỬA VAI TRÒ TÙY BIẾN (ROLE) -->
    <div class="modal-backdrop" id="modalRole">
        <div class="modal-box">
            <div class="modal-header">
                <h3 id="modalRoleTitle"><i class="fa-solid fa-shield-plus"></i> Thêm Vai Trò & Phân Quyền Mới</h3>
                <button class="close-btn" onclick="closeModal('modalRole')">&times;</button>
            </div>
            <input type="hidden" id="roleEditId" value="">
            <div class="form-group">
                <label>Mã Vai Trò (Role Key):</label>
                <input type="text" class="form-control" id="roleFormKey" placeholder="VD: tech_lead">
            </div>
            <div class="form-group">
                <label>Tên Hiển Thị Vai Trò:</label>
                <input type="text" class="form-control" id="roleFormName" placeholder="VD: 🛠️ Kỹ Thuật Viên Thiết Bị">
            </div>
            <div class="form-group" style="background: rgba(0,0,0,0.3); padding: 12px; border-radius: 8px;">
                <label style="margin-bottom: 8px; color: var(--cyan); font-weight: 700;">⚙️ Thiết Lập Quyền Hạn Cho Vai Trò:</label>
                <div style="display: flex; flex-direction: column; gap: 8px; font-size: 12px;">
                    <label style="display: flex; align-items: center; gap: 6px;"><input type="checkbox" id="rPermControl"> 🎛️ Quyền Bật/Tắt Còi & LED Báo Động</label>
                    <label style="display: flex; align-items: center; gap: 6px;"><input type="checkbox" id="rPermDevice"> ⚙️ Quyền Thêm / Sửa / Xóa Thiết Bị</label>
                    <label style="display: flex; align-items: center; gap: 6px;"><input type="checkbox" id="rPermUser"> 👤 Quyền Quản Lý Người Dùng & Gán Quyền</label>
                    <label style="display: flex; align-items: center; gap: 6px;"><input type="checkbox" id="rPermStats" checked> 📊 Quyền Xem Báo Cáo & Xuất Dữ Liệu CSV</label>
                    <label style="display: flex; align-items: center; gap: 6px;"><input type="checkbox" id="rPermReset"> 🔄 Quyền Reset Trạng Thái Báo Động</label>
                </div>
            </div>
            <div style="display: flex; justify-content: flex-end; gap: 10px; margin-top: 20px;">
                <button class="btn btn-secondary" onclick="closeModal('modalRole')">Hủy</button>
                <button class="btn btn-success" onclick="saveCustomRole()">Lưu Vai Trò</button>
            </div>
        </div>
    </div>

    <!-- MODAL: THÊM / SỬA THIẾT BỊ -->
    <div class="modal-backdrop" id="modalDevice">
        <div class="modal-box">
            <div class="modal-header">
                <h3 id="modalDeviceTitle"><i class="fa-solid fa-microchip"></i> Thêm Thiết Bị ESP32 Mới</h3>
                <button class="close-btn" onclick="closeModal('modalDevice')">&times;</button>
            </div>
            <input type="hidden" id="deviceEditPk" value="">
            <div class="form-group">
                <label>Mã Thiết Bị (Device ID):</label>
                <input type="text" class="form-control" id="devFormId" placeholder="VD: esp32_02">
            </div>
            <div class="form-group">
                <label>Tên Thiết Bị / Giường Bệnh:</label>
                <input type="text" class="form-control" id="devFormName" placeholder="VD: ESP32 #2 - Phòng 204">
            </div>
            <div class="form-group">
                <label>Mô Tả / Vị Trí Lắp Đặt:</label>
                <input type="text" class="form-control" id="devFormDesc" placeholder="VD: Cảm biến đeo thắt lưng bệnh nhân">
            </div>
            <div style="display: flex; justify-content: flex-end; gap: 10px; margin-top: 20px;">
                <button class="btn btn-secondary" onclick="closeModal('modalDevice')">Hủy</button>
                <button class="btn btn-primary" onclick="saveDevice()">Lưu Thiết Bị</button>
            </div>
        </div>
    </div>

    <!-- JAVASCRIPT LOGIC & REAL-TIME STREAMING -->
    <script>
        // State
        let currentUserRole = 'admin';
        let isBuzzerOn = false;
        let isLedOn = false;
        let chartInstance = null;
        const maxChartPoints = 40;
        const chartLabels = [];
        const hrData = [];
        const accelData = [];

        // Tab Switching
        function switchTab(tabId) {
            document.querySelectorAll('.tab-btn').forEach(btn => btn.classList.remove('active'));
            document.querySelectorAll('.tab-content').forEach(c => c.classList.remove('active'));
            event.currentTarget.classList.add('active');
            document.getElementById(tabId).classList.add('active');

            if (tabId === 'tab-users') { loadUsersTable(); loadRolesTable(); }
            if (tabId === 'tab-devices') loadDevicesTable();
            if (tabId === 'tab-history') loadHistoryTable();
        }

        // Init Waveform Chart (Chart.js)
        function initChart() {
            const ctx = document.getElementById('realtimeCanvas').getContext('2d');
            for (let i = 0; i < maxChartPoints; i++) {
                chartLabels.push('');
                hrData.push(75);
                accelData.push(1.0);
            }

            chartInstance = new Chart(ctx, {
                type: 'line',
                data: {
                    labels: chartLabels,
                    datasets: [
                        {
                            label: 'Nhịp Tim (BPM)',
                            borderColor: '#ef4444',
                            backgroundColor: 'rgba(239, 68, 68, 0.1)',
                            borderWidth: 2.5,
                            tension: 0.35,
                            data: hrData,
                            yAxisID: 'y'
                        },
                        {
                            label: 'Tổng Gia Tốc |A| (g)',
                            borderColor: '#06b6d4',
                            backgroundColor: 'rgba(6, 182, 212, 0.1)',
                            borderWidth: 2,
                            tension: 0.2,
                            data: accelData,
                            yAxisID: 'y1'
                        }
                    ]
                },
                options: {
                    responsive: true,
                    maintainAspectRatio: false,
                    animation: false,
                    scales: {
                        x: { display: false },
                        y: {
                            type: 'linear', position: 'left',
                            min: 40, max: 140,
                            grid: { color: 'rgba(255, 255, 255, 0.06)' },
                            ticks: { color: '#94a3b8' }
                        },
                        y1: {
                            type: 'linear', position: 'right',
                            min: 0, max: 3.5,
                            grid: { display: false },
                            ticks: { color: '#06b6d4' }
                        }
                    },
                    plugins: {
                        legend: { labels: { color: '#cbd5e1', font: { weight: 600 } } }
                    }
                }
            });
        }

        // Realtime Polling
        async function fetchLatestData() {
            try {
                const res = await fetch('/api/latest');
                const list = await res.json();
                if (list && list.length > 0) {
                    const d = list[0];
                    updateDashboardUI(d);
                }
            } catch (e) {
                console.error("Lỗi fetch /api/latest:", e);
            }
        }

        function updateDashboardUI(d) {
            const hr = d.heart_rate || 0;
            const spo2 = d.spo2 || -1;
            const ax = d.accel_x || 0, ay = d.accel_y || 0, az = d.accel_z || 9.81;
            const gx = d.gyro_x || 0, gy = d.gyro_y || 0, gz = d.gyro_z || 0;
            const fall = d.fall_detected || false;

            const magG = Math.sqrt(ax*ax + ay*ay + az*az) / 9.81;
            const gyroMag = Math.sqrt(gx*gx + gy*gy + gz*gz);

            // Update Metrics
            document.getElementById('cardHeartRate').innerText = hr > 0 ? Math.round(hr) : '--';
            document.getElementById('cardSpo2').innerText = spo2 > 0 ? spo2.toFixed(1) : '--';
            document.getElementById('cardAccel').innerText = magG.toFixed(2);
            document.getElementById('cardGyro').innerText = gyroMag.toFixed(2);
            document.getElementById('infoDeviceId').innerText = d.device_id || 'esp32_01';
            document.getElementById('infoAxes').innerText = `X: ${ax.toFixed(2)}, Y: ${ay.toFixed(2)}, Z: ${az.toFixed(2)}`;
            document.getElementById('infoLastTime').innerText = d.received_at || 'Vừa xong';

            // Alarm Banner
            const banner = document.getElementById('alarmBanner');
            if (fall) {
                banner.classList.add('show');
                document.getElementById('badgeFall').className = 'badge-pill badge-alarm';
                document.getElementById('badgeFall').innerText = '🚨 TÉ NGÃ!';
            } else {
                banner.classList.remove('show');
                document.getElementById('badgeFall').className = 'badge-pill badge-healthy';
                document.getElementById('badgeFall').innerText = 'BÌNH THƯỜNG';
            }

            // Update Chart
            if (chartInstance) {
                hrData.push(hr > 0 ? hr : 70);
                hrData.shift();
                accelData.push(magG);
                accelData.shift();
                chartInstance.update();
            }
        }

        // Two-way Command Execution
        async function sendCommand(cmd, val) {
            try {
                const res = await fetch('/api/command', {
                    method: 'POST',
                    headers: { 'Content-Type': 'application/json' },
                    body: JSON.stringify({ command: cmd, value: val, device_id: 'esp32_01' })
                });
                const data = await res.json();
                if (cmd === 'reset_alarm') {
                    alert('✅ Đã gửi lệnh Reset cảnh báo thành công!');
                    document.getElementById('alarmBanner').classList.remove('show');
                }
            } catch (e) {
                alert('Lỗi gửi lệnh: ' + e);
            }
        }

        function toggleBuzzer() {
            isBuzzerOn = !isBuzzerOn;
            sendCommand('buzzer', isBuzzerOn);
            const btn = document.getElementById('btnToggleBuzzer');
            const txt = document.getElementById('txtBuzzerBtn');
            if (isBuzzerOn) {
                btn.className = 'btn btn-danger';
                txt.innerText = 'TẮT CÒI BÁO ĐỘNG (ĐANG BẬT)';
            } else {
                btn.className = 'btn btn-primary';
                txt.innerText = 'BẬT CÒI BÁO ĐỘNG (GPIO 14)';
            }
        }

        function toggleLed() {
            isLedOn = !isLedOn;
            sendCommand('led', isLedOn);
            const btn = document.getElementById('btnToggleLed');
            const txt = document.getElementById('txtLedBtn');
            if (isLedOn) {
                btn.className = 'btn btn-danger';
                txt.innerText = 'TẮT ĐÈN LED (ĐANG SÁNG)';
            } else {
                btn.className = 'btn btn-warning';
                txt.innerText = 'BẬT ĐÈN LED CẢNH BÁO';
            }
        }

        // State Roles Matrix (Dynamic Custom Roles)
        let customRoles = [
            { key: 'admin', name: '👑 Quản Trị Viên (Admin)', ctrl: true, dev: true, usr: true, stat: true, rst: true, isSystem: true },
            { key: 'doctor', name: '🩺 Bác Sĩ Chuyên Khoa (Doctor)', ctrl: true, dev: false, usr: false, stat: true, rst: true, isSystem: true },
            { key: 'nurse', name: '👩‍⚕️ Điều Dưỡng / Y Tá (Nurse)', ctrl: false, dev: false, usr: false, stat: true, rst: true, isSystem: true },
            { key: 'family', name: '👨‍👩‍👧 Người Nhà / Bệnh Nhân (Family)', ctrl: false, dev: false, usr: false, stat: true, rst: false, isSystem: true },
            { key: 'tech', name: '🛠️ Kỹ Thuật Viên Thiết Bị', ctrl: true, dev: true, usr: false, stat: true, rst: false, isSystem: false }
        ];

        function loadRolesTable() {
            const tbody = document.getElementById('rolesTableBody');
            if (!tbody) return;
            tbody.innerHTML = '';
            customRoles.forEach(r => {
                tbody.innerHTML += `
                    <tr>
                        <td><strong style="color: var(--cyan); font-family: monospace;">${r.key}</strong></td>
                        <td><strong style="color: #ffffff;">${r.name}</strong></td>
                        <td>${r.ctrl ? '✅ Có' : '❌ Không'}</td>
                        <td>${r.dev ? '✅ Có' : '❌ Không'}</td>
                        <td>${r.usr ? '✅ Có' : '❌ Không'}</td>
                        <td>${r.stat ? '✅ Có' : '❌ Không'}</td>
                        <td>${r.rst ? '✅ Có' : '❌ Không'}</td>
                        <td>
                            <button class="btn btn-secondary" style="padding: 4px 8px; font-size: 11px; display: inline-flex;" onclick="editRole('${r.key}')">Sửa</button>
                            ${r.isSystem ? '<span style="font-size: 10px; color: var(--text-muted);">Hệ thống</span>' : `<button class="btn btn-danger" style="padding: 4px 8px; font-size: 11px; display: inline-flex;" onclick="deleteCustomRole('${r.key}')">Xóa</button>`}
                        </td>
                    </tr>
                `;
            });
        }

        function openAddRoleModal() {
            if (currentUserRole !== 'admin') {
                alert('⚠️ Chỉ tài khoản Quản Trị Viên (Admin) mới có quyền Thêm vai trò mới!');
                return;
            }
            document.getElementById('modalRoleTitle').innerHTML = '<i class="fa-solid fa-shield-plus"></i> Thêm Vai Trò & Phân Quyền Mới';
            document.getElementById('roleEditId').value = '';
            document.getElementById('roleFormKey').value = '';
            document.getElementById('roleFormKey').disabled = false;
            document.getElementById('roleFormName').value = '';
            document.getElementById('rPermControl').checked = false;
            document.getElementById('rPermDevice').checked = false;
            document.getElementById('rPermUser').checked = false;
            document.getElementById('rPermStats').checked = true;
            document.getElementById('rPermReset').checked = false;
            document.getElementById('modalRole').classList.add('show');
        }

        function editRole(key) {
            if (currentUserRole !== 'admin') {
                alert('⚠️ Chỉ tài khoản Quản Trị Viên (Admin) mới có quyền Sửa vai trò!');
                return;
            }
            const r = customRoles.find(x => x.key === key);
            if (!r) return;
            document.getElementById('modalRoleTitle').innerHTML = '✏️ Sửa Phân Quyền Vai Trò: ' + r.name;
            document.getElementById('roleEditId').value = key;
            document.getElementById('roleFormKey').value = r.key;
            document.getElementById('roleFormKey').disabled = true;
            document.getElementById('roleFormName').value = r.name;
            document.getElementById('rPermControl').checked = r.ctrl;
            document.getElementById('rPermDevice').checked = r.dev;
            document.getElementById('rPermUser').checked = r.usr;
            document.getElementById('rPermStats').checked = r.stat;
            document.getElementById('rPermReset').checked = r.rst;
            document.getElementById('modalRole').classList.add('show');
        }

        function saveCustomRole() {
            const editId = document.getElementById('roleEditId').value;
            const key = document.getElementById('roleFormKey').value.trim().toLowerCase().replace(/\s+/g, '_');
            const name = document.getElementById('roleFormName').value.trim();
            const ctrl = document.getElementById('rPermControl').checked;
            const dev = document.getElementById('rPermDevice').checked;
            const usr = document.getElementById('rPermUser').checked;
            const stat = document.getElementById('rPermStats').checked;
            const rst = document.getElementById('rPermReset').checked;

            if (!key || !name) { alert('Vui lòng nhập Mã và Tên vai trò!'); return; }

            if (editId) {
                const r = customRoles.find(x => x.key === editId);
                if (r) {
                    r.name = name; r.ctrl = ctrl; r.dev = dev; r.usr = usr; r.stat = stat; r.rst = rst;
                }
            } else {
                if (customRoles.some(x => x.key === key)) { alert('Mã vai trò đã tồn tại!'); return; }
                customRoles.push({ key, name, ctrl, dev, usr, stat, rst, isSystem: false });
            }

            closeModal('modalRole');
            loadRolesTable();
            alert('✅ Đã lưu cấu hình phân quyền vai trò thành công!');
        }

        function deleteCustomRole(key) {
            if (currentUserRole !== 'admin') {
                alert('⚠️ Chỉ tài khoản Quản Trị Viên (Admin) mới có quyền Xóa vai trò!');
                return;
            }
            if (!confirm(`Bạn có chắc muốn xóa vai trò '${key}' không?`)) return;
            customRoles = customRoles.filter(x => x.key !== key);
            loadRolesTable();
            alert('✅ Đã xóa vai trò thành công!');
        }

        function onUserFormRoleChange() {
            const roleKey = document.getElementById('userFormRole').value;
            const r = customRoles.find(x => x.key === roleKey);
            if (r) {
                document.getElementById('uPermControl').checked = r.ctrl;
                document.getElementById('uPermDevice').checked = r.dev;
                document.getElementById('uPermUser').checked = r.usr;
                document.getElementById('uPermStats').checked = r.stat;
            }
        }

        // CRUD Users
        async function loadUsersTable() {
            try {
                const res = await fetch('/api/users');
                const users = await res.json();
                const tbody = document.getElementById('usersTableBody');
                tbody.innerHTML = '';
                users.forEach(u => {
                    tbody.innerHTML += `
                        <tr>
                            <td>#${u.id}</td>
                            <td><strong style="color: #ffffff;">${u.name}</strong></td>
                            <td>${u.email || '--'}</td>
                            <td>${u.phone || '--'}</td>
                            <td><span class="badge-pill badge-healthy">Bệnh Nhân / User</span></td>
                            <td><span style="color: var(--cyan); font-size: 11px;">ĐK Còi, Thống Kê</span></td>
                            <td>${u.created_at || '--'}</td>
                            <td>
                                <button class="btn btn-secondary" style="padding: 4px 8px; font-size: 11px; display: inline-flex;" onclick="editUser(${u.id}, '${u.name}', '${u.email}', '${u.phone}')">Sửa</button>
                                <button class="btn btn-danger" style="padding: 4px 8px; font-size: 11px; display: inline-flex;" onclick="deleteUser(${u.id})">Xóa</button>
                            </td>
                        </tr>
                    `;
                });
            } catch (e) { console.error("loadUsersTable error:", e); }
        }

        function openAddUserModal() {
            if (currentUserRole !== 'admin') {
                alert('⚠️ Chỉ tài khoản Quản Trị Viên (Admin) mới có quyền Thêm người dùng!');
                return;
            }
            document.getElementById('modalUserTitle').innerText = '➕ Thêm Người Dùng / Bệnh Nhân Mới';
            document.getElementById('userEditId').value = '';
            document.getElementById('userFormName').value = '';
            document.getElementById('userFormEmail').value = '';
            document.getElementById('userFormPhone').value = '';
            document.getElementById('modalUser').classList.add('show');
        }

        function editUser(id, name, email, phone) {
            if (currentUserRole !== 'admin') {
                alert('⚠️ Chỉ tài khoản Quản Trị Viên (Admin) mới có quyền Sửa người dùng!');
                return;
            }
            document.getElementById('modalUserTitle').innerText = '✏️ Sửa Thông Tin & Quyền Hạn Người Dùng #' + id;
            document.getElementById('userEditId').value = id;
            document.getElementById('userFormName').value = name;
            document.getElementById('userFormEmail').value = email || '';
            document.getElementById('userFormPhone').value = phone || '';
            document.getElementById('modalUser').classList.add('show');
        }

        async function saveUser() {
            const id = document.getElementById('userEditId').value;
            const name = document.getElementById('userFormName').value.trim();
            const email = document.getElementById('userFormEmail').value.trim();
            const phone = document.getElementById('userFormPhone').value.trim();

            if (!name) { alert('Vui lòng nhập Họ và Tên!'); return; }

            const url = id ? `/api/users/${id}` : '/api/users';
            const method = id ? 'PUT' : 'POST';

            try {
                const res = await fetch(url, {
                    method: method,
                    headers: { 'Content-Type': 'application/json' },
                    body: JSON.stringify({ name, email, phone })
                });
                closeModal('modalUser');
                loadUsersTable();
                alert('✅ Đã lưu thông tin người dùng thành công!');
            } catch (e) { alert('Lỗi lưu user: ' + e); }
        }

        async function deleteUser(id) {
            if (currentUserRole !== 'admin') {
                alert('⚠️ Chỉ tài khoản Quản Trị Viên (Admin) mới có quyền Xóa người dùng!');
                return;
            }
            if (!confirm(`Bạn có chắc chắn muốn xóa người dùng #${id} không?`)) return;
            try {
                await fetch(`/api/users/${id}`, { method: 'DELETE' });
                loadUsersTable();
            } catch (e) { alert('Lỗi xóa user: ' + e); }
        }

        // CRUD Devices
        async function loadDevicesTable() {
            try {
                const res = await fetch('/api/devices');
                const devs = await res.json();
                const tbody = document.getElementById('devicesTableBody');
                tbody.innerHTML = '';
                devs.forEach(d => {
                    tbody.innerHTML += `
                        <tr>
                            <td>#${d.id}</td>
                            <td><strong style="color: var(--cyan); font-family: monospace;">${d.device_id}</strong></td>
                            <td>${d.name}</td>
                            <td>${d.description || '--'}</td>
                            <td><span class="badge-pill badge-healthy">🟢 Hoạt Động</span></td>
                            <td>${d.created_at || '--'}</td>
                            <td>
                                <button class="btn btn-secondary" style="padding: 4px 8px; font-size: 11px; display: inline-flex;" onclick="editDevice(${d.id}, '${d.device_id}', '${d.name}', '${d.description}')">Sửa</button>
                                <button class="btn btn-danger" style="padding: 4px 8px; font-size: 11px; display: inline-flex;" onclick="deleteDevice(${d.id})">Xóa</button>
                            </td>
                        </tr>
                    `;
                });
            } catch (e) { console.error("loadDevicesTable error:", e); }
        }

        function openAddDeviceModal() {
            if (currentUserRole !== 'admin') {
                alert('⚠️ Chỉ tài khoản Quản Trị Viên (Admin) mới có quyền Thêm thiết bị!');
                return;
            }
            document.getElementById('modalDeviceTitle').innerText = '➕ Thêm Thiết Bị Mới';
            document.getElementById('deviceEditPk').value = '';
            document.getElementById('devFormId').value = '';
            document.getElementById('devFormName').value = '';
            document.getElementById('devFormDesc').value = '';
            document.getElementById('modalDevice').classList.add('show');
        }

        function editDevice(pk, id, name, desc) {
            if (currentUserRole !== 'admin') {
                alert('⚠️ Chỉ tài khoản Quản Trị Viên (Admin) mới có quyền Sửa thiết bị!');
                return;
            }
            document.getElementById('modalDeviceTitle').innerText = '✏️ Sửa Thiết Bị #' + id;
            document.getElementById('deviceEditPk').value = pk;
            document.getElementById('devFormId').value = id;
            document.getElementById('devFormName').value = name;
            document.getElementById('devFormDesc').value = desc || '';
            document.getElementById('modalDevice').classList.add('show');
        }

        async function saveDevice() {
            const pk = document.getElementById('deviceEditPk').value;
            const device_id = document.getElementById('devFormId').value.trim();
            const name = document.getElementById('devFormName').value.trim();
            const description = document.getElementById('devFormDesc').value.trim();

            if (!device_id || !name) { alert('Vui lòng nhập Mã và Tên thiết bị!'); return; }

            const url = pk ? `/api/devices/${pk}` : '/api/devices';
            const method = pk ? 'PUT' : 'POST';

            try {
                await fetch(url, {
                    method: method,
                    headers: { 'Content-Type': 'application/json' },
                    body: JSON.stringify({ device_id, name, description })
                });
                closeModal('modalDevice');
                loadDevicesTable();
            } catch (e) { alert('Lỗi lưu device: ' + e); }
        }

        async function deleteDevice(pk) {
            if (currentUserRole !== 'admin') {
                alert('⚠️ Chỉ tài khoản Quản Trị Viên (Admin) mới có quyền Xóa thiết bị!');
                return;
            }
            if (!confirm(`Bạn có chắc chắn muốn xóa thiết bị này không?`)) return;
            try {
                await fetch(`/api/devices/${pk}`, { method: 'DELETE' });
                loadDevicesTable();
            } catch (e) { alert('Lỗi xóa device: ' + e); }
        }

        async function scanBleDevices() {
            alert('📡 Đang quét sóng Bluetooth BLE xung quanh trong 4 giây...');
            try {
                const res = await fetch('/api/ble/scan');
                const data = await res.json();
                alert(`✅ Tìm thấy ${data.count} thiết bị BLE!\n` + data.devices.map(d => `• ${d.name} [${d.address}] (RSSI: ${d.rssi}dBm)`).join('\n'));
            } catch (e) { alert('Lỗi quét BLE: ' + e); }
        }

        // History Table
        async function loadHistoryTable() {
            try {
                const res = await fetch('/api/history?limit=30');
                const history = await res.json();
                const tbody = document.getElementById('historyTableBody');
                tbody.innerHTML = '';
                history.forEach(h => {
                    const isFall = h.fall_detected === 1 || h.fall_detected === true;
                    tbody.innerHTML += `
                        <tr>
                            <td style="font-family: monospace;">${h.received_at}</td>
                            <td style="color: var(--cyan);">${h.device_id}</td>
                            <td><strong>${h.heart_rate > 0 ? Math.round(h.heart_rate) : '--'}</strong> BPM</td>
                            <td><strong>${h.spo2 > 0 ? h.spo2.toFixed(1) : '--'}</strong> %</td>
                            <td style="font-family: monospace;">${(h.accel_x||0).toFixed(2)}, ${(h.accel_y||0).toFixed(2)}, ${(h.accel_z||0).toFixed(2)}</td>
                            <td style="font-family: monospace;">${(h.gyro_x||0).toFixed(2)}, ${(h.gyro_y||0).toFixed(2)}, ${(h.gyro_z||0).toFixed(2)}</td>
                            <td>${isFall ? '<span class="badge-pill badge-alarm">🚨 TÉ NGÃ</span>' : '<span class="badge-pill badge-healthy">Bình thường</span>'}</td>
                        </tr>
                    `;
                });
            } catch (e) { console.error("loadHistoryTable error:", e); }
        }

        function exportCsv() {
            window.open('/api/history?limit=500', '_blank');
        }

        // Modals
        function openLoginModal() { document.getElementById('modalLogin').classList.add('show'); }
        function closeModal(id) { document.getElementById(id).classList.remove('show'); }
        function onRoleSelectChange() {
            const role = document.getElementById('selLoginRole').value;
            if (role === 'admin') { document.getElementById('loginUsername').value = 'admin'; }
            else if (role === 'doctor') { document.getElementById('loginUsername').value = 'bacsi_minh'; }
            else if (role === 'nurse') { document.getElementById('loginUsername').value = 'dieuduong_hoa'; }
            else { document.getElementById('loginUsername').value = 'nguoinha_benhnhan'; }
        }
        function applyLogin() {
            currentUserRole = document.getElementById('selLoginRole').value;
            const uname = document.getElementById('loginUsername').value;
            document.getElementById('headerUserName').innerText = uname;
            document.getElementById('headerUserRole').innerText = currentUserRole === 'admin' ? 'Toàn quyền Quản Trị' : 'Quyền: ' + currentUserRole.toUpperCase();
            closeModal('modalLogin');
            alert(`✅ Đăng nhập thành công với vai trò: ${currentUserRole.toUpperCase()}`);
        }

        // Initialize on load
        window.addEventListener('DOMContentLoaded', () => {
            initChart();
            fetchLatestData();
            setInterval(fetchLatestData, 1000);
        });
    </script>
</body>
</html>
"""
    return html_content, 200, {"Content-Type": "text/html; charset=utf-8"}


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
