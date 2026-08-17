#ifndef BLECENTRALCLIENT_H
#define BLECENTRALCLIENT_H

/**
 * BleCentralClient – BLE GATT Central (Client) cho Qt
 * =====================================================
 * Kết nối trực tiếp với ESP32 qua BLE (Bluetooth Low Energy).
 * Thay thế MqttClient trong kiến trúc mới:
 *
 *   ESP32 (BLE Peripheral) ──[BLE Notify]──► BleCentralClient ──► MainWindow
 *                          ◄──[BLE Write]──  BleCentralClient ◄── sendCommand()
 *
 * UUID phải khớp với esp32_client.ino:
 *   Service  : 4fafc201-1fb5-459e-8fcc-c5c9c331914b
 *   SENSOR   : beb5483e-36e1-4688-b7f5-ea07361b26a8  (Read+Notify)
 *   COMMAND  : cba1d466-344c-4be3-ab3f-189f80dd7518  (Write)
 *   STATUS   : d45d7e89-1234-5678-abcd-ef1234567890  (Read+Notify)
 *
 * Yêu cầu trong CMakeLists.txt:
 *   find_package(Qt6 COMPONENTS Bluetooth REQUIRED)
 *   target_link_libraries(... Qt6::Bluetooth)
 */

#include <QObject>
#include <QString>
#include <QByteArray>
#include <QJsonObject>
#include <QTimer>
#include <QBluetoothDeviceInfo>
#include <QBluetoothDeviceDiscoveryAgent>
#include <QLowEnergyController>
#include <QLowEnergyService>
#include <QLowEnergyCharacteristic>
#include <QLowEnergyDescriptor>

// ── BLE UUID (phải khớp với esp32_client.ino) ────────────────────────────────
static const QString BLE_SERVICE_UUID  = "4fafc201-1fb5-459e-8fcc-c5c9c331914b";
static const QString BLE_SENSOR_UUID   = "beb5483e-36e1-4688-b7f5-ea07361b26a8";
static const QString BLE_COMMAND_UUID  = "cba1d466-344c-4be3-ab3f-189f80dd7518";
static const QString BLE_STATUS_UUID   = "d45d7e89-1234-5678-abcd-ef1234567890";
static const QString BLE_DEVICE_NAME   = "ESP32_HealthMonitor";
// ─────────────────────────────────────────────────────────────────────────────

class BleCentralClient : public QObject {
    Q_OBJECT

public:
    enum class State {
        Idle,         // Chưa làm gì
        Scanning,     // Đang scan BLE
        Connecting,   // Đang kết nối GATT
        Discovering,  // Đang discover services
        Connected,    // Đã kết nối và subscribe notify thành công
        Disconnected  // Đã mất kết nối
    };
    Q_ENUM(State)

    explicit BleCentralClient(QObject *parent = nullptr);
    ~BleCentralClient() override;

    // Bắt đầu scan BLE và tự động kết nối khi tìm thấy ESP32
    void startScan();
    // Dừng scan
    void stopScan();
    // Ngắt kết nối BLE
    void disconnectDevice();

    // Gửi lệnh điều khiển xuống ESP32 (JSON: {"command":"buzzer","value":true})
    void sendCommand(const QString &command, bool value);

    // Trạng thái hiện tại
    State state()       const { return m_state; }
    bool  isConnected() const { return m_state == State::Connected; }

signals:
    // Đã kết nối BLE và sẵn sàng nhận dữ liệu
    void connected();
    // Đã ngắt kết nối
    void disconnected();
    // Nhận được dữ liệu cảm biến từ ESP32 (BLE Notify)
    void sensorDataReceived(const QJsonObject &data);
    // Nhận được cập nhật trạng thái ESP32 (online/offline)
    void deviceStatusChanged(const QString &deviceId, const QString &status);
    // Trạng thái client thay đổi
    void stateChanged(BleCentralClient::State newState);
    // Lỗi xảy ra
    void errorOccurred(const QString &errorString);

private slots:
    // ── Discovery Agent ──────────────────────────────────────────────
    void onDeviceDiscovered(const QBluetoothDeviceInfo &device);
    void onScanFinished();
    void onScanError(QBluetoothDeviceDiscoveryAgent::Error error);

    // ── LE Controller ────────────────────────────────────────────────
    void onControllerConnected();
    void onControllerDisconnected();
    void onControllerError(QLowEnergyController::Error error);
    void onServiceDiscovered(const QBluetoothUuid &serviceUuid);
    void onServiceDiscoveryFinished();

    // ── LE Service ───────────────────────────────────────────────────
    void onServiceStateChanged(QLowEnergyService::ServiceState newState);
    void onCharacteristicChanged(const QLowEnergyCharacteristic &c,
                                 const QByteArray &value);

    // ── Auto-reconnect ───────────────────────────────────────────────
    void onReconnectTimer();

private:
    void connectToDevice(const QBluetoothDeviceInfo &device);
    void setupService();
    void enableNotifications(QLowEnergyService *service,
                             const QLowEnergyCharacteristic &c);
    void setState(State s);
    void cleanupController();

    // ── BLE Objects ──────────────────────────────────────────────────
    QBluetoothDeviceDiscoveryAgent *m_discoveryAgent = nullptr;
    QLowEnergyController           *m_controller     = nullptr;
    QLowEnergyService              *m_sensorService  = nullptr;

    QLowEnergyCharacteristic        m_sensorChar;
    QLowEnergyCharacteristic        m_commandChar;
    QLowEnergyCharacteristic        m_statusChar;

    QBluetoothDeviceInfo            m_targetDevice;

    // ── Timers ───────────────────────────────────────────────────────
    QTimer *m_reconnectTimer = nullptr;   // Tự động scan lại sau khi mất kết nối

    // ── State ────────────────────────────────────────────────────────
    State m_state                 = State::Idle;
    bool  m_intentionalDisconnect = false;  // True khi user tự ngắt
};

#endif // BLECENTRALCLIENT_H
