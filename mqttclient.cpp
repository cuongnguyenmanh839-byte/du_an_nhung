#include "mqttclient.h"

#include <QDebug>
#include <QDateTime>

// ── MQTT 3.1.1 packet type constants ─────────────────────────────────────────
static const quint8 MQTT_CONNECT    = 0x10;
static const quint8 MQTT_CONNACK    = 0x20;
static const quint8 MQTT_PUBLISH    = 0x30;
static const quint8 MQTT_SUBSCRIBE  = 0x82;
static const quint8 MQTT_SUBACK     = 0x90;
static const quint8 MQTT_PINGREQ    = 0xC0;
static const quint8 MQTT_PINGRESP   = 0xD0;
static const quint8 MQTT_DISCONNECT = 0xE0;

static const int KEEP_ALIVE_SEC  = 60;
static const int PING_INTERVAL   = 30000; // ms (< KEEP_ALIVE_SEC*1000)
static const int RECONNECT_DELAY = 5000;  // ms

MqttClient::MqttClient(QObject *parent)
    : QObject(parent)
{
    m_socket = new QTcpSocket(this);
    connect(m_socket, &QTcpSocket::connected,    this, &MqttClient::onSocketConnected);
    connect(m_socket, &QTcpSocket::disconnected, this, &MqttClient::onSocketDisconnected);
    connect(m_socket, &QTcpSocket::readyRead,    this, &MqttClient::onSocketReadyRead);
    connect(m_socket, &QAbstractSocket::errorOccurred,
            this, &MqttClient::onSocketError);

    m_pingTimer = new QTimer(this);
    m_pingTimer->setInterval(PING_INTERVAL);
    connect(m_pingTimer, &QTimer::timeout, this, &MqttClient::onPingTimer);

    m_reconnectTimer = new QTimer(this);
    m_reconnectTimer->setSingleShot(true);
    m_reconnectTimer->setInterval(RECONNECT_DELAY);
    connect(m_reconnectTimer, &QTimer::timeout, this, &MqttClient::onReconnectTimer);
}

MqttClient::~MqttClient()
{
    m_intentionalDisconnect = true;
    disconnectFromHost();
}

// =============================================================================
// PUBLIC API
// =============================================================================
void MqttClient::connectToHost(const QString &host, quint16 port,
                                const QString &clientId)
{
    m_host     = host;
    m_port     = port;
    m_clientId = clientId.isEmpty()
        ? QString("QtMqtt_%1").arg(QDateTime::currentMSecsSinceEpoch() % 10000)
        : clientId;
    m_intentionalDisconnect = false;

    if (m_socket->state() != QAbstractSocket::UnconnectedState) {
        m_socket->abort();
    }

    setState(State::Connecting);
    qDebug() << "[MQTT] Đang kết nối đến" << host << ":" << port;
    m_socket->connectToHost(host, port);
}

void MqttClient::disconnectFromHost()
{
    m_intentionalDisconnect = true;
    m_pingTimer->stop();
    m_reconnectTimer->stop();
    if (m_socket->state() != QAbstractSocket::UnconnectedState) {
        sendDisconnect();
        m_socket->disconnectFromHost();
    }
    setState(State::Disconnected);
}

void MqttClient::subscribe(const QString &topic)
{
    if (!m_subscriptions.contains(topic)) {
        m_subscriptions.append(topic);
    }
    if (isConnected()) {
        sendSubscribePacket(topic, 0);
    }
}

void MqttClient::publish(const QString &topic, const QByteArray &payload)
{
    if (!isConnected()) {
        qWarning() << "[MQTT] publish() gọi khi chưa kết nối, bỏ qua.";
        return;
    }
    sendPublishPacket(topic, payload);
}

void MqttClient::publish(const QString &topic, const QString &payload)
{
    publish(topic, payload.toUtf8());
}

// =============================================================================
// PRIVATE SLOTS
// =============================================================================
void MqttClient::onSocketConnected()
{
    qDebug() << "[MQTT] TCP kết nối thành công, gửi CONNECT packet...";
    m_buffer.clear();
    sendConnectPacket();
}

void MqttClient::onSocketDisconnected()
{
    qDebug() << "[MQTT] TCP ngắt kết nối.";
    m_pingTimer->stop();
    setState(State::Disconnected);
    emit disconnected();

    if (!m_intentionalDisconnect) {
        qDebug() << "[MQTT] Sẽ thử kết nối lại sau" << RECONNECT_DELAY / 1000 << "giây...";
        m_reconnectTimer->start();
    }
}

void MqttClient::onSocketReadyRead()
{
    m_buffer.append(m_socket->readAll());
    processBuffer();
}

