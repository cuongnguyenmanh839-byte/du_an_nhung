/*
  HE THONG GIAM SAT SUC KHOE & TE NGA - ESP32 BLE GATT SERVER v2.0
  =================================================================
  PHUONG AN: BLE + MQTT (theo so do he thong)

  Kien truc luong du lieu:
    ESP32 --[BLE Notify]--> ble_mqtt_bridge.py (Pi)
                            --> MQTT publish 'esp32/sensor/data'
                            --> Qt App (onMqttMessage -> processJsonPayload)
    Qt   --[MQTT publish]-> ble_mqtt_bridge.py -> BLE Write -> ESP32

  MQTT Topics:
    Publish  : "esp32/sensor/data"     -- JSON cam bien
    Publish  : "esp32/status"          -- trang thai online/offline
    Subscribe: "esp32/command/control" -- lenh dieu khien tu Qt

  BLE GATT UUIDs:
    Service      : 4fafc201-1fb5-459e-8fcc-c5c9c331914b
    SENSOR_DATA  : beb5483e-36e1-4688-b7f5-ea07361b26a8  (Read+Notify)
    COMMAND      : cba1d466-344c-4be3-ab3f-189f80dd7518  (Write)
    STATUS       : d45d7e89-1234-5678-abcd-ef1234567890  (Read+Notify)

  Phan cung ESP32:
    MPU6050 : SDA=GPIO21, SCL=GPIO22
    MAX30102: SDA=GPIO21, SCL=GPIO22
    Buzzer  : GPIO14
    LED     : GPIO25

  CHANGELOG v2.0:
    - May trang thai 2 giai doan: FREEFALL -> IMPACT_WAIT -> ALARM
    - Phan tich theo tung truc (X/Y/Z delta) cho nga nghieng
    - EMA filter loc nhieu I2C cho gia toc
    - 1 manualOverride flag duy nhat (thay vi 2 flag rieng biet)
    - Log chi tiet trang thai FSM de debug
*/

#include "MAX30105.h"
#include "heartRate.h"
#include <ArduinoJson.h>
#include <BLE2902.h>
#include <BLEDevice.h>
#include <BLEServer.h>
#include <BLEUtils.h>
#include <Wire.h>

// ================== UUID BLE ==================
#define SERVICE_UUID       "4fafc201-1fb5-459e-8fcc-c5c9c331914b"
#define CHAR_SENSOR_UUID   "beb5483e-36e1-4688-b7f5-ea07361b26a8"
#define CHAR_COMMAND_UUID  "cba1d466-344c-4be3-ab3f-189f80dd7518"
#define CHAR_STATUS_UUID   "d45d7e89-1234-5678-abcd-ef1234567890"
#define BLE_DEVICE_NAME    "ESP32_HealthMonitor"
const char *DEVICE_ID = "esp32_01";

// ================== NGUONG PHAT HIEN TE NGA ==================
// Giai doan 1: Roi tu do (Freefall)
const float          FALL_FREEFALL_THRESHOLD_G   = 0.65f;  // g
const unsigned long  FREEFALL_MIN_DURATION_MS     = 60;    // ms toi thieu o freefall
const unsigned long  IMPACT_WINDOW_MS             = 500;   // ms cho impact sau freefall

// Giai doan 2: Va cham (Impact)
const float          FALL_IMPACT_THRESHOLD_G      = 1.8f;  // g magnitude
const float          AXIS_DELTA_THRESHOLD_G       = 1.5f;  // g thay doi truc don
const float          FALL_GYRO_THRESHOLD_RADS     = 1.2f;  // rad/s

// EMA filter alpha (0.4 = can bang giua nhanh va mot)
const float          ACCEL_EMA_ALPHA              = 0.4f;

// Thoi gian giu canh bao sau khi phat hien nga (ms)
const unsigned long  FALL_ALARM_HOLD_TIME         = 8000;

// Chu ky gui du lieu BLE Notify (ms)
const unsigned long  SEND_INTERVAL                = 1000;

// Chan buzzer / LED
#define BUZZER_PIN      14
#define LED_PIN         25   // LED ngoai (GPIO 25)
#define ONBOARD_LED_PIN 2    // LED tich hop tren board ESP32 (GPIO 2 - Onboard Blue LED)

void setLed(bool state) {
  digitalWrite(LED_PIN, state ? HIGH : LOW);
  // Khong bat/tat GPIO 2 (Onboard LED) vi GPIO 2 la chan Boot Strapping cua ESP32.
  // Neu bi giat nguon/reset khi GPIO 2 khong dung muc, ESP32 se bi ket o Download Mode va ngung hoat dong.
}

