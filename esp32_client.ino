/*
  HỆ THỐNG GIÁM SÁT SỨC KHỎE & TÉ NGÃ — ESP32 BLE GATT SERVER
  ==============================================================
  PHƯƠNG ÁN: BLE + MQTT (theo sơ đồ hệ thống)

  Kiến trúc luồng dữ liệu:
  ┌─────────────────────────────────────────────────────────┐
  │  ESP32 (BLE Peripheral / GATT Server)                   │
  │    ├─ MPU6050  (gia tốc kế + con quay hồi chuyển)       │
  │    └─ MAX30102 (nhịp tim / SpO2)                        │
  └────────────────────┬────────────────────────────────────┘
                       │  BLE (Bluetooth Low Energy)
                       │  Notify: dữ liệu cảm biến JSON
                       │  Write : lệnh buzzer/LED từ Pi
                       ▼
  ┌─────────────────────────────────────────────────────────┐
  │  RASPBERRY PI 5 (Máy tính nhúng)                        │
  │    ├─ ble_mqtt_bridge.py  ← BLE Central + MQTT bridge   │
  │    │    • Scan & kết nối ESP32 qua BLE                  │
  │    │    • Nhận Notify → publish lên Mosquitto MQTT       │
  │    │    • Subscribe MQTT lệnh → ghi BLE Write xuống ESP32│
  │    ├─ Mosquitto MQTT Broker (port 1883, localhost)       │
  │    ├─ SQLite  (lưu trữ dữ liệu lịch sử)                 │
  │    └─ Qt App  (giao diện Desktop)                        │
  │         • Subscribe MQTT → hiển thị real-time           │
  │         • Publish MQTT  → điều khiển buzzer/LED         │
  └─────────────────────────────────────────────────────────┘

  MQTT Topics (dùng trong cả bridge lẫn Qt App):
    Publish  : "esp32/sensor/data"     — JSON cảm biến
    Publish  : "esp32/status"          — trạng thái online/offline
    Subscribe: "esp32/command/control" — lệnh điều khiển từ Qt

  BLE GATT UUIDs (phải khớp với ble_mqtt_bridge.py):
    Service      : 4fafc201-1fb5-459e-8fcc-c5c9c331914b
    SENSOR_DATA  : beb5483e-36e1-4688-b7f5-ea07361b26a8  (Read+Notify)
    COMMAND      : cba1d466-344c-4be3-ab3f-189f80dd7518  (Write)
    STATUS       : d45d7e89-1234-5678-abcd-ef1234567890  (Read+Notify)

  Phần cứng ESP32:
    MPU6050 : SDA=GPIO21, SCL=GPIO22 (bus I2C chung)
    MAX30102: SDA=GPIO21, SCL=GPIO22 (bus I2C chung)
    Buzzer  : GPIO25
    LED     : GPIO26

  ⚠️  LƯU Ý: giá trị SpO2 tính theo công thức thực nghiệm (SpO2 ≈ 104 - 17*R),
      CHỈ MANG TÍNH THAM KHẢO / MINH HOẠ, KHÔNG phải thiết bị y tế đã hiệu chuẩn.

  Thư viện cần cài (Arduino IDE → Sketch > Manage Libraries):
    - SparkFun MAX3010x Pulse and Proximity Sensor Library
    - Adafruit MPU6050 + Adafruit Unified Sensor
    - ArduinoJson (v6)
    *** BLEDevice.h có sẵn trong ESP32 Arduino Core >= 2.0.0 ***
*/


#include "MAX30105.h"
#include "heartRate.h"
#include <ArduinoJson.h>
#include <BLE2902.h>        // BLE Client Characteristic Configuration Descriptor
#include <BLEDevice.h>      // BLE core
#include <BLEServer.h>      // BLE GATT Server
#include <BLEUtils.h>       // BLE utilities
#include <Wire.h>

// ================== UUID BLE - PHẢI KHỚP VỚI ble_mqtt_bridge.py ==================
#define SERVICE_UUID        "4fafc201-1fb5-459e-8fcc-c5c9c331914b"
#define CHAR_SENSOR_UUID    "beb5483e-36e1-4688-b7f5-ea07361b26a8"  // Notify: JSON cảm biến
#define CHAR_COMMAND_UUID   "cba1d466-344c-4be3-ab3f-189f80dd7518"  // Write: lệnh từ Pi
#define CHAR_STATUS_UUID    "d45d7e89-1234-5678-abcd-ef1234567890"  // Read+Notify: trạng thái
// ====================================================================================

