/*
 * BleCentralClient — BLE GATT Central cho Qt
 * ===========================================
 * Triển khai thuần Qt Bluetooth LE: scan, kết nối, subscribe Notify,
 * gửi Write xuống ESP32.
 */

#include "blecentralclient.h"

#include <QDebug>
#include <QJsonDocument>
#include <QJsonObject>

// Thời gian scan BLE mỗi lần (ms)
static constexpr int SCAN_TIMEOUT_MS      = 8000;
// Thời gian chờ trước khi tự động scan lại sau mất kết nối (ms)
static constexpr int RECONNECT_DELAY_MS   = 5000;

// =============================================================================
// Constructor / Destructor
// =============================================================================

BleCentralClient::BleCentralClient(QObject *parent)
    : QObject(parent)
{
    // ── Auto-reconnect timer ─────────────────────────────────────────────────
    m_reconnectTimer = new QTimer(this);
    m_reconnectTimer->setSingleShot(true);
    connect(m_reconnectTimer, &QTimer::timeout,
            this, &BleCentralClient::onReconnectTimer);
}

BleCentralClient::~BleCentralClient() {
    m_intentionalDisconnect = true;
    m_reconnectTimer->stop();
    disconnectDevice();
}

// =============================================================================
// Public API
// =============================================================================

void BleCentralClient::startScan() {
    if (m_state == State::Scanning || m_state == State::Connecting ||
        m_state == State::Connected || m_state == State::Discovering) {
        qDebug() << "[BLE] startScan() bỏ qua — đang ở trạng thái:" << static_cast<int>(m_state);
        return;
    }

    m_intentionalDisconnect = false;
    setState(State::Scanning);

    // Tạo mới discovery agent mỗi lần scan để tránh cache cũ
    if (m_discoveryAgent) {
        m_discoveryAgent->deleteLater();
        m_discoveryAgent = nullptr;
    }

    m_discoveryAgent = new QBluetoothDeviceDiscoveryAgent(this);
    m_discoveryAgent->setLowEnergyDiscoveryTimeout(SCAN_TIMEOUT_MS);

    connect(m_discoveryAgent, &QBluetoothDeviceDiscoveryAgent::deviceDiscovered,
            this, &BleCentralClient::onDeviceDiscovered);
    connect(m_discoveryAgent, &QBluetoothDeviceDiscoveryAgent::finished,
            this, &BleCentralClient::onScanFinished);
    connect(m_discoveryAgent,
            QOverload<QBluetoothDeviceDiscoveryAgent::Error>::of(
                &QBluetoothDeviceDiscoveryAgent::errorOccurred),
            this, &BleCentralClient::onScanError);

    m_discoveryAgent->start(QBluetoothDeviceDiscoveryAgent::LowEnergyMethod);
    qDebug() << "[BLE] Bắt đầu scan BLE, tìm:" << BLE_DEVICE_NAME;
}

void BleCentralClient::stopScan() {
    if (m_discoveryAgent && m_discoveryAgent->isActive()) {
        m_discoveryAgent->stop();
        qDebug() << "[BLE] Dừng scan.";
    }
    if (m_state == State::Scanning) {
        setState(State::Idle);
    }
}

void BleCentralClient::disconnectDevice() {
    m_intentionalDisconnect = true;
    m_reconnectTimer->stop();
    stopScan();
    cleanupController();
    setState(State::Idle);
}

void BleCentralClient::sendCommand(const QString &command, bool value) {
    if (!isConnected() || !m_commandChar.isValid()) {
        qWarning() << "[BLE] sendCommand() thất bại: chưa kết nối hoặc COMMAND char không hợp lệ.";
        return;
    }
    if (!m_sensorService) return;

    QJsonObject json;
    json["command"]   = command;
    json["value"]     = value;
    json["device_id"] = "esp32_01";

    QByteArray data = QJsonDocument(json).toJson(QJsonDocument::Compact);
    m_sensorService->writeCharacteristic(m_commandChar, data,
                                         QLowEnergyService::WriteWithoutResponse);
    qDebug() << "[BLE] → Write command:" << data;
}

// =============================================================================
// Discovery Agent Slots
// =============================================================================

void BleCentralClient::onDeviceDiscovered(const QBluetoothDeviceInfo &device) {
    // Lọc chỉ BLE devices
    if (!(device.coreConfigurations() & QBluetoothDeviceInfo::LowEnergyCoreConfiguration))
        return;

    qDebug() << "[BLE] Tìm thấy:" << device.name() << "[" << device.address().toString() << "]";

    if (device.name().contains(BLE_DEVICE_NAME, Qt::CaseInsensitive)) {
        qDebug() << "[BLE] ✅ Đúng thiết bị ESP32! Dừng scan, đang kết nối...";
        m_discoveryAgent->stop();
        connectToDevice(device);
    }
}