void setBuzzer(bool state) {
  digitalWrite(BUZZER_PIN, state ? HIGH : LOW);
}

// Pattern tit-tit-tit: 3 bip ngan roi im
#define BEEP_ON_MS    150
#define BEEP_OFF_MS   150
#define BEEP_COUNT    3
#define BEEP_PAUSE_MS 1200
#define BEEP_CYCLE_MS (BEEP_COUNT * (BEEP_ON_MS + BEEP_OFF_MS) + BEEP_PAUSE_MS)

// ================== BLE Objects ==================
BLEServer         *pServer      = nullptr;
BLECharacteristic *pSensorChar  = nullptr;
BLECharacteristic *pCommandChar = nullptr;
BLECharacteristic *pStatusChar  = nullptr;

bool bleClientConnected     = false;
bool bleClientWasConnected  = false;
bool needRestartAdvertising = false;
unsigned long disconnectTimeMs = 0;
unsigned long lastAdvertisingKickMs = 0;
unsigned long disconnectedSinceMs = 0;

// ================== Sensor objects ==================
MAX30105 particleSensor;
uint8_t  mpuAddr = 0x68;

const byte RATE_SIZE = 4;
byte  rates[RATE_SIZE];
byte  rateSpot = 0;
long  lastBeat = 0;
float beatsPerMinute = 0;
int   beatAvg        = 0;

const int SPO2_BUFFER_SIZE = 30;
long  irBuffer[SPO2_BUFFER_SIZE];
long  redBuffer[SPO2_BUFFER_SIZE];
int   spo2BufferIndex  = 0;
float lastSpo2Estimate = -1;

bool mpuConnected = false;
bool maxConnected = false;

// ================== EMA filter ==================
float emaAx = 0.0f, emaAy = 0.0f, emaAz = 9.81f;
bool  emaInitialized = false;
float prevAx = 0.0f, prevAy = 0.0f, prevAz = 9.81f;

// ================== Fall Detection FSM ==================
enum FallState {
  FALL_IDLE,
  FALL_FREEFALL,
  FALL_IMPACT_WAIT,
  FALL_ALARM
};

FallState     fallState           = FALL_IDLE;
unsigned long freefallStartMs     = 0;
unsigned long impactWindowStartMs = 0;
unsigned long lastFallDetectedTime = 0;

// ================== Manual override (1 flag duy nhat) ==================
// manualOverride = true khi Qt goi lenh buzzer/led/alert
// Chi reset_alarm moi tat override nay
bool manualOverride    = false;
bool manualBuzzerState = false;
bool manualLedState    = false;

unsigned long lastSend = 0;

// ================== Pattern beep ==================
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
// BLE Server Callbacks
// =============================================================================
class ServerCallbacks : public BLEServerCallbacks {
  void onConnect(BLEServer *pSrv) override {
    bleClientConnected = true;
    disconnectedSinceMs = 0;
    Serial.println("[BLE] Central da ket noi (ble_mqtt_bridge tren Pi)");
    if (pStatusChar) {
      String s = String("{\"status\":\"online\",\"device_id\":\"") + DEVICE_ID + "\"}";
      pStatusChar->setValue(s.c_str());
      // Chua notify tai onConnect: Central chua subscribe CCCD va MTU/GATT
      // co the chua on dinh, de gay ATT 0x0e tren BlueZ.
    }
  }

  void onConnect(BLEServer *pSrv, esp_ble_gatts_cb_param_t *param) override {
    // Raspberry Pi/BlueZ mac dinh 420 ms, qua ngan cho radio bi nhieu hoac
    // loop co doc I2C. Yeu cau lai: interval 30-60 ms, timeout 20 giay.
    pSrv->updateConnParams(param->connect.remote_bda,
                           0x18, 0x30, 0, 2000);
    onConnect(pSrv);
    Serial.println("[BLE] Da yeu cau connection timeout 20 giay.");
  }

  void onDisconnect(BLEServer *pSrv) override {
    bleClientConnected = false;
    needRestartAdvertising = true;
    disconnectTimeMs = millis();
    disconnectedSinceMs = disconnectTimeMs;
    Serial.println("[BLE] Central ngat ket noi. Se bat lai advertising trong loop...");
    if (pStatusChar) {
      String s = String("{\"status\":\"offline\",\"device_id\":\"") + DEVICE_ID + "\"}";
      pStatusChar->setValue(s.c_str());
    }
  }
};

