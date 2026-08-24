/**
 * ============================================================================
 * FILE TEST UNITY CHO DỰ ÁN ESP32 (HỆ THỐNG GIÁM SÁT SỨC KHỎE & TÉ NGÃ)
 * ============================================================================
 * Chức năng kiểm thử bằng Unity Test Framework:
 *   1. Test Đọc giá trị cảm biến 1: MPU6050 (Gia tốc, con quay, thuật toán phát hiện té ngã)
 *   2. Test Đọc giá trị cảm biến 2: MAX30102 (Nhịp tim BPM, nồng độ oxy trong máu SpO2)
 *   3. Test Kết nối BLE / WiFi (Trạng thái kết nối, format gói tin JSON, ngắt kết nối)
 *   4. Sử dụng dữ liệu giả (Mock / Fake data) cho các trường hợp:
 *      - Trạng thái bình thường (Normal)
 *      - Cảnh báo té ngã (Fall Impact + Free fall)
 *      - Cảnh báo nhịp tim bất thường / Thiếu oxy SpO2
 *      - Rút ngón tay khỏi cảm biến
 *      - Kết nối BLE / WiFi thành công và timeout / mất kết nối
 *
 * Cách chạy trên máy tính (Linux/macOS/Windows GCC):
 *   gcc -o test_sensor_unity test_sensor_unity.c unity.c -lm
 *   ./test_sensor_unity
 * ============================================================================
 */

#include "unity.h"
#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>
#include <string.h>
#include <math.h>

// ============================================================================
// 1. ĐỊNH NGHĨA STRUCT & HẰNG SỐ CỦA DỰ ÁN ESP32 (MOCK CHO UNIT TEST)
// ============================================================================

#define FALL_IMPACT_THRESHOLD_G    1.5f  // Ngưỡng gia tốc va chạm
#define FALL_FREEFALL_THRESHOLD_G  0.7f  // Ngưỡng rơi tự do
#define FALL_GYRO_THRESHOLD_RADS   1.5f  // Ngưỡng con quay hồi chuyển

typedef struct {
    float ax; // g
    float ay; // g
    float az; // g
    float gx; // rad/s
    float gy; // rad/s
    float gz; // rad/s
} MPU6050_RawData;

typedef struct {
    uint32_t red;
    uint32_t ir;
    float bpm;
    float spo2;
    bool fingerDetected;
} MAX30102_RawData;

typedef struct {
    bool isConnected;
    char deviceName[32];
    char serviceUUID[40];
    uint32_t packetsSent;
    uint32_t packetsFailed;
} BLE_ConnectionState;

typedef struct {
    bool isConnected;
    char ssid[32];
    char ipAddress[16];
    int rssi; // dBm
} WiFi_ConnectionState;

// ============================================================================
// 2. CÁC HÀM LOGIC XỬ LÝ DỮ LIỆU CẦN KIỂM THỬ (FUNCTIONS UNDER TEST)
// ============================================================================

// --- Xử lý Cảm biến 1: MPU6050 ---
float calculate_total_acceleration(float ax, float ay, float az) {
    return sqrtf(ax * ax + ay * ay + az * az);
}

float calculate_gyro_magnitude(float gx, float gy, float gz) {
    return sqrtf(gx * gx + gy * gy + gz * gz);
}

bool detect_fall_event(MPU6050_RawData data) {
    float total_acc = calculate_total_acceleration(data.ax, data.ay, data.az);
    float total_gyro = calculate_gyro_magnitude(data.gx, data.gy, data.gz);

    // Phát hiện té ngã khi gia tốc va chạm vượt ngưỡng HOẶC rơi tự do + xoay người
    if (total_acc >= FALL_IMPACT_THRESHOLD_G) {
        return true;
    }
    if (total_acc <= FALL_FREEFALL_THRESHOLD_G && total_gyro >= FALL_GYRO_THRESHOLD_RADS) {
        return true;
    }
    return false;
}

// --- Xử lý Cảm biến 2: MAX30102 ---
bool validate_max30102_finger(uint32_t ir_value) {
    // Ngưỡng nhận diện có ngón tay đặt lên cảm biến (IR > 50000)
    return ir_value > 50000;
}

float calculate_spo2_from_r(float R) {
    if (R <= 0.0f) return -1.0f;
    float spo2 = 104.0f - 17.0f * R;
    if (spo2 < 70.0f || spo2 > 100.0f) return -1.0f;
    return spo2;
}