// Tên thiết bị BLE (hiển thị khi scan)
#define BLE_DEVICE_NAME     "ESP32_HealthMonitor"
// Mã định danh thiết bị (gửi kèm trong JSON)
const char *DEVICE_ID = "esp32_01";

// ================= CẤU HÌNH NGƯỠNG PHÁT HIỆN TÉ NGÃ =================
// Ngưỡng gia tốc va chạm mạnh (g) - Đã giảm để nhạy hơn với tác động thực tế
const float FALL_IMPACT_THRESHOLD_G   = 1.5f;   // Cũ: 2.6g → Mới: 1.5g
// Ngưỡng rơi tự do / mất trọng lượng (g)
const float FALL_FREEFALL_THRESHOLD_G = 0.7f;   // Cũ: 0.6g → Mới: 0.7g
// Ngưỡng tốc độ xoay góc tổng hợp (rad/s)
const float FALL_GYRO_THRESHOLD_RADS  = 1.5f;   // Cũ: 2.5 → Mới: 1.5

// Thời gian duy trì cảnh báo té ngã (ms)
const unsigned long FALL_ALARM_HOLD_TIME = 6000;
// Chu kỳ gửi dữ liệu cảm biến qua BLE Notify (ms)
const unsigned long SEND_INTERVAL = 2000;

// Chân buzzer / LED cảnh báo (tuỳ chọn phần cứng)
#define BUZZER_PIN 25
#define LED_PIN    26

// ── Pattern còi/LED: Tít-Tít-Tít (3 bíp ngắn rồi tắt) ──────────────────────
// Chu kỳ 1 pattern = 3*(ON+OFF) + pause = 3*(100+100)+1500 = 2100ms
#define BEEP_ON_MS    100   // Thời gian bật mỗi tiếng bíp (ms)
#define BEEP_OFF_MS   100   // Khoảng nghỉ giữa các bíp (ms)
#define BEEP_COUNT    3     // Số bíp mỗi chu kỳ
#define BEEP_PAUSE_MS 1500  // Khoảng im sau 3 bíp trước khi lặp lại (ms)
// Tổng chu kỳ 1 pattern = BEEP_COUNT*(ON+OFF) + PAUSE = 3*200 + 1500 = 2100 ms
#define BEEP_CYCLE_MS (BEEP_COUNT * (BEEP_ON_MS + BEEP_OFF_MS) + BEEP_PAUSE_MS)
// ============================================================================

// ── BLE Objects ──────────────────────────────────────────────────────────────
BLEServer          *pServer        = nullptr;
BLECharacteristic  *pSensorChar    = nullptr;  // Notify dữ liệu cảm biến
BLECharacteristic  *pCommandChar   = nullptr;  // Write lệnh từ Pi
BLECharacteristic  *pStatusChar    = nullptr;  // Read/Notify trạng thái

bool bleClientConnected    = false;
bool bleClientWasConnected = false;
// ─────────────────────────────────────────────────────────────────────────────

// ── Sensor objects ───────────────────────────────────────────────────────────
MAX30105 particleSensor;
uint8_t  mpuAddr = 0x68;

const byte RATE_SIZE = 4;
byte  rates[RATE_SIZE];
byte  rateSpot = 0;
long  lastBeat = 0;
float beatsPerMinute = 0;
int   beatAvg        = 0;

const int SPO2_BUFFER_SIZE = 100;
long  irBuffer[SPO2_BUFFER_SIZE];
long  redBuffer[SPO2_BUFFER_SIZE];
int   spo2BufferIndex  = 0;
float lastSpo2Estimate = -1;

bool mpuConnected = false;
bool maxConnected = false;
// ─────────────────────────────────────────────────────────────────────────────

// ── Trạng thái điều khiển thủ công (từ lệnh BLE Write) ───────────────────────
bool manualBuzzerOverride = false;
bool manualBuzzerState    = false;
bool manualLedOverride    = false;
bool manualLedState       = false;

unsigned long lastSend             = 0;
unsigned long lastFallDetectedTime = 0;