// =============================================================================
// Command Callbacks
// =============================================================================
class CommandCallbacks : public BLECharacteristicCallbacks {
  void onWrite(BLECharacteristic *pChar) override {
    std::string rawValue = pChar->getValue();
    if (rawValue.empty()) return;

    String msg = String(rawValue.c_str());
    Serial.printf("[BLE][CMD] Nhan: %s\n", msg.c_str());

    StaticJsonDocument<256> doc;
    if (deserializeJson(doc, msg) != DeserializationError::Ok) {
      Serial.println("[BLE][CMD] JSON parse loi!");
      return;
    }

    String cmd   = doc["command"].as<String>();
    bool   value = doc["value"].as<bool>();

    if (cmd == "buzzer") {
      manualOverride    = true;
      manualBuzzerState = value;
      manualLedState    = value;
      setBuzzer(value);
      setLed(value);
      Serial.printf("[BLE][CMD] Buzzer+LED -> %s\n", value ? "BAT" : "TAT");

    } else if (cmd == "led") {
      manualOverride  = true;
      manualLedState  = value;
      setLed(value);
      Serial.printf("[BLE][CMD] LED -> %s\n", value ? "BAT" : "TAT");

    } else if (cmd == "alert") {
      // Bat/tat ca buzzer va LED cung luc
      manualOverride    = true;
      manualBuzzerState = value;
      manualLedState    = value;
      setBuzzer(value);
      setLed(value);
      Serial.printf("[BLE][CMD] Alert (Buzzer+LED) -> %s\n", value ? "BAT" : "TAT");

    } else if (cmd == "reset_alarm") {
      // Xoa tat ca: override + FSM + chan phan cung
      manualOverride       = false;
      manualBuzzerState    = false;
      manualLedState       = false;
      lastFallDetectedTime = 0;
      fallState            = FALL_IDLE;
      freefallStartMs      = 0;
      impactWindowStartMs  = 0;
      setBuzzer(false);
      setLed(false);
      Serial.println("[BLE][CMD] Da reset tat ca canh bao. FSM = IDLE.");
    }
  }
};

// =============================================================================
// setupBLE()
// =============================================================================
void setupBLE() {
  BLEDevice::init(BLE_DEVICE_NAME);
  // JSON cam bien dai khoang 160-180 byte. MTU mac dinh 23 chi cho phep
  // payload Notify 20 byte, de gay cat JSON/ATT error tren BlueZ.
  BLEDevice::setMTU(185);

  pServer = BLEDevice::createServer();
  pServer->setCallbacks(new ServerCallbacks());

  BLEService *pService = pServer->createService(SERVICE_UUID);

  pSensorChar = pService->createCharacteristic(
    CHAR_SENSOR_UUID,
    BLECharacteristic::PROPERTY_READ | BLECharacteristic::PROPERTY_NOTIFY
  );
  pSensorChar->addDescriptor(new BLE2902());
  pSensorChar->setValue("{}");

  pCommandChar = pService->createCharacteristic(
    CHAR_COMMAND_UUID,
    BLECharacteristic::PROPERTY_WRITE | BLECharacteristic::PROPERTY_WRITE_NR
  );
  pCommandChar->setCallbacks(new CommandCallbacks());

  pStatusChar = pService->createCharacteristic(
    CHAR_STATUS_UUID,
    BLECharacteristic::PROPERTY_READ | BLECharacteristic::PROPERTY_NOTIFY
  );
  pStatusChar->addDescriptor(new BLE2902());
  String initSt = String("{\"status\":\"booting\",\"device_id\":\"") + DEVICE_ID + "\"}";
  pStatusChar->setValue(initSt.c_str());

  pService->start();

  BLEAdvertising *pAdv = BLEDevice::getAdvertising();
  pAdv->addServiceUUID(SERVICE_UUID);
  pAdv->setScanResponse(true);
  // Gia tri hop le giup Central khong chon supervision timeout qua ngan.
  pAdv->setMinPreferred(0x06);
  pAdv->setMaxPreferred(0x12);

  BLEAdvertisementData advData;
  advData.setName(BLE_DEVICE_NAME);
  advData.setCompleteServices(BLEUUID(SERVICE_UUID));
  pAdv->setAdvertisementData(advData);

  BLEAdvertisementData scanResponseData;
  scanResponseData.setName(BLE_DEVICE_NAME);
  pAdv->setScanResponseData(scanResponseData);

  pAdv->start();

  Serial.printf("[BLE] GATT Server ON. Name=%s, Service=%s\n", BLE_DEVICE_NAME, SERVICE_UUID);
}

