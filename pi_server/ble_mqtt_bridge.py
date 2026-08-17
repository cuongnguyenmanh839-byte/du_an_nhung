#!/usr/bin/env python3
"""
BLE-to-MQTT Bridge — Raspberry Pi
===================================
Chạy trên Raspberry Pi, đóng vai trò BLE Central (GATT Client):
  - Scan và kết nối ESP32 qua BLE
  - Nhận dữ liệu cảm biến từ ESP32 qua BLE Notify → publish lên MQTT broker
  - Subscribe MQTT topic lệnh điều khiển → forward xuống ESP32 qua BLE Write

Cách chạy:
    pip install bleak paho-mqtt
    python ble_mqtt_bridge.py

UUID phải khớp với esp32_client.ino:
    SERVICE_UUID     : 4fafc201-1fb5-459e-8fcc-c5c9c331914b
    CHAR_SENSOR_UUID : beb5483e-36e1-4688-b7f5-ea07361b26a8  (Notify)
    CHAR_COMMAND_UUID: cba1d466-344c-4be3-ab3f-189f80dd7518  (Write)
    CHAR_STATUS_UUID : d45d7e89-1234-5678-abcd-ef1234567890  (Read+Notify)
"""

import asyncio
import json
import logging
import signal
import sys
import threading
import time

import paho.mqtt.client as mqtt
from bleak import BleakClient, BleakScanner
from bleak.exc import BleakError

# ======================== CẤU HÌNH ========================
# BLE — ESP32
BLE_DEVICE_NAME    = "ESP32_HealthMonitor"   # Tên BLE device (trong esp32_client.ino)
SERVICE_UUID       = "4fafc201-1fb5-459e-8fcc-c5c9c331914b"
CHAR_SENSOR_UUID   = "beb5483e-36e1-4688-b7f5-ea07361b26a8"  # Notify
CHAR_COMMAND_UUID  = "cba1d466-344c-4be3-ab3f-189f80dd7518"  # Write
CHAR_STATUS_UUID   = "d45d7e89-1234-5678-abcd-ef1234567890"  # Read+Notify

BLE_SCAN_TIMEOUT   = 10.0   # Giây tìm kiếm BLE
BLE_RECONNECT_DELAY = 5.0   # Giây chờ trước khi reconnect

# MQTT — Mosquitto trên Pi
MQTT_BROKER        = "localhost"
MQTT_PORT          = 1883
MQTT_CLIENT_ID     = "ble_mqtt_bridge"
# Topics — phải khớp với Qt App và Flask server
MQTT_TOPIC_DATA    = "esp32/sensor/data"      # Publish lên (Qt subscribe)
MQTT_TOPIC_STATUS  = "esp32/status"           # Publish trạng thái ESP32
MQTT_TOPIC_CMD     = "esp32/command/control"  # Subscribe (nhận lệnh từ Qt)

MQTT_RECONNECT_DELAY = 3.0  # Giây chờ trước khi reconnect MQTT
# ===========================================================

logging.basicConfig(
    level=logging.INFO,
    format="[%(asctime)s] [%(levelname)s] %(message)s",
    datefmt="%H:%M:%S"
)
log = logging.getLogger("ble_bridge")

from typing import Optional

# ── Trạng thái toàn cục ──────────────────────────────────────────────────────
ble_client: Optional[BleakClient] = None
mqtt_client: Optional[mqtt.Client] = None
running = True          # Flag dừng bridge khi nhận Ctrl+C
ble_connected = False   # Trạng thái kết nối BLE hiện tại

# asyncio event loop chạy trên thread riêng
_loop: Optional[asyncio.AbstractEventLoop] = None


# =============================================================================
# MQTT Callbacks
# =============================================================================

def on_mqtt_connect(client, userdata, flags, rc):
    if rc == 0:
        log.info("[MQTT] ✅ Kết nối Mosquitto thành công.")
        # Subscribe topic lệnh điều khiển từ Qt App
        client.subscribe(MQTT_TOPIC_CMD)
        log.info(f"[MQTT] Subscribe topic: '{MQTT_TOPIC_CMD}'")
    else:
        log.error(f"[MQTT] ❌ Kết nối thất bại, rc={rc}")


def on_mqtt_disconnect(client, userdata, rc):
    if rc != 0:
        log.warning(f"[MQTT] Mất kết nối (rc={rc}), tự động reconnect...")


def on_mqtt_message(client, userdata, msg):
    """
    Nhận lệnh điều khiển từ Qt App qua MQTT → forward xuống ESP32 qua BLE Write.
    Payload JSON: {"command": "buzzer", "value": true}
    """
    try:
        payload_str = msg.payload.decode("utf-8")
        log.info(f"[MQTT] ← Nhận lệnh từ Qt: topic='{msg.topic}', data={payload_str}")

        if not ble_connected or ble_client is None:
            log.warning("[MQTT] ESP32 chưa kết nối BLE, bỏ qua lệnh.")
            return

        # Parse JSON để validate trước khi gửi xuống BLE
        cmd_data = json.loads(payload_str)
        if "command" not in cmd_data:
            log.warning(f"[MQTT] JSON lệnh thiếu field 'command': {payload_str}")
            return

        # Gửi lệnh xuống ESP32 qua BLE Write (chạy trong asyncio loop)
        if _loop and _loop.is_running():
            asyncio.run_coroutine_threadsafe(
                _ble_write_command(payload_str),
                _loop
            )
    except json.JSONDecodeError as e:
        log.error(f"[MQTT] JSON parse error: {e}")
    except Exception as e:
        log.error(f"[MQTT] Lỗi xử lý lệnh: {e}")