void BleCentralClient::onScanFinished() {
    if (m_state == State::Scanning) {
        // Không tìm thấy ESP32 trong lần scan này
        qWarning() << "[BLE] Scan xong, không tìm thấy" << BLE_DEVICE_NAME << ". Thử lại sau" << RECONNECT_DELAY_MS/1000 << "s...";
        setState(State::Disconnected);
        if (!m_intentionalDisconnect) {
            m_reconnectTimer->start(RECONNECT_DELAY_MS);
        }
    }
}

void BleCentralClient::onScanError(QBluetoothDeviceDiscoveryAgent::Error error) {
    QString msg = m_discoveryAgent ? m_discoveryAgent->errorString() : "Unknown";
    qWarning() << "[BLE] Lỗi scan:" << error << "-" << msg;
    emit errorOccurred(QString("BLE Scan lỗi: %1").arg(msg));
    setState(State::Disconnected);
    if (!m_intentionalDisconnect) {
        m_reconnectTimer->start(RECONNECT_DELAY_MS);
    }
}

// =============================================================================
// LE Controller Setup & Slots
// =============================================================================

void BleCentralClient::connectToDevice(const QBluetoothDeviceInfo &device) {
    m_targetDevice = device;
    cleanupController();

    setState(State::Connecting);

    m_controller = QLowEnergyController::createCentral(device, this);
    m_controller->setRemoteAddressType(QLowEnergyController::PublicAddress);

    connect(m_controller, &QLowEnergyController::connected,
            this, &BleCentralClient::onControllerConnected);
    connect(m_controller, &QLowEnergyController::disconnected,
            this, &BleCentralClient::onControllerDisconnected);
    connect(m_controller,
            QOverload<QLowEnergyController::Error>::of(
                &QLowEnergyController::errorOccurred),
            this, &BleCentralClient::onControllerError);
    connect(m_controller, &QLowEnergyController::serviceDiscovered,
            this, &BleCentralClient::onServiceDiscovered);
    connect(m_controller, &QLowEnergyController::discoveryFinished,
            this, &BleCentralClient::onServiceDiscoveryFinished);

    qDebug() << "[BLE] Đang kết nối GATT đến" << device.address().toString() << "...";
    m_controller->connectToDevice();
}

void BleCentralClient::onControllerConnected() {
    qDebug() << "[BLE] GATT connected. Đang discover services...";
    setState(State::Discovering);
    m_controller->discoverServices();
}

void BleCentralClient::onControllerDisconnected() {
    qDebug() << "[BLE] GATT disconnected.";
    m_sensorService = nullptr;
    setState(State::Disconnected);
    emit disconnected();

    if (!m_intentionalDisconnect) {
        qDebug() << "[BLE] Sẽ scan lại sau" << RECONNECT_DELAY_MS/1000 << "s...";
        m_reconnectTimer->start(RECONNECT_DELAY_MS);
    }
}

void BleCentralClient::onControllerError(QLowEnergyController::Error error) {
    QString msg = m_controller ? m_controller->errorString() : "Unknown";
    qWarning() << "[BLE] Controller lỗi:" << error << "-" << msg;
    emit errorOccurred(QString("BLE lỗi: %1").arg(msg));

    if (m_state != State::Connected) {
        setState(State::Disconnected);
        if (!m_intentionalDisconnect) {
            m_reconnectTimer->start(RECONNECT_DELAY_MS);
        }
    }
}

void BleCentralClient::onServiceDiscovered(const QBluetoothUuid &serviceUuid) {
    qDebug() << "[BLE] Service tìm thấy:" << serviceUuid.toString();
}

void BleCentralClient::onServiceDiscoveryFinished() {
    qDebug() << "[BLE] Service discovery hoàn tất. Đang setup Health Monitor Service...";

    if (!m_controller) return;

    QBluetoothUuid targetUuid(BLE_SERVICE_UUID);
    m_sensorService = m_controller->createServiceObject(targetUuid, this);

    if (!m_sensorService) {
        qWarning() << "[BLE] ❌ Không tìm thấy Health Monitor Service UUID:" << BLE_SERVICE_UUID;
        emit errorOccurred("Không tìm thấy BLE Service trên ESP32. Kiểm tra UUID và firmware.");
        if (!m_intentionalDisconnect) {
            m_reconnectTimer->start(RECONNECT_DELAY_MS);
        }
        return;
    }

    connect(m_sensorService, &QLowEnergyService::stateChanged,
            this, &BleCentralClient::onServiceStateChanged);
    connect(m_sensorService, &QLowEnergyService::characteristicChanged,
            this, &BleCentralClient::onCharacteristicChanged);

    m_sensorService->discoverDetails();
}

// =============================================================================
// LE Service Slots
// =============================================================================

void BleCentralClient::onServiceStateChanged(QLowEnergyService::ServiceState newState) {
    qDebug() << "[BLE] Service state:" << newState;

    if (newState == QLowEnergyService::RemoteServiceDiscovered) {
        setupService();
    }
}