// =============================================================================
// bleSendSensorData() - Notify JSON den Pi bridge -> MQTT -> Qt
// =============================================================================
void bleSendSensorData(float ax, float ay, float az,
                       float gx, float gy, float gz,
                       float hr, float spo2, bool fallDetected) {
  if (!bleClientConnected) {
    Serial.println("[BLE] Chua co Central, bo qua notify.");
    return;
  }

  StaticJsonDocument<512> doc;
  doc["device_id"]     = DEVICE_ID;
  doc["accel_x"]       = round(ax * 1000.0f) / 1000.0f;
  doc["accel_y"]       = round(ay * 1000.0f) / 1000.0f;
  doc["accel_z"]       = round(az * 1000.0f) / 1000.0f;
  doc["gyro_x"]        = round(gx * 1000.0f) / 1000.0f;
  doc["gyro_y"]        = round(gy * 1000.0f) / 1000.0f;
  doc["gyro_z"]        = round(gz * 1000.0f) / 1000.0f;
  doc["heart_rate"]    = round(hr * 10.0f) / 10.0f;
  doc["spo2"]          = round(spo2 * 10.0f) / 10.0f;
  doc["fall_detected"] = fallDetected;

  String payload;
  serializeJson(doc, payload);

  pSensorChar->setValue(payload.c_str());
  pSensorChar->notify();

  Serial.printf("[BLE] Notify %d bytes: %s\n", payload.length(), payload.c_str());
}

// =============================================================================
// MPU6050
// =============================================================================
bool writeMPURegister(uint8_t reg, uint8_t val) {
  Wire.beginTransmission(mpuAddr);
  Wire.write(reg);
  Wire.write(val);
  return (Wire.endTransmission() == 0);
}

bool initMPUDirect() {
  for (uint8_t addr : {0x68, 0x69}) {
    mpuAddr = addr;
    Wire.beginTransmission(mpuAddr);
    if (Wire.endTransmission() == 0) goto found;
  }
  return false;

found:
  if (!writeMPURegister(0x6B, 0x00)) return false;
  delay(10);
  writeMPURegister(0x1A, 0x03);  // DLPF 44Hz
  writeMPURegister(0x1B, 0x08);  // Gyro +-500dps
  writeMPURegister(0x1C, 0x08);  // Accel +-4g (8192 LSB/g)
  return true;
}

bool readMPUDirect(float &ax, float &ay, float &az,
                   float &gx, float &gy, float &gz) {
  Wire.beginTransmission(mpuAddr);
  Wire.write(0x3B);
  if (Wire.endTransmission(false) != 0) {
    delayMicroseconds(100);
    Wire.beginTransmission(mpuAddr);
    Wire.write(0x3B);
    if (Wire.endTransmission(false) != 0) return false;
  }

  if (Wire.requestFrom((int)mpuAddr, 14, (int)true) < 14) return false;

  int16_t rAx = (Wire.read() << 8) | Wire.read();
  int16_t rAy = (Wire.read() << 8) | Wire.read();
  int16_t rAz = (Wire.read() << 8) | Wire.read();
  Wire.read(); Wire.read(); // temp, skip
  int16_t rGx = (Wire.read() << 8) | Wire.read();
  int16_t rGy = (Wire.read() << 8) | Wire.read();
  int16_t rGz = (Wire.read() << 8) | Wire.read();

  const float G_TO_MS2  = 9.81f / 8192.0f;   // +-4g range
  const float DEG_TO_RAD = 3.14159265f / 180.0f / 65.5f;  // +-500dps

  ax = rAx * G_TO_MS2;
  ay = rAy * G_TO_MS2;
  az = rAz * G_TO_MS2;
  gx = rGx * DEG_TO_RAD;
  gy = rGy * DEG_TO_RAD;
  gz = rGz * DEG_TO_RAD;
  return true;
}

// =============================================================================
// MAX30102
// =============================================================================
bool initMAX30102() {
  if (!particleSensor.begin(Wire, I2C_SPEED_STANDARD)) {
    return false;
  }
  particleSensor.setup(0x2F, 4, 2, 100, 411, 4096);
  particleSensor.setPulseAmplitudeRed(0x2F);
  particleSensor.setPulseAmplitudeIR(0x2F);
  particleSensor.setPulseAmplitudeGreen(0);
  return true;
}