// ── Trạng thái pattern tít-tít-tít ───────────────────────────────────────────
// alarmPhaseMs: vị trí (ms) trong 1 chu kỳ BEEP_CYCLE_MS
// Ví dụ BEEP_CYCLE_MS=2100: 0-100=bíp1, 100-200=tắt, 200-300=bíp2,
//   300-400=tắt, 400-500=bíp3, 500-600=tắt, 600-2100=im (pause)
bool getBeepState(unsigned long nowMs) {
  unsigned long phase = (nowMs - lastFallDetectedTime) % BEEP_CYCLE_MS;
  for (int i = 0; i < BEEP_COUNT; i++) {
    unsigned long beepStart = (unsigned long)i * (BEEP_ON_MS + BEEP_OFF_MS);
    unsigned long beepEnd   = beepStart + BEEP_ON_MS;
    if (phase >= beepStart && phase < beepEnd) return true;
  }
  return false;
}

// =============================================================================
// BLE Server Callbacks — xử lý connect / disconnect của Central (Pi bridge)
// =============================================================================
class ServerCallbacks : public BLEServerCallbacks {
  void onConnect(BLEServer *pSrv) override {
    bleClientConnected = true;
    Serial.println("[BLE] ✅ Central đã kết nối (ble_mqtt_bridge trên Pi)");

    // Publish trạng thái online qua STATUS characteristic
    if (pStatusChar) {
      String statusJson = String("{\"status\":\"online\",\"device_id\":\"") + DEVICE_ID + "\"}";
      pStatusChar->setValue(statusJson.c_str());
      pStatusChar->notify();
    }
  }

  void onDisconnect(BLEServer *pSrv) override {
    bleClientConnected = false;
    Serial.println("[BLE] ❌ Central ngắt kết nối. Bắt đầu advertising lại...");

    // Ghi trạng thái offline vào STATUS
    if (pStatusChar) {
      String statusJson = String("{\"status\":\"offline\",\"device_id\":\"") + DEVICE_ID + "\"}";
      pStatusChar->setValue(statusJson.c_str());
    }
    // Tự động advertising lại để Central có thể kết nối lại
    BLEDevice::startAdvertising();
  }
};

// =============================================================================
// Command Characteristic Callbacks — xử lý lệnh Write từ Pi bridge
// Định dạng JSON: {"command":"buzzer","value":true}
//                 {"command":"led","value":false}
//                 {"command":"reset_alarm","value":true}
// =============================================================================
class CommandCallbacks : public BLECharacteristicCallbacks {
  void onWrite(BLECharacteristic *pChar) override {
    std::string rawValue = pChar->getValue();
    if (rawValue.empty()) return;

    String msg = String(rawValue.c_str());
    Serial.printf("[BLE] <- Nhan lenh: %s\n", msg.c_str());

    StaticJsonDocument<256> doc;
    DeserializationError err = deserializeJson(doc, msg);
    if (err) {
      Serial.printf("[BLE][CMD] JSON loi: %s\n", err.c_str());
      return;
    }

    String command = doc["command"].as<String>();
    bool   value   = doc["value"].as<bool>();

    Serial.printf("[BLE][CMD] %s = %s\n", command.c_str(), value ? "BAT" : "TAT");

    if (command == "buzzer") {
      manualBuzzerOverride = true;
      manualBuzzerState    = value;
      digitalWrite(BUZZER_PIN, value ? HIGH : LOW);
    } else if (command == "led") {
      manualLedOverride = true;
      manualLedState    = value;
      digitalWrite(LED_PIN, value ? HIGH : LOW);
    } else if (command == "reset_alarm") {
      manualBuzzerOverride = false;
      manualLedOverride    = false;
      lastFallDetectedTime = 0;
      digitalWrite(BUZZER_PIN, LOW);
      digitalWrite(LED_PIN, LOW);
      Serial.println("[BLE][CMD] Da reset canh bao te nga.");
    }
  }
};