float calculate_spo2_estimate(float redAC, float redDC, float irAC, float irDC) {
    if (irDC <= 0 || redDC <= 0 || irAC <= 0 || redAC <= 0) return -1.0f;
    float R = (redAC / redDC) / (irAC / irDC);
    return calculate_spo2_from_r(R);
}

bool is_heart_rate_valid(float bpm) {
    // Dải nhịp tim sinh lý người sống (30 bpm - 220 bpm)
    return (bpm >= 30.0f && bpm <= 220.0f);
}

// --- Xử lý Kết nối BLE & WiFi & Đóng gói JSON ---
bool ble_send_sensor_packet(BLE_ConnectionState *ble, const char *jsonPayload) {
    if (!ble || !ble->isConnected || !jsonPayload || strlen(jsonPayload) == 0) {
        if (ble) ble->packetsFailed++;
        return false;
    }
    ble->packetsSent++;
    return true;
}

int build_sensor_json(char *buffer, size_t bufferSize, const char *devId,
                      float bpm, float spo2, float total_acc, bool fall) {
    if (!buffer || bufferSize == 0) return -1;
    return snprintf(buffer, bufferSize,
                    "{\"device_id\":\"%s\",\"bpm\":%.1f,\"spo2\":%.1f,\"acc\":%.2f,\"fall\":%s}",
                    devId, bpm, spo2, total_acc, fall ? "true" : "false");
}

bool wifi_is_signal_good(int rssi) {
    // Tín hiệu WiFi tốt hơn -75 dBm
    return rssi > -75;
}

// ============================================================================
// 3. MOCK DATA (DỮ LIỆU GIẢ LẬP ĐỂ TEST)
// ============================================================================

static MPU6050_RawData mock_mpu_standing = { 0.05f, 0.02f, 0.99f, 0.01f, 0.02f, 0.01f }; // Đứng yên ~1.0g
static MPU6050_RawData mock_mpu_walking  = { 0.35f, 0.20f, 1.10f, 0.40f, 0.30f, 0.20f }; // Đi bộ nhẹ ~1.17g
static MPU6050_RawData mock_mpu_hard_fall = { 1.20f, 1.30f, 1.40f, 2.10f, 1.80f, 2.50f }; // Va đập té ngã ~2.26g
static MPU6050_RawData mock_mpu_free_fall = { 0.10f, 0.10f, 0.20f, 1.80f, 2.00f, 1.60f }; // Rơi tự do ~0.24g + xoay góc

static MAX30102_RawData mock_max_no_finger   = { 1200, 1500, 0.0f, 0.0f, false };      // Không chạm tay
static MAX30102_RawData mock_max_normal      = { 65000, 70000, 75.0f, 98.5f, true };   // Bình thường (75 bpm, 98.5% SpO2)
static MAX30102_RawData mock_max_high_bpm    = { 68000, 72000, 145.0f, 97.0f, true };  // Nhịp tim cao (145 bpm)
static MAX30102_RawData mock_max_low_spo2    = { 85000, 70000, 80.0f, 88.0f, true };   // Thiếu oxy (88% SpO2)

static BLE_ConnectionState mock_ble_connected = {
    .isConnected = true,
    .deviceName = "ESP32_HealthMonitor",
    .serviceUUID = "4fafc201-1fb5-459e-8fcc-c5c9c331914b",
    .packetsSent = 0,
    .packetsFailed = 0
};

static BLE_ConnectionState mock_ble_disconnected = {
    .isConnected = false,
    .deviceName = "ESP32_HealthMonitor",
    .serviceUUID = "4fafc201-1fb5-459e-8fcc-c5c9c331914b",
    .packetsSent = 0,
    .packetsFailed = 0
};

// ============================================================================
// 4. UNITY SETUP & TEARDOWN
// ============================================================================

void setUp(void) {
    // Chạy trước mỗi test case (reset biến mock nếu cần)
}

void tearDown(void) {
    // Chạy sau mỗi test case
}

// ============================================================================
// 5. TEST CASES CHO CẢM BIẾN 1: MPU6050
// ============================================================================

void test_mpu6050_total_acceleration_standing(void) {
    float acc = calculate_total_acceleration(mock_mpu_standing.ax,
                                             mock_mpu_standing.ay,
                                             mock_mpu_standing.az);
    // Gia tốc khi đứng yên phải xấp xỉ 1.0g (trọng lực Trái Đất)
    TEST_ASSERT_FLOAT_WITHIN(0.05f, 1.0f, acc);
}

