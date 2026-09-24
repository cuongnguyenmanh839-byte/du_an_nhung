/*
 * MAINWINDOW - Multi-Tab High Performance Dashboard (Trắng Tĩnh Nét - Zero Delay)
 * ==============================================================================
 * Quản lý 4 Tab chính:
 *   Tab 1: 🏥 Bảng Giám Sát Thời Gian Thực (Dashboard)
 *   Tab 2: 👤 Quản Lý Người Dùng & Gán Quyền (User & Permission Management)
 *   Tab 3: ⚙️ Quản Lý Thiết Bị & Cảm Biến (Device & Sensor Management)
 *   Tab 4: 📊 Xem & Thống Kê Dữ Liệu (Statistics & Analytics)
 */

#include "mainwindow.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QHeaderView>
#include <QDateTime>
#include <QDebug>
#include <QNetworkRequest>
#include <QJsonParseError>
#include <QFont>
#include <QBrush>
#include <QColor>
#include <QMessageBox>
#include <QScreen>
#include <QGuiApplication>
#include <QCoreApplication>
#include <QDialog>
#include <QFileDialog>
#include <QStandardPaths>
#include <QSettings>
#include <QFormLayout>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <cmath>

static const QString FLASK_BASE_URL = "http://127.0.0.1:5000";
static const int POLL_INTERVAL_MS   = 2000;