// =============================================================================
// Khởi tạo BLE GATT Server
// =============================================================================
void setupBLE() {
  BLEDevice::init(BLE_DEVICE_NAME);
  // MTU tối đa để gửi được JSON ~300 bytes trong 1 packet
  BLEDevice::setMTU(517);

  // Tạo BLE Server
  pServer = BLEDevice::createServer();
  pServer->setCallbacks(new ServerCallbacks());

  // Tạo GATT Service
  BLEService *pService = pServer->createService(SERVICE_UUID);

  // ── Characteristic 1: SENSOR_DATA (Read + Notify) ──────────────────────────
  pSensorChar = pService->createCharacteristic(
    CHAR_SENSOR_UUID,
    BLECharacteristic::PROPERTY_READ | BLECharacteristic::PROPERTY_NOTIFY
  );
  // CCCD descriptor để Central có thể enable Notify
  pSensorChar->addDescriptor(new BLE2902());
  pSensorChar->setValue("{}");

  // ── Characteristic 2: COMMAND (Write) ──────────────────────────────────────
  pCommandChar = pService->createCharacteristic(
    CHAR_COMMAND_UUID,
    BLECharacteristic::PROPERTY_WRITE | BLECharacteristic::PROPERTY_WRITE_NR
  );
  pCommandChar->setCallbacks(new CommandCallbacks());

  // ── Characteristic 3: STATUS (Read + Notify) ───────────────────────────────
  pStatusChar = pService->createCharacteristic(
    CHAR_STATUS_UUID,
    BLECharacteristic::PROPERTY_READ | BLECharacteristic::PROPERTY_NOTIFY
  );
  pStatusChar->addDescriptor(new BLE2902());
  String initStatus = String("{\"status\":\"booting\",\"device_id\":\"") + DEVICE_ID + "\"}";
  pStatusChar->setValue(initStatus.c_str());

  // Khởi động service
  pService->start();

  // Cấu hình Advertising
  BLEAdvertising *pAdvertising = BLEDevice::getAdvertising();
  pAdvertising->addServiceUUID(SERVICE_UUID);
  pAdvertising->setScanResponse(true);
  // Interval ngắn để kết nối nhanh hơn
  pAdvertising->setMinPreferred(0x06);
  pAdvertising->setMaxPreferred(0x12);
  BLEDevice::startAdvertising();

  Serial.println("[BLE] BLE GATT Server khoi dong xong.");
  Serial.printf("[BLE] Ten thiet bi: %s\n", BLE_DEVICE_NAME);
  Serial.printf("[BLE] Service UUID: %s\n", SERVICE_UUID);
  Serial.println("[BLE] Dang advertising... Cho Pi bridge ket noi.");
}

// =============================================================================
// Gửi dữ liệu cảm biến qua BLE Notify
// =============================================================================
void bleSendSensorData(float ax, float ay, float az, float gx, float gy, float gz,
                       float hr, float spo2, bool fallDetected) {
  if (!bleClientConnected) {
    Serial.println("[BLE] Chua co Central ket noi, bo qua gui data.");
    return;
  }

  StaticJsonDocument<512> doc;
  doc["device_id"]     = DEVICE_ID;
  doc["accel_x"]       = ax;
  doc["accel_y"]       = ay;
  doc["accel_z"]       = az;
  doc["gyro_x"]        = gx;
  doc["gyro_y"]        = gy;
  doc["gyro_z"]        = gz;
  doc["heart_rate"]    = hr;
  doc["spo2"]          = spo2;
  doc["fall_detected"] = fallDetected;

  String payload;
  serializeJson(doc, payload);

  pSensorChar->setValue(payload.c_str());
  pSensorChar->notify();

  Serial.printf("[BLE] -> Notify sensor data (%d bytes)\n", payload.length());
}

// =============================================================================
// MPU6050 — Khởi tạo và đọc dữ liệu trực tiếp qua I2C
// =============================================================================
bool writeMPURegister(uint8_t reg, uint8_t val) {
  Wire.beginTransmission(mpuAddr);
  Wire.write(reg);
  Wire.write(val);
  return (Wire.endTransmission() == 0);
}

bool initMPUDirect() {
  mpuAddr = 0x68;
  Wire.beginTransmission(mpuAddr);
  if (Wire.endTransmission() != 0) {
    mpuAddr = 0x69;
    Wire.beginTransmission(mpuAddr);
    if (Wire.endTransmission() != 0) {
      return false;
    }
  }

  if (!writeMPURegister(0x6B, 0x00)) return false;
  delay(10);

  writeMPURegister(0x1A, 0x03);  // DLPF ~44Hz
  writeMPURegister(0x1B, 0x08);  // Gyro ±500°/s
  writeMPURegister(0x1C, 0x08);  // Accel ±4g (sensitivity 8192 LSB/g, tốt hơn ±8g cho phát hiện té ngã)

  return true;
}