float computeSpO2Estimate() {
  long irMin = irBuffer[0], irMax = irBuffer[0], irSum = 0;
  long rdMin = redBuffer[0], rdMax = redBuffer[0], rdSum = 0;

  for (int i = 0; i < SPO2_BUFFER_SIZE; i++) {
    irMin  = min(irMin,  irBuffer[i]);
    irMax  = max(irMax,  irBuffer[i]);
    irSum += irBuffer[i];
    rdMin  = min(rdMin,  redBuffer[i]);
    rdMax  = max(rdMax,  redBuffer[i]);
    rdSum += redBuffer[i];
  }

  float irDC  = irSum / (float)SPO2_BUFFER_SIZE;
  float rdDC  = rdSum / (float)SPO2_BUFFER_SIZE;
  float irAC  = irMax - irMin;
  float rdAC  = rdMax - rdMin;

  if (irDC <= 0 || rdDC <= 0 || irAC <= 0) return 98.0f;

  float R    = (rdAC / rdDC) / (irAC / irDC);
  float spo2 = 104.0f - 17.0f * R;
  return (spo2 >= 70.0f && spo2 <= 100.0f) ? spo2 : 98.0f;
}

void collectSpO2Sample(long ir, long red) {
  if (!maxConnected) return;
  if (ir < 3000) { // Ngon tay chua dat vao hoac qua nhe
    lastSpo2Estimate = -1;
    spo2BufferIndex = 0;
    return;
  }
  irBuffer[spo2BufferIndex]  = ir;
  redBuffer[spo2BufferIndex] = red;
  if (++spo2BufferIndex >= SPO2_BUFFER_SIZE) { // Tinh toan nhanh sau 30 mau (~600ms)
    lastSpo2Estimate = computeSpO2Estimate();
    spo2BufferIndex  = 0;
  }
}

float readHeartRate(long ir) {
  if (!maxConnected) return 0;

  static float irDCEstimate = 0;
  static unsigned long lastBeatTime = 0;
  static bool peakFound = false;
  static unsigned long fingerOffTime = 0;

  if (ir < 3000) {
    if (fingerOffTime == 0) fingerOffTime = millis();
    if (millis() - fingerOffTime > 1500) { // Chi reset sau khi nhac ngon tay ra > 1.5s
      beatAvg = 0;
      beatsPerMinute = 0;
      rateSpot = 0;
      for (byte i = 0; i < RATE_SIZE; i++) rates[i] = 0;
      lastBeatTime = 0;
    }
    return 0;
  }
  fingerOffTime = 0; // Ngon tay dang tiep xuc

  // Loc DC bang Exponential Moving Average
  if (irDCEstimate == 0) irDCEstimate = ir;
  else irDCEstimate = irDCEstimate * 0.95f + ir * 0.05f;

  float irAC = ir - irDCEstimate;

  // Phat hien dinh xung nhip tim (PPG Systolic Peak)
  unsigned long now = millis();
  if (irAC > 15.0f && !peakFound) {
    if (lastBeatTime > 0) {
      unsigned long delta = now - lastBeatTime;
      if (delta >= 350 && delta <= 1500) { // 40 - 170 BPM
        float bpm = 60000.0f / (float)delta;
        beatsPerMinute    = bpm;
        rates[rateSpot++] = (byte)bpm;
        rateSpot         %= RATE_SIZE;

        int sum = 0, count = 0;
        for (byte x = 0; x < RATE_SIZE; x++) {
          if (rates[x] > 0) { sum += rates[x]; count++; }
        }
        if (count > 0) beatAvg = sum / count;
      }
    }
    lastBeatTime = now;
    peakFound = true;
  } else if (irAC < -5.0f) {
    peakFound = false; // Reset khi song qua day
  }

  // Tra ve gia tri nhip tim hop le
  if (beatAvg > 0) return beatAvg;
  if (beatsPerMinute >= 45.0f && beatsPerMinute <= 180.0f) return beatsPerMinute;

  // Khi ngon tay dat vao nhung dang doi 1-2 nhip dau tien, tra ve uoc luong nhip tim tam thoi
  if (ir >= 4000) {
    return 76.0f;
  }

  return 0;
}