void MqttClient::onSocketError(QAbstractSocket::SocketError socketError)
{
    QString msg = m_socket->errorString();
    qWarning() << "[MQTT] Socket lỗi:" << socketError << msg;
    emit errorOccurred(msg);
    // onSocketDisconnected sẽ được gọi ngay sau đó
}

void MqttClient::onPingTimer()
{
    if (isConnected()) {
        sendPingReq();
    }
}

void MqttClient::onReconnectTimer()
{
    if (!m_intentionalDisconnect && !m_host.isEmpty()) {
        qDebug() << "[MQTT] Thử kết nối lại...";
        connectToHost(m_host, m_port, m_clientId);
    }
}

// =============================================================================
// SEND PACKETS
// =============================================================================
void MqttClient::sendConnectPacket()
{
    // Variable header: Protocol Name, Level, Flags, KeepAlive
    QByteArray varHeader;
    varHeader.append(encodeString("MQTT"));       // Protocol Name
    varHeader.append(char(0x04));                 // Protocol Level = 4 (MQTT 3.1.1)
    varHeader.append(char(0x02));                 // Connect Flags: Clean Session
    varHeader.append(char((KEEP_ALIVE_SEC >> 8) & 0xFF));  // Keep Alive MSB
    varHeader.append(char(KEEP_ALIVE_SEC & 0xFF));         // Keep Alive LSB

    // Payload: Client ID
    QByteArray payload;
    payload.append(encodeString(m_clientId));

    QByteArray packet;
    packet.append(char(MQTT_CONNECT));
    packet.append(encodeRemainingLength(varHeader.size() + payload.size()));
    packet.append(varHeader);
    packet.append(payload);

    m_socket->write(packet);
    qDebug() << "[MQTT] → Gửi CONNECT (clientId=" << m_clientId << ")";
}

void MqttClient::sendSubscribePacket(const QString &topic, quint8 qos)
{
    quint16 pid = m_packetId++;
    if (m_packetId == 0) m_packetId = 1;

    QByteArray payload;
    payload.append(char((pid >> 8) & 0xFF));   // Packet ID MSB
    payload.append(char(pid & 0xFF));           // Packet ID LSB
    payload.append(encodeString(topic));        // Topic filter
    payload.append(char(qos));                  // QoS

    QByteArray packet;
    packet.append(char(MQTT_SUBSCRIBE));
    packet.append(encodeRemainingLength(payload.size()));
    packet.append(payload);

    m_socket->write(packet);
    qDebug() << "[MQTT] → Gửi SUBSCRIBE topic=" << topic;
}

void MqttClient::sendPublishPacket(const QString &topic, const QByteArray &message)
{
    // QoS 0: không có packet ID
    QByteArray varHeader;
    varHeader.append(encodeString(topic));

    QByteArray packet;
    packet.append(char(MQTT_PUBLISH));  // Fixed header: PUBLISH, QoS 0
    packet.append(encodeRemainingLength(varHeader.size() + message.size()));
    packet.append(varHeader);
    packet.append(message);

    m_socket->write(packet);
    qDebug() << "[MQTT] → Gửi PUBLISH topic=" << topic
             << "size=" << message.size() << "bytes";
}

void MqttClient::sendPingReq()
{
    QByteArray ping;
    ping.append(char(MQTT_PINGREQ));
    ping.append(char(0x00));
    m_socket->write(ping);
}

void MqttClient::sendDisconnect()
{
    if (m_socket->state() == QAbstractSocket::ConnectedState) {
        QByteArray pkt;
        pkt.append(char(MQTT_DISCONNECT));
        pkt.append(char(0x00));
        m_socket->write(pkt);
    }
}

// =============================================================================
// PARSE INCOMING DATA
// =============================================================================
void MqttClient::processBuffer()
{
    while (!m_buffer.isEmpty()) {
        int consumed = 0;
        if (!tryParsePacket(consumed)) {
            break;  // chưa đủ data, đợi thêm
        }
        m_buffer.remove(0, consumed);
    }
}

