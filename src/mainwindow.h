#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include "logindialog.h"
#include "userstore.h"
#include "sensordb.h"
#include "mqttclient.h"

#include <QMainWindow>
#include <QLabel>
#include <QPushButton>
#include <QTableWidget>
#include <QProgressBar>
#include <QJsonObject>
#include <QJsonDocument>
#include <QTimer>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QJsonArray>
#include <QTabWidget>
#include "realtimechartwidget.h"
#include <QComboBox>
#include <QCheckBox>
#include <QLineEdit>
#include <QSpinBox>
#include <QDateTimeEdit>

struct DeviceInfoItem {
    QString id;
    QString name;
    QString location;
    QString ipAddress;
    QString status;
};

class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(const LoginInfo &loginInfo, QWidget *parent = nullptr);
    ~MainWindow();

    bool isLogoutRequested() const { return m_logoutRequested; }

    friend class ScreenshotGenerator;

private slots:
    // Core polling & networking
    void pollSensorData();
    void onLatestDataReply(QNetworkReply *reply);
    void sendCommand(const QString &cmd, bool value);
    void onCommandReply(QNetworkReply *reply);
    void resetEmergencyAlarm();
    void onLogoutClicked();
    void onTabChanged(int index);
    void onBleReconnectClicked();
    void openThresholdSettings();

    // Tab 2: User Management slots
    void onUserTableSelectionChanged();
    void onAddUserClicked();
    void onEditUserClicked();
    void onDeleteUserClicked();
    void onSaveUserClicked();
    void onUserRoleComboChanged(int index);

    // Tab 3: Device Management slots
    void onDeviceTableSelectionChanged();
    void onAddDeviceClicked();
    void onEditDeviceClicked();
    void onDeleteDeviceClicked();
    void onSaveDeviceClicked();
    void onScanBleClicked();
    void onBleScanReply(QNetworkReply *reply);

    // Tab 4: Statistics slots
    void onStatFilterChanged();
    void onLoadDbClicked();       // Tải dữ liệu từ SQLite local vào bảng
    void onExportCsvClicked();    // Xuất toàn bộ dữ liệu ra file CSV
    void onPruneDbClicked();      // Xóa bản ghi cũ hơn N ngày

    // MQTT slots
    void onMqttConnected();
    void onMqttDisconnected();
    void onMqttMessage(const QString &topic, const QByteArray &payload);
    void onMqttStateChanged(MqttClient::State state);