bool readMPUDirect(float &ax, float &ay, float &az, float &gx, float &gy, float &gz) {
  Wire.beginTransmission(mpuAddr);
  Wire.write(0x3B);
  if (Wire.endTransmission(false) != 0) {
    delayMicroseconds(100);
    Wire.beginTransmission(mpuAddr);
    Wire.write(0x3B);
    if (Wire.endTransmission(false) != 0) return false;
  }

  uint8_t bytesRead = Wire.requestFrom((int)mpuAddr, 14, (int)true);
  if (bytesRead < 14) return false;

  int16_t rawAx   = (Wire.read() << 8) | Wire.read();
  int16_t rawAy   = (Wire.read() << 8) | Wire.read();
  int16_t rawAz   = (Wire.read() << 8) | Wire.read();
  int16_t rawTemp = (Wire.read() << 8) | Wire.read();  // bỏ qua nhiệt độ
  int16_t rawGx   = (Wire.read() << 8) | Wire.read();
  int16_t rawGy   = (Wire.read() << 8) | Wire.read();
  int16_t rawGz   = (Wire.read() << 8) | Wire.read();

  (void)rawTemp;

  // ±4g  → sensitivity = 8192 LSB/g (độ phân giải tốt hơn cho phát hiện té ngã)
  ax = (rawAx / 8192.0f) * 9.81f;
  ay = (rawAy / 8192.0f) * 9.81f;
  az = (rawAz / 8192.0f) * 9.81f;

  // ±500°/s → sensitivity = 65.5 LSB/(°/s) → chuyển sang rad/s
  gx = (rawGx / 65.5f) * (3.14159265f / 180.0f);
  gy = (rawGy / 65.5f) * (3.14159265f / 180.0f);
  gz = (rawGz / 65.5f) * (3.14159265f / 180.0f);

  return true;
}

// =============================================================================
// MAX30102 — SpO2 estimation
// =============================================================================
float computeSpO2Estimate() {
  long irMin = irBuffer[0], irMax = irBuffer[0], irSum = 0;
  long redMin = redBuffer[0], redMax = redBuffer[0], redSum = 0;

  for (int i = 0; i < SPO2_BUFFER_SIZE; i++) {
    irMin   = min(irMin,  irBuffer[i]);
    irMax   = max(irMax,  irBuffer[i]);
    irSum  += irBuffer[i];
    redMin  = min(redMin,  redBuffer[i]);
    redMax  = max(redMax,  redBuffer[i]);
    redSum += redBuffer[i];
  }

  float irDC  = irSum  / (float)SPO2_BUFFER_SIZE;
  float redDC = redSum / (float)SPO2_BUFFER_SIZE;
  float irAC  = irMax  - irMin;
  float redAC = redMax - redMin;

  if (irDC <= 0 || redDC <= 0 || irAC <= 0)
    return -1;

  float R    = (redAC / redDC) / (irAC / irDC);
  float spo2 = 104.0f - 17.0f * R;

  if (spo2 < 70.0f || spo2 > 100.0f)
    return -1;
  return spo2;
}

void collectSpO2Sample() {
  if (!maxConnected) return;

  long ir  = particleSensor.getIR();
  long red = particleSensor.getRed();

  if (ir < 20000 || ir > 250000) return;

  irBuffer[spo2BufferIndex]  = ir;
  redBuffer[spo2BufferIndex] = red;
  spo2BufferIndex++;

  if (spo2BufferIndex >= SPO2_BUFFER_SIZE) {
    lastSpo2Estimate = computeSpO2Estimate();
    spo2BufferIndex  = 0;
  }
}

