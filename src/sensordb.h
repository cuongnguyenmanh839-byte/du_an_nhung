#ifndef SENSORDB_H
#define SENSORDB_H

/**
 * SensorDb – Lớp quản lý cơ sở dữ liệu SQLite local cho ứng dụng Qt
 * ===================================================================
 * Lưu trữ toàn bộ dữ liệu cảm biến nhận từ ESP32 (qua Flask Server)
 * vào file SQLite ngay trên Raspberry Pi, không phụ thuộc mạng.
 *
 * Bảng: sensor_records
 *   id, received_at, device_id,
 *   heart_rate, spo2,
 *   accel_x, accel_y, accel_z,
 *   gyro_x, gyro_y, gyro_z,
 *   fall_detected
 */

#include <QString>
#include <QSqlDatabase>
#include <QList>
#include <QDateTime>

// Struct đại diện cho một bản ghi cảm biến
struct SensorRecord {
    int     id           = 0;
    QString receivedAt;
    QString deviceId;
    double  heartRate    = 0.0;
    double  spo2         = -1.0;
    double  accelX       = 0.0;
    double  accelY       = 0.0;
    double  accelZ       = 0.0;
    double  gyroX        = 0.0;
    double  gyroY        = 0.0;
    double  gyroZ        = 0.0;
    bool    fallDetected = false;
};

// Struct thống kê tổng hợp
struct DbStats {
    int    totalRecords = 0;
    int    fallCount    = 0;
    double avgHr        = 0.0;
    double avgSpo2      = 0.0;
    double maxAccel     = 0.0;
    double minHr        = 0.0;
    double maxHr        = 0.0;
};

class SensorDb {
public:
    SensorDb();
    ~SensorDb();

    // Mở (hoặc tạo mới) file database
    bool open(const QString &filePath);

    // Đóng kết nối database
    void close();

    // Kiểm tra trạng thái kết nối
    bool isOpen() const;

    // Lấy đường dẫn file database hiện tại
    QString filePath() const { return m_filePath; }

    // Lấy thông báo lỗi gần nhất
    QString lastError() const { return m_lastError; }

    // ── Ghi dữ liệu ──────────────────────────────────────────────────
    // Lưu một bản ghi cảm biến mới, trả về true nếu thành công
    bool insertRecord(const SensorRecord &rec);

    // ── Đọc dữ liệu ──────────────────────────────────────────────────
    // Lấy N bản ghi mới nhất (mặc định 100)
    QList<SensorRecord> queryRecent(int limit = 100) const;

    // Lấy bản ghi theo khoảng thời gian
    QList<SensorRecord> queryByDateRange(const QDateTime &from,
                                         const QDateTime &to) const;

    // Lấy bản ghi theo device_id
    QList<SensorRecord> queryByDevice(const QString &deviceId,
                                       int limit = 100) const;

    // ── Thống kê ─────────────────────────────────────────────────────
    DbStats queryStats() const;

    // ── Bảo trì ──────────────────────────────────────────────────────
    // Xóa các bản ghi cũ hơn keepDays ngày
    int pruneOldRecords(int keepDays = 30);

    // Tổng số bản ghi hiện có trong DB
    int totalCount() const;

    // Xuất toàn bộ dữ liệu ra file CSV
    bool exportToCsv(const QString &csvPath) const;

private:
    bool createTableIfNotExists();

    QSqlDatabase m_db;
    QString      m_filePath;
    QString      m_lastError;
    QString      m_connName;  // tên kết nối duy nhất tránh xung đột
};

#endif // SENSORDB_H