def mqtt_publish_sensor(payload_str: str):
    """Publish dữ liệu cảm biến từ BLE lên MQTT broker."""
    if mqtt_client and mqtt_client.is_connected():
        result = mqtt_client.publish(MQTT_TOPIC_DATA, payload_str, qos=0)
        if result.rc == mqtt.MQTT_ERR_SUCCESS:
            log.info(f"[MQTT] → Publish sensor data: {payload_str[:80]}...")
        else:
            log.warning(f"[MQTT] Publish thất bại, rc={result.rc}")
    else:
        log.warning("[MQTT] Chưa kết nối broker, bỏ qua publish.")


def mqtt_publish_status(status: str, device_id: str = "esp32_01"):
    """Publish trạng thái ESP32 lên MQTT broker."""
    if mqtt_client and mqtt_client.is_connected():
        payload = json.dumps({"status": status, "device_id": device_id})
        mqtt_client.publish(MQTT_TOPIC_STATUS, payload, qos=0, retain=True)
        log.info(f"[MQTT] → Publish status: {payload}")


def setup_mqtt() -> mqtt.Client:
    """Khởi tạo và kết nối MQTT client."""
    client = mqtt.Client(client_id=MQTT_CLIENT_ID, protocol=mqtt.MQTTv311)
    client.on_connect    = on_mqtt_connect
    client.on_disconnect = on_mqtt_disconnect
    client.on_message    = on_mqtt_message

    # Will message: tự động publish khi bridge bị ngắt đột ngột
    will_payload = json.dumps({"status": "bridge_offline", "device_id": "esp32_01"})
    client.will_set(MQTT_TOPIC_STATUS, will_payload, qos=0, retain=True)

    while running:
        try:
            client.connect(MQTT_BROKER, MQTT_PORT, keepalive=60)
            client.loop_start()  # Thread riêng xử lý MQTT I/O
            log.info(f"[MQTT] Đang kết nối {MQTT_BROKER}:{MQTT_PORT}...")
            time.sleep(1.5)  # Chờ on_connect callback
            return client
        except Exception as e:
            log.error(f"[MQTT] Không kết nối được broker: {e}. Thử lại sau {MQTT_RECONNECT_DELAY}s...")
            time.sleep(MQTT_RECONNECT_DELAY)

    return client


# =============================================================================
# BLE Callbacks
# =============================================================================

def on_sensor_notify(sender, data: bytearray):
    """
    Callback nhận dữ liệu từ SENSOR_DATA characteristic (BLE Notify).
    Nhận JSON bytes từ ESP32 → decode → publish lên MQTT.
    """
    try:
        payload_str = data.decode("utf-8")
        log.info(f"[BLE] ← Notify sensor ({len(data)} bytes): {payload_str[:100]}")

        # Validate JSON
        json.loads(payload_str)
        # Forward lên MQTT để Qt App nhận
        mqtt_publish_sensor(payload_str)

    except (UnicodeDecodeError, json.JSONDecodeError) as e:
        log.warning(f"[BLE] Dữ liệu cảm biến không hợp lệ: {e}")
    except Exception as e:
        log.error(f"[BLE] Lỗi xử lý notify: {e}")


def on_status_notify(sender, data: bytearray):
    """
    Callback nhận trạng thái từ STATUS characteristic (BLE Notify).
    """
    try:
        status_str = data.decode("utf-8")
        log.info(f"[BLE] ← Status notify: {status_str}")
        # Forward trạng thái ESP32 lên MQTT
        if mqtt_client and mqtt_client.is_connected():
            mqtt_client.publish(MQTT_TOPIC_STATUS, status_str, qos=0, retain=True)
    except Exception as e:
        log.error(f"[BLE] Lỗi xử lý status notify: {e}")


async def _ble_write_command(payload_str: str):
    """Ghi lệnh điều khiển xuống ESP32 qua BLE COMMAND characteristic."""
    global ble_client
    if ble_client is None or not ble_client.is_connected:
        log.warning("[BLE] Không thể write: ESP32 chưa kết nối.")
        return
    try:
        data = payload_str.encode("utf-8")
        await ble_client.write_gatt_char(CHAR_COMMAND_UUID, data, response=False)
        log.info(f"[BLE] → Write command: {payload_str}")
    except Exception as e:
        log.error(f"[BLE] Write lệnh thất bại: {e}")


# =============================================================================
# BLE Scan & Connect
# =============================================================================