float readHeartRate() {
  if (!maxConnected) return 0;

  long irValue = particleSensor.getIR();

  if (irValue < 20000 || irValue > 250000) {
    beatAvg        = 0;
    beatsPerMinute = 0;
    rateSpot       = 0;
    for (byte i = 0; i < RATE_SIZE; i++) rates[i] = 0;
    return 0;
  }

  static float irDC = 0;
  static unsigned long lastBeatTime = 0;
  static bool peakDetected = false;

  if (irDC == 0) {
    irDC = irValue;
  } else {
    irDC = irDC * 0.93f + irValue * 0.07f;
  }

  float irAC = irValue - irDC;

  if (irAC > 100.0f && !peakDetected) {
    unsigned long now   = millis();
    unsigned long delta = now - lastBeatTime;

    if (delta > 300 && delta < 1500) {
      float instantBPM = 60000.0f / (float)delta;

      if (instantBPM >= 40.0f && instantBPM <= 180.0f) {
        beatsPerMinute    = instantBPM;
        rates[rateSpot++] = (byte)beatsPerMinute;
        rateSpot         %= RATE_SIZE;

        int  sum   = 0;
        byte count = 0;
        for (byte x = 0; x < RATE_SIZE; x++) {
          if (rates[x] > 0) { sum += rates[x]; count++; }
        }
        if (count > 0) beatAvg = sum / count;
      }
    }
    lastBeatTime = now;
    peakDetected = true;
  } else if (irAC < 0.0f) {
    peakDetected = false;
  }

  if (beatAvg > 0) return beatAvg;
  if (beatsPerMinute >= 40 && beatsPerMinute <= 180) return beatsPerMinute;
  return 0;
}

// =============================================================================
// setup()
// =============================================================================
void setup() {
  Serial.begin(115200);
  delay(100);
  Serial.println("\n========= ESP32 BLE Health Monitor =========");

  pinMode(BUZZER_PIN, OUTPUT);
  pinMode(LED_PIN, OUTPUT);
  digitalWrite(BUZZER_PIN, LOW);
  digitalWrite(LED_PIN, LOW);

  // I2C bus cho MPU6050 + MAX30102
  Wire.begin();
  Wire.setClock(100000);
  Wire.setTimeOut(1000);

  // Khởi tạo MPU6050
  if (!initMPUDirect()) {
    mpuConnected = false;
    Serial.println("LOI: Khong tim thay MPU6050/MPU6500 (I2C 0x68/0x69). Kiem tra day SDA: GPIO21, SCL: GPIO22.");
  } else {
    mpuConnected = true;
    Serial.printf("MPU (Direct I2C tai 0x%02X) da san sang.\n", mpuAddr);
  }

  // Khởi tạo MAX30102
  if (!particleSensor.begin(Wire, I2C_SPEED_STANDARD)) {
    maxConnected = false;
    Serial.println("LOI: Khong tim thay MAX30102. Kiem tra day noi I2C.");
  } else {
    maxConnected = true;
    particleSensor.setup(0x1F, 4, 2, 200, 411, 4096);
    particleSensor.setPulseAmplitudeRed(0x1F);
    particleSensor.setPulseAmplitudeIR(0x1F);
    particleSensor.setPulseAmplitudeGreen(0);
    Serial.println("MAX30102 da san sang.");
  }

  // Khởi tạo BLE (thay WiFi + MQTT)
  setupBLE();
  Serial.println("=============================================\n");
}

