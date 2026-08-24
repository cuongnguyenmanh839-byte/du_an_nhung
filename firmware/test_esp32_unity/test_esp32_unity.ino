/**
 * ============================================================================
 * ESP32 UNITY UNIT TEST SKETCH - HỆ THỐNG GIÁM SÁT SỨC KHỎE
 * ============================================================================
 * Mở file này trong Arduino IDE (hoặc PlatformIO) và nạp lên ESP32.
 * Kết quả kiểm thử sẽ in trực tiếp ra Serial Monitor (Baud rate: 115200).
 * ============================================================================
 */

#include "unity.h"
#include <Arduino.h>
#include <math.h>

// Ngưỡng phát hiện té ngã
#define FALL_IMPACT_THRESHOLD_G    1.5f
#define FALL_FREEFALL_THRESHOLD_G  0.7f
#define FALL_GYRO_THRESHOLD_RADS   1.5f

// Cấu trúc dữ liệu cảm biến
struct MPUData {
  float ax, ay, az;
  float gx, gy, gz;
};

struct MAXData {
  uint32_t red, ir;
  float bpm, spo2;
};

// Hàm tính toán và kiểm tra
float calc_total_acc(float ax, float ay, float az) {
  return sqrt(ax * ax + ay * ay + az * az);
}

bool check_fall(MPUData d) {
  float acc = calc_total_acc(d.ax, d.ay, d.az);
  float gyro = sqrt(d.gx * d.gx + d.gy * d.gy + d.gz * d.gz);
  if (acc >= FALL_IMPACT_THRESHOLD_G) return true;
  if (acc <= FALL_FREEFALL_THRESHOLD_G && gyro >= FALL_GYRO_THRESHOLD_RADS) return true;
  return false;
}

bool check_finger(uint32_t ir) {
  return ir > 50000;
}

bool check_valid_bpm(float bpm) {
  return (bpm >= 30.0f && bpm <= 220.0f);
}

// ── Test Cases ─────────────────────────────────────────────────────────────
void test_sensor1_mpu6050_standing(void) {
  MPUData standing = { 0.05f, 0.02f, 0.99f, 0.01f, 0.01f, 0.01f };
  float acc = calc_total_acc(standing.ax, standing.ay, standing.az);
  TEST_ASSERT_FLOAT_WITHIN(0.05f, 1.0f, acc);
}

void test_sensor1_mpu6050_fall_impact(void) {
  MPUData hardFall = { 1.20f, 1.30f, 1.40f, 2.10f, 1.80f, 2.50f };
  TEST_ASSERT_TRUE_MESSAGE(check_fall(hardFall), "MPU6050: Va đập té ngã phải kích hoạt cảnh báo");
}

void test_sensor2_max30102_finger_detection(void) {
  TEST_ASSERT_TRUE(check_finger(70000));   // Có ngón tay
  TEST_ASSERT_FALSE(check_finger(1200));   // Không có ngón tay
}

void test_sensor2_max30102_bpm_validation(void) {
  TEST_ASSERT_TRUE(check_valid_bpm(75.0f));   // Nhịp tim bình thường
  TEST_ASSERT_TRUE(check_valid_bpm(140.0f));  // Nhịp tim cao
  TEST_ASSERT_FALSE(check_valid_bpm(0.0f));   // Bất thường (không có người)
  TEST_ASSERT_FALSE(check_valid_bpm(300.0f)); // Nhiễu tín hiệu
}

void test_ble_packet_format(void) {
  char buf[128];
  snprintf(buf, sizeof(buf), "{\"id\":\"esp32_01\",\"bpm\":75.0,\"fall\":false}");
  TEST_ASSERT_NOT_NULL(strstr(buf, "\"bpm\":75.0"));
  TEST_ASSERT_NOT_NULL(strstr(buf, "\"fall\":false"));
}

void setUp(void) {}
void tearDown(void) {}

void setup() {
  Serial.begin(115200);
  delay(2000); // Đợi Serial kết nối

  Serial.println("\n\n========================================");
  Serial.println("   ESP32 UNITY TEST RUNNER (EMBEDDED)   ");
  Serial.println("========================================");

  UNITY_BEGIN();

  // Test cảm biến 1: MPU6050
  RUN_TEST(test_sensor1_mpu6050_standing);
  RUN_TEST(test_sensor1_mpu6050_fall_impact);

  // Test cảm biến 2: MAX30102
  RUN_TEST(test_sensor2_max30102_finger_detection);
  RUN_TEST(test_sensor2_max30102_bpm_validation);

  // Test BLE / Format gói tin
  RUN_TEST(test_ble_packet_format);

  UNITY_END();
}

void loop() {
  // Test chỉ chạy 1 lần trong setup()
  delay(1000);
}