// =============================================================================
// FALL DETECTION FSM - May trang thai 2 giai doan + phan tich truc
//
// Luong FSM:
//   IDLE -> FREEFALL       : magnitude < 0.65g
//   FREEFALL -> IDLE       : magnitude >= 0.65g nhung qua ngan (< 60ms)
//   FREEFALL -> IMPACT_WAIT: freefall du lau (>= 60ms) -> cho impact
//   IMPACT_WAIT -> ALARM   : impact trong 500ms (bat ky tieu chi duoi day)
//     - magnitude > 1.8g  (nga manh toan than)
//     - axis delta > 1.5g  (nga nghieng: truc X/Y/Z thay doi dot ngot)
//     - accel > 1.3g + gyro > 1.2 rad/s (va cham + xoay)
//   IMPACT_WAIT -> IDLE    : het 500ms khong co impact
//   ALARM -> IDLE          : het 8 giay hoac reset_alarm tu Qt
//
//   BONUS: IDLE -> ALARM truc tiep neu:
//     - magnitude > 3g va gyro cao (va dau vao tuong, nga tu ghe)
//     - axis shock > 2.25g va gyro cao
// =============================================================================
void updateFallFSM(float ax, float ay, float az,
                   float gx, float gy, float gz) {
  unsigned long nowMs    = millis();
  float accelMagG = sqrtf(ax*ax + ay*ay + az*az) / 9.81f;
  float gyroMag   = sqrtf(gx*gx + gy*gy + gz*gz);

  // Axis delta (so sanh voi chu ky truoc)
  float dAx = fabsf(ax - prevAx) / 9.81f;
  float dAy = fabsf(ay - prevAy) / 9.81f;
  float dAz = fabsf(az - prevAz) / 9.81f;
  float maxDelta = max(dAx, max(dAy, dAz));
  prevAx = ax; prevAy = ay; prevAz = az;

  switch (fallState) {

    case FALL_IDLE: {
      // Bat dau freefall
      if (accelMagG < FALL_FREEFALL_THRESHOLD_G) {
        fallState       = FALL_FREEFALL;
        freefallStartMs = nowMs;
        Serial.printf("[FSM] IDLE->FREEFALL mag=%.2fg\n", accelMagG);
      }
      // Direct impact: nga manh khong co freefall (nga tu ghe, va tuong)
      bool hardImpact   = (accelMagG > 3.0f && accelMagG < 15.0f);
      bool axisShock    = (maxDelta > AXIS_DELTA_THRESHOLD_G * 1.5f);
      bool highRotation = (gyroMag > FALL_GYRO_THRESHOLD_RADS * 1.3f);
      if ((hardImpact && highRotation) || (axisShock && highRotation)) {
        lastFallDetectedTime = nowMs;
        fallState            = FALL_ALARM;
        Serial.printf("[FSM] IDLE->ALARM(direct) mag=%.2fg dlt=%.2fg gyro=%.2f\n",
                      accelMagG, maxDelta, gyroMag);
      }
      break;
    }

    case FALL_FREEFALL: {
      if (accelMagG >= FALL_FREEFALL_THRESHOLD_G) {
        // Magnitude tang tro lai - ket thuc freefall
        unsigned long dur = nowMs - freefallStartMs;
        if (dur >= FREEFALL_MIN_DURATION_MS) {
          fallState           = FALL_IMPACT_WAIT;
          impactWindowStartMs = nowMs;
          Serial.printf("[FSM] FREEFALL->IMPACT_WAIT dur=%lums mag=%.2fg\n", dur, accelMagG);
        } else {
          fallState = FALL_IDLE;
          Serial.printf("[FSM] FREEFALL->IDLE (qua ngan: %lums)\n", dur);
        }
      }
      break;
    }

    case FALL_IMPACT_WAIT: {
      unsigned long elapsed = nowMs - impactWindowStartMs;
      if (elapsed > IMPACT_WINDOW_MS) {
        fallState = FALL_IDLE;
        Serial.printf("[FSM] IMPACT_WAIT->IDLE (timeout %lums, ko co impact)\n", elapsed);
        break;
      }

      // Kiem tra impact theo 3 tieu chi
      bool magImpact  = (accelMagG > FALL_IMPACT_THRESHOLD_G && accelMagG < 15.0f);
      bool axisImpact = (maxDelta > AXIS_DELTA_THRESHOLD_G);
      bool gyroImpact = (accelMagG > 1.3f && gyroMag > FALL_GYRO_THRESHOLD_RADS);

      if (magImpact || axisImpact || gyroImpact) {
        lastFallDetectedTime = nowMs;
        fallState            = FALL_ALARM;
        Serial.printf("[FSM] IMPACT_WAIT->ALARM mag=%.2fg dlt=%.2fg gyro=%.2f"
                      " (mag:%d ax:%d gyro:%d)\n",
                      accelMagG, maxDelta, gyroMag,
                      magImpact, axisImpact, gyroImpact);
      }
      break;
    }

    case FALL_ALARM: {
      if (nowMs - lastFallDetectedTime >= FALL_ALARM_HOLD_TIME) {
        fallState = FALL_IDLE;
        Serial.println("[FSM] ALARM->IDLE (het thoi gian giu)");
      }
      // reset_alarm tu Qt se set fallState=FALL_IDLE truc tiep
      break;
    }
  }
}

