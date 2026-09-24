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
import subprocess
import sys
import threading
import time

import paho.mqtt.client as mqtt
from bleak import BleakClient, BleakScanner
from bleak.exc import BleakError

# ======================== CẤU HÌNH ========================
# BLE — ESP32 (Hỗ trợ kết nối THẲNG qua địa chỉ MAC trực tiếp)
ESP32_MAC          = "28:05:A5:2E:1E:1A"     # MAC cố định của ESP32 để bắt thẳng <1 giây
BLE_DEVICE_NAME    = "ESP32_HealthMonitor"   # Tên BLE device dự phòng
SERVICE_UUID       = "4fafc201-1fb5-459e-8fcc-c5c9c331914b"
CHAR_SENSOR_UUID   = "beb5483e-36e1-4688-b7f5-ea07361b26a8"  # Notify
CHAR_COMMAND_UUID  = "cba1d466-344c-4be3-ab3f-189f80dd7518"  # Write
CHAR_STATUS_UUID   = "d45d7e89-1234-5678-abcd-ef1234567890"  # Read+Notify

BLE_SCAN_TIMEOUT   = 6.0    # Giây tìm kiếm BLE nếu scan
BLE_RECONNECT_DELAY = 3.0   # Giây chờ trước khi reconnect
BLE_RECOVER_AFTER_FAILURES = 8
BLE_NOTIFY_START_TIMEOUT = 8.0
BLE_DATA_WATCHDOG = 20.0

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


async def recover_bluez_adapter():
    """Power-cycle hci0 sau nhieu loi lien tiep de xoa trang thai GATT ket."""
    log.warning("[BLE] 🔄 Nhiều lỗi liên tiếp, đang tự phục hồi adapter BlueZ...")
    for args in (("bluetoothctl", "power", "off"),
                 ("bluetoothctl", "power", "on")):
        try:
            result = await asyncio.to_thread(
                subprocess.run, args, capture_output=True, text=True, timeout=10
            )
            if result.returncode != 0:
                log.warning(f"[BLE] {' '.join(args)}: {result.stderr.strip()}")
        except Exception as e:
            log.warning(f"[BLE] Không reset được adapter: {e!r}")
        await asyncio.sleep(2.0)
    log.info("[BLE] ✅ Adapter BlueZ đã phục hồi, quét lại.")


async def bluez_preconnect(address: str) -> bool:
    """Nhờ bluetoothctl mở ACL trước khi Bleak lấy GATT proxy.

    BlueZ 5.x trên Raspberry Pi đôi lúc abort lệnh Connect D-Bus của Bleak,
    trong khi cùng thiết bị vẫn kết nối ổn qua bluetoothctl. Kết nối ACL là
    dùng chung trong BlueZ nên Bleak có thể tiếp quản GATT ngay sau đó.
    """
    try:
        result = await asyncio.to_thread(
            subprocess.run,
            ("bluetoothctl", "connect", address),
            capture_output=True,
            text=True,
            timeout=15,
        )
        output = (result.stdout + " " + result.stderr).strip()
        if result.returncode == 0 or "Connection successful" in output or "Connected: yes" in output:
            log.info(f"[BLE] ✅ BlueZ pre-connect thành công: {address}")
            return True
        log.warning(f"[BLE] BlueZ pre-connect chưa thành công: {output}")
    except Exception as e:
        log.warning(f"[BLE] BlueZ pre-connect lỗi: {e!r}")
    return False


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

        # Parse JSON để validate
        cmd_data = json.loads(payload_str)
        cmd_name = cmd_data.get("command", "")

        # Xử lý lệnh yêu cầu kết nối lại BLE từ Qt App
        if cmd_name in ("reconnect_ble", "scan_ble", "reconnect"):
            log.info("[MQTT] ⚡ Nhận yêu cầu KẾT NỐI LẠI BLE từ Qt!")
            if ble_client and ble_client.is_connected and _loop and _loop.is_running():
                asyncio.run_coroutine_threadsafe(ble_client.disconnect(), _loop)
            return

        if not ble_connected or ble_client is None:
            log.warning("[MQTT] ESP32 chưa kết nối BLE, bỏ qua lệnh điều khiển.")
            return

        if not cmd_name:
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
    try:
        client = mqtt.Client(mqtt.CallbackAPIVersion.VERSION1, client_id=MQTT_CLIENT_ID, protocol=mqtt.MQTTv311)
    except (AttributeError, TypeError):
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

