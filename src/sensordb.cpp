#include "sensordb.h"

#include <QSqlQuery>
#include <QSqlError>
#include <QSqlRecord>
#include <QVariant>
#include <QFile>
#include <QTextStream>
#include <QDebug>
#include <QUuid>

SensorDb::SensorDb()
    : m_connName(QUuid::createUuid().toString(QUuid::WithoutBraces))
{
}

SensorDb::~SensorDb()
{
    close();
}

bool SensorDb::open(const QString &filePath)
{
    m_filePath = filePath;

    // Tạo kết nối SQLite với tên duy nhất
    m_db = QSqlDatabase::addDatabase("QSQLITE", m_connName);
    m_db.setDatabaseName(filePath);

    if (!m_db.open()) {
        m_lastError = m_db.lastError().text();
        qWarning() << "[SensorDb] Không mở được database:" << m_lastError;
        return false;
    }

    // Bật WAL mode và busy timeout để ghi nhanh hơn, tránh lock
    QSqlQuery q(m_db);
    q.exec("PRAGMA journal_mode=WAL");
    q.exec("PRAGMA synchronous=NORMAL");
    q.exec("PRAGMA busy_timeout=3000");

    if (!createTableIfNotExists()) {
        return false;
    }

    qDebug() << "[SensorDb] Đã mở database:" << filePath;
    return true;
}

void SensorDb::close()
{
    if (m_db.isOpen()) {
        m_db.close();
    }
    QSqlDatabase::removeDatabase(m_connName);
}

bool SensorDb::isOpen() const
{
    return m_db.isOpen();
}

bool SensorDb::createTableIfNotExists()
{
    QSqlQuery q(m_db);
    bool ok = q.exec(R"(
        CREATE TABLE IF NOT EXISTS sensor_records (
            id            INTEGER PRIMARY KEY AUTOINCREMENT,
            received_at   TEXT    NOT NULL,
            device_id     TEXT    NOT NULL DEFAULT 'esp32_01',
            heart_rate    REAL    NOT NULL DEFAULT 0,
            spo2          REAL    NOT NULL DEFAULT -1,
            accel_x       REAL    NOT NULL DEFAULT 0,
            accel_y       REAL    NOT NULL DEFAULT 0,
            accel_z       REAL    NOT NULL DEFAULT 0,
            gyro_x        REAL    NOT NULL DEFAULT 0,
            gyro_y        REAL    NOT NULL DEFAULT 0,
            gyro_z        REAL    NOT NULL DEFAULT 0,
            fall_detected INTEGER NOT NULL DEFAULT 0
        )
    )");
    if (!ok) {
        m_lastError = q.lastError().text();
        qWarning() << "[SensorDb] Tạo bảng thất bại:" << m_lastError;
        return false;
    }

    // Tạo index để tăng tốc truy vấn theo thời gian
    q.exec("CREATE INDEX IF NOT EXISTS idx_received_at ON sensor_records(received_at DESC)");
    q.exec("CREATE INDEX IF NOT EXISTS idx_device_id   ON sensor_records(device_id)");
    return true;
}

bool SensorDb::insertRecord(const SensorRecord &rec)
{
    if (!m_db.isOpen()) return false;

    QString ts = rec.receivedAt.isEmpty()
        ? QDateTime::currentDateTime().toString("yyyy-MM-dd hh:mm:ss")
        : rec.receivedAt;

    QSqlQuery q(m_db);
    q.prepare(R"(
        INSERT INTO sensor_records
            (received_at, device_id, heart_rate, spo2,
             accel_x, accel_y, accel_z,
             gyro_x, gyro_y, gyro_z, fall_detected)
        VALUES
            (:received_at, :device_id, :heart_rate, :spo2,
             :accel_x, :accel_y, :accel_z,
             :gyro_x, :gyro_y, :gyro_z, :fall_detected)
    )");

    q.bindValue(":received_at",   ts);
    q.bindValue(":device_id",     rec.deviceId.isEmpty() ? "esp32_01" : rec.deviceId);
    q.bindValue(":heart_rate",    rec.heartRate);
    q.bindValue(":spo2",          rec.spo2);
    q.bindValue(":accel_x",       rec.accelX);
    q.bindValue(":accel_y",       rec.accelY);
    q.bindValue(":accel_z",       rec.accelZ);
    q.bindValue(":gyro_x",        rec.gyroX);
    q.bindValue(":gyro_y",        rec.gyroY);
    q.bindValue(":gyro_z",        rec.gyroZ);
    q.bindValue(":fall_detected", rec.fallDetected ? 1 : 0);

    if (!q.exec()) {
        m_lastError = q.lastError().text();
        qWarning() << "[SensorDb] insertRecord thất bại:" << m_lastError;
        return false;
    }
    return true;
}

static SensorRecord rowToRecord(QSqlQuery &q)
{
    SensorRecord r;
    r.id           = q.value("id").toInt();
    r.receivedAt   = q.value("received_at").toString();
    r.deviceId     = q.value("device_id").toString();
    r.heartRate    = q.value("heart_rate").toDouble();
    r.spo2         = q.value("spo2").toDouble();
    r.accelX       = q.value("accel_x").toDouble();
    r.accelY       = q.value("accel_y").toDouble();
    r.accelZ       = q.value("accel_z").toDouble();
    r.gyroX        = q.value("gyro_x").toDouble();
    r.gyroY        = q.value("gyro_y").toDouble();
    r.gyroZ        = q.value("gyro_z").toDouble();
    r.fallDetected = q.value("fall_detected").toInt() != 0;
    return r;
}