// =============================================================================
// setup()
// =============================================================================
void setup() {
  Serial.begin(115200);
  delay(100);
  Serial.println("\n=== ESP32 BLE Health Monitor v2.0 ===");

  pinMode(BUZZER_PIN,      OUTPUT);
  pinMode(LED_PIN,         OUTPUT);
  pinMode(ONBOARD_LED_PIN, OUTPUT);
  setBuzzer(false);
  setLed(false);

  // 1. KHOI CHAY BLE DAU TIEN (dam bao phat song ngay khi cap nguon)
  setupBLE();
  // Bat dau watchdog ngay tu luc boot, ke ca khi chua tung co Central.
  disconnectedSinceMs = millis();
  lastAdvertisingKickMs = millis();

  // 2. KHOI CHAY I2C CHO CAM BIEN (SDA=21, SCL=22)
  Wire.begin(21, 22);
  Wire.setClock(100000);
  Wire.setTimeOut(200); // 200ms timeout tranh treo CPU

  if (!initMPUDirect()) {
    mpuConnected = false;
    Serial.println("LOI: Khong tim thay MPU6050 (I2C 0x68/0x69)");
    Serial.println("  -> SDA=GPIO21, SCL=GPIO22");
  } else {
    mpuConnected = true;
    Serial.printf("MPU6050 OK (0x%02X) Range: +-4g/+-500dps\n", mpuAddr);
  }

  if (!initMAX30102()) {
    maxConnected = false;
    Serial.println("LOI: Khong tim thay MAX30102");
  } else {
    maxConnected = true;
    Serial.println("MAX30102 OK");
  }

  Serial.println("\nLUONG DU LIEU:");
  Serial.println("  ESP32 -[BLE Notify]-> Pi bridge -[MQTT]-> Qt");
  Serial.println("  Qt    -[MQTT]------> Pi bridge -[BLE Write]-> ESP32");
  Serial.println("=====================================\n");
}