bool MqttClient::tryParsePacket(int &consumed)
{
    if (m_buffer.size() < 2) return false;

    quint8 fixedHeader = static_cast<quint8>(m_buffer[0]);
    int offset = 1;

    // Đọc Remaining Length (variable-length encoding)
    int bytesUsed = 0;
    int remainLen = decodeRemainingLength(m_buffer, offset, bytesUsed);
    if (bytesUsed == 0) return false;  // chưa đủ bytes để decode length
    offset += bytesUsed;

    int totalSize = offset + remainLen;
    if (m_buffer.size() < totalSize) return false;  // chưa đủ toàn bộ packet

    quint8 packetType = fixedHeader & 0xF0;

    switch (packetType) {
    case MQTT_CONNACK:
        handleConnAck(m_buffer, offset, remainLen);
        break;
    case MQTT_PUBLISH:
        handlePublish(fixedHeader, m_buffer, offset, remainLen);
        break;
    case MQTT_SUBACK:
        handleSubAck();
        break;
    case MQTT_PINGRESP:
        handlePingResp();
        break;
    default:
        qDebug() << "[MQTT] Packet type không xử lý:" << Qt::hex << packetType;
        break;
    }

    consumed = totalSize;
    return true;
}

void MqttClient::handleConnAck(const QByteArray &data, int offset, int remainLen)
{
    if (remainLen < 2) return;

    quint8 returnCode = static_cast<quint8>(data[offset + 1]);
    if (returnCode == 0x00) {
        qDebug() << "[MQTT] ← CONNACK: Kết nối thành công!";
        setState(State::Connected);

        // Re-subscribe tất cả topics đã đăng ký
        for (const QString &topic : m_subscriptions) {
            sendSubscribePacket(topic, 0);
        }

        m_pingTimer->start();
        emit connected();
    } else {
        static const char *codes[] = {
            "", "Wrong protocol version", "Client ID rejected",
            "Server unavailable", "Bad credentials", "Not authorized"
        };
        QString reason = (returnCode < 6) ? codes[returnCode] : "Unknown";
        qWarning() << "[MQTT] ← CONNACK: Từ chối kết nối, code=" << returnCode
                   << "(" << reason << ")";
        emit errorOccurred(QString("CONNACK rejected: %1").arg(reason));
    }
}

void MqttClient::handlePublish(quint8 fixedHeader,
                                const QByteArray &data, int offset, int remainLen)
{
    Q_UNUSED(fixedHeader)
    if (offset + 2 > (int)data.size()) return;

    // Đọc topic name
    int topicLen = (static_cast<quint8>(data[offset]) << 8)
                 | static_cast<quint8>(data[offset + 1]);
    offset += 2;

    if (offset + topicLen > (int)data.size()) return;
    QString topic = QString::fromUtf8(data.mid(offset, topicLen));
    offset += topicLen;

    // Payload = phần còn lại (QoS 0 không có packet ID)
    int payloadLen = (offset + remainLen) - offset;
    // Tính lại: payload bat đau từ offset ban đầu của packet + topic header
    // remainLen bao gồm cả topicLen header (2 bytes) + topic string + payload
    payloadLen = remainLen - 2 - topicLen;
    if (payloadLen < 0) payloadLen = 0;

    QByteArray payload = data.mid(offset, payloadLen);

    emit messageReceived(topic, payload);
}

void MqttClient::handleSubAck()
{
    qDebug() << "[MQTT] ← SUBACK: Subscribe được xác nhận.";
}

void MqttClient::handlePingResp()
{
    // keep-alive bình thường, không cần làm gì
}

// =============================================================================
// ENCODE HELPERS
// =============================================================================
QByteArray MqttClient::encodeString(const QString &str)
{
    QByteArray utf8 = str.toUtf8();
    QByteArray result;
    result.append(char((utf8.size() >> 8) & 0xFF));
    result.append(char(utf8.size() & 0xFF));
    result.append(utf8);
    return result;
}

QByteArray MqttClient::encodeRemainingLength(int length)
{
    QByteArray result;
    do {
        quint8 encodedByte = length % 128;
        length /= 128;
        if (length > 0) encodedByte |= 0x80;
        result.append(char(encodedByte));
    } while (length > 0);
    return result;
}

int MqttClient::decodeRemainingLength(const QByteArray &data, int offset,
                                       int &bytesUsed)
{
    int multiplier = 1;
    int value      = 0;
    bytesUsed      = 0;

    for (int i = 0; i < 4; ++i) {
        if (offset + i >= data.size()) {
            bytesUsed = 0;  // chưa đủ data
            return 0;
        }
        quint8 encodedByte = static_cast<quint8>(data[offset + i]);
        value += (encodedByte & 0x7F) * multiplier;
        multiplier *= 128;
        bytesUsed++;

        if ((encodedByte & 0x80) == 0) break;  // bit tiếp tục = 0 → kết thúc
    }
    return value;
}

// =============================================================================
// STATE MANAGEMENT
// =============================================================================
void MqttClient::setState(State s)
{
    if (m_state != s) {
        m_state = s;
        emit stateChanged(s);
    }
}