private:
    void setupUI();
    void setupDashboardTab(QWidget *tab);
    void setupUserMgmtTab(QWidget *tab);
    void setupDeviceMgmtTab(QWidget *tab);
    void setupStatTab(QWidget *tab);

    void processJsonPayload(const QJsonObject &json);

    // User management helpers
    void refreshUserTable();
    void showUserForm(bool show, bool editMode = false);
    void setUserStatus(const QString &msg, bool ok = true);
    void updateCheckboxesFromRole(UserRole role);

    // Device management helpers
    void loadSampleDevices();
    void refreshDeviceTable();
    void refreshSensorTable(const QString &deviceId);
    void showDeviceForm(bool show, bool editMode = false);
    void setDeviceStatus(const QString &msg, bool ok = true);

    // Statistics helpers
    void updateStatisticsAndTable();

    LoginInfo m_loginInfo;
    bool m_logoutRequested = false;

    // ── Cơ sở dữ liệu SQLite local ──────────────────────────────────
    SensorDb   *m_db    = nullptr;  // Object quản lý SQLite

    // ── MQTT Client ────────────────────────────────────────────────────────────
    MqttClient *m_mqtt            = nullptr;  // MQTT real-time client (localhost:1883)
    QLabel     *m_bleStatusLabel  = nullptr;  // Hiển thị trạng thái BLE trong UI
    QPushButton *m_bleReconnectBtn = nullptr; // Nút kết nối lại BLE khi ngắt

    QString m_serverBaseUrl;
    QNetworkAccessManager *m_netManager;
    QTimer *m_pollTimer;

    // Tabs & Top Bar
    QTabWidget *m_tabWidget;
    QLabel *m_userInfoLabel;
    QLabel *m_statusLabel;
    QLabel *m_connectionLabel;
    QPushButton *m_logoutBtn;

    // ---- TAB 1: Dashboard Elements ----
    QLabel *m_emergencyBanner;
    QLabel *m_thresholdAlertLabel = nullptr;  // Panel cảnh báo vượt ngưỡng HR/SpO2/Accel
    QPushButton *m_resetAlarmBtn;
    QPushButton *m_buzzerOnBtn;
    QPushButton *m_buzzerOffBtn;
    QPushButton *m_thresholdSettingsBtn = nullptr;

    QLabel *m_bpmValueLabel;
    QLabel *m_spo2ValueLabel;
    QLabel *m_accelValueLabel;
    QLabel *m_accelStatusLabel;  // Phân loại trạng thái chuyển động
    QLabel *m_gyroAngleLabel;    // Hiển thị góc nghiêng (độ °)
    QLabel *m_gyroValueLabel;
    QLabel *m_gyroStatusLabel;   // Phân loại góc nghiêng
    QLabel *m_deviceIdLabel;

    QProgressBar *m_bpmBar;
    QProgressBar *m_spo2Bar;
    RealtimeChartWidget *m_realtimeChart;
    QTableWidget *m_liveLogTable;

    QTimer *m_alarmBlinkTimer;
    bool m_alarmBlinkState;
    bool m_isFallDetected;
    bool m_autoBuzzerOn;   // true khi còi đang bật tự động do vượt ngưỡng
    int m_failCount;

    // Ngưỡng cảnh báo do người dùng cấu hình (được lưu bằng QSettings)
    double m_hrLowThreshold = 50.0;
    double m_hrHighThreshold = 120.0;
    double m_spo2LowThreshold = 94.0;
    double m_accelHighThreshold = 1.2;
    double m_gyroHighThreshold = 1.2;

    // ---- TAB 2: User Management Elements ----
    QTableWidget *m_userTable;
    QPushButton  *m_btnAddUser;
    QPushButton  *m_btnEditUser;
    QPushButton  *m_btnDeleteUser;
    QLabel       *m_lblUserStatus;

    QWidget      *m_userFormPanel;
    QLineEdit    *m_edtUsername;
    QLineEdit    *m_edtPassword;
    QLineEdit    *m_edtFullName;
    QComboBox    *m_cmbUserRole;
    QCheckBox    *m_chkControl;
    QCheckBox    *m_chkManageDevices;
    QCheckBox    *m_chkManageUsers;
    QCheckBox    *m_chkViewStats;
    QPushButton  *m_btnSaveUser;
    QPushButton  *m_btnCancelUser;
    QString      m_editingUsername;
    bool         m_isUserEditing = false;

    // ---- TAB 3: Device Management Elements ----
    QTableWidget *m_devTable;
    QTableWidget *m_sensorTable;
    QPushButton  *m_btnAddDev;
    QPushButton  *m_btnEditDev;
    QPushButton  *m_btnDeleteDev;
    QPushButton  *m_btnScanBle;
    QLabel       *m_lblDevStatus;

    QWidget      *m_devFormPanel;
    QLineEdit    *m_edtDevId;
    QLineEdit    *m_edtDevName;
    QLineEdit    *m_edtDevLocation;
    QLineEdit    *m_edtDevIp;
    QComboBox    *m_cmbDevStatus;
    QPushButton  *m_btnSaveDev;
    QPushButton  *m_btnCancelDev;
    QString      m_editingDevId;
    bool         m_isDevEditing = false;
    QList<DeviceInfoItem> m_devicesList;

    // ---- TAB 4: Statistics Elements ----
    QComboBox    *m_cmbStatDevice;
    QComboBox    *m_cmbStatSensor;
    QComboBox    *m_cmbStatStatus;
    QPushButton  *m_btnRefreshStat;

    QLabel       *m_lblTotalRecords;
    QLabel       *m_lblFallCount;
    QLabel       *m_lblHeartRateStats;
    QLabel       *m_lblSpo2Stats;
    QLabel       *m_lblMaxAccel;
    QTableWidget *m_statTable;

    // ── SQLite Local Database UI ─────────────────────────────────────
    QLabel       *m_lblDbPath;       // Hiển thị đường dẫn file .db
    QLabel       *m_lblDbCount;      // Hiển thị số bản ghi trong DB
    QSpinBox     *m_spnPruneDays;    // Số ngày giữ lại dữ liệu
    QTableWidget *m_dbTable;         // Bảng hiển thị dữ liệu từ SQLite

    // Data Cache & Timing
    QJsonArray   m_recentDataArray;
    qint64       m_lastMqttMsgTime = 0;
};

#endif // MAINWINDOW_H