void BleCentralClient::setupService() {
    if (!m_sensorService) return;

    // ── Lấy SENSOR_DATA characteristic ──────────────────────────────────────
    m_sensorChar = m_sensorService->characteristic(
        QBluetoothUuid(BLE_SENSOR_UUID));
    if (!m_sensorChar.isValid()) {
        qWarning() << "[BLE] ❌ SENSOR_DATA characteristic không hợp lệ!";
        emit errorOccurred("Không tìm thấy SENSOR_DATA characteristic.");
        return;
    }

    // ── Lấy COMMAND characteristic ───────────────────────────────────────────
    m_commandChar = m_sensorService->characteristic(
        QBluetoothUuid(BLE_COMMAND_UUID));
    if (!m_commandChar.isValid()) {
        qWarning() << "[BLE] ❌ COMMAND characteristic không hợp lệ!";
    }

    // ── Lấy STATUS characteristic (tuỳ chọn) ────────────────────────────────
    m_statusChar = m_sensorService->characteristic(
        QBluetoothUuid(BLE_STATUS_UUID));

    // ── Enable Notify cho SENSOR_DATA ────────────────────────────────────────
    enableNotifications(m_sensorService, m_sensorChar);

    // ── Enable Notify cho STATUS (nếu có) ────────────────────────────────────
    if (m_statusChar.isValid()) {
        enableNotifications(m_sensorService, m_statusChar);
    }

    setState(State::Connected);
    emit connected();
    qDebug() << "[BLE] ✅ Kết nối BLE hoàn tất! Đang nhận dữ liệu cảm biến...";
}

void BleCentralClient::enableNotifications(QLowEnergyService *service,
                                           const QLowEnergyCharacteristic &c) {
    // Ghi CCCD = 0x0001 để bật Notify
    QLowEnergyDescriptor cccd = c.descriptor(
        QBluetoothUuid::DescriptorType::ClientCharacteristicConfiguration);
    if (cccd.isValid()) {
        service->writeDescriptor(cccd, QByteArray::fromHex("0100"));
        qDebug() << "[BLE] Đã bật Notify cho characteristic:" << c.uuid().toString();
    } else {
        qWarning() << "[BLE] CCCD không tìm thấy cho characteristic:" << c.uuid().toString();
    }
}

void BleCentralClient::onCharacteristicChanged(const QLowEnergyCharacteristic &c,
                                               const QByteArray &value) {
    QBluetoothUuid uuid = c.uuid();

    if (uuid == QBluetoothUuid(BLE_SENSOR_UUID)) {
        // ── Nhận dữ liệu cảm biến từ ESP32 ──────────────────────────────────
        QJsonParseError parseErr;
        QJsonDocument doc = QJsonDocument::fromJson(value, &parseErr);
        if (parseErr.error == QJsonParseError::NoError && doc.isObject()) {
            qDebug() << "[BLE] ← Sensor data (" << value.size() << "bytes):" << value.left(80);
            emit sensorDataReceived(doc.object());
        } else {
            qWarning() << "[BLE] JSON parse lỗi:" << parseErr.errorString()
                       << "| Raw:" << value.left(50);
        }

    } else if (uuid == QBluetoothUuid(BLE_STATUS_UUID)) {
        // ── Nhận trạng thái ESP32 ────────────────────────────────────────────
        QJsonParseError parseErr;
        QJsonDocument doc = QJsonDocument::fromJson(value, &parseErr);
        if (parseErr.error == QJsonParseError::NoError && doc.isObject()) {
            QString devId  = doc.object().value("device_id").toString("esp32_01");
            QString status = doc.object().value("status").toString("unknown");
            qDebug() << "[BLE] ← Status:" << devId << "-" << status;
            emit deviceStatusChanged(devId, status);
        }
    }
}

// =============================================================================
// Auto-reconnect Timer
// =============================================================================

void BleCentralClient::onReconnectTimer() {
    if (!m_intentionalDisconnect && m_state != State::Connected &&
        m_state != State::Scanning && m_state != State::Connecting) {
        qDebug() << "[BLE] Auto-reconnect: bắt đầu scan lại...";
        startScan();
    }
}

// =============================================================================
// Helpers
// =============================================================================

void BleCentralClient::setState(State s) {
    if (m_state == s) return;
    m_state = s;
    emit stateChanged(s);
}

void BleCentralClient::cleanupController() {
    if (m_sensorService) {
        // Tắt notify trước khi xóa
        if (m_sensorChar.isValid()) {
            QLowEnergyDescriptor cccd = m_sensorChar.descriptor(
                QBluetoothUuid::DescriptorType::ClientCharacteristicConfiguration);
            if (cccd.isValid()) {
                m_sensorService->writeDescriptor(cccd, QByteArray::fromHex("0000"));
            }
        }
        delete m_sensorService;
        m_sensorService = nullptr;
    }
    if (m_controller) {
        m_controller->disconnectFromDevice();
        delete m_controller;
        m_controller = nullptr;
    }
    m_sensorChar  = QLowEnergyCharacteristic();
    m_commandChar = QLowEnergyCharacteristic();
    m_statusChar  = QLowEnergyCharacteristic();
}