static const char *TAB_LIGHT_STYLE = R"(
QMainWindow {
    background-color: #eef2f7;
    font-family: 'DejaVu Sans';
    color: #111827;
}
QWidget#topBar {
    background-color: #ffffff;
    border: 1px solid #cbd5e1;
    border-radius: 6px;
}
QTabWidget::pane {
    border: 1px solid #94a3b8;
    background-color: #ffffff;
    border-radius: 6px;
    top: -1px;
}
QTabBar::tab {
    background-color: #e2e8f0;
    color: #334155;
    border: 1px solid #94a3b8;
    border-bottom: none;
    border-top-left-radius: 6px;
    border-top-right-radius: 6px;
    padding: 9px 18px;
    font-weight: bold;
    font-size: 13px;
    margin-right: 2px;
}
QTabBar::tab:selected {
    background-color: #ffffff;
    color: #0f4c81;
    border-bottom: 3px solid #0f6cbd;
}
QTabBar::tab:hover:!selected {
    background-color: #e2e8f0;
    color: #0f172a;
}
QGroupBox {
    color: #0f172a;
    font-weight: bold;
    font-size: 13px;
    border: 1px solid #cbd5e1;
    border-radius: 6px;
    margin-top: 6px;
    padding: 10px;
    background-color: #ffffff;
}
QGroupBox::title {
    subcontrol-origin: margin;
    subcontrol-position: top left;
    padding: 0 4px;
    color: #172554;
}
QLabel {
    color: #1f2937;
    font-size: 13px;
}
QTableWidget {
    background-color: #ffffff;
    alternate-background-color: #f1f5f9;
    color: #111827;
    gridline-color: #cbd5e1;
    border: 1px solid #94a3b8;
    border-radius: 4px;
    font-size: 12px;
}
QHeaderView::section {
    background-color: #dbe4ee;
    color: #172554;
    padding: 7px;
    font-weight: bold;
    border: none;
    border-right: 1px solid #cbd5e1;
    border-bottom: 1px solid #cbd5e1;
}
QLineEdit, QComboBox, QSpinBox, QDoubleSpinBox, QDateTimeEdit {
    background-color: #ffffff;
    color: #0f172a;
    border: 1px solid #94a3b8;
    border-radius: 4px;
    padding: 6px 10px;
}
QLineEdit:focus, QComboBox:focus, QSpinBox:focus, QDoubleSpinBox:focus {
    border: 2px solid #0f6cbd;
}
QCheckBox {
    color: #334155;
    font-weight: 600;
}
QProgressBar {
    border: 1px solid #94a3b8;
    border-radius: 4px;
    text-align: center;
    background-color: #f1f5f9;
    color: #0f172a;
    font-weight: bold;
}
QProgressBar::chunk {
    background-color: #0f6cbd;
    border-radius: 4px;
}
QPushButton {
    background-color: #2563eb;
    color: #ffffff;
    font-weight: bold;
    font-size: 13px;
    border: none;
    border: 1px solid #0b5a9d;
    border-radius: 5px;
    padding: 7px 14px;
    min-height: 26px;
}
QPushButton:hover { background-color: #0b5a9d; }
QPushButton:pressed { background-color: #083f73; }
QPushButton:disabled { background-color: #e2e8f0; color: #94a3b8; }
QPushButton#btnBuzzerOn { background-color: #dc2626; }
QPushButton#btnBuzzerOn:hover { background-color: #b91c1c; }
QPushButton#btnBuzzerOff { background-color: #166534; }
QPushButton#btnBuzzerOff:hover { background-color: #15803d; }
QPushButton#btnLogout { background-color: #64748b; }
QPushButton#btnLogout:hover { background-color: #475569; }
QPushButton#btnDelete { background-color: #dc2626; }
QPushButton#btnDelete:hover { background-color: #b91c1c; }
QPushButton#btnCancel { background-color: #64748b; }
QPushButton#btnCancel:hover { background-color: #475569; }
)";

MainWindow::MainWindow(const LoginInfo &loginInfo, QWidget *parent)
    : QMainWindow(parent),
      m_loginInfo(loginInfo),
      m_logoutRequested(false),
      m_serverBaseUrl(FLASK_BASE_URL),
      m_netManager(new QNetworkAccessManager(this)),
      m_pollTimer(new QTimer(this)),
      m_alarmBlinkTimer(new QTimer(this)),
      m_alarmBlinkState(false),
      m_isFallDetected(false),
      m_autoBuzzerOn(false),
      m_failCount(0)
{
    QSettings settings("ICTU", "HealthMonitoring");
    m_hrLowThreshold = settings.value("alerts/hrLow", 50.0).toDouble();
    m_hrHighThreshold = settings.value("alerts/hrHigh", 120.0).toDouble();
    m_spo2LowThreshold = settings.value("alerts/spo2Low", 94.0).toDouble();
    m_accelHighThreshold = settings.value("alerts/accelHigh", 1.2).toDouble();
    m_gyroHighThreshold = settings.value("alerts/gyroHigh", 1.2).toDouble();

    // ── Khởi tạo CSDL SQLite local ────────────────────────────────────
    m_db = new SensorDb();
    QString dbPath = QCoreApplication::applicationDirPath() + "/sensor_local.db";
    if (m_db->open(dbPath)) {
        qDebug() << "[MainWindow] SQLite đã mở tại:" << dbPath;
        int pruned = m_db->pruneOldRecords(30);
        if (pruned > 0) {
            qDebug() << "[MainWindow] Đã tự động xóa" << pruned << "bản ghi cũ.";
        }
    } else {
        qWarning() << "[MainWindow] Không mở được SQLite:" << m_db->lastError();
    }
    // ── Khởi tạo MQTT Client ──────────────────────────────────────
    m_mqtt = new MqttClient(this);
    connect(m_mqtt, &MqttClient::connected,
            this, &MainWindow::onMqttConnected);
    connect(m_mqtt, &MqttClient::disconnected,
            this, &MainWindow::onMqttDisconnected);
    connect(m_mqtt, &MqttClient::messageReceived,
            this, &MainWindow::onMqttMessage);
    connect(m_mqtt, &MqttClient::stateChanged,
            this, &MainWindow::onMqttStateChanged);
    // Đăng ký nhận dữ liệu cảm biến real-time
    m_mqtt->subscribe("esp32/sensor/data");
    m_mqtt->subscribe("esp32/status");
    // Kết nối đến Mosquitto broker trên Raspberry Pi (localhost khi chạy trên Pi)
    m_mqtt->connectToHost("127.0.0.1", 1883, "qt_monitor_client");

    loadSampleDevices();
    setupUI();

    connect(m_netManager, &QNetworkAccessManager::finished,
            this, [this](QNetworkReply *reply) {
        QString path = reply->url().path();
        if (path == "/api/latest") {
            onLatestDataReply(reply);
        } else if (path == "/api/command") {
            onCommandReply(reply);
        } else if (path == "/api/ble/scan") {
            onBleScanReply(reply);
        }
        reply->deleteLater();
    });

    connect(m_pollTimer, &QTimer::timeout, this, &MainWindow::pollSensorData);
    m_pollTimer->start(POLL_INTERVAL_MS);

    QTimer::singleShot(300, this, &MainWindow::pollSensorData);

    connect(m_alarmBlinkTimer, &QTimer::timeout, [this]() {
        if (m_isFallDetected) {
            m_alarmBlinkState = !m_alarmBlinkState;
            if (m_alarmBlinkState) {
                m_emergencyBanner->setStyleSheet(
                    "background-color: #dc2626; color: #ffffff; font-size: 17px; font-weight: bold; "
                    "padding: 10px; border-radius: 6px; text-align: center; border: 2px solid #b91c1c;"
                );
            } else {
                m_emergencyBanner->setStyleSheet(
                    "background-color: #b91c1c; color: #fef2f2; font-size: 17px; font-weight: bold; "
                    "padding: 10px; border-radius: 6px; text-align: center; border: 2px solid #991b1b;"
                );
            }
        }
    });

    m_statusLabel->setText(QString("🔄 Đang kết nối Flask server tại %1...").arg(m_serverBaseUrl));
}

MainWindow::~MainWindow() {
    m_pollTimer->stop();
    if (m_mqtt) {
        m_mqtt->disconnectFromHost();
        delete m_mqtt;
        m_mqtt = nullptr;
    }
    if (m_db) {
        m_db->close();
        delete m_db;
        m_db = nullptr;
    }
}

void MainWindow::setupUI() {
    setWindowTitle("HỆ THỐNG GIÁM SÁT SỨC KHỎE VÀ CẢNH BÁO TÉ NGÃ THÔNG MINH");
    resize(1200, 800);
    setStyleSheet(TAB_LIGHT_STYLE);

    QWidget *centralWidget = new QWidget(this);
    QVBoxLayout *mainLayout = new QVBoxLayout(centralWidget);
    mainLayout->setSpacing(8);
    mainLayout->setContentsMargins(12, 10, 12, 10);

    // ── Header Banner ──────────────────────────────────────────────────
    QWidget *academicBanner = new QWidget(this);
    academicBanner->setStyleSheet(
        "background-color: #123b63; border: 1px solid #0b2945; "
        "border-radius: 6px; padding: 6px 14px;"
    );
    QHBoxLayout *acadLayout = new QHBoxLayout(academicBanner);
    acadLayout->setContentsMargins(8, 4, 8, 4);

    QLabel *lblProjTitle = new QLabel("HỆ THỐNG GIÁM SÁT SỨC KHỎE & CẢNH BÁO TÉ NGÃ THỜI GIAN THỰC", academicBanner);
    lblProjTitle->setStyleSheet("color: #ffffff; font-size: 15px; font-weight: 800; letter-spacing: 0.5px;");

    QLabel *lblSubTitle = new QLabel("NỀN TẢNG IoT & EMBEDDED REAL-TIME (ESP32 + RASPBERRY PI)", academicBanner);
    lblSubTitle->setStyleSheet("color: #bae6fd; font-size: 11px; font-weight: 700;");

    acadLayout->addWidget(lblProjTitle);
    acadLayout->addStretch();
    acadLayout->addWidget(lblSubTitle);
    mainLayout->addWidget(academicBanner);

    // ---- Top Bar (User Info & Status) ----
    QWidget *topBar = new QWidget(this);
    topBar->setObjectName("topBar");
    QHBoxLayout *topUserBar = new QHBoxLayout(topBar);
    topUserBar->setContentsMargins(12, 6, 12, 6);

    QString roleStr, roleColor, roleBg;
    switch (m_loginInfo.role) {
    case UserRole::Admin:
        roleStr = "Quản Trị Viên (Admin)";
        roleColor = "#1e40af";
        roleBg = "#dbeafe";
        break;
    case UserRole::NhanVien:
        roleStr = "Nhân Viên / Bác Sĩ";
        roleColor = "#166534";
        roleBg = "#dcfce7";
        break;
    case UserRole::Viewer:
        roleStr = "Người Nhà (Chỉ Xem)";
        roleColor = "#475569";
        roleBg = "#f1f5f9";
        break;
    }

    m_userInfoLabel = new QLabel(QString("Tài khoản: <b>%1</b> <span style='background:%2; color:%3; padding:2px 8px; border-radius:10px; font-size:11px; font-weight:bold;'>%4</span>")
                                 .arg(m_loginInfo.fullName, roleBg, roleColor, roleStr), topBar);
    m_userInfoLabel->setStyleSheet("font-size: 13px; color: #0f172a;");

    m_deviceIdLabel = new QLabel("Thiết bị: ESP32_01", topBar);
    m_deviceIdLabel->setStyleSheet("font-size: 12px; color: #0369a1; background: #e0f2fe; padding: 4px 10px; border-radius: 8px; border: 1px solid #bae6fd; font-weight: 600;");

    // BLE Status Label
    m_bleStatusLabel = new QLabel("BLE: Đang kết nối...", topBar);
    m_bleStatusLabel->setStyleSheet("font-size: 12px; color: #2563eb; background: #eff6ff; padding: 4px 10px; border-radius: 8px; font-weight: bold; border: 1px solid #bfdbfe;");

    // Nút kết nối lại BLE (luôn hiển thị, nổi bật khi ngắt)
    m_bleReconnectBtn = new QPushButton("Kết Nối Lại BLE", topBar);
    m_bleReconnectBtn->setCursor(Qt::PointingHandCursor);
    m_bleReconnectBtn->setStyleSheet("background-color: #f59e0b; color: #ffffff; font-weight: bold; font-size: 12px; padding: 4px 14px; border-radius: 8px; border: 1px solid #d97706;");
    m_bleReconnectBtn->setVisible(true);
    connect(m_bleReconnectBtn, &QPushButton::clicked, this, &MainWindow::onBleReconnectClicked);

    m_logoutBtn = new QPushButton("Đăng Xuất", topBar);
    m_logoutBtn->setObjectName("btnLogout");
    connect(m_logoutBtn, &QPushButton::clicked, this, &MainWindow::onLogoutClicked);

    topUserBar->addWidget(m_userInfoLabel);
    topUserBar->addSpacing(10);
    topUserBar->addWidget(m_deviceIdLabel);
    topUserBar->addWidget(m_bleStatusLabel);
    topUserBar->addWidget(m_bleReconnectBtn);
    topUserBar->addStretch();
    topUserBar->addWidget(m_logoutBtn);

    mainLayout->addWidget(topBar);

    // Status label
    m_statusLabel = new QLabel("Hệ thống đang hoạt động bình thường...", this);
    m_statusLabel->setStyleSheet("color: #059669; font-size: 12px; font-weight: 600; margin-left: 4px;");
    mainLayout->addWidget(m_statusLabel);

    // ---- QTabWidget Multi-Tab ----
    m_tabWidget = new QTabWidget(this);

    QWidget *tabDashboard = new QWidget();
    QWidget *tabUserMgmt  = new QWidget();
    QWidget *tabDeviceMgmt= new QWidget();
    QWidget *tabStat      = new QWidget();

    setupDashboardTab(tabDashboard);
    setupUserMgmtTab(tabUserMgmt);
    setupDeviceMgmtTab(tabDeviceMgmt);
    setupStatTab(tabStat);

    m_tabWidget->addTab(tabDashboard, "Giám Sát Real-Time");
    m_tabWidget->addTab(tabUserMgmt,  "Quản Lý Người Dùng & Phân Quyền");
    m_tabWidget->addTab(tabDeviceMgmt,"Quản Lý Thiết Bị ESP32");
    m_tabWidget->addTab(tabStat,      "Thống Kê & SQLite Database");

    // Phân quyền Tab Quản lý User
    if (!m_loginInfo.canManageUsers) {
        m_tabWidget->setTabEnabled(1, false);
        m_tabWidget->setTabToolTip(1, "Chỉ tài khoản Quản Trị Viên (Admin) mới có quyền truy cập Tab này");
    }

    connect(m_tabWidget, &QTabWidget::currentChanged, this, &MainWindow::onTabChanged);

    mainLayout->addWidget(m_tabWidget, 1);
    setCentralWidget(centralWidget);
}

// =============================================================================
// TAB 1: BẢNG GIÁM SÁT THỜI GIAN THỰC (DASHBOARD)
// =============================================================================
void MainWindow::setupDashboardTab(QWidget *tab) {
    QVBoxLayout *layout = new QVBoxLayout(tab);
    layout->setSpacing(8);
    layout->setContentsMargins(10, 10, 10, 10);

    // ── Emergency Banner (Té Ngã) ─────────────────────────────────────────────
    m_emergencyBanner = new QLabel("CẢNH BÁO: PHÁT HIỆN TRẠNG THÁI TÉ NGÃ!", tab);
    m_emergencyBanner->setAlignment(Qt::AlignCenter);
    m_emergencyBanner->setMinimumHeight(44);
    m_emergencyBanner->setVisible(false);

    m_resetAlarmBtn = new QPushButton("Tắt Cảnh Báo", tab);
    m_resetAlarmBtn->setStyleSheet("background-color: #d97706; color: #ffffff; font-weight: bold; font-size: 13px;");
    m_resetAlarmBtn->setVisible(false);
    connect(m_resetAlarmBtn, &QPushButton::clicked, this, &MainWindow::resetEmergencyAlarm);

    QHBoxLayout *alarmLayout = new QHBoxLayout();
    alarmLayout->addWidget(m_emergencyBanner, 4);
    alarmLayout->addWidget(m_resetAlarmBtn, 1);
    layout->addLayout(alarmLayout);

    // ── Panel Cảnh Báo Vượt Ngưỡng ──────────────────────────────────────────
    m_thresholdAlertLabel = new QLabel("Tất cả chỉ số trong ngưỡng an toàn", tab);
    m_thresholdAlertLabel->setAlignment(Qt::AlignCenter);
    m_thresholdAlertLabel->setMinimumHeight(36);
    m_thresholdAlertLabel->setStyleSheet(
        "background-color: #dcfce7; color: #166534; font-size: 13px; font-weight: 600; "
        "padding: 6px 12px; border-radius: 6px; border: 1px solid #86efac;"
    );
    layout->addWidget(m_thresholdAlertLabel);

    // Cards Grid
    QGridLayout *metricsGrid = new QGridLayout();
    metricsGrid->setSpacing(8);

    QGroupBox *bpmGroup = new QGroupBox("Nhịp Tim (MAX30102)", tab);
    QVBoxLayout *bpmLayout = new QVBoxLayout(bpmGroup);
    m_bpmValueLabel = new QLabel("-- BPM", tab);
    m_bpmValueLabel->setStyleSheet("font-size: 28px; font-weight: bold; color: #e11d48;");
    m_bpmValueLabel->setAlignment(Qt::AlignCenter);
    m_bpmBar = new QProgressBar(tab);
    m_bpmBar->setRange(0, 200);
    m_bpmBar->setValue(0);
    m_bpmBar->setStyleSheet("QProgressBar::chunk { background-color: #e11d48; }");
    bpmLayout->addWidget(m_bpmValueLabel);
    bpmLayout->addWidget(m_bpmBar);

    QGroupBox *spo2Group = new QGroupBox("Oxy Trong Máu (SpO2 %)", tab);
    QVBoxLayout *spo2Layout = new QVBoxLayout(spo2Group);
    m_spo2ValueLabel = new QLabel("-- %", tab);
    m_spo2ValueLabel->setStyleSheet("font-size: 28px; font-weight: bold; color: #166534;");
    m_spo2ValueLabel->setAlignment(Qt::AlignCenter);
    m_spo2Bar = new QProgressBar(tab);
    m_spo2Bar->setRange(70, 100);
    m_spo2Bar->setValue(70);
    m_spo2Bar->setStyleSheet("QProgressBar::chunk { background-color: #166534; }");
    spo2Layout->addWidget(m_spo2ValueLabel);
    spo2Layout->addWidget(m_spo2Bar);

    QGroupBox *accelGroup = new QGroupBox("Gia Tốc & Phát Hiện Chuyển Động (MPU6050)", tab);
    QVBoxLayout *accelLayout = new QVBoxLayout(accelGroup);
    m_accelValueLabel = new QLabel("X: -- | Y: -- | Z: -- m/s²\nTổng gia tốc: -- g", tab);
    m_accelValueLabel->setStyleSheet("font-size: 12px; font-weight: bold; color: #0284c7;");
    m_accelValueLabel->setAlignment(Qt::AlignCenter);
    // Label phân loại trạng thái chuyển động
    m_accelStatusLabel = new QLabel("🔵 Đang chờ dữ liệu...", tab);
    m_accelStatusLabel->setAlignment(Qt::AlignCenter);
    m_accelStatusLabel->setStyleSheet(
        "font-size: 13px; font-weight: 800; color: #1e40af; "
        "background: #dbeafe; border-radius: 6px; padding: 4px 8px;"
    );
    accelLayout->addWidget(m_accelValueLabel);
    accelLayout->addWidget(m_accelStatusLabel);

    QGroupBox *gyroGroup = new QGroupBox("Góc Nghiêng & Con Quay Hồi Chuyển (MPU6050)", tab);
    QVBoxLayout *gyroLayout = new QVBoxLayout(gyroGroup);

    // Label góc nghiêng chính (độ °) chữ to nổi bật
    m_gyroAngleLabel = new QLabel("📐 Góc nghiêng: --°", tab);
    m_gyroAngleLabel->setStyleSheet("font-size: 22px; font-weight: 800; color: #6d28d9; margin-top: 2px; margin-bottom: 2px;");
    m_gyroAngleLabel->setAlignment(Qt::AlignCenter);

    m_gyroValueLabel = new QLabel("Pitch: --° | Roll: --°\nX: -- | Y: -- | Z: -- rad/s", tab);
    m_gyroValueLabel->setStyleSheet("font-size: 11px; font-weight: 600; color: #475569;");
    m_gyroValueLabel->setAlignment(Qt::AlignCenter);

    // Label phân loại mức xoay/nghiêng
    m_gyroStatusLabel = new QLabel("🔵 Đang chờ dữ liệu...", tab);
    m_gyroStatusLabel->setAlignment(Qt::AlignCenter);
    m_gyroStatusLabel->setStyleSheet(
        "font-size: 12px; font-weight: 800; color: #6d28d9; "
        "background: #ede9fe; border-radius: 6px; padding: 4px 8px;"
    );

    gyroLayout->addWidget(m_gyroAngleLabel);
    gyroLayout->addWidget(m_gyroValueLabel);
    gyroLayout->addWidget(m_gyroStatusLabel);

    metricsGrid->addWidget(bpmGroup,   0, 0);
    metricsGrid->addWidget(spo2Group,  0, 1);
    metricsGrid->addWidget(accelGroup, 1, 0);
    metricsGrid->addWidget(gyroGroup,  1, 1);

    layout->addLayout(metricsGrid);

    // Biểu đồ sóng thời gian thực
    QGroupBox *chartGroup = new QGroupBox("Biểu Đồ Dữ Liệu Cảm Biến Thời Gian Thực", tab);
    QVBoxLayout *chartLayout = new QVBoxLayout(chartGroup);
    m_realtimeChart = new RealtimeChartWidget(chartGroup);
    chartLayout->addWidget(m_realtimeChart);
    layout->addWidget(chartGroup);

    // Control Panel
    QGroupBox *controlGroup = new QGroupBox("Điều Khiển Còi / Đèn & Ngưỡng Cảnh Báo", tab);
    QHBoxLayout *controlLayout = new QHBoxLayout(controlGroup);

    m_buzzerOnBtn = new QPushButton("Bật Buzzer + LED", tab);
    m_buzzerOnBtn->setObjectName("btnBuzzerOn");

    m_buzzerOffBtn = new QPushButton("Tắt Buzzer + LED", tab);
    m_buzzerOffBtn->setObjectName("btnBuzzerOff");

    QPushButton *refreshBtn = new QPushButton("Làm Mới", tab);
    m_thresholdSettingsBtn = new QPushButton("Cài Đặt Ngưỡng Kêu", tab);
    m_thresholdSettingsBtn->setStyleSheet("background-color: #7c3aed; color: white; font-weight: bold;");

    connect(m_buzzerOnBtn,  &QPushButton::clicked, [this]() { sendCommand("alert", true);  });
    connect(m_buzzerOffBtn, &QPushButton::clicked, [this]() { sendCommand("alert", false); });
    connect(refreshBtn,     &QPushButton::clicked, this, &MainWindow::pollSensorData);
    connect(m_thresholdSettingsBtn, &QPushButton::clicked,
            this, &MainWindow::openThresholdSettings);

    controlLayout->addWidget(m_buzzerOnBtn);
    controlLayout->addWidget(m_buzzerOffBtn);
    controlLayout->addWidget(refreshBtn);
    controlLayout->addWidget(m_thresholdSettingsBtn);
    layout->addWidget(controlGroup);

    if (!m_loginInfo.canControlDevices) {
        m_buzzerOnBtn->setEnabled(false);
        m_buzzerOffBtn->setEnabled(false);
        m_resetAlarmBtn->setEnabled(false);
        m_thresholdSettingsBtn->setEnabled(false);
    }

    // Live Table
    QGroupBox *tableGroup = new QGroupBox("Nhật Ký Dữ Liệu Cảm Biến Trực Tiếp", tab);
    QVBoxLayout *tableLayout = new QVBoxLayout(tableGroup);

    m_liveLogTable = new QTableWidget(0, 7, tab);
    QStringList headers = {"Thời gian", "Thiết bị", "Nhịp tim (BPM)", "SpO2 (%)", "Gia tốc (g)", "Gyro (rad/s)", "Trạng thái ngã"};
    m_liveLogTable->setHorizontalHeaderLabels(headers);
    m_liveLogTable->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    m_liveLogTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_liveLogTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_liveLogTable->setAlternatingRowColors(true);
    tableLayout->addWidget(m_liveLogTable);

    layout->addWidget(tableGroup, 1);
}

// =============================================================================
// TAB 2: QUẢN LÝ NGƯỜI DÙNG & PHÂN QUYỀN ADMIN TÙY BIẾN
// =============================================================================
void MainWindow::setupUserMgmtTab(QWidget *tab) {
    QVBoxLayout *layout = new QVBoxLayout(tab);
    layout->setSpacing(8);
    layout->setContentsMargins(10, 10, 10, 10);

    // ── 1. HÀNG NÚT THAO TÁC CHÍNH ĐẶT NGAY TRÊN ĐẦU (LUÔN HIỂN THỊ RÕ) ──
    QWidget *topActionBox = new QWidget(tab);
    topActionBox->setStyleSheet("background-color: #f1f5f9; border-radius: 8px; padding: 6px; border: 1px solid #cbd5e1;");
    auto *actRow = new QHBoxLayout(topActionBox);
    actRow->setContentsMargins(6, 4, 6, 4);
    actRow->setSpacing(10);

    m_btnAddUser = new QPushButton("➕ THÊM TÀI KHOẢN MỚI", topActionBox);
    m_btnAddUser->setStyleSheet("background-color: #2563eb; color: #ffffff; font-weight: 800; font-size: 13px; padding: 8px 16px; border-radius: 6px;");

    m_btnEditUser = new QPushButton("✏️ SỬA & PHÂN QUYỀN", topActionBox);
    m_btnEditUser->setStyleSheet("background-color: #d97706; color: #ffffff; font-weight: 800; font-size: 13px; padding: 8px 16px; border-radius: 6px;");

    m_btnDeleteUser = new QPushButton("🗑️ XÓA TÀI KHOẢN", topActionBox);
    m_btnDeleteUser->setObjectName("btnDelete");
    m_btnDeleteUser->setStyleSheet("background-color: #dc2626; color: #ffffff; font-weight: 800; font-size: 13px; padding: 8px 16px; border-radius: 6px;");

    QPushButton *btnRefreshUser = new QPushButton("🔄 LÀM MỚI", topActionBox);
    btnRefreshUser->setStyleSheet("background-color: #475569; color: #ffffff; font-weight: 700; font-size: 13px; padding: 8px 14px; border-radius: 6px;");

    m_lblUserStatus = new QLabel("", topActionBox);
    m_lblUserStatus->setStyleSheet("font-size: 12px; font-weight: 700; color: #059669;");

    actRow->addWidget(m_btnAddUser);
    actRow->addWidget(m_btnEditUser);
    actRow->addWidget(m_btnDeleteUser);
    actRow->addWidget(btnRefreshUser);
    actRow->addWidget(m_lblUserStatus, 1);

    layout->addWidget(topActionBox);

    // ── 2. FORM NHẬP LIỆU & PHÂN QUYỀN CHI TIẾT (Ẩn/Hiện khi bấm Thêm hoặc Sửa) ──
    m_userFormPanel = new QWidget(tab);
    m_userFormPanel->setStyleSheet("background-color: #ffffff; border: 1.5px solid #3b82f6; border-radius: 8px; padding: 8px; margin-bottom: 4px;");
    auto *formLayout = new QVBoxLayout(m_userFormPanel);
    formLayout->setContentsMargins(8, 8, 8, 8);

    auto *grid = new QGridLayout();
    grid->addWidget(new QLabel("<b>Tên đăng nhập:</b>"), 0, 0);
    m_edtUsername = new QLineEdit(m_userFormPanel);
    grid->addWidget(m_edtUsername, 0, 1);

    grid->addWidget(new QLabel("<b>Mật khẩu:</b>"), 0, 2);
    m_edtPassword = new QLineEdit(m_userFormPanel);
    m_edtPassword->setEchoMode(QLineEdit::Password);
    grid->addWidget(m_edtPassword, 0, 3);

    grid->addWidget(new QLabel("<b>Họ và tên:</b>"), 1, 0);
    m_edtFullName = new QLineEdit(m_userFormPanel);
    grid->addWidget(m_edtFullName, 1, 1);

    grid->addWidget(new QLabel("<b>Vai trò:</b>"), 1, 2);
    m_cmbUserRole = new QComboBox(m_userFormPanel);
    m_cmbUserRole->addItem("👑 Quản Trị Viên (Admin)", static_cast<int>(UserRole::Admin));
    m_cmbUserRole->addItem("🩺 Bác Sĩ / Y Tá (NhanVien)", static_cast<int>(UserRole::NhanVien));
    m_cmbUserRole->addItem("👁️ Người Nhà (Viewer)", static_cast<int>(UserRole::Viewer));
    grid->addWidget(m_cmbUserRole, 1, 3);

    formLayout->addLayout(grid);

    // Box Cấu hình phân quyền chi tiết
    auto *boxPerm = new QGroupBox("⚙️ Tùy Biến Phân Quyền Chi Tiết (Admin Tự Tích Chọn Hoặc Dùng Mẫu)", m_userFormPanel);
    auto *permMainLayout = new QVBoxLayout(boxPerm);

    auto *presetRow = new QHBoxLayout();
    QLabel *lblPreset = new QLabel("<b>Mẫu Phân Quyền Nhanh:</b>", boxPerm);
    QPushButton *btnPresetAdmin = new QPushButton("👑 Full Quyền (Admin)", boxPerm);
    btnPresetAdmin->setStyleSheet("background-color: #1e40af; font-size: 11px; padding: 4px 8px; color: white;");
    QPushButton *btnPresetDoctor = new QPushButton("🩺 Bác Sĩ / Y Tá", boxPerm);
    btnPresetDoctor->setStyleSheet("background-color: #059669; font-size: 11px; padding: 4px 8px; color: white;");
    QPushButton *btnPresetViewer = new QPushButton("👁️ Người Nhà (Chỉ Xem)", boxPerm);
    btnPresetViewer->setStyleSheet("background-color: #475569; font-size: 11px; padding: 4px 8px; color: white;");
    QPushButton *btnClearAllPerm = new QPushButton("🧹 Bỏ Chọn Hết", boxPerm);
    btnClearAllPerm->setStyleSheet("background-color: #94a3b8; font-size: 11px; padding: 4px 8px; color: white;");

    presetRow->addWidget(lblPreset);
    presetRow->addWidget(btnPresetAdmin);
    presetRow->addWidget(btnPresetDoctor);
    presetRow->addWidget(btnPresetViewer);
    presetRow->addWidget(btnClearAllPerm);
    presetRow->addStretch();
    permMainLayout->addLayout(presetRow);

    auto *permLayout = new QHBoxLayout();
    m_chkControl       = new QCheckBox("🎛️ Bật/Tắt Còi & Reset Alarm", boxPerm);
    m_chkManageDevices  = new QCheckBox("⚙️ Thêm/Sửa/Xóa Thiết Bị", boxPerm);
    m_chkManageUsers    = new QCheckBox("👤 Quản Lý User & Gán Quyền", boxPerm);
    m_chkViewStats      = new QCheckBox("📊 Xem & Thống Kê Dữ Liệu", boxPerm);

    permLayout->addWidget(m_chkControl);
    permLayout->addWidget(m_chkManageDevices);
    permLayout->addWidget(m_chkManageUsers);
    permLayout->addWidget(m_chkViewStats);
    permMainLayout->addLayout(permLayout);

    formLayout->addWidget(boxPerm);

    connect(btnPresetAdmin, &QPushButton::clicked, [this]() {
        m_chkControl->setChecked(true); m_chkManageDevices->setChecked(true);
        m_chkManageUsers->setChecked(true); m_chkViewStats->setChecked(true);
    });
    connect(btnPresetDoctor, &QPushButton::clicked, [this]() {
        m_chkControl->setChecked(true); m_chkManageDevices->setChecked(false);
        m_chkManageUsers->setChecked(false); m_chkViewStats->setChecked(true);
    });
    connect(btnPresetViewer, &QPushButton::clicked, [this]() {
        m_chkControl->setChecked(false); m_chkManageDevices->setChecked(false);
        m_chkManageUsers->setChecked(false); m_chkViewStats->setChecked(true);
    });
    connect(btnClearAllPerm, &QPushButton::clicked, [this]() {
        m_chkControl->setChecked(false); m_chkManageDevices->setChecked(false);
        m_chkManageUsers->setChecked(false); m_chkViewStats->setChecked(false);
    });

    auto *btnRow = new QHBoxLayout();
    m_btnSaveUser   = new QPushButton("💾 LƯU TÀI KHOẢN & PHÂN QUYỀN", m_userFormPanel);
    m_btnSaveUser->setStyleSheet("background-color: #16a34a; color: white; font-weight: bold; font-size: 13px; padding: 7px 16px;");
    m_btnCancelUser = new QPushButton("❌ HỦY", m_userFormPanel);
    m_btnCancelUser->setObjectName("btnCancel");
    m_btnCancelUser->setStyleSheet("background-color: #64748b; color: white; font-weight: bold; font-size: 13px; padding: 7px 16px;");
    btnRow->addStretch();
    btnRow->addWidget(m_btnSaveUser);
    btnRow->addWidget(m_btnCancelUser);
    formLayout->addLayout(btnRow);

    m_userFormPanel->setVisible(false);
    layout->addWidget(m_userFormPanel);

    // ── 3. BẢNG DANH SÁCH TÀI KHOẢN TRONG HỆ THỐNG ──────────────────
    auto *boxTable = new QGroupBox("Danh Sách Tài Khoản & Quyền Hạn Trong Hệ Thống", tab);
    auto *boxTableLayout = new QVBoxLayout(boxTable);
    boxTableLayout->setContentsMargins(6, 6, 6, 6);

    m_userTable = new QTableWidget(boxTable);
    m_userTable->setColumnCount(6);
    m_userTable->setHorizontalHeaderLabels({"Tên Đăng Nhập", "Họ và Tên", "Vai Trò", "ĐK Còi/Đèn", "QL Thiết Bị", "QL User"});
    m_userTable->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    m_userTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_userTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    boxTableLayout->addWidget(m_userTable);

    layout->addWidget(boxTable, 1);

    connect(m_userTable, &QTableWidget::itemSelectionChanged, this, &MainWindow::onUserTableSelectionChanged);
    connect(m_btnAddUser, &QPushButton::clicked, this, &MainWindow::onAddUserClicked);
    connect(m_btnEditUser, &QPushButton::clicked, this, &MainWindow::onEditUserClicked);
    connect(m_btnDeleteUser, &QPushButton::clicked, this, &MainWindow::onDeleteUserClicked);
    connect(m_btnSaveUser, &QPushButton::clicked, this, &MainWindow::onSaveUserClicked);
    connect(m_btnCancelUser, &QPushButton::clicked, this, [this]() { showUserForm(false); });
    connect(btnRefreshUser, &QPushButton::clicked, this, &MainWindow::refreshUserTable);
    connect(m_cmbUserRole, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &MainWindow::onUserRoleComboChanged);

    refreshUserTable();
}

// =============================================================================
// TAB 3: QUẢN LÝ THIẾT BỊ & CẢM BIẾN (DEVICE MANAGEMENT TAB)
// =============================================================================
void MainWindow::setupDeviceMgmtTab(QWidget *tab) {
    QVBoxLayout *layout = new QVBoxLayout(tab);
    layout->setSpacing(8);
    layout->setContentsMargins(10, 10, 10, 10);

    // ── HÀNG NÚT THAO TÁC THIẾT BỊ ĐẶT NGAY TRÊN ĐẦU (LUÔN HIỂN THỊ) ──
    QWidget *topDevActionBox = new QWidget(tab);
    topDevActionBox->setStyleSheet("background-color: #f1f5f9; border-radius: 8px; padding: 6px; border: 1px solid #cbd5e1;");
    auto *actRow = new QHBoxLayout(topDevActionBox);
    actRow->setContentsMargins(6, 4, 6, 4);
    actRow->setSpacing(10);

    m_btnAddDev    = new QPushButton("➕ THÊM THIẾT BỊ", topDevActionBox);
    m_btnAddDev->setStyleSheet("background-color: #2563eb; color: #ffffff; font-weight: 800; font-size: 13px; padding: 8px 16px; border-radius: 6px;");

    m_btnEditDev   = new QPushButton("✏️ SỬA THIẾT BỊ", topDevActionBox);
    m_btnEditDev->setStyleSheet("background-color: #d97706; color: #ffffff; font-weight: 800; font-size: 13px; padding: 8px 16px; border-radius: 6px;");

    m_btnDeleteDev = new QPushButton("🗑️ XÓA THIẾT BỊ", topDevActionBox);
    m_btnDeleteDev->setObjectName("btnDelete");
    m_btnDeleteDev->setStyleSheet("background-color: #dc2626; color: #ffffff; font-weight: 800; font-size: 13px; padding: 8px 16px; border-radius: 6px;");

    m_btnScanBle   = new QPushButton("🔍 DÒ TÌM BLE ESP32", topDevActionBox);
    m_btnScanBle->setStyleSheet("background-color: #0284c7; color: #ffffff; font-weight: 800; font-size: 13px; padding: 8px 16px; border-radius: 6px;");

    m_lblDevStatus = new QLabel("", topDevActionBox);
    m_lblDevStatus->setStyleSheet("font-size: 12px; font-weight: 700; color: #059669;");

    actRow->addWidget(m_btnAddDev);
    actRow->addWidget(m_btnEditDev);
    actRow->addWidget(m_btnDeleteDev);
    actRow->addWidget(m_btnScanBle);
    actRow->addWidget(m_lblDevStatus, 1);

    layout->addWidget(topDevActionBox);

    // Form Panel Thiết bị
    m_devFormPanel = new QWidget(tab);
    m_devFormPanel->setStyleSheet("background-color: #ffffff; border: 1.5px solid #0284c7; border-radius: 8px; padding: 8px; margin-bottom: 4px;");
    auto *formGrid = new QGridLayout(m_devFormPanel);
    formGrid->setContentsMargins(8, 8, 8, 8);

    formGrid->addWidget(new QLabel("<b>Mã thiết bị ID:</b>"), 0, 0);
    m_edtDevId = new QLineEdit(m_devFormPanel);
    formGrid->addWidget(m_edtDevId, 0, 1);

    formGrid->addWidget(new QLabel("<b>Tên thiết bị:</b>"), 0, 2);
    m_edtDevName = new QLineEdit(m_devFormPanel);
    formGrid->addWidget(m_edtDevName, 0, 3);

    formGrid->addWidget(new QLabel("<b>Vị trí lắp đặt:</b>"), 1, 0);
    m_edtDevLocation = new QLineEdit(m_devFormPanel);
    formGrid->addWidget(m_edtDevLocation, 1, 1);

    formGrid->addWidget(new QLabel("<b>Địa chỉ IP / MAC:</b>"), 1, 2);
    m_edtDevIp = new QLineEdit(m_devFormPanel);
    formGrid->addWidget(m_edtDevIp, 1, 3);

    formGrid->addWidget(new QLabel("<b>Trạng thái:</b>"), 2, 0);
    m_cmbDevStatus = new QComboBox(m_devFormPanel);
    m_cmbDevStatus->addItems({"Hoạt động", "Ngắt kết nối", "Bảo trì"});
    formGrid->addWidget(m_cmbDevStatus, 2, 1);

    auto *btnBox = new QHBoxLayout();
    m_btnSaveDev = new QPushButton("💾 LƯU THIẾT BỊ", m_devFormPanel);
    m_btnSaveDev->setStyleSheet("background-color: #16a34a; color: white; font-weight: bold; font-size: 13px; padding: 7px 16px;");
    m_btnCancelDev = new QPushButton("❌ HỦY", m_devFormPanel);
    m_btnCancelDev->setObjectName("btnCancel");
    m_btnCancelDev->setStyleSheet("background-color: #64748b; color: white; font-weight: bold; font-size: 13px; padding: 7px 16px;");
    btnBox->addWidget(m_btnSaveDev);
    btnBox->addWidget(m_btnCancelDev);
    formGrid->addLayout(btnBox, 2, 2, 1, 2);

    m_devFormPanel->setVisible(false);
    layout->addWidget(m_devFormPanel);

    // Device table
    auto *boxDev = new QGroupBox("Danh Sách Thiết Bị ESP32 Trong Hệ Thống", tab);
    auto *boxDevLayout = new QVBoxLayout(boxDev);
    boxDevLayout->setContentsMargins(6, 6, 6, 6);

    m_devTable = new QTableWidget(boxDev);
    m_devTable->setColumnCount(5);
    m_devTable->setHorizontalHeaderLabels({"Device ID", "Tên thiết bị", "Vị trí", "IP WiFi", "Trạng thái"});
    m_devTable->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    m_devTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_devTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    boxDevLayout->addWidget(m_devTable);

    layout->addWidget(boxDev);

    // Sensor table
    auto *boxSensor = new QGroupBox("Chi Tiết Cảm Biến Kết Nối Với Thiết Bị Được Chọn", tab);
    auto *boxSensorLayout = new QVBoxLayout(boxSensor);
    boxSensorLayout->setContentsMargins(6, 6, 6, 6);

    m_sensorTable = new QTableWidget(boxSensor);
    m_sensorTable->setColumnCount(4);
    m_sensorTable->setHorizontalHeaderLabels({"Tên Cảm Biến", "Chức năng / Đo đạc", "Chân Pin I2C / GPIO", "Trạng thái"});
    m_sensorTable->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    m_sensorTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    boxSensorLayout->addWidget(m_sensorTable);

    layout->addWidget(boxSensor, 1);

    if (!m_loginInfo.canManageDevices) {
        m_btnAddDev->setVisible(false);
        m_btnEditDev->setVisible(false);
        m_btnDeleteDev->setVisible(false);
    }

    connect(m_devTable, &QTableWidget::itemSelectionChanged, this, &MainWindow::onDeviceTableSelectionChanged);
    connect(m_btnAddDev, &QPushButton::clicked, this, &MainWindow::onAddDeviceClicked);
    connect(m_btnEditDev, &QPushButton::clicked, this, &MainWindow::onEditDeviceClicked);
    connect(m_btnDeleteDev, &QPushButton::clicked, this, &MainWindow::onDeleteDeviceClicked);
    connect(m_btnScanBle, &QPushButton::clicked, this, &MainWindow::onScanBleClicked);
    connect(m_btnSaveDev, &QPushButton::clicked, this, &MainWindow::onSaveDeviceClicked);
    connect(m_btnCancelDev, &QPushButton::clicked, this, [this]() { showDeviceForm(false); });

    refreshDeviceTable();
}

// =============================================================================
// TAB 4: XEM & THỐNG KÊ DỮ LIỆU CẢM BIẾN (STATISTICS & SQLITE DATABASE TAB)
// =============================================================================
void MainWindow::setupStatTab(QWidget *tab) {
    QVBoxLayout *layout = new QVBoxLayout(tab);
    layout->setSpacing(6);
    layout->setContentsMargins(8, 6, 8, 6);

    // ── 1. HÀNG THANH CÔNG CỤ BỘ LỌC & THAO TÁC CƠ SỞ DỮ LIỆU ─────────────
    QWidget *topFilterBox = new QWidget(tab);
    topFilterBox->setStyleSheet("background-color: #f1f5f9; border-radius: 6px; padding: 4px 8px; border: 1px solid #cbd5e1;");
    auto *filterRow = new QHBoxLayout(topFilterBox);
    filterRow->setContentsMargins(4, 2, 4, 2);
    filterRow->setSpacing(8);

    filterRow->addWidget(new QLabel("<b>Thiết bị:</b>", topFilterBox));
    m_cmbStatDevice = new QComboBox(topFilterBox);
    m_cmbStatDevice->addItems({"Tất cả thiết bị", "esp32_01", "esp32_02"});
    filterRow->addWidget(m_cmbStatDevice);

    filterRow->addWidget(new QLabel("<b>Cảm biến:</b>", topFilterBox));
    m_cmbStatSensor = new QComboBox(topFilterBox);
    m_cmbStatSensor->addItems({"Tất cả cảm biến", "MPU6050 (Gia tốc & Té ngã)", "MAX30102 (Nhịp tim & SpO2)"});
    filterRow->addWidget(m_cmbStatSensor);

    filterRow->addWidget(new QLabel("<b>Trạng thái:</b>", topFilterBox));
    m_cmbStatStatus = new QComboBox(topFilterBox);
    m_cmbStatStatus->addItems({"Tất cả bản ghi", "Chỉ sự cố Té ngã", "Chỉ Nhịp tim > 0"});
    filterRow->addWidget(m_cmbStatStatus);

    auto *btnLoadDb = new QPushButton("🔍 TẢI DỮ LIỆU SQLITE", topFilterBox);
    btnLoadDb->setStyleSheet("background-color: #2563eb; color: white; font-weight: bold; border-radius: 4px; padding: 6px 12px; font-size: 12px;");
    filterRow->addWidget(btnLoadDb);

    auto *btnExport = new QPushButton("📤 XUẤT CSV", topFilterBox);
    btnExport->setStyleSheet("background-color: #059669; color: white; font-weight: bold; border-radius: 4px; padding: 6px 12px; font-size: 12px;");
    filterRow->addWidget(btnExport);

    filterRow->addWidget(new QLabel("Xóa >", topFilterBox));
    m_spnPruneDays = new QSpinBox(topFilterBox);
    m_spnPruneDays->setRange(1, 365);
    m_spnPruneDays->setValue(30);
    m_spnPruneDays->setSuffix(" ngày");
    filterRow->addWidget(m_spnPruneDays);

    auto *btnPrune = new QPushButton("🗑️ XÓA CŨ", topFilterBox);
    btnPrune->setObjectName("btnDelete");
    btnPrune->setStyleSheet("background-color: #dc2626; color: white; font-weight: bold; border-radius: 4px; padding: 6px 10px; font-size: 12px;");
    filterRow->addWidget(btnPrune);

    m_btnRefreshStat = new QPushButton("🔄 LÀM MỚI", topFilterBox);
    m_btnRefreshStat->setStyleSheet("background-color: #475569; color: white; font-weight: bold; border-radius: 4px; padding: 6px 10px; font-size: 12px;");
    filterRow->addWidget(m_btnRefreshStat);

    layout->addWidget(topFilterBox);

    // ── 2. HÀNG THẺ KPI TỔNG QUAN (COMPACT HORIZONTAL KPI CARDS) ─────────
    QWidget *kpiBar = new QWidget(tab);
    auto *kpiLayout = new QHBoxLayout(kpiBar);
    kpiLayout->setContentsMargins(0, 0, 0, 0);
    kpiLayout->setSpacing(8);

    auto makeCompactCard = [](const QString &icon, const QString &title, QLabel *&valLbl, const QString &valColor, QWidget *parent) -> QWidget* {
        QWidget *card = new QWidget(parent);
        card->setStyleSheet(QString("background: #ffffff; border: 1px solid #e2e8f0; border-left: 4px solid %1; border-radius: 6px; padding: 4px 8px;").arg(valColor));
        auto *l = new QVBoxLayout(card);
        l->setContentsMargins(4, 2, 4, 2);
        l->setSpacing(1);

        QLabel *lblTitle = new QLabel(icon + " " + title, card);
        lblTitle->setStyleSheet("font-size: 11px; color: #64748b; font-weight: 600;");
        l->addWidget(lblTitle);

        valLbl = new QLabel("0", card);
        valLbl->setStyleSheet(QString("font-size: 14px; font-weight: 800; color: %1;").arg(valColor));
        l->addWidget(valLbl);

        return card;
    };

    kpiLayout->addWidget(makeCompactCard("📦", "Tổng Bản Ghi DB", m_lblTotalRecords, "#2563eb", kpiBar));
    kpiLayout->addWidget(makeCompactCard("🚨", "Sự Cố Té Ngã", m_lblFallCount, "#dc2626", kpiBar));
    kpiLayout->addWidget(makeCompactCard("💓", "Nhịp Tim (Min/Avg/Max)", m_lblHeartRateStats, "#059669", kpiBar));
    kpiLayout->addWidget(makeCompactCard("🫁", "SpO2 Trung Bình", m_lblSpo2Stats, "#0284c7", kpiBar));
    m_lblMaxAccel = new QLabel("0.0g", kpiBar); // dummy anchor
    m_lblMaxAccel->setVisible(false);

    layout->addWidget(kpiBar);

    // ── 3. SUB-TAB ĐIỀU HƯỚNG BẢNG DỮ LIỆU (TỐI ƯU KHÔNG GIAN TOÀN MÀN HÌNH) ──
    QTabWidget *subTab = new QTabWidget(tab);
    subTab->setStyleSheet(
        "QTabBar::tab { font-size: 12px; font-weight: 700; padding: 6px 14px; } "
        "QTabBar::tab:selected { color: #1e40af; border-bottom: 2px solid #2563eb; background: #eff6ff; }"
    );

    // SUB-TAB 1: Bảng Dữ Liệu SQLite Local
    QWidget *subTabSqlite = new QWidget();
    auto *sqliteLayout = new QVBoxLayout(subTabSqlite);
    sqliteLayout->setContentsMargins(4, 4, 4, 4);
    sqliteLayout->setSpacing(4);

    auto *dbInfoRow = new QHBoxLayout();
    m_lblDbPath  = new QLabel("📂 DB: /usr/local/bin/sensor_local.db", subTabSqlite);
    m_lblDbPath->setStyleSheet("font-size: 11px; color: #475569;");
    m_lblDbCount = new QLabel("📦 Tổng bản ghi: <b>0</b>", subTabSqlite);
    m_lblDbCount->setStyleSheet("font-size: 12px; color: #1d4ed8; font-weight: bold;");
    dbInfoRow->addWidget(m_lblDbPath, 3);
    dbInfoRow->addWidget(m_lblDbCount, 1);
    sqliteLayout->addLayout(dbInfoRow);

    m_dbTable = new QTableWidget(subTabSqlite);
    m_dbTable->setColumnCount(10);
    m_dbTable->setHorizontalHeaderLabels({
        "ID", "Thời gian", "Thiết bị",
        "Nhịp tim (BPM)", "SpO2 (%)",
        "Accel X", "Accel Y", "Accel Z",
        "Gyro Mag", "Té ngã"
    });
    m_dbTable->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    m_dbTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_dbTable->setAlternatingRowColors(true);
    sqliteLayout->addWidget(m_dbTable, 1);

    subTab->addTab(subTabSqlite, "🗄️ Cơ Sở Dữ Liệu SQLite Local (Raspberry Pi)");

    // SUB-TAB 2: Bảng Lịch Sử Lọc & Thống Kê
    QWidget *subTabHistory = new QWidget();
    auto *historyLayout = new QVBoxLayout(subTabHistory);
    historyLayout->setContentsMargins(4, 4, 4, 4);
    historyLayout->setSpacing(4);

    m_statTable = new QTableWidget(subTabHistory);
    m_statTable->setColumnCount(7);
    m_statTable->setHorizontalHeaderLabels({"Thời gian", "Thiết bị", "Cảm biến", "Gia tốc (g)", "Nhịp tim (BPM)", "SpO2 (%)", "Té ngã"});
    m_statTable->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    m_statTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_statTable->setAlternatingRowColors(true);
    historyLayout->addWidget(m_statTable, 1);

    subTab->addTab(subTabHistory, "📊 Chi Tiết Lọc & Thống Kê Theo Bộ Lọc");

    layout->addWidget(subTab, 1);

    // Signals & Slots
    connect(m_cmbStatDevice, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &MainWindow::onStatFilterChanged);
    connect(m_cmbStatSensor, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &MainWindow::onStatFilterChanged);
    connect(m_cmbStatStatus, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &MainWindow::onStatFilterChanged);
    connect(m_btnRefreshStat, &QPushButton::clicked, this, &MainWindow::pollSensorData);
    connect(btnLoadDb, &QPushButton::clicked, this, &MainWindow::onLoadDbClicked);
    connect(btnExport, &QPushButton::clicked, this, &MainWindow::onExportCsvClicked);
    connect(btnPrune,  &QPushButton::clicked, this, &MainWindow::onPruneDbClicked);

    if (m_db && m_db->isOpen()) {
        m_lblDbPath->setText("📂 DB: " + m_db->filePath());
        m_lblDbCount->setText(QString("📦 Tổng bản ghi: <b>%1</b>").arg(m_db->totalCount()));
    }
}

// =============================================================================
// CORE POLLING & HIGH PERFORMANCE OPTIMIZATIONS
// =============================================================================
void MainWindow::pollSensorData() {
    // Chỉ bỏ qua HTTP polling khi MQTT thực sự nhận dữ liệu mới trong 2.5s gần đây.
    qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    if (m_mqtt && m_mqtt->isConnected() && m_lastMqttMsgTime > 0 && (nowMs - m_lastMqttMsgTime < 2500)) {
        return;
    }
    QUrl url(m_serverBaseUrl + "/api/latest");
    QNetworkRequest request(url);
    request.setTransferTimeout(1500);
    m_netManager->get(request);
}

void MainWindow::onLatestDataReply(QNetworkReply *reply) {
    if (reply->error() != QNetworkReply::NoError) {
        m_failCount++;
        m_statusLabel->setText(QString("⚠️ Không thể kết nối Flask server (%1)").arg(reply->errorString()));
        return;
    }

    m_failCount = 0;

    QByteArray data = reply->readAll();
    QJsonParseError err;
    QJsonDocument doc = QJsonDocument::fromJson(data, &err);

    if (err.error != QJsonParseError::NoError || !doc.isArray()) {
        m_statusLabel->setText("⚠️ Nhận dữ liệu không hợp lệ từ Server");
        return;
    }

    m_recentDataArray = doc.array();

    if (m_recentDataArray.isEmpty()) {
        m_statusLabel->setText("ℹ️ Chưa có dữ liệu từ ESP32");
        return;
    }

    QJsonObject latestObj = m_recentDataArray.first().toObject();
    processJsonPayload(latestObj);

    if (m_tabWidget->currentIndex() == 3) {
        updateStatisticsAndTable();
    }

    m_statusLabel->setText(QString("✅ Đã cập nhật dữ liệu từ Server lúc %1")
                               .arg(QDateTime::currentDateTime().toString("hh:mm:ss")));
}

void MainWindow::processJsonPayload(const QJsonObject &json) {
    QString deviceId = json.value("device_id").toString("esp32_01");
    QString deviceName = json.value("device_name").toString(deviceId);
    m_deviceIdLabel->setText(QString("Thiết bị: %1 (%2)").arg(deviceName, deviceId));

    double hr   = json.value("heart_rate").toDouble(0.0);
    double spo2 = json.value("spo2").toDouble(-1.0);
    double ax   = json.value("accel_x").toDouble(0.0);
    double ay   = json.value("accel_y").toDouble(0.0);
    double az   = json.value("accel_z").toDouble(0.0);
    double gx   = json.value("gyro_x").toDouble(0.0);
    double gy   = json.value("gyro_y").toDouble(0.0);
    double gz   = json.value("gyro_z").toDouble(0.0);

    bool fallDetected = json.value("fall_detected").toBool(false) ||
                        json.value("fall_detected").toInt(0) == 1;

    if (hr > 0) {
        m_bpmValueLabel->setText(QString("%1 BPM").arg((int)hr));
        m_bpmBar->setValue(qBound(0, (int)hr, 200));
    } else {
        m_bpmValueLabel->setText("Đang đo...");
        m_bpmBar->setValue(0);
    }

    if (spo2 > 0) {
        m_spo2ValueLabel->setText(QString("%1 %").arg(spo2, 0, 'f', 1));
        m_spo2Bar->setValue(qBound(70, (int)spo2, 100));
    } else {
        m_spo2ValueLabel->setText("Đang đo...");
        m_spo2Bar->setValue(70);
    }

    float accelMag = std::sqrt(ax * ax + ay * ay + az * az) / 9.81f;
    m_accelValueLabel->setText(
        QString("X: %1 | Y: %2 | Z: %3 m/s²\nTổng gia tốc: %4 g")
            .arg(ax, 0, 'f', 2).arg(ay, 0, 'f', 2).arg(az, 0, 'f', 2)
            .arg(accelMag, 0, 'f', 2)
    );

    // ── Phân loại trạng thái chuyển động theo biên độ gia tốc ─────────────
    if (m_accelStatusLabel) {
        QString accelStatus;
        QString accelBg, accelFg;
        if (fallDetected) {
            accelStatus = "🚨 PHÁT HIỆN TÉ NGÃ!";
            accelBg = "#fee2e2"; accelFg = "#dc2626";
        } else if (accelMag < 0.3f) {
            accelStatus = "😴 Nằm yên / Không chuyển động";
            accelBg = "#f0fdf4"; accelFg = "#166534";
        } else if (accelMag < 0.8f) {
            accelStatus = "🟢 Bình thường (Ngồi / Đứng yên)";
            accelBg = "#dcfce7"; accelFg = "#15803d";
        } else if (accelMag < 1.5f) {
            accelStatus = "🚶 Đang di chuyển / Đi bộ";
            accelBg = "#dbeafe"; accelFg = "#1d4ed8";
        } else if (accelMag < 2.5f) {
            accelStatus = "⚠️ Chuyển động mạnh / Chạy";
            accelBg = "#fef9c3"; accelFg = "#92400e";
        } else {
            accelStatus = "🔴 Va chạm / Rung lắc cực mạnh";
            accelBg = "#fee2e2"; accelFg = "#dc2626";
        }
        m_accelStatusLabel->setText(accelStatus);
        m_accelStatusLabel->setStyleSheet(
            QString("font-size: 13px; font-weight: 800; color: %1; "
                    "background: %2; border-radius: 6px; padding: 4px 8px;")
            .arg(accelFg, accelBg)
        );
    }

    // ── Tính toán góc nghiêng từ gia tốc MPU6050 (Pitch, Roll, Tilt Angle) ─
    float accelNorm = std::sqrt(ax * ax + ay * ay + az * az);
    float tiltDeg   = 0.0f;
    float pitchDeg  = 0.0f;
    float rollDeg   = 0.0f;
    if (accelNorm > 0.05f) {
        // Góc nghiêng tổng so với phương thẳng đứng Z (0° = thăng bằng phẳng, 90° = đứng thẳng / nghiêng vuông góc)
        tiltDeg  = std::atan2(std::sqrt(ax * ax + ay * ay), std::abs(az)) * (180.0f / M_PI);
        pitchDeg = std::atan2(-ax, std::sqrt(ay * ay + az * az)) * (180.0f / M_PI);
        rollDeg  = std::atan2(ay, az) * (180.0f / M_PI);
    }

    float gyroMag  = std::sqrt(gx * gx + gy * gy + gz * gz);
    float gyroDegS = gyroMag * (180.0f / M_PI);

    if (m_gyroAngleLabel) {
        m_gyroAngleLabel->setText(QString("📐 Góc nghiêng: %1°").arg(tiltDeg, 0, 'f', 1));
    }

    m_gyroValueLabel->setText(
        QString("Pitch: %1° | Roll: %2°\nX: %3 | Y: %4 | Z: %5 rad/s (Xoay: %6°/s)")
            .arg(pitchDeg, 0, 'f', 1)
            .arg(rollDeg, 0, 'f', 1)
            .arg(gx, 0, 'f', 2).arg(gy, 0, 'f', 2).arg(gz, 0, 'f', 2)
            .arg(gyroDegS, 0, 'f', 1)
    );

    // ── Phân loại mức xoay / nghiêng theo góc nghiêng và gyroMag ─────────
    if (m_gyroStatusLabel) {
        QString gyroStatus;
        QString gyroBg, gyroFg;
        if (tiltDeg > 65.0f || gyroMag >= 1.5f) {
            gyroStatus = QString("🔴 Nghiêng lớn / Nguy cơ ngã (%1° | %2 rad/s)")
                             .arg(tiltDeg, 0, 'f', 0).arg(gyroMag, 0, 'f', 1);
            gyroBg = "#fee2e2"; gyroFg = "#dc2626";
        } else if (tiltDeg > 40.0f || gyroMag >= 0.8f) {
            gyroStatus = QString("🟡 Nghiêng nhiều / Vận động mạnh (%1°)")
                             .arg(tiltDeg, 0, 'f', 0);
            gyroBg = "#fef9c3"; gyroFg = "#92400e";
        } else if (tiltDeg > 20.0f || gyroMag >= 0.25f) {
            gyroStatus = QString("🔵 Nghiêng nhẹ / Cử động vừa (%1°)")
                             .arg(tiltDeg, 0, 'f', 0);
            gyroBg = "#dbeafe"; gyroFg = "#1d4ed8";
        } else {
            gyroStatus = QString("🟢 Cân bằng / Thẳng đứng (%1°)")
                             .arg(tiltDeg, 0, 'f', 0);
            gyroBg = "#dcfce7"; gyroFg = "#15803d";
        }
        m_gyroStatusLabel->setText(gyroStatus);
        m_gyroStatusLabel->setStyleSheet(
            QString("font-size: 13px; font-weight: 800; color: %1; "
                    "background: %2; border-radius: 6px; padding: 4px 8px;")
            .arg(gyroFg, gyroBg)
        );
    }

    // Cập nhật biểu đồ sóng thời gian thực
    if (m_realtimeChart) {
        m_realtimeChart->addDataPoint(hr, spo2, accelMag);
    }

    m_isFallDetected = fallDetected;
    if (m_isFallDetected) {
        m_emergencyBanner->setVisible(true);
        if (m_loginInfo.canControlDevices) {
            m_resetAlarmBtn->setVisible(true);
        }
        if (!m_alarmBlinkTimer->isActive()) {
            m_alarmBlinkTimer->start(400);
        }
    } else {
        m_emergencyBanner->setVisible(false);
        m_resetAlarmBtn->setVisible(false);
        m_alarmBlinkTimer->stop();
    }

    // ── Kiểm tra và hiển thị cảnh báo vượt ngưỡng ─────────────────────────
    {
        // Chi doi trang thai canh bao sau 3 mau lien tiep de tranh spam
        // alert=true/false khi gia tri cam bien dao dong quanh nguong.
        static int safeSamples = 0;
        static int alertSamples = 0;
        QStringList alerts;

        // Ngưỡng nhịp tim
        if (hr > 0 && hr > m_hrHighThreshold)
            alerts << QString("❤️ Nhịp tim CAO: %1 BPM (ng. %2)")
                          .arg((int)hr).arg(m_hrHighThreshold, 0, 'f', 0);
        if (hr > 0 && hr < m_hrLowThreshold)
            alerts << QString("❤️ Nhịp tim THẤP: %1 BPM (ng. %2)")
                          .arg((int)hr).arg(m_hrLowThreshold, 0, 'f', 0);

        // Ngưỡng SpO2
        if (spo2 > 0 && spo2 < m_spo2LowThreshold)
            alerts << QString("🫁 SpO2 thấp: %1% (ng. %2%)")
                          .arg(spo2, 0, 'f', 1).arg(m_spo2LowThreshold, 0, 'f', 1);

        // Ngưỡng gia tốc
        if (accelMag > m_accelHighThreshold)
            alerts << QString("📉 Gia tốc cao: %1g (ng. %2g)")
                          .arg(accelMag, 0, 'f', 2).arg(m_accelHighThreshold, 0, 'f', 2);

        // Ngưỡng gyro
        if (gyroMag > m_gyroHighThreshold)
            alerts << QString("🔄 Xoay đột ngột: %1 rad/s (ng. %2)")
                          .arg(gyroMag, 0, 'f', 2).arg(m_gyroHighThreshold, 0, 'f', 2);

        if (m_thresholdAlertLabel) {
            if (alerts.isEmpty()) {
                ++safeSamples;
                alertSamples = 0;
                m_thresholdAlertLabel->setText("✅  Tất cả chỉ số trong ngưỡng an toàn");
                m_thresholdAlertLabel->setStyleSheet(
                    "background-color: #dcfce7; color: #166534; font-size: 13px; font-weight: 600; "
                    "padding: 6px 12px; border-radius: 6px; border: 1px solid #86efac;"
                );
                // ── Auto tắt còi + LED khi mọi chỉ số trở về an toàn ────────
                if (m_autoBuzzerOn && safeSamples >= 3) {
                    m_autoBuzzerOn = false;
                    sendCommand("alert", false);
                    qDebug() << "[AutoBuzzer] Còi + LED TẮT - chỉ số trở về ngưỡng an toàn";
                }
            } else {
                ++alertSamples;
                safeSamples = 0;
                m_thresholdAlertLabel->setText("⚠️  VƯỢT NGƯỠNG: " + alerts.join("   |   "));
                // Màu cam/đỏ tùy mức độ
                bool isCritical = (hr > 0 && (hr > m_hrHighThreshold + 10 || hr < m_hrLowThreshold - 5)) ||
                                  (spo2 > 0 && spo2 < m_spo2LowThreshold - 4);
                if (isCritical) {
                    m_thresholdAlertLabel->setStyleSheet(
                        "background-color: #fee2e2; color: #dc2626; font-size: 13px; font-weight: 700; "
                        "padding: 6px 12px; border-radius: 6px; border: 2px solid #fca5a5;"
                    );
                } else {
                    m_thresholdAlertLabel->setStyleSheet(
                        "background-color: #fef9c3; color: #92400e; font-size: 13px; font-weight: 600; "
                        "padding: 6px 12px; border-radius: 6px; border: 1px solid #fde68a;"
                    );
                }
                // ── Auto bật còi + LED khi vượt ngưỡng (chỉ gửi 1 lần, không spam) ─
                if (!m_autoBuzzerOn && alertSamples >= 3 && m_loginInfo.canControlDevices) {
                    m_autoBuzzerOn = true;
                    sendCommand("alert", true);
                    qDebug() << "[AutoBuzzer] Còi + LED BẬT -" << alerts.join(", ");
                }
            }
        }
    }

    // High performance batch table update (Zero Delay)
    m_liveLogTable->setUpdatesEnabled(false);
    QString timeStr = json.value("received_at").toString(QDateTime::currentDateTime().toString("yyyy-MM-dd hh:mm:ss"));

    m_liveLogTable->insertRow(0);
    m_liveLogTable->setItem(0, 0, new QTableWidgetItem(timeStr));
    m_liveLogTable->setItem(0, 1, new QTableWidgetItem(deviceId));
    m_liveLogTable->setItem(0, 2, new QTableWidgetItem(hr > 0 ? QString::number((int)hr) : "--"));
    m_liveLogTable->setItem(0, 3, new QTableWidgetItem(spo2 > 0 ? QString::number(spo2, 'f', 1) : "--"));
    m_liveLogTable->setItem(0, 4, new QTableWidgetItem(QString::number(accelMag, 'f', 2)));
    m_liveLogTable->setItem(0, 5, new QTableWidgetItem(QString::number(gyroMag, 'f', 2)));

    QTableWidgetItem *fallItem = new QTableWidgetItem(
        fallDetected ? "⚠️ Trạng Thái Té Ngã" : "✅ Bình Thường"
    );
    if (fallDetected) {
        fallItem->setForeground(QBrush(QColor("#dc2626")));
        fallItem->setFont(QFont("Arial", 9, QFont::Bold));
        fallItem->setBackground(QBrush(QColor("#fee2e2")));
    } else {
        fallItem->setForeground(QBrush(QColor("#166534")));
    }
    m_liveLogTable->setItem(0, 6, fallItem);

    if (m_liveLogTable->rowCount() > 20) {
        m_liveLogTable->removeRow(20);
    }
    m_liveLogTable->setUpdatesEnabled(true);

    // ── Lưu vào SQLite local (Tối ưu hoá: Throttling 2 giây / lần ghi để không treo GUI) ─────────────────
    static qint64 s_lastDbInsertMs = 0;
    static qint64 s_lastDbCountMs  = 0;
    static int    s_cachedTotalDb  = -1;
    qint64 nowMs = QDateTime::currentMSecsSinceEpoch();

    if (m_db && m_db->isOpen()) {
        // Chỉ ghi DB khi có té ngã HOẶC đã cách lần ghi trước > 2000ms
        if (fallDetected || (nowMs - s_lastDbInsertMs >= 2000)) {
            s_lastDbInsertMs = nowMs;
            SensorRecord rec;
            rec.receivedAt   = json.value("received_at")
                                   .toString(QDateTime::currentDateTime().toString("yyyy-MM-dd hh:mm:ss"));
            rec.deviceId     = deviceId;
            rec.heartRate    = hr;
            rec.spo2         = spo2;
            rec.accelX       = ax;
            rec.accelY       = ay;
            rec.accelZ       = az;
            rec.gyroX        = gx;
            rec.gyroY        = gy;
            rec.gyroZ        = gz;
            rec.fallDetected = fallDetected;
            m_db->insertRecord(rec);
        }

        // Cập nhật số bản ghi lên UI (cache 10 giây/lần để tránh SELECT COUNT(*) làm chậm UI)
        if (m_lblDbCount) {
            if (s_cachedTotalDb < 0 || (nowMs - s_lastDbCountMs >= 10000)) {
                s_cachedTotalDb = m_db->totalCount();
                s_lastDbCountMs = nowMs;
            }
            m_lblDbCount->setText(QString("Tổng bản ghi DB: <b>%1</b>").arg(s_cachedTotalDb));
        }
    }
}

void MainWindow::onTabChanged(int index) {
    if (index == 1) {
        refreshUserTable();
    } else if (index == 2) {
        refreshDeviceTable();
    } else if (index == 3) {
        updateStatisticsAndTable();
    }
}

void MainWindow::sendCommand(const QString &cmd, bool value) {
    if (!m_loginInfo.canControlDevices) {
        QMessageBox::warning(this, "Không có quyền", "Tài khoản của bạn chưa được gán quyền gửi lệnh điều khiển!");
        return;
    }

    QJsonObject json;
    json["command"] = cmd;
    json["value"] = value;
    json["device_id"] = "esp32_01";
    QJsonDocument doc(json);

    // Gửi qua MQTT (tức thì, real-time <100ms)
    if (m_mqtt && m_mqtt->isConnected()) {
        m_mqtt->publish("esp32/command/control", doc.toJson(QJsonDocument::Compact));
        qDebug() << "[MainWindow] Đã gửi lệnh MQTT:" << cmd << value;
    }

    // Gửi qua HTTP POST (dự phòng)
    QUrl url(m_serverBaseUrl + "/api/command");
    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    m_netManager->post(request, doc.toJson());

    m_statusLabel->setText(QString("📤 Đã gửi lệnh '%1=%2' (MQTT + HTTP)...").arg(cmd, value ? "true" : "false"));
}


void MainWindow::onCommandReply(QNetworkReply *reply) {
    if (reply->error() == QNetworkReply::NoError) {
        m_statusLabel->setText("✅ Flask Server đã nhận lệnh điều khiển thành công!");
    } else {
        m_statusLabel->setText(QString("❌ Lỗi gửi lệnh: %1").arg(reply->errorString()));
    }
}

void MainWindow::resetEmergencyAlarm() {
    if (!m_loginInfo.canControlDevices) return;
    sendCommand("reset_alarm", true);
    m_isFallDetected = false;
    m_emergencyBanner->setVisible(false);
    m_resetAlarmBtn->setVisible(false);
    m_alarmBlinkTimer->stop();
    m_statusLabel->setText("🟢 Đã reset cảnh báo khẩn cấp.");
}

void MainWindow::onLogoutClicked() {
    if (QMessageBox::question(this, "Đăng xuất", "Bạn có chắc chắn muốn đăng xuất khỏi hệ thống?", QMessageBox::Yes | QMessageBox::No) == QMessageBox::Yes) {
        m_logoutRequested = true;
        close();
    }
}

// =============================================================================
// TAB 2 HELPERS: USER MANAGEMENT
// =============================================================================
void MainWindow::refreshUserTable() {
    m_userTable->setUpdatesEnabled(false);
    m_userTable->setRowCount(0);
    const auto users = UserStore::instance().allUsers();
    for (int i = 0; i < users.size(); ++i) {
        const auto &u = users[i];
        m_userTable->insertRow(i);
        m_userTable->setItem(i, 0, new QTableWidgetItem(u.username));
        m_userTable->setItem(i, 1, new QTableWidgetItem(u.fullName));

        QString roleName;
        switch (u.role) {
        case UserRole::Admin:    roleName = "👑 Admin"; break;
        case UserRole::NhanVien: roleName = "👨‍⚕️ Nhân Viên"; break;
        case UserRole::Viewer:   roleName = "👁️ Chỉ Xem"; break;
        }
        m_userTable->setItem(i, 2, new QTableWidgetItem(roleName));
        m_userTable->setItem(i, 3, new QTableWidgetItem(u.canControlDevices ? "✅ Có" : "❌ Không"));
        m_userTable->setItem(i, 4, new QTableWidgetItem(u.canManageDevices  ? "✅ Có" : "❌ Không"));
        m_userTable->setItem(i, 5, new QTableWidgetItem(u.canManageUsers    ? "✅ Có" : "❌ Không"));
    }
    if (!users.isEmpty()) {
        m_userTable->selectRow(0);
    }
    m_userTable->setUpdatesEnabled(true);
}

void MainWindow::onUserTableSelectionChanged() {
    bool hasSel = m_userTable->currentRow() >= 0;
    m_btnEditUser->setEnabled(hasSel);
    m_btnDeleteUser->setEnabled(hasSel);
}

void MainWindow::showUserForm(bool show, bool editMode) {
    m_userFormPanel->setVisible(show);
    m_isUserEditing = editMode;
    m_edtUsername->setEnabled(!editMode);
    if (!show) {
        m_edtUsername->clear();
        m_edtPassword->clear();
        m_edtFullName->clear();
    }
}

void MainWindow::onAddUserClicked() {
    m_editingUsername.clear();
    showUserForm(true, false);
    m_cmbUserRole->setCurrentIndex(1);
    updateCheckboxesFromRole(UserRole::NhanVien);
    m_edtUsername->setFocus();
}

void MainWindow::onEditUserClicked() {
    int row = m_userTable->currentRow();
    if (row < 0) return;
    QString username = m_userTable->item(row, 0)->text();

    UserRecord rec;
    if (UserStore::instance().findUser(username, rec)) {
        m_editingUsername = rec.username;
        m_edtUsername->setText(rec.username);
        m_edtPassword->setText(rec.password);
        m_edtFullName->setText(rec.fullName);

        int idx = m_cmbUserRole->findData(static_cast<int>(rec.role));
        if (idx >= 0) m_cmbUserRole->setCurrentIndex(idx);

        m_chkControl->setChecked(rec.canControlDevices);
        m_chkManageDevices->setChecked(rec.canManageDevices);
        m_chkManageUsers->setChecked(rec.canManageUsers);
        m_chkViewStats->setChecked(rec.canViewStats);

        showUserForm(true, true);
    }
}

void MainWindow::onDeleteUserClicked() {
    int row = m_userTable->currentRow();
    if (row < 0) return;
    QString username = m_userTable->item(row, 0)->text();

    if (QMessageBox::question(this, "Xác nhận", QString("Bạn có chắc muốn xóa tài khoản '%1'?").arg(username)) == QMessageBox::Yes) {
        QString err;
        if (UserStore::instance().deleteUser(username, err)) {
            refreshUserTable();
            setUserStatus("Đã xóa tài khoản thành công!", true);
        } else {
            setUserStatus(err, false);
        }
    }
}

void MainWindow::onSaveUserClicked() {
    UserRecord rec;
    rec.username          = m_edtUsername->text().trimmed();
    rec.password          = m_edtPassword->text();
    rec.fullName          = m_edtFullName->text().trimmed();
    rec.role              = static_cast<UserRole>(m_cmbUserRole->currentData().toInt());
    rec.canControlDevices = m_chkControl->isChecked();
    rec.canManageDevices  = m_chkManageDevices->isChecked();
    rec.canManageUsers    = m_chkManageUsers->isChecked();
    rec.canViewStats      = m_chkViewStats->isChecked();

    QString err;
    bool ok = false;
    if (m_isUserEditing) {
        ok = UserStore::instance().updateUser(m_editingUsername, rec, err);
    } else {
        ok = UserStore::instance().addUser(rec, err);
    }

    if (ok) {
        showUserForm(false);
        refreshUserTable();
        setUserStatus(m_isUserEditing ? "Đã cập nhật thông tin và gán quyền!" : "Đã thêm tài khoản mới thành công!", true);
    } else {
        setUserStatus(err, false);
    }
}

void MainWindow::onUserRoleComboChanged(int index) {
    UserRole role = static_cast<UserRole>(m_cmbUserRole->itemData(index).toInt());
    updateCheckboxesFromRole(role);
}

void MainWindow::updateCheckboxesFromRole(UserRole role) {
    switch (role) {
    case UserRole::Admin:
        m_chkControl->setChecked(true);
        m_chkManageDevices->setChecked(true);
        m_chkManageUsers->setChecked(true);
        m_chkViewStats->setChecked(true);
        break;
    case UserRole::NhanVien:
        m_chkControl->setChecked(true);
        m_chkManageDevices->setChecked(false);
        m_chkManageUsers->setChecked(false);
        m_chkViewStats->setChecked(true);
        break;
    case UserRole::Viewer:
        m_chkControl->setChecked(false);
        m_chkManageDevices->setChecked(false);
        m_chkManageUsers->setChecked(false);
        m_chkViewStats->setChecked(true);
        break;
    }
}

void MainWindow::setUserStatus(const QString &msg, bool ok) {
    m_lblUserStatus->setText(msg);
    m_lblUserStatus->setStyleSheet(ok ? "color: #166534; font-weight: bold;" : "color: #dc2626; font-weight: bold;");
}

// =============================================================================
// TAB 3 HELPERS: DEVICE MANAGEMENT
// =============================================================================
void MainWindow::loadSampleDevices() {
    if (!m_devicesList.isEmpty()) return;

    DeviceInfoItem d1;
    d1.id = "esp32_01";
    d1.name = "ESP32 Giám sát té ngã #1";
    d1.location = "Phòng 101 - Giường 1";
    d1.ipAddress = "192.168.137.45";
    d1.status = "Hoạt động";

    DeviceInfoItem d2;
    d2.id = "esp32_02";
    d2.name = "ESP32 Giám sát té ngã #2";
    d2.location = "Phòng 102 - Giường 3";
    d2.ipAddress = "192.168.137.46";
    d2.status = "Hoạt động";

    m_devicesList.append(d1);
    m_devicesList.append(d2);
}

void MainWindow::refreshDeviceTable() {
    m_devTable->setUpdatesEnabled(false);
    m_devTable->setRowCount(0);
    for (int i = 0; i < m_devicesList.size(); ++i) {
        const auto &d = m_devicesList[i];
        m_devTable->insertRow(i);
        m_devTable->setItem(i, 0, new QTableWidgetItem(d.id));
        m_devTable->setItem(i, 1, new QTableWidgetItem(d.name));
        m_devTable->setItem(i, 2, new QTableWidgetItem(d.location));
        m_devTable->setItem(i, 3, new QTableWidgetItem(d.ipAddress));
        m_devTable->setItem(i, 4, new QTableWidgetItem(d.status));
    }
    if (!m_devicesList.isEmpty()) {
        m_devTable->selectRow(0);
    }
    m_devTable->setUpdatesEnabled(true);
}

void MainWindow::onDeviceTableSelectionChanged() {
    int row = m_devTable->currentRow();
    if (row >= 0 && row < m_devicesList.size()) {
        refreshSensorTable(m_devicesList[row].id);
    }
}

void MainWindow::refreshSensorTable(const QString &deviceId) {
    m_sensorTable->setUpdatesEnabled(false);
    m_sensorTable->setRowCount(0);

    m_sensorTable->insertRow(0);
    m_sensorTable->setItem(0, 0, new QTableWidgetItem("MPU6050"));
    m_sensorTable->setItem(0, 1, new QTableWidgetItem("Gia tốc & Con quay (Té ngã)"));
    m_sensorTable->setItem(0, 2, new QTableWidgetItem("SDA: GPIO21, SCL: GPIO22"));
    m_sensorTable->setItem(0, 3, new QTableWidgetItem("Hoạt động"));

    m_sensorTable->insertRow(1);
    m_sensorTable->setItem(1, 0, new QTableWidgetItem("MAX30102"));
    m_sensorTable->setItem(1, 1, new QTableWidgetItem("Nhịp tim & SpO2"));
    m_sensorTable->setItem(1, 2, new QTableWidgetItem("SDA: GPIO21, SCL: GPIO22"));
    m_sensorTable->setItem(1, 3, new QTableWidgetItem(deviceId == "esp32_01" ? "Hoạt động" : "Ngắt kết nối"));

    m_sensorTable->setUpdatesEnabled(true);
}

void MainWindow::showDeviceForm(bool show, bool editMode) {
    m_devFormPanel->setVisible(show);
    m_isDevEditing = editMode;
    m_edtDevId->setEnabled(!editMode);
    if (!show) {
        m_edtDevId->clear();
        m_edtDevName->clear();
        m_edtDevLocation->clear();
        m_edtDevIp->clear();
    }
}

void MainWindow::onAddDeviceClicked() {
    showDeviceForm(true, false);
    m_edtDevId->setFocus();
}

void MainWindow::onEditDeviceClicked() {
    int row = m_devTable->currentRow();
    if (row < 0 || row >= m_devicesList.size()) return;
    const auto &d = m_devicesList[row];
    m_editingDevId = d.id;
    m_edtDevId->setText(d.id);
    m_edtDevName->setText(d.name);
    m_edtDevLocation->setText(d.location);
    m_edtDevIp->setText(d.ipAddress);
    m_cmbDevStatus->setCurrentText(d.status);
    showDeviceForm(true, true);
}

void MainWindow::onDeleteDeviceClicked() {
    int row = m_devTable->currentRow();
    if (row < 0 || row >= m_devicesList.size()) return;
    QString id = m_devicesList[row].id;
    if (QMessageBox::question(this, "Xác nhận", QString("Bạn có chắc muốn xóa thiết bị '%1'?").arg(id)) == QMessageBox::Yes) {
        m_devicesList.removeAt(row);
        refreshDeviceTable();
        setDeviceStatus("Đã xóa thiết bị thành công!", true);
    }
}

void MainWindow::onSaveDeviceClicked() {
    QString id = m_edtDevId->text().trimmed();
    QString name = m_edtDevName->text().trimmed();
    if (id.isEmpty() || name.isEmpty()) {
        setDeviceStatus("ID và Tên thiết bị không được để trống", false);
        return;
    }

    if (m_isDevEditing) {
        for (auto &d : m_devicesList) {
            if (d.id == m_editingDevId) {
                d.name = name;
                d.location = m_edtDevLocation->text().trimmed();
                d.ipAddress = m_edtDevIp->text().trimmed();
                d.status = m_cmbDevStatus->currentText();
                break;
            }
        }
        setDeviceStatus("Đã cập nhật thiết bị!", true);
    } else {
        DeviceInfoItem d;
        d.id = id;
        d.name = name;
        d.location = m_edtDevLocation->text().trimmed();
        d.ipAddress = m_edtDevIp->text().trimmed();
        d.status = m_cmbDevStatus->currentText();
        m_devicesList.append(d);
        setDeviceStatus("Đã thêm thiết bị mới!", true);
    }
    showDeviceForm(false);
    refreshDeviceTable();
}

void MainWindow::setDeviceStatus(const QString &msg, bool ok) {
    m_lblDevStatus->setText(msg);
    m_lblDevStatus->setStyleSheet(ok ? "color: #166534; font-weight: bold;" : "color: #dc2626; font-weight: bold;");
}

void MainWindow::onScanBleClicked() {
    if (m_btnScanBle) {
        m_btnScanBle->setEnabled(false);
        m_btnScanBle->setText("⏳ Đang quét BLE...");
    }
    setDeviceStatus("🔍 Đang phát hiện các thiết bị BLE ESP32 xung quanh (4s)...", true);

    QUrl url(m_serverBaseUrl + "/api/ble/scan");
    QNetworkRequest request(url);
    request.setTransferTimeout(6000);
    m_netManager->get(request);
}

void MainWindow::onBleScanReply(QNetworkReply *reply) {
    if (m_btnScanBle) {
        m_btnScanBle->setEnabled(true);
        m_btnScanBle->setText("🔍 Dò tìm BLE ESP32");
    }

    if (reply->error() != QNetworkReply::NoError) {
        setDeviceStatus("❌ Lỗi dò tìm BLE: " + reply->errorString(), false);
        QMessageBox::warning(this, "Lỗi BLE Scan", "Không thể kết nối đến dịch vụ dò tìm BLE!\nChi tiết: " + reply->errorString());
        return;
    }

    QByteArray data = reply->readAll();
    QJsonParseError err;
    QJsonDocument doc = QJsonDocument::fromJson(data, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) {
        setDeviceStatus("❌ Dữ liệu phản hồi BLE không hợp lệ", false);
        return;
    }

    QJsonArray devArray = doc.object().value("devices").toArray();
    setDeviceStatus(QString("✅ Đã dò tìm xong! Phát hiện %1 thiết bị BLE.").arg(devArray.size()), true);

    // Hiển thị Dialog kết quả Dò tìm BLE
    QDialog scanDialog(this);
    scanDialog.setWindowTitle("🔍 Dò Tìm Thiết Bị BLE ESP32 (Cấu Hình)");
    scanDialog.resize(700, 430);
    scanDialog.setStyleSheet(TAB_LIGHT_STYLE);

    QVBoxLayout *dLayout = new QVBoxLayout(&scanDialog);

    QLabel *lblTitle = new QLabel("📡 <b>Danh Sách Thiết Bị BLE Xung Quanh Phát Hiện Được</b>", &scanDialog);
    lblTitle->setStyleSheet("font-size: 14px; color: #1e40af;");
    dLayout->addWidget(lblTitle);

    QLabel *lblSub = new QLabel("Chọn thiết bị ESP32 bên dưới để tự động điền cấu hình và thêm vào hệ thống:", &scanDialog);
    lblSub->setStyleSheet("font-size: 12px; color: #475569;");
    dLayout->addWidget(lblSub);

    QTableWidget *scanTable = new QTableWidget(0, 5, &scanDialog);
    scanTable->setHorizontalHeaderLabels({"Tên Thiết Bị", "Địa Chỉ MAC", "Tín Hiệu (RSSI)", "Nhận Diện", "Thao Tác"});
    scanTable->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    scanTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    scanTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    scanTable->setAlternatingRowColors(true);

    for (int i = 0; i < devArray.size(); ++i) {
        QJsonObject dObj = devArray[i].toObject();
        QString name = dObj.value("name").toString("ESP32 BLE");
        QString addr = dObj.value("address").toString("00:00:00:00:00:00");
        int rssi = dObj.value("rssi").toInt(-70);
        bool isEsp32 = dObj.value("is_esp32").toBool(true);
        QString devId = dObj.value("device_id").toString("esp32_01");

        scanTable->insertRow(i);
        scanTable->setItem(i, 0, new QTableWidgetItem(name));
        scanTable->setItem(i, 1, new QTableWidgetItem(addr));

        QTableWidgetItem *rssiItem = new QTableWidgetItem(QString("%1 dBm %2").arg(rssi).arg(rssi > -65 ? "📶 Mạnh" : "📶 Vừa"));
        if (rssi > -65) rssiItem->setForeground(QBrush(QColor("#166534")));
        else rssiItem->setForeground(QBrush(QColor("#d97706")));
        scanTable->setItem(i, 2, rssiItem);

        QTableWidgetItem *typeItem = new QTableWidgetItem(isEsp32 ? "⚡ ESP32 Health" : "🔹 BLE Device");
        if (isEsp32) {
            typeItem->setForeground(QBrush(QColor("#2563eb")));
            typeItem->setFont(QFont("Arial", 9, QFont::Bold));
        }
        scanTable->setItem(i, 3, typeItem);

        QPushButton *btnSelect = new QPushButton("➕ Chọn & Thêm", scanTable);
        btnSelect->setStyleSheet("background-color: #2563eb; color: #ffffff; font-weight: bold; padding: 4px 8px; border-radius: 4px;");

        connect(btnSelect, &QPushButton::clicked, [this, &scanDialog, devId, name, addr]() {
            showDeviceForm(true, false);
            m_edtDevId->setText(devId);
            m_edtDevName->setText(name);
            m_edtDevLocation->setText("Phòng Giám Sát BLE");
            m_edtDevIp->setText(addr);
            m_cmbDevStatus->setCurrentText("Hoạt động");

            setDeviceStatus(QString("✅ Đã chọn BLE: %1 [%2]. Nhấn 'Lưu thiết bị' để hoàn tất!").arg(name, devId), true);
            scanDialog.accept();
        });

        scanTable->setCellWidget(i, 4, btnSelect);
    }

    dLayout->addWidget(scanTable);

    QHBoxLayout *bRow = new QHBoxLayout();
    QPushButton *btnReScan = new QPushButton("🔄 Quét lại", &scanDialog);
    QPushButton *btnClose = new QPushButton("Đóng", &scanDialog);
    btnClose->setObjectName("btnCancel");

    connect(btnReScan, &QPushButton::clicked, [this, &scanDialog]() {
        scanDialog.reject();
        onScanBleClicked();
    });
    connect(btnClose, &QPushButton::clicked, &scanDialog, &QDialog::reject);

    bRow->addWidget(btnReScan);
    bRow->addStretch();
    bRow->addWidget(btnClose);
    dLayout->addLayout(bRow);

    scanDialog.exec();
}

// =============================================================================
// TAB 4 HELPERS: STATISTICS & ANALYTICS
// =============================================================================
void MainWindow::onStatFilterChanged() {
    updateStatisticsAndTable();
}

void MainWindow::updateStatisticsAndTable() {
    m_statTable->setUpdatesEnabled(false);

    QString targetDev = m_cmbStatDevice->currentText();
    int sensorIdx = m_cmbStatSensor->currentIndex();
    int statusIdx = m_cmbStatStatus->currentIndex();

    m_statTable->setRowCount(0);

    int count = 0;
    int fallCount = 0;
    float maxAccel = 0.0f;

    double hrSum = 0;
    int hrValidCount = 0;
    double hrMin = 999;
    double hrMax = 0;

    double spo2Sum = 0;
    int spo2ValidCount = 0;

    int row = 0;
    for (int i = 0; i < m_recentDataArray.size(); ++i) {
        QJsonObject obj = m_recentDataArray[i].toObject();
        QString dev = obj.value("device_id").toString();
        bool isFall = obj.value("fall_detected").toBool() || obj.value("fall_detected").toInt() == 1;

        double ax = obj.value("accel_x").toDouble();
        double ay = obj.value("accel_y").toDouble();
        double az = obj.value("accel_z").toDouble();
        float accelMag = std::sqrt(ax * ax + ay * ay + az * az) / 9.81f;

        double hr = obj.value("heart_rate").toDouble();
        double spo2 = obj.value("spo2").toDouble();
        QString timeStr = obj.value("received_at").toString();

        if (targetDev != "Tất cả thiết bị" && dev != targetDev) continue;
        if (statusIdx == 1 && !isFall) continue;
        if (statusIdx == 2 && hr <= 0) continue;

        count++;
        if (isFall) fallCount++;
        if (accelMag > maxAccel) maxAccel = accelMag;

        if (hr > 0) {
            hrSum += hr;
            hrValidCount++;
            if (hr < hrMin) hrMin = hr;
            if (hr > hrMax) hrMax = hr;
        }

        if (spo2 > 0) {
            spo2Sum += spo2;
            spo2ValidCount++;
        }

        m_statTable->insertRow(row);
        m_statTable->setItem(row, 0, new QTableWidgetItem(timeStr));
        m_statTable->setItem(row, 1, new QTableWidgetItem(dev));
        m_statTable->setItem(row, 2, new QTableWidgetItem(sensorIdx == 1 ? "MPU6050" : (sensorIdx == 2 ? "MAX30102" : "MPU6050 + MAX30102")));
        m_statTable->setItem(row, 3, new QTableWidgetItem(QString::number(accelMag, 'f', 2) + " g"));
        m_statTable->setItem(row, 4, new QTableWidgetItem(hr > 0 ? QString::number(hr, 'f', 0) + " BPM" : "--"));
        m_statTable->setItem(row, 5, new QTableWidgetItem(spo2 > 0 ? QString::number(spo2, 'f', 1) + " %" : "--"));

        auto *itemFall = new QTableWidgetItem(isFall ? "⚠️ TÉ NGÃ!" : "Bình thường");
        if (isFall) {
            itemFall->setForeground(QBrush(QColor("#dc2626")));
            itemFall->setFont(QFont("Arial", 9, QFont::Bold));
        } else {
            itemFall->setForeground(QBrush(QColor("#166534")));
        }
        m_statTable->setItem(row, 6, itemFall);
        row++;
    }

    m_lblTotalRecords->setText(QString::number(count));
    m_lblFallCount->setText(QString::number(fallCount));
    m_lblFallCount->setStyleSheet(fallCount > 0 ? "font-size: 16px; font-weight: bold; color: #dc2626;" : "font-size: 16px; font-weight: bold; color: #166534;");
    m_lblMaxAccel->setText(QString::number(maxAccel, 'f', 2) + " g");

    if (hrValidCount > 0) {
        double hrAvg = hrSum / hrValidCount;
        m_lblHeartRateStats->setText(QString("%1 / %2 / %3 BPM")
                                      .arg(QString::number(hrMin, 'f', 0))
                                      .arg(QString::number(hrAvg, 'f', 0))
                                      .arg(QString::number(hrMax, 'f', 0)));
    } else {
        m_lblHeartRateStats->setText("Chưa có mẫu hợp lệ");
    }

    if (spo2ValidCount > 0) {
        double spo2Avg = spo2Sum / spo2ValidCount;
        m_lblSpo2Stats->setText(QString("%1 %").arg(QString::number(spo2Avg, 'f', 1)));
    } else {
        m_lblSpo2Stats->setText("Chưa có mẫu hợp lệ");
    }

    m_statTable->setUpdatesEnabled(true);
}

// =============================================================================
// SQLITE LOCAL DATABASE HANDLERS
// =============================================================================
void MainWindow::onLoadDbClicked()
{
    if (!m_db || !m_db->isOpen()) {
        QMessageBox::warning(this, "SQLite", "Cơ sở dữ liệu chưa mở hoặc bị lỗi!");
        return;
    }

    QList<SensorRecord> records = m_db->queryRecent(200);

    m_dbTable->setUpdatesEnabled(false);
    m_dbTable->setRowCount(0);

    int row = 0;
    for (const SensorRecord &r : records) {
        m_dbTable->insertRow(row);
        m_dbTable->setItem(row, 0, new QTableWidgetItem(QString::number(r.id)));
        m_dbTable->setItem(row, 1, new QTableWidgetItem(r.receivedAt));
        m_dbTable->setItem(row, 2, new QTableWidgetItem(r.deviceId));
        m_dbTable->setItem(row, 3, new QTableWidgetItem(
            r.heartRate > 0 ? QString::number(r.heartRate, 'f', 0) : "--"));
        m_dbTable->setItem(row, 4, new QTableWidgetItem(
            r.spo2 > 0 ? QString::number(r.spo2, 'f', 1) : "--"));
        m_dbTable->setItem(row, 5, new QTableWidgetItem(QString::number(r.accelX, 'f', 2)));
        m_dbTable->setItem(row, 6, new QTableWidgetItem(QString::number(r.accelY, 'f', 2)));
        m_dbTable->setItem(row, 7, new QTableWidgetItem(QString::number(r.accelZ, 'f', 2)));
        float gyroMag = std::sqrt(r.gyroX * r.gyroX + r.gyroY * r.gyroY + r.gyroZ * r.gyroZ);
        m_dbTable->setItem(row, 8, new QTableWidgetItem(QString::number(gyroMag, 'f', 2)));

        auto *fallItem = new QTableWidgetItem(r.fallDetected ? "⚠️ Té ngã!" : "Bình thường");
        if (r.fallDetected) {
            fallItem->setForeground(QBrush(QColor("#dc2626")));
            fallItem->setFont(QFont("Arial", 9, QFont::Bold));
        } else {
            fallItem->setForeground(QBrush(QColor("#166534")));
        }
        m_dbTable->setItem(row, 9, fallItem);
        row++;
    }

    m_dbTable->setUpdatesEnabled(true);

    // Cập nhật thông tin DB stats
    DbStats stats = m_db->queryStats();
    m_lblTotalRecords->setText(QString::number(stats.totalRecords));
    m_lblFallCount->setText(QString::number(stats.fallCount));
    m_lblMaxAccel->setText(QString::number(stats.maxAccel, 'f', 2) + " g");
    m_lblHeartRateStats->setText(
        QString("%1 / %2 / %3 BPM")
            .arg(stats.minHr, 0, 'f', 0)
            .arg(stats.avgHr, 0, 'f', 0)
            .arg(stats.maxHr, 0, 'f', 0));
    m_lblSpo2Stats->setText(QString("%1 %").arg(stats.avgSpo2, 0, 'f', 1));
    m_lblDbCount->setText(QString("📦 Tổng bản ghi DB: <b>%1</b>").arg(stats.totalRecords));

    m_statusLabel->setText(QString("📊 Đã tải %1 bản ghi từ SQLite local").arg(records.size()));
}

void MainWindow::onExportCsvClicked()
{
    if (!m_db || !m_db->isOpen()) {
        QMessageBox::warning(this, "SQLite", "Cơ sở dữ liệu chưa mở!");
        return;
    }

    // Gợi ý tên file với timestamp
    QString defaultName = QString("sensor_export_%1.csv")
                              .arg(QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss"));
    QString savePath = QFileDialog::getSaveFileName(
        this,
        "Xuất dữ liệu cảm biến ra CSV",
        QStandardPaths::writableLocation(QStandardPaths::HomeLocation) + "/" + defaultName,
        "CSV Files (*.csv);;All Files (*)"
    );

    if (savePath.isEmpty()) return;

    if (m_db->exportToCsv(savePath)) {
        QMessageBox::information(this, "Xuất CSV thành công",
            QString("✅ Đã xuất dữ liệu ra file:\n%1").arg(savePath));
        m_statusLabel->setText("✅ Xuất CSV thành công: " + savePath);
    } else {
        QMessageBox::critical(this, "Lỗi xuất CSV",
            "❌ Không thể ghi file CSV. Kiểm tra quyền ghi thư mục!");
    }
}

void MainWindow::onPruneDbClicked()
{
    if (!m_db || !m_db->isOpen()) {
        QMessageBox::warning(this, "SQLite", "Cơ sở dữ liệu chưa mở!");
        return;
    }

    int days = m_spnPruneDays->value();
    auto reply = QMessageBox::question(
        this,
        "Xác nhận xóa dữ liệu",
        QString("Bạn có chắc muốn xóa tất cả bản ghi cảm biến\ncũ hơn %1 ngày khỏi SQLite local?\n\nHành động này không thể hoàn tác!").arg(days),
        QMessageBox::Yes | QMessageBox::No
    );

    if (reply != QMessageBox::Yes) return;

    int removed = m_db->pruneOldRecords(days);
    m_lblDbCount->setText(QString("📦 Tổng bản ghi DB: <b>%1</b>").arg(m_db->totalCount()));
    m_statusLabel->setText(QString("🗑️ Đã xóa %1 bản ghi cũ hơn %2 ngày khỏi SQLite.").arg(removed).arg(days));

    QMessageBox::information(this, "Xóa xong",
        QString("✅ Đã xóa %1 bản ghi cũ hơn %2 ngày.\nDung lượng DB đã được thu hồi.").arg(removed).arg(days));
}

// =============================================================================
// MQTT CLIENT SLOT HANDLERS
// =============================================================================
// =============================================================================
// MQTT CLIENT SLOT HANDLERS
// =============================================================================
void MainWindow::onMqttConnected() {
    qDebug() << "[MainWindow] MQTT/BLE bridge connected!";
    if (m_bleStatusLabel) {
        m_bleStatusLabel->setText("MQTT: Đã nối | BLE: Đang kiểm tra...");
        m_bleStatusLabel->setStyleSheet("font-size: 12px; color: #1e40af; background: #dbeafe; padding: 4px 10px; border-radius: 8px; font-weight: bold; border: 1px solid #93c5fd;");
    }
    if (m_bleReconnectBtn) {
        m_bleReconnectBtn->setText("🔄 Quét / Kết Nối Lại");
        m_bleReconnectBtn->setStyleSheet("background-color: #f1f5f9; color: #475569; font-weight: 600; font-size: 12px; padding: 4px 12px; border-radius: 8px; border: 1px solid #cbd5e1;");
        m_bleReconnectBtn->setEnabled(true);
    }
}

void MainWindow::onMqttDisconnected() {
    qDebug() << "[MainWindow] MQTT/BLE bridge disconnected.";
    if (m_bleStatusLabel) {
        m_bleStatusLabel->setText("MQTT: Mất Kết Nối");
        m_bleStatusLabel->setStyleSheet("font-size: 12px; color: #dc2626; background: #fee2e2; padding: 4px 10px; border-radius: 8px; font-weight: bold; border: 1px solid #fca5a5;");
    }
    if (m_bleReconnectBtn) {
        m_bleReconnectBtn->setText("KẾT NỐI LẠI BLE");
        m_bleReconnectBtn->setStyleSheet("background-color: #dc2626; color: #ffffff; font-weight: bold; font-size: 12px; padding: 4px 14px; border-radius: 8px; border: 1px solid #b91c1c;");
        m_bleReconnectBtn->setEnabled(true);
    }
}

void MainWindow::onMqttStateChanged(MqttClient::State state) {
    if (!m_bleStatusLabel) return;
    switch (state) {
    case MqttClient::State::Connected:
        m_bleStatusLabel->setText("MQTT: Đã nối | BLE: Đang kiểm tra...");
        m_bleStatusLabel->setStyleSheet("font-size: 12px; color: #1e40af; background: #dbeafe; padding: 4px 10px; border-radius: 8px; font-weight: bold; border: 1px solid #93c5fd;");
        if (m_bleReconnectBtn) {
            m_bleReconnectBtn->setText("🔄 Quét / Kết Nối Lại");
            m_bleReconnectBtn->setStyleSheet("background-color: #f1f5f9; color: #475569; font-weight: 600; font-size: 12px; padding: 4px 12px; border-radius: 8px; border: 1px solid #cbd5e1;");
        }
        break;
    case MqttClient::State::Connecting:
        m_bleStatusLabel->setText("BLE: Đang kết nối...");
        m_bleStatusLabel->setStyleSheet("font-size: 12px; color: #92400e; background: #fef9c3; padding: 4px 10px; border-radius: 8px; font-weight: bold; border: 1px solid #fde047;");
        break;
    case MqttClient::State::Disconnected:
        m_bleStatusLabel->setText("MQTT: Mất Kết Nối");
        m_bleStatusLabel->setStyleSheet("font-size: 12px; color: #dc2626; background: #fee2e2; padding: 4px 10px; border-radius: 8px; font-weight: bold; border: 1px solid #fca5a5;");
        if (m_bleReconnectBtn) {
            m_bleReconnectBtn->setText("KẾT NỐI LẠI BLE");
            m_bleReconnectBtn->setStyleSheet("background-color: #dc2626; color: #ffffff; font-weight: bold; font-size: 12px; padding: 4px 14px; border-radius: 8px; border: 1px solid #b91c1c;");
        }
        break;
    }
}

void MainWindow::onMqttMessage(const QString &topic, const QByteArray &payload) {
    if (topic == "esp32/sensor/data") {
        QJsonParseError err;
        QJsonDocument doc = QJsonDocument::fromJson(payload, &err);
        if (err.error == QJsonParseError::NoError && doc.isObject()) {
            m_lastMqttMsgTime = QDateTime::currentMSecsSinceEpoch();
            QJsonObject sensorObj = doc.object();
            // Cập nhật giao diện real-time ngay tức thì (<100ms)
            processJsonPayload(sensorObj);
            m_statusLabel->setText(QString("Real-time update (MQTT) lúc %1")
                                       .arg(QDateTime::currentDateTime().toString("hh:mm:ss")));
        }
    } else if (topic == "esp32/status") {
        QJsonParseError err;
        QJsonDocument doc = QJsonDocument::fromJson(payload, &err);
        if (err.error == QJsonParseError::NoError && doc.isObject()) {
            QString devId  = doc.object().value("device_id").toString("esp32_01");
            QString status = doc.object().value("status").toString("unknown");
            if (status == "online") {
                m_deviceIdLabel->setText(QString("Thiết bị: %1 (● Online)").arg(devId));
                if (m_bleStatusLabel) {
                    m_bleStatusLabel->setText("BLE: Đã Kết Nối");
                    m_bleStatusLabel->setStyleSheet("font-size: 12px; color: #166534; background: #dcfce7; padding: 4px 10px; border-radius: 8px; font-weight: bold; border: 1px solid #86efac;");
                }
                if (m_bleReconnectBtn) {
                    m_bleReconnectBtn->setText("🔄 Quét / Kết Nối Lại");
                    m_bleReconnectBtn->setStyleSheet("background-color: #f1f5f9; color: #475569; font-weight: 600; font-size: 12px; padding: 4px 12px; border-radius: 8px; border: 1px solid #cbd5e1;");
                }
            } else if (status == "offline") {
                m_deviceIdLabel->setText(QString("Thiết bị: %1 (● Offline)").arg(devId));
                // ESP32 offline -> cập nhật BLE label & nút reconnect
                if (m_bleStatusLabel) {
                    m_bleStatusLabel->setText("BLE: ESP32 Offline");
                    m_bleStatusLabel->setStyleSheet("font-size: 12px; color: #dc2626; background: #fee2e2; padding: 4px 10px; border-radius: 8px; font-weight: bold; border: 1px solid #fca5a5;");
                }
                if (m_bleReconnectBtn) {
                    m_bleReconnectBtn->setText("KẾT NỐI LẠI BLE");
                    m_bleReconnectBtn->setStyleSheet("background-color: #dc2626; color: #ffffff; font-weight: bold; font-size: 12px; padding: 4px 14px; border-radius: 8px; border: 1px solid #b91c1c;");
                    m_bleReconnectBtn->setEnabled(true);
                }
            }
        }
    }
}

void MainWindow::openThresholdSettings() {
    QDialog dialog(this);
    dialog.setWindowTitle("⚙️ Cài đặt ngưỡng tự động bật còi");
    dialog.setMinimumWidth(430);

    QVBoxLayout *dialogLayout = new QVBoxLayout(&dialog);
    QLabel *help = new QLabel(
        "Còi và LED sẽ tự bật khi một chỉ số vượt ngưỡng trong 3 mẫu liên tiếp. "
        "Cấu hình được lưu lại cho các lần chạy sau.", &dialog);
    help->setWordWrap(true);
    help->setStyleSheet("color:#475569; padding:6px; background:#f1f5f9; border-radius:5px;");
    dialogLayout->addWidget(help);

    QFormLayout *form = new QFormLayout();
    auto makeSpin = [&dialog](double min, double max, double value,
                              double step, int decimals, const QString &suffix) {
        QDoubleSpinBox *spin = new QDoubleSpinBox(&dialog);
        spin->setRange(min, max);
        spin->setValue(value);
        spin->setSingleStep(step);
        spin->setDecimals(decimals);
        spin->setSuffix(suffix);
        spin->setMinimumWidth(170);
        return spin;
    };

    QDoubleSpinBox *hrLow = makeSpin(30, 100, m_hrLowThreshold, 1, 0, " BPM");
    QDoubleSpinBox *hrHigh = makeSpin(60, 220, m_hrHighThreshold, 1, 0, " BPM");
    QDoubleSpinBox *spo2Low = makeSpin(70, 100, m_spo2LowThreshold, 1, 0, " %");
    QDoubleSpinBox *accelHigh = makeSpin(0.5, 8.0, m_accelHighThreshold, 0.1, 1, " g");
    QDoubleSpinBox *gyroHigh = makeSpin(0.1, 20.0, m_gyroHighThreshold, 0.1, 1, " rad/s");

    form->addRow("Nhịp tim thấp hơn:", hrLow);
    form->addRow("Nhịp tim cao hơn:", hrHigh);
    form->addRow("SpO₂ thấp hơn:", spo2Low);
    form->addRow("Gia tốc cao hơn:", accelHigh);
    form->addRow("Gyro cao hơn:", gyroHigh);
    dialogLayout->addLayout(form);

    QDialogButtonBox *buttons = new QDialogButtonBox(
        QDialogButtonBox::Save | QDialogButtonBox::Cancel, &dialog);
    buttons->button(QDialogButtonBox::Save)->setText("💾 Lưu ngưỡng");
    buttons->button(QDialogButtonBox::Cancel)->setText("Hủy");
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, [&]() {
        if (hrLow->value() >= hrHigh->value()) {
            QMessageBox::warning(&dialog, "Ngưỡng không hợp lệ",
                                 "Ngưỡng nhịp tim thấp phải nhỏ hơn ngưỡng nhịp tim cao.");
            return;
        }
        dialog.accept();
    });
    dialogLayout->addWidget(buttons);

    if (dialog.exec() != QDialog::Accepted) return;

    m_hrLowThreshold = hrLow->value();
    m_hrHighThreshold = hrHigh->value();
    m_spo2LowThreshold = spo2Low->value();
    m_accelHighThreshold = accelHigh->value();
    m_gyroHighThreshold = gyroHigh->value();

    QSettings settings("ICTU", "HealthMonitoring");
    settings.setValue("alerts/hrLow", m_hrLowThreshold);
    settings.setValue("alerts/hrHigh", m_hrHighThreshold);
    settings.setValue("alerts/spo2Low", m_spo2LowThreshold);
    settings.setValue("alerts/accelHigh", m_accelHighThreshold);
    settings.setValue("alerts/gyroHigh", m_gyroHighThreshold);
    settings.sync();

    m_statusLabel->setText(QString("✅ Đã lưu ngưỡng: HR %1–%2 BPM, SpO₂ ≥%3%, gia tốc ≤%4g, gyro ≤%5 rad/s")
        .arg(m_hrLowThreshold, 0, 'f', 0)
        .arg(m_hrHighThreshold, 0, 'f', 0)
        .arg(m_spo2LowThreshold, 0, 'f', 0)
        .arg(m_accelHighThreshold, 0, 'f', 1)
        .arg(m_gyroHighThreshold, 0, 'f', 1));
}

// =============================================================================
// BLE RECONNECT SLOT
// =============================================================================
void MainWindow::onBleReconnectClicked() {
    if (m_bleStatusLabel) {
        m_bleStatusLabel->setText("BLE: Đang kết nối lại...");
        m_bleStatusLabel->setStyleSheet("font-size: 12px; color: #92400e; background: #fef9c3; padding: 4px 10px; border-radius: 8px; font-weight: bold; border: 1px solid #fde047;");
    }
    if (m_bleReconnectBtn) {
        m_bleReconnectBtn->setText("Đang thử lại...");
        m_bleReconnectBtn->setEnabled(false);
        QTimer::singleShot(4000, this, [this]() {
            if (m_bleReconnectBtn) {
                m_bleReconnectBtn->setEnabled(true);
                m_bleReconnectBtn->setText("KẾT NỐI LẠI BLE");
            }
        });
    }

    // Chỉ gửi một lần. Không ngắt MQTT vì MQTT là đường truyền lệnh tới bridge.
    QJsonObject command;
    command["command"] = "reconnect_ble";
    command["value"] = true;
    command["device_id"] = "esp32_01";
    const QByteArray payload = QJsonDocument(command).toJson(QJsonDocument::Compact);
    if (m_mqtt && m_mqtt->isConnected()) {
        m_mqtt->publish("esp32/command/control", payload);
    } else {
        QNetworkRequest request(QUrl(m_serverBaseUrl + "/api/command"));
        request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
        m_netManager->post(request, payload);
    }
    m_statusLabel->setText("🔄 Đang gửi yêu cầu kết nối lại BLE...");
}