// =============================================================================
// loop()
// =============================================================================
void loop() {
  // ── Xử lý BLE reconnect sau khi Central ngắt kết nối ────────────────────────
  if (!bleClientConnected && bleClientWasConnected) {
    delay(500);  // Cho BLE stack ổn định
    BLEDevice::startAdvertising();
    Serial.println("[BLE] Advertising lai...");
    bleClientWasConnected = false;
  }
  if (bleClientConnected) {
    bleClientWasConnected = true;
  }

  // ── Đọc MPU6050 ─────────────────────────────────────────────────────────────
  float ax = 0, ay = 0, az = 0, gx = 0, gy = 0, gz = 0;
  bool  mpuOk = false;

  if (!mpuConnected) {
    mpuConnected = initMPUDirect();
  }
  if (mpuConnected) {
    mpuOk = readMPUDirect(ax, ay, az, gx, gy, gz);
    if (!mpuOk) {
      mpuConnected = false;
    }
  }

  // ── Đọc MAX30102 ─────────────────────────────────────────────────────────────
  float hr = readHeartRate();
  collectSpO2Sample();

  // ── Phát hiện té ngã ─────────────────────────────────────────────────────────
  float accelMag = 0.0f;
  float gyroMag  = 0.0f;

  if (mpuOk) {
    accelMag = sqrt(ax * ax + ay * ay + az * az) / 9.81f;
    gyroMag  = sqrt(gx * gx + gy * gy + gz * gz);

    bool isImpact               = (accelMag > FALL_IMPACT_THRESHOLD_G && accelMag < 15.0f);
    bool isFreeFallWithRotation = (accelMag < FALL_FREEFALL_THRESHOLD_G && gyroMag > FALL_GYRO_THRESHOLD_RADS);

    if (isImpact || isFreeFallWithRotation) {
      lastFallDetectedTime = millis();
    }
  } else {
    Serial.println("Loi doc MPU (I2C chap chon)");
  }

  bool fallDetected = (millis() - lastFallDetectedTime < FALL_ALARM_HOLD_TIME);

  // ── Điều khiển Buzzer / LED: Pattern TÍT-TÍT-TÍT (3 bíp ngắn) ──────────────
  if (manualBuzzerOverride) {
    // Chế độ thủ công từ lệnh BLE (Qt GUI) — bật/tắt hoàn toàn
    digitalWrite(BUZZER_PIN, manualBuzzerState ? HIGH : LOW);
    digitalWrite(LED_PIN,    manualLedState    ? HIGH : LOW);
  } else if (fallDetected) {
    // Chế độ tự động khi phát hiện té ngã: pattern tít-tít-tít
    bool beepOn = getBeepState(millis());
    digitalWrite(BUZZER_PIN, beepOn ? HIGH : LOW);
    digitalWrite(LED_PIN,    beepOn ? HIGH : LOW);
  } else {
    // Bình thường: tắt cả
    digitalWrite(BUZZER_PIN, LOW);
    digitalWrite(LED_PIN,    LOW);
  }

  // ── Gửi dữ liệu qua BLE Notify mỗi SEND_INTERVAL ms ────────────────────────
  if (millis() - lastSend > SEND_INTERVAL) {
    Serial.println("\n--------------------------------------------------");
    Serial.printf("[DU LIEU CAM BIEN ESP32 - BLE]\n");

    if (mpuOk) {
      Serial.printf("  * Gia toc (m/s2): X=%.2f, Y=%.2f, Z=%.2f (Tong: %.2fg)\n",
                    ax, ay, az, accelMag);
      Serial.printf("  * Con quay (rad/s): X=%.2f, Y=%.2f, Z=%.2f (Tong: %.2f rad/s)\n",
                    gx, gy, gz, gyroMag);
    } else {
      Serial.printf("  * MPU: Khong doc duoc du lieu I2C\n");
    }

    if (maxConnected) {
      Serial.printf("  * MAX30102 IR Raw: %ld\n", particleSensor.getIR());
    } else {
      Serial.printf("  * MAX30102: Khong ket noi duoc I2C\n");
    }

    Serial.printf("  * Nhip tim: %.0f BPM\n", hr);

    if (lastSpo2Estimate > 0) {
      Serial.printf("  * SpO2 uoc tinh: %.1f%%\n", lastSpo2Estimate);
    } else {
      Serial.printf("  * SpO2 uoc tinh: Dang thu thap mau...\n");
    }

    Serial.printf("  * Trang thai te nga: %s\n",
                  fallDetected ? "PHAT HIEN TE NGA / VA CHAM!" : "Binh thuong");
    Serial.printf("  * Buzzer: %s | LED: %s\n",
                  (manualBuzzerOverride ? (manualBuzzerState ? "BAT (BLE)" : "TAT (BLE)")
                                        : (fallDetected ? "BAT (auto)" : "TAT")),
                  (manualLedOverride ? (manualLedState ? "BAT (BLE)" : "TAT (BLE)")
                                     : (fallDetected ? "BAT (auto)" : "TAT")));
    Serial.printf("  * BLE Central: %s\n",
                  bleClientConnected ? "Ket noi" : "Chua ket noi");

    // Gửi dữ liệu qua BLE Notify (thay thế sendData HTTP + mqttPublish)
    bleSendSensorData(ax, ay, az, gx, gy, gz, hr, lastSpo2Estimate, fallDetected);
    lastSend = millis();
  }

  delay(10);
}