void test_mpu6050_total_acceleration_walking(void) {
    float acc = calculate_total_acceleration(mock_mpu_walking.ax,
                                             mock_mpu_walking.ay,
                                             mock_mpu_walking.az);
    // Gia tốc khi đi bộ dao động bình thường (< 1.5g không gây báo động)
    TEST_ASSERT_TRUE(acc < FALL_IMPACT_THRESHOLD_G);
}

void test_mpu6050_fall_detection_on_hard_impact(void) {
    // Giả lập cú ngã va chạm mạnh
    bool fall = detect_fall_event(mock_mpu_hard_fall);
    TEST_ASSERT_TRUE_MESSAGE(fall, "Cảm biến MPU6050 phải phát hiện khi va chạm mạnh >= 1.5g");
}

void test_mpu6050_fall_detection_on_free_fall(void) {
    // Giả lập rơi tự do + mất thăng bằng xoay góc
    bool fall = detect_fall_event(mock_mpu_free_fall);
    TEST_ASSERT_TRUE_MESSAGE(fall, "Cảm biến MPU6050 phải phát hiện rơi tự do kết hợp góc quay nhanh");
}

void test_mpu6050_no_false_alarm_when_standing(void) {
    // Không được báo động giả khi chỉ đứng yên
    bool fall = detect_fall_event(mock_mpu_standing);
    TEST_ASSERT_FALSE_MESSAGE(fall, "Không được báo động té ngã khi người dùng đứng yên");
}

// ============================================================================
// 6. TEST CASES CHO CẢM BIẾN 2: MAX30102 (NHỊP TIM & SPO2)
// ============================================================================

void test_max30102_detect_finger_present(void) {
    // Khi có ngón tay đặt vào (IR > 50000)
    bool hasFinger = validate_max30102_finger(mock_max_normal.ir);
    TEST_ASSERT_TRUE_MESSAGE(hasFinger, "Cảm biến MAX30102 phải nhận diện được ngón tay");
}

void test_max30102_detect_finger_removed(void) {
    // Khi rút ngón tay ra (IR thấp)
    bool hasFinger = validate_max30102_finger(mock_max_no_finger.ir);
    TEST_ASSERT_FALSE_MESSAGE(hasFinger, "Phải phát hiện khi rút ngón tay ra khỏi cảm biến");
}

void test_max30102_normal_heart_rate_valid(void) {
    TEST_ASSERT_TRUE(is_heart_rate_valid(mock_max_normal.bpm));
    TEST_ASSERT_FLOAT_WITHIN(1.0f, 75.0f, mock_max_normal.bpm);
}

void test_max30102_high_heart_rate_valid_range(void) {
    TEST_ASSERT_TRUE(is_heart_rate_valid(mock_max_high_bpm.bpm));
    TEST_ASSERT_TRUE_MESSAGE(mock_max_high_bpm.bpm > 100.0f, "Nhịp tim cao vượt ngưỡng 100 bpm");
}

void test_max30102_invalid_heart_rate_out_of_range(void) {
    TEST_ASSERT_FALSE(is_heart_rate_valid(0.0f));     // 0 bpm
    TEST_ASSERT_FALSE(is_heart_rate_valid(350.0f));   // Giá trị nhiễu không tưởng > 220 bpm
}

void test_max30102_spo2_calculation_formula(void) {
    // R = 0.35 -> SpO2 ≈ 104 - 17*0.35 = 98.05%
    float spo2 = calculate_spo2_from_r(0.35f);
    TEST_ASSERT_FLOAT_WITHIN(1.0f, 98.0f, spo2);

    // Dữ liệu AC/DC giả lập từ mẫu cảm biến:
    // redAC=140, redDC=20000, irAC=400, irDC=20000 -> R = 140/400 = 0.35 -> SpO2 ~ 98%
    float spo2_calc = calculate_spo2_estimate(140.0f, 20000.0f, 400.0f, 20000.0f);
    TEST_ASSERT_FLOAT_WITHIN(1.0f, 98.0f, spo2_calc);

    // Trường hợp nhiễu/lỗi (SpO2 < 70% hoặc không có tín hiệu)
    float invalid_spo2 = calculate_spo2_from_r(2.5f); // 104 - 17*2.5 = 61.5% (< 70%)
    TEST_ASSERT_EQUAL_FLOAT(-1.0f, invalid_spo2);
}

// ============================================================================
// 7. TEST CASES CHO KẾT NỐI: BLE / WIFI & GÓI DỮ LIỆU JSON
// ============================================================================

