#!/usr/bin/env python3
import time
import random
import urllib.request
import json
import sys

SERVER_URL = sys.argv[1] if len(sys.argv) > 1 else "http://192.168.137.66:5000/api/data"
API_KEY = "ESP32_SECRET_KEY_2024"

print(f"==================================================")
print(f" 🚀 ĐANG GIẢ LẬP ESP32 GỬI DỮ LIỆU TỚI: {SERVER_URL}")
print(f" Nhấn Ctrl+C để dừng")
print(f"==================================================")

while True:
    try:
        hr = round(random.uniform(70.0, 95.0), 1)
        spo2 = round(random.uniform(96.0, 99.5), 1)
        ax = round(random.uniform(-0.2, 0.2), 2)
        ay = round(random.uniform(-0.2, 0.2), 2)
        az = round(random.uniform(9.7, 9.9), 2)
        gx = round(random.uniform(-0.05, 0.05), 2)
        gy = round(random.uniform(-0.05, 0.05), 2)
        gz = round(random.uniform(-0.05, 0.05), 2)

        payload = {
            "device_id": "esp32_01",
            "accel_x": ax,
            "accel_y": ay,
            "accel_z": az,
            "gyro_x": gx,
            "gyro_y": gy,
            "gyro_z": gz,
            "heart_rate": hr,
            "spo2": spo2,
            "fall_detected": False
        }

        req = urllib.request.Request(
            SERVER_URL,
            data=json.dumps(payload).encode('utf-8'),
            headers={
                "Content-Type": "application/json",
                "X-API-KEY": API_KEY
            }
        )

        with urllib.request.urlopen(req) as resp:
            res_text = resp.read().decode('utf-8')
            print(f"[POST] Nhịp tim: {hr} BPM | SpO2: {spo2}% | Gia tốc Z: {az}g -> Res: {res_text.strip()}")

    except Exception as e:
        print(f"❌ Lỗi gửi dữ liệu: {e}")

    time.sleep(2)