async def ble_main_loop():
    """
    Vòng lặp chính: giữ scanner hoạt động trong lúc BlueZ mở GATT.

    Trên một số bản BlueZ, dừng discovery ngay sau khi lấy BLEDevice có
    thể làm D-Bus object bị purge, khiến Connect/ServicesResolved bị abort.
    """
    global ble_client, ble_connected, _loop
    _loop = asyncio.get_running_loop()
    consecutive_failures = 0

    while running:
        scanner = BleakScanner()
        try:
            log.info(f"[BLE] Đang quét tìm ESP32 ({BLE_DEVICE_NAME} / {ESP32_MAC})...")
            await scanner.start()

            target_device = None
            for _ in range(30):
                if not running:
                    break
                await asyncio.sleep(0.2)
                for d in scanner.discovered_devices:
                    if (ESP32_MAC and d.address.upper() == ESP32_MAC.upper()) or \
                       (BLE_DEVICE_NAME.lower() in (d.name or "").lower()) or \
                       ("esp32" in (d.name or "").lower()):
                        target_device = d
                        break
                if target_device:
                    break

            if target_device is None:
                await scanner.stop()
                consecutive_failures += 1
                log.warning(f"[BLE] Chưa thấy ESP32 phát sóng. Sẽ thử lại sau {BLE_RECONNECT_DELAY}s...")
                if consecutive_failures >= BLE_RECOVER_AFTER_FAILURES:
                    await recover_bluez_adapter()
                    consecutive_failures = 0
                await asyncio.sleep(BLE_RECONNECT_DELAY)
                continue

            log.info(f"[BLE] ✅ Tìm thấy: {target_device.name or 'ESP32'} [{target_device.address}]. Đang mở kết nối...")

            # Workaround cho BlueZ trên Pi: để Bleak bắt đầu Connect trước,
            # rồi bluetoothctl hỗ trợ mở ACL sau 1.5 giây. Nếu pre-connect
            # hoàn tất trước Bleak, lệnh Connect thứ hai có thể tự abort.
            async def delayed_bluez_kick():
                await asyncio.sleep(1.5)
                await bluez_preconnect(target_device.address)

            bluez_kick_task = asyncio.create_task(delayed_bluez_kick())

            async with BleakClient(target_device, timeout=15.0) as client:
                if not bluez_kick_task.done():
                    bluez_kick_task.cancel()
                ble_client    = client
                ble_connected = True
                consecutive_failures = 0
                log.info(f"[BLE] ✅ Kết nối BLE thành công! MTU={client.mtu_size}")

                # Pi này dùng BlueZ cũ: phải giữ discovery cho tới khi GATT đã
                # kết nối, nếu dừng sớm D-Bus sẽ purge device object.
                await scanner.stop()
                # Cho GATT server ESP32 thời gian hoàn tất MTU/service setup trước CCCD.
                await asyncio.sleep(2.0)

                # Notify không chiếm bus GATT liên tục như read_gatt_char. Trên
                # BlueZ cũ, D-Bus StartNotify đôi khi trả lời chậm dù dữ liệu
                # đã tới; vì vậy theo dõi callback thực tế thay vì chờ vô hạn.
                data_event = asyncio.Event()
                last_data_at = time.monotonic()

                def sensor_notify(sender, data):
                    nonlocal last_data_at
                    last_data_at = time.monotonic()
                    data_event.set()
                    on_sensor_notify(sender, data)

                notify_task = asyncio.create_task(
                    client.start_notify(CHAR_SENSOR_UUID, sensor_notify)
                )
                event_task = asyncio.create_task(data_event.wait())
                done, _ = await asyncio.wait(
                    {notify_task, event_task},
                    timeout=BLE_NOTIFY_START_TIMEOUT,
                    return_when=asyncio.FIRST_COMPLETED,
                )

                if event_task in done:
                    log.info("[BLE] ✅ SENSOR_DATA Notify đang hoạt động.")
                elif notify_task in done:
                    notify_task.result()
                    log.info("[BLE] ✅ Subscribe SENSOR_DATA Notify thành công.")
                else:
                    raise TimeoutError("Không khởi động được SENSOR_DATA Notify")

                # Chỉ báo online sau khi kênh Notify thực sự sẵn sàng.
                mqtt_publish_status("online")

                event_task.cancel()
                # Luôn thu exception muộn từ D-Bus để không sinh warning.
                if not notify_task.done():
                    notify_task.add_done_callback(
                        lambda task: task.exception() if not task.cancelled() else None
                    )

                while running and client.is_connected:
                    await asyncio.sleep(1.0)
                    if time.monotonic() - last_data_at > BLE_DATA_WATCHDOG:
                        raise TimeoutError(
                            f"Không có SENSOR_DATA trong {BLE_DATA_WATCHDOG:.0f}s"
                        )

            ble_client    = None
            ble_connected = False
            log.warning("[BLE] Mất kết nối BLE.")
            mqtt_publish_status("offline")
            await asyncio.sleep(BLE_RECONNECT_DELAY)

        except BleakError as e:
            consecutive_failures += 1
            ble_client    = None
            ble_connected = False
            log.error(f"[BLE] Lỗi BLE: {e}")
            mqtt_publish_status("offline")
            try:
                await scanner.stop()
            except Exception:
                pass
            if consecutive_failures >= BLE_RECOVER_AFTER_FAILURES:
                await recover_bluez_adapter()
                consecutive_failures = 0
            await asyncio.sleep(2.0)

        except Exception as e:
            consecutive_failures += 1
            ble_client    = None
            ble_connected = False
            log.error(f"[BLE] Lỗi không xác định: {type(e).__name__}: {e!r}")
            mqtt_publish_status("offline")
            try:
                await scanner.stop()
            except Exception:
                pass
            if consecutive_failures >= BLE_RECOVER_AFTER_FAILURES:
                await recover_bluez_adapter()
                consecutive_failures = 0
            await asyncio.sleep(2.0)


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

    # 1. Kết nối MQTT (MQTT I/O tự động chạy trên thread nền của loop_start)
    mqtt_client = setup_mqtt()

    # 2. Chạy BLE Asyncio trực tiếp trên Main Thread (đảm bảo BlueZ DBus nhận signal mượt mà)
    try:
        asyncio.run(ble_main_loop())
    except (KeyboardInterrupt, SystemExit):
        handle_exit(None, None)


if __name__ == "__main__":
    main()
