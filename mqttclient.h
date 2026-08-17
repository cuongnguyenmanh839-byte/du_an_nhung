#ifndef MQTTCLIENT_H
#define MQTTCLIENT_H

/**
 * MqttClient – Lightweight MQTT 3.1.1 client cho Qt (không cần Qt6::Mqtt)
 * =========================================================================
 * Triển khai thuần bằng QTcpSocket + xử lý protocol MQTT 3.1.1 thủ công.
 * Hỗ trợ: CONNECT, DISCONNECT, SUBSCRIBE, PUBLISH (QoS 0), PINGREQ/RESP.
 * Đủ dùng cho use-case real-time sensor data (QoS 0 là hợp lý).
 *
 * Topics được dùng trong hệ thống:
 *   Subscribe: "esp32/sensor/data"    ← nhận dữ liệu cảm biến từ ESP32
 *   Subscribe: "esp32/status"         ← trạng thái kết nối ESP32
 *   Publish:   "esp32/command/control"→ gửi lệnh điều khiển đến ESP32
 */

#include <QObject>
#include <QString>
#include <QByteArray>
#include <QList>
#include <QPair>
#include <QTcpSocket>
#include <QTimer>

class MqttClient : public QObject {
    Q_OBJECT

public:
    enum class State { Disconnected, Connecting, Connected };

    explicit MqttClient(QObject *parent = nullptr);
    ~MqttClient() override;

    // Kết nối đến MQTT broker
    void connectToHost(const QString &host,
                       quint16 port = 1883,
                       const QString &clientId = "QtMqttClient");

    // Ngắt kết nối
    void disconnectFromHost();

    // Đăng ký nhận tin từ topic (QoS 0)
    void subscribe(const QString &topic);

    // Gửi tin lên topic (QoS 0)
    void publish(const QString &topic, const QByteArray &payload);
    void publish(const QString &topic, const QString &payload);

    // Trạng thái hiện tại
    State state() const { return m_state; }
    bool isConnected() const { return m_state == State::Connected; }

    QString host() const { return m_host; }
    quint16 port() const { return m_port; }

signals:
    void connected();
    void disconnected();
    void messageReceived(const QString &topic, const QByteArray &payload);
    void stateChanged(MqttClient::State newState);
    void errorOccurred(const QString &errorString);

private slots:
    void onSocketConnected();
    void onSocketDisconnected();
    void onSocketReadyRead();
    void onSocketError(QAbstractSocket::SocketError socketError);
    void onPingTimer();
    void onReconnectTimer();

private:
    // ── Gửi packets MQTT ─────────────────────────────────────────────
    void sendConnectPacket();
    void sendSubscribePacket(const QString &topic, quint8 qos = 0);
    void sendPublishPacket(const QString &topic, const QByteArray &payload);
    void sendPingReq();
    void sendDisconnect();

    // ── Parser packets nhận vào ──────────────────────────────────────
    void processBuffer();
    bool tryParsePacket(int &consumed);
    void handleConnAck(const QByteArray &data, int offset, int remainLen);
    void handlePublish(quint8 fixedHeader, const QByteArray &data,
                       int offset, int remainLen);
    void handlePingResp();
    void handleSubAck();

    // ── Tiện ích encode MQTT ─────────────────────────────────────────
    static QByteArray encodeString(const QString &str);
    static QByteArray encodeRemainingLength(int length);
    static int decodeRemainingLength(const QByteArray &data, int offset,
                                     int &bytesUsed);

    void setState(State s);

    // ── Members ──────────────────────────────────────────────────────
    QTcpSocket  *m_socket        = nullptr;
    QTimer      *m_pingTimer     = nullptr;   // keep-alive PINGREQ
    QTimer      *m_reconnectTimer = nullptr;  // auto-reconnect

    QString     m_host;
    quint16     m_port           = 1883;
    QString     m_clientId;
    State       m_state          = State::Disconnected;

    QByteArray  m_buffer;                              // incoming byte buffer
    QList<QString> m_subscriptions;                    // topics để re-subscribe sau reconnect
    quint16     m_packetId       = 1;                  // tăng dần cho mỗi packet
    bool        m_intentionalDisconnect = false;       // ngăn auto-reconnect nếu user tự ngắt
};

#endif // MQTTCLIENT_H