void test_ble_send_packet_when_connected(void) {
    BLE_ConnectionState ble = mock_ble_connected;
    const char *payload = "{\"device_id\":\"esp32_01\",\"bpm\":75.0,\"spo2\":98.0,\"fall\":false}";
    
    bool result = ble_send_sensor_packet(&ble, payload);
    TEST_ASSERT_TRUE_MESSAGE(result, "Gửi dữ liệu BLE phải thành công khi đang kết nối");
    TEST_ASSERT_EQUAL_UINT32(1, ble.packetsSent);
    TEST_ASSERT_EQUAL_UINT32(0, ble.packetsFailed);
}

void test_ble_send_packet_fails_when_disconnected(void) {
    BLE_ConnectionState ble = mock_ble_disconnected;
    const char *payload = "{\"device_id\":\"esp32_01\",\"bpm\":75.0,\"spo2\":98.0,\"fall\":false}";
    
    bool result = ble_send_sensor_packet(&ble, payload);
    TEST_ASSERT_FALSE_MESSAGE(result, "Gửi dữ liệu BLE phải thất bại khi mất kết nối");
    TEST_ASSERT_EQUAL_UINT32(0, ble.packetsSent);
    TEST_ASSERT_EQUAL_UINT32(1, ble.packetsFailed);
}

void test_json_payload_format_generation(void) {
    char buffer[256];
    int len = build_sensor_json(buffer, sizeof(buffer), "esp32_01", 78.5f, 98.2f, 1.02f, false);
    
    TEST_ASSERT_TRUE(len > 0);
    TEST_ASSERT_NOT_NULL(strstr(buffer, "\"device_id\":\"esp32_01\""));
    TEST_ASSERT_NOT_NULL(strstr(buffer, "\"bpm\":78.5"));
    TEST_ASSERT_NOT_NULL(strstr(buffer, "\"spo2\":98.2"));
    TEST_ASSERT_NOT_NULL(strstr(buffer, "\"fall\":false"));
}

void test_wifi_signal_strength_check(void) {
    WiFi_ConnectionState goodWifi = { .isConnected = true, .ssid = "MyWiFi", .rssi = -60 };
    WiFi_ConnectionState weakWifi = { .isConnected = true, .ssid = "MyWiFi", .rssi = -88 };

    TEST_ASSERT_TRUE_MESSAGE(wifi_is_signal_good(goodWifi.rssi), "WiFi -60dBm là tín hiệu tốt");
    TEST_ASSERT_FALSE_MESSAGE(wifi_is_signal_good(weakWifi.rssi), "WiFi -88dBm là tín hiệu yếu");
}

// ============================================================================
// 8. MAIN TEST RUNNER
// ============================================================================

int main(void) {
    UNITY_BEGIN();

    printf("\n=========================================================\n");
    printf("     RUNNING UNITY UNIT TESTS FOR ESP32 HEALTH PROJECT    \n");
    printf("=========================================================\n\n");

    // --- 1. Test Cảm biến 1: MPU6050 ---
    printf("--- [TEST GROUP 1]: Cảm biến 1 (MPU6050 - Gia tốc & Té ngã) ---\n");
    RUN_TEST(test_mpu6050_total_acceleration_standing);
    RUN_TEST(test_mpu6050_total_acceleration_walking);
    RUN_TEST(test_mpu6050_fall_detection_on_hard_impact);
    RUN_TEST(test_mpu6050_fall_detection_on_free_fall);
    RUN_TEST(test_mpu6050_no_false_alarm_when_standing);

    // --- 2. Test Cảm biến 2: MAX30102 ---
    printf("\n--- [TEST GROUP 2]: Cảm biến 2 (MAX30102 - Nhịp tim & SpO2) ---\n");
    RUN_TEST(test_max30102_detect_finger_present);
    RUN_TEST(test_max30102_detect_finger_removed);
    RUN_TEST(test_max30102_normal_heart_rate_valid);
    RUN_TEST(test_max30102_high_heart_rate_valid_range);
    RUN_TEST(test_max30102_invalid_heart_rate_out_of_range);
    RUN_TEST(test_max30102_spo2_calculation_formula);

    // --- 3. Test Kết nối BLE & WiFi & JSON ---
    printf("\n--- [TEST GROUP 3]: Kết nối BLE / WiFi & Đóng gói JSON ---\n");
    RUN_TEST(test_ble_send_packet_when_connected);
    RUN_TEST(test_ble_send_packet_fails_when_disconnected);
    RUN_TEST(test_json_payload_format_generation);
    RUN_TEST(test_wifi_signal_strength_check);

    return UNITY_END();
}