QList<SensorRecord> SensorDb::queryRecent(int limit) const
{
    QList<SensorRecord> result;
    if (!m_db.isOpen()) return result;

    QSqlQuery q(m_db);
    q.prepare("SELECT * FROM sensor_records ORDER BY id DESC LIMIT :limit");
    q.bindValue(":limit", limit);
    if (q.exec()) {
        while (q.next()) {
            result.append(rowToRecord(q));
        }
    }
    return result;
}

QList<SensorRecord> SensorDb::queryByDateRange(const QDateTime &from,
                                                const QDateTime &to) const
{
    QList<SensorRecord> result;
    if (!m_db.isOpen()) return result;

    QSqlQuery q(m_db);
    q.prepare("SELECT * FROM sensor_records WHERE received_at >= :from AND received_at <= :to ORDER BY id DESC");
    q.bindValue(":from", from.toString("yyyy-MM-dd hh:mm:ss"));
    q.bindValue(":to",   to.toString("yyyy-MM-dd hh:mm:ss"));
    if (q.exec()) {
        while (q.next()) {
            result.append(rowToRecord(q));
        }
    }
    return result;
}

QList<SensorRecord> SensorDb::queryByDevice(const QString &deviceId, int limit) const
{
    QList<SensorRecord> result;
    if (!m_db.isOpen()) return result;

    QSqlQuery q(m_db);
    q.prepare("SELECT * FROM sensor_records WHERE device_id = :dev ORDER BY id DESC LIMIT :limit");
    q.bindValue(":dev",   deviceId);
    q.bindValue(":limit", limit);
    if (q.exec()) {
        while (q.next()) {
            result.append(rowToRecord(q));
        }
    }
    return result;
}

DbStats SensorDb::queryStats() const
{
    DbStats stats;
    if (!m_db.isOpen()) return stats;

    QSqlQuery q(m_db);
    if (q.exec(R"(
        SELECT
            COUNT(*)                                    AS total,
            SUM(fall_detected)                          AS falls,
            ROUND(AVG(CASE WHEN heart_rate > 0 THEN heart_rate END), 1) AS avg_hr,
            ROUND(AVG(CASE WHEN spo2 > 0      THEN spo2      END), 1) AS avg_spo2,
            ROUND(MAX(ABS(accel_x) + ABS(accel_y) + ABS(accel_z)) / 9.81, 2) AS max_accel,
            ROUND(MIN(CASE WHEN heart_rate > 0 THEN heart_rate END), 1) AS min_hr,
            ROUND(MAX(heart_rate), 1)                   AS max_hr
        FROM sensor_records
    )") && q.next()) {
        stats.totalRecords = q.value("total").toInt();
        stats.fallCount    = q.value("falls").toInt();
        stats.avgHr        = q.value("avg_hr").toDouble();
        stats.avgSpo2      = q.value("avg_spo2").toDouble();
        stats.maxAccel     = q.value("max_accel").toDouble();
        stats.minHr        = q.value("min_hr").toDouble();
        stats.maxHr        = q.value("max_hr").toDouble();
    }
    return stats;
}

int SensorDb::pruneOldRecords(int keepDays)
{
    if (!m_db.isOpen()) return 0;

    QString cutoff = QDateTime::currentDateTime()
                         .addDays(-keepDays)
                         .toString("yyyy-MM-dd hh:mm:ss");

    QSqlQuery q(m_db);
    q.prepare("DELETE FROM sensor_records WHERE received_at < :cutoff");
    q.bindValue(":cutoff", cutoff);
    q.exec();
    int removed = q.numRowsAffected();
    if (removed > 0) {
        QSqlQuery vac(m_db);
        vac.exec("VACUUM");
        qDebug() << "[SensorDb] Đã xóa" << removed << "bản ghi cũ hơn" << keepDays << "ngày.";
    }
    return removed;
}

int SensorDb::totalCount() const
{
    if (!m_db.isOpen()) return 0;
    QSqlQuery q(m_db);
    if (q.exec("SELECT COUNT(*) FROM sensor_records") && q.next()) {
        return q.value(0).toInt();
    }
    return 0;
}

bool SensorDb::exportToCsv(const QString &csvPath) const
{
    if (!m_db.isOpen()) return false;

    QFile file(csvPath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        qWarning() << "[SensorDb] Không mở được file CSV:" << csvPath;
        return false;
    }

    QTextStream out(&file);
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    out.setEncoding(QStringConverter::Utf8);
#else
    out.setCodec("UTF-8");
#endif

    // Header
    out << "ID,Thời gian,Thiết bị,Nhịp tim (BPM),SpO2 (%)"
        << ",Accel X,Accel Y,Accel Z"
        << ",Gyro X,Gyro Y,Gyro Z"
        << ",Té ngã\n";

    QSqlQuery q(m_db);
    q.exec("SELECT * FROM sensor_records ORDER BY id ASC");
    while (q.next()) {
        out << q.value("id").toInt() << ","
            << q.value("received_at").toString() << ","
            << q.value("device_id").toString() << ","
            << q.value("heart_rate").toDouble() << ","
            << q.value("spo2").toDouble() << ","
            << q.value("accel_x").toDouble() << ","
            << q.value("accel_y").toDouble() << ","
            << q.value("accel_z").toDouble() << ","
            << q.value("gyro_x").toDouble() << ","
            << q.value("gyro_y").toDouble() << ","
            << q.value("gyro_z").toDouble() << ","
            << (q.value("fall_detected").toInt() ? "Có" : "Không") << "\n";
    }
    file.close();
    qDebug() << "[SensorDb] Xuất CSV thành công:" << csvPath;
    return true;
}