async def scan_for_esp32() -> Optional[str]:
    """Scan BLE và trả về địa chỉ MAC của ESP32 nếu tìm thấy."""
    log.info(f"[BLE] Đang scan BLE, tìm '{BLE_DEVICE_NAME}' (timeout={BLE_SCAN_TIMEOUT}s)...")
    try:
        devices = await BleakScanner.discover(timeout=BLE_SCAN_TIMEOUT)
        for device in devices:
            log.debug(f"[BLE]   Tìm thấy: {device.name} [{device.address}]")
            if device.name and BLE_DEVICE_NAME in device.name:
                log.info(f"[BLE] ✅ Tìm thấy ESP32: {device.name} [{device.address}]")
                return device.address
        log.warning(f"[BLE] Không tìm thấy '{BLE_DEVICE_NAME}'. Thử lại...")
        return None
    except BleakError as e:
        log.error(f"[BLE] Lỗi scan: {e}")
        return None


async def connect_and_run(address: str):
    """
    Kết nối BLE tới ESP32, subscribe Notify, giữ kết nối đến khi mất.
    Trả về khi mất kết nối hoặc running=False.
    """
    global ble_client, ble_connected

    log.info(f"[BLE] Đang kết nối {address}...")
    async with BleakClient(address, timeout=15.0) as client:
        ble_client    = client
        ble_connected = True
        log.info(f"[BLE] ✅ Kết nối BLE thành công! MTU={client.mtu_size}")

        # Publish trạng thái online lên MQTT
        mqtt_publish_status("online")

        # Subscribe Notify cho SENSOR_DATA
        await client.start_notify(CHAR_SENSOR_UUID, on_sensor_notify)
        log.info(f"[BLE] Subscribe Notify: SENSOR_DATA ({CHAR_SENSOR_UUID})")

        # Subscribe Notify cho STATUS (nếu có)
        try:
            await client.start_notify(CHAR_STATUS_UUID, on_status_notify)
            log.info(f"[BLE] Subscribe Notify: STATUS ({CHAR_STATUS_UUID})")
        except Exception:
            log.warning("[BLE] STATUS characteristic không hỗ trợ Notify, bỏ qua.")

        # Giữ kết nối: chạy vòng lặp cho đến khi mất BLE hoặc Ctrl+C
        while running and client.is_connected:
            await asyncio.sleep(1.0)

        # Dọn dẹp khi thoát
        try:
            await client.stop_notify(CHAR_SENSOR_UUID)
        except Exception:
            pass

    ble_client    = None
    ble_connected = False
    log.warning("[BLE] Mất kết nối BLE.")
    mqtt_publish_status("offline")


async def ble_main_loop():
    """
    Vòng lặp chính: scan → connect → giữ kết nối → reconnect khi mất.
    """
    while running:
        address = await scan_for_esp32()
        if address is None:
            await asyncio.sleep(BLE_RECONNECT_DELAY)
            continue

        try:
            await connect_and_run(address)
        except BleakError as e:
            log.error(f"[BLE] Lỗi kết nối BLE: {e}")
        except Exception as e:
            log.error(f"[BLE] Lỗi không xác định: {e}")

        if running:
            log.info(f"[BLE] Sẽ reconnect sau {BLE_RECONNECT_DELAY}s...")
            await asyncio.sleep(BLE_RECONNECT_DELAY)


# =============================================================================
# Entry point
# =============================================================================

def run_asyncio_loop(loop: asyncio.AbstractEventLoop):
    """Chạy asyncio event loop trên thread riêng."""
    loop.run_until_complete(ble_main_loop())


def handle_exit(signum, frame):
    global running
    log.info("\n[Bridge] Nhận tín hiệu dừng, đang thoát...")
    running = False
    if mqtt_client:
        mqtt_publish_status("bridge_offline")
        mqtt_client.loop_stop()
        mqtt_client.disconnect()
    sys.exit(0)


def main():
    global mqtt_client, _loop

    log.info("=" * 55)
    log.info(" BLE ↔ MQTT Bridge — Raspberry Pi")
    log.info(f"  BLE Device : {BLE_DEVICE_NAME}")
    log.info(f"  MQTT Broker: {MQTT_BROKER}:{MQTT_PORT}")
    log.info(f"  Publish    : {MQTT_TOPIC_DATA}")
    log.info(f"  Subscribe  : {MQTT_TOPIC_CMD}")
    log.info("=" * 55)

    # Xử lý Ctrl+C và SIGTERM
    signal.signal(signal.SIGINT,  handle_exit)
    signal.signal(signal.SIGTERM, handle_exit)

    # Kết nối MQTT trước (blocking đến khi thành công)
    mqtt_client = setup_mqtt()

    # Khởi động asyncio loop cho BLE trên thread riêng
    _loop = asyncio.new_event_loop()
    ble_thread = threading.Thread(
        target=run_asyncio_loop,
        args=(_loop,),
        daemon=True,
        name="BLE-Thread"
    )
    ble_thread.start()
    log.info("[Bridge] BLE thread đã khởi động.")

    # Main thread giữ chương trình chạy
    try:
        while running:
            time.sleep(1)
    except KeyboardInterrupt:
        handle_exit(None, None)

    ble_thread.join(timeout=5)
    log.info("[Bridge] Đã dừng.")


if __name__ == "__main__":
    main()