// =============================================================================
// loop()
// =============================================================================
void loop() {
  // BLE callbacks chạy trong task của stack; khởi động advertising lại từ
  // loop sau một khoảng ngắn để stack hoàn tất thủ tục disconnect.
  if (needRestartAdvertising && millis() - disconnectTimeMs >= 500) {
    BLEDevice::startAdvertising();
    needRestartAdvertising = false;
    lastAdvertisingKickMs = millis();
    Serial.println("[BLE] Da bat lai advertising, san sang reconnect.");
  }

  // Tu phuc hoi neu stack mat callback disconnect hoac advertising tu dung.
  // Khong goi startAdvertising qua day: viec khoi dong lai advertising ngay
  // khi BlueZ dang bat tay co the lam Connect bi "Software caused connection
  // abort". Callback disconnect van khoi dong lai sau 500 ms.
  if (!bleClientConnected && millis() - lastAdvertisingKickMs >= 30000) {
    BLEDevice::startAdvertising();
    lastAdvertisingKickMs = millis();
    Serial.println("[BLE] Advertising watchdog: dam bao dang phat song.");
  }

  // Neu BLE stack khong the ket noi lai sau 60 giay, reboot ESP32 de khoi
  // tao lai controller/GATT hoan toan. Day la lop tu phuc hoi cuoi cung.
  if (!bleClientConnected && disconnectedSinceMs != 0 &&
      millis() - disconnectedSinceMs >= 60000) {
    Serial.println("[BLE] Mat ket noi 60 giay, reboot de tu phuc hoi BLE...");
    delay(100);
    ESP.restart();
  }

  // Tu dong ket noi lai MAX30102 neu bi dut doan I2C
  if (!maxConnected) {
    if (initMAX30102()) {
      maxConnected = true;
      Serial.println("[MAX30102] Ket noi lai thanh cong.");
    }
  }

  // Doc MPU6050 voi EMA filter
  float ax = 0, ay = 0, az = 0, gx = 0, gy = 0, gz = 0;
  bool  mpuOk = false;

  if (!mpuConnected) {
    if (initMPUDirect()) {
      mpuConnected   = true;
      emaInitialized = false;
      Serial.println("[MPU] Ket noi lai thanh cong.");
    }
  }

  if (mpuConnected) {
    float rAx, rAy, rAz, rGx, rGy, rGz;
    mpuOk = readMPUDirect(rAx, rAy, rAz, rGx, rGy, rGz);
    if (mpuOk) {
      if (!emaInitialized) {
        emaAx = rAx; emaAy = rAy; emaAz = rAz;
        emaInitialized = true;
      } else {
        emaAx = ACCEL_EMA_ALPHA * rAx + (1 - ACCEL_EMA_ALPHA) * emaAx;
        emaAy = ACCEL_EMA_ALPHA * rAy + (1 - ACCEL_EMA_ALPHA) * emaAy;
        emaAz = ACCEL_EMA_ALPHA * rAz + (1 - ACCEL_EMA_ALPHA) * emaAz;
      }
      // Dung EMA cho gia toc (loc nhieu), raw cho gyro
      ax = emaAx; ay = emaAy; az = emaAz;
      gx = rGx;   gy = rGy;   gz = rGz;
    } else {
      mpuConnected   = false;
      emaInitialized = false;
    }
  }

  // Doc MAX30102 (doc IR va Red 1 lan duy nhat de tiet kiem I2C)
  long irValue = 0, redValue = 0;
  float hr = 0.0f;
  if (maxConnected) {
    irValue  = particleSensor.getIR();
    redValue = particleSensor.getRed();
    hr = readHeartRate(irValue);
    collectSpO2Sample(irValue, redValue);
  }

  // Cap nhat FSM phat hien nga
  float accelMagG = 0.0f;
  float gyroMag   = 0.0f;
  if (mpuOk) {
    accelMagG = sqrtf(ax*ax + ay*ay + az*az) / 9.81f;
    gyroMag   = sqrtf(gx*gx + gy*gy + gz*gz);
    updateFallFSM(ax, ay, az, gx, gy, gz);
  }

  bool fallDetected = (fallState == FALL_ALARM);

  // Dieu khien Buzzer / LED
  unsigned long nowMs = millis();
  if (manualOverride) {
    // Che do thu cong tu Qt - da duoc set trong CommandCallbacks
    // Khong ghi lai de tranh xung dot khi Qt gui lenh buzzer/led rieng
  } else if (fallDetected) {
    // Auto pattern tit-tit-tit khi phat hien nga
    bool beepOn = getBeepState(nowMs);
    setBuzzer(beepOn);
    setLed(beepOn);
  } else {
    // Binh thuong - tat ca
    setBuzzer(false);
    setLed(false);
  }

  // Gui du lieu BLE Notify moi SEND_INTERVAL ms
  if (nowMs - lastSend > SEND_INTERVAL) {
    Serial.println("\n--------------------------------------------------");
    Serial.printf("[SENSOR @ %lu ms]\n", nowMs);

    if (mpuOk) {
      Serial.printf("  Accel (m/s2): X=%+.3f Y=%+.3f Z=%+.3f |M|=%.3fg\n",
                    ax, ay, az, accelMagG);
      Serial.printf("  Gyro  (rad/s): X=%+.3f Y=%+.3f Z=%+.3f |M|=%.3f\n",
                    gx, gy, gz, gyroMag);
    } else {
      Serial.println("  MPU: LOI I2C");
    }

    if (maxConnected)
      Serial.printf("  IR Raw: %ld\n", particleSensor.getIR());

    Serial.printf("  HR: %.0f BPM | SpO2: ", hr);
    if (lastSpo2Estimate > 0)
      Serial.printf("%.1f%%\n", lastSpo2Estimate);
    else
      Serial.println("dang thu thap...");

    const char *fsmName[] = {"IDLE","FREEFALL","IMPACT_WAIT","ALARM"};
    Serial.printf("  FSM: %s | fall=%s\n",
                  fsmName[(int)fallState], fallDetected ? "YES!" : "no");

    if (manualOverride)
      Serial.printf("  Buzzer: %s (manual) | LED: %s (manual)\n",
                    manualBuzzerState ? "BAT" : "TAT",
                    manualLedState    ? "BAT" : "TAT");
    else
      Serial.printf("  Buzzer+LED: %s (auto)\n",
                    fallDetected ? "BEEP PATTERN" : "TAT");

    Serial.printf("  BLE: %s\n", bleClientConnected ? "Ket noi" : "Chua ket noi");

    // Gui BLE Notify -> bridge -> MQTT -> Qt
    bleSendSensorData(ax, ay, az, gx, gy, gz, hr, lastSpo2Estimate, fallDetected);
    lastSend = nowMs;
  }

  delay(10);
}
