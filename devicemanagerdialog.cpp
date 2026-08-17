#include "devicemanagerdialog.h"
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QGridLayout>
#include <QHeaderView>
#include <QMessageBox>
#include <QFrame>
#include <QScreen>
#include <QGuiApplication>
#include <QGroupBox>

static const char *DEV_DLG_LIGHT_STYLE = R"(
QDialog {
    background-color: #f8fafc;
    font-family: 'Segoe UI', Arial, sans-serif;
    font-size: 13px;
    color: #0f172a;
}
QWidget#headerStrip {
    background-color: #ffffff;
    border-bottom: 1px solid #e2e8f0;
}
QLabel#lblHeader {
    color: #0f172a;
    font-size: 16px;
    font-weight: 800;
}
QTableWidget {
    background-color: #ffffff;
    alternate-background-color: #f8fafc;
    color: #0f172a;
    gridline-color: #e2e8f0;
    border: 1px solid #cbd5e1;
    border-radius: 6px;
    selection-background-color: #2563eb;
    selection-color: #ffffff;
    font-size: 12px;
}
QHeaderView::section {
    background-color: #f1f5f9;
    color: #334155;
    padding: 7px;
    border: none;
    border-right: 1px solid #cbd5e1;
    border-bottom: 1px solid #cbd5e1;
    font-weight: 700;
}
QLineEdit, QComboBox {
    background-color: #ffffff;
    color: #0f172a;
    border: 1px solid #cbd5e1;
    border-radius: 5px;
    padding: 6px 10px;
}
QGroupBox {
    color: #0f172a;
    font-weight: bold;
    border: 1px solid #e2e8f0;
    border-radius: 6px;
    margin-top: 8px;
    padding-top: 8px;
    background-color: #ffffff;
}
QPushButton {
    background-color: #2563eb;
    color: #ffffff;
    border: none;
    border-radius: 5px;
    padding: 6px 16px;
    font-weight: 700;
    min-height: 28px;
}
QPushButton:hover { background-color: #1d4ed8; }
QPushButton:disabled { background-color: #e2e8f0; color: #94a3b8; }
QPushButton#btnDelete { background-color: #dc2626; }
QPushButton#btnDelete:hover { background-color: #b91c1c; }
QPushButton#btnCancel { background-color: #64748b; }
QPushButton#btnCancel:hover { background-color: #475569; }
)";

DeviceManagerDialog::DeviceManagerDialog(UserRole role, QWidget *parent)
    : QDialog(parent), m_userRole(role)
{
    setWindowTitle("Quản Lý Thiết Bị & Cảm Biến");
    resize(880, 590);
    setStyleSheet(DEV_DLG_LIGHT_STYLE);

    loadSampleDevices();
    buildUi();

    if (auto *scr = QGuiApplication::primaryScreen()) {
        QRect g = scr->geometry();
        move((g.width() - width()) / 2, (g.height() - height()) / 2);
    }
}

void DeviceManagerDialog::loadSampleDevices()
{
    DeviceItem d1;
    d1.id = "esp32_01";
    d1.name = "ESP32 Giám sát té ngã #1";
    d1.location = "Phòng 101 - Giường 1";
    d1.ipAddress = "192.168.137.45";
    d1.status = "Hoạt động";
    d1.sensors.append({"MPU6050", "Gia tốc & Con quay (Té ngã)", "SDA: GPIO21, SCL: GPIO22", "Hoạt động"});
    d1.sensors.append({"MAX30102", "Nhịp tim & SpO2", "SDA: GPIO21, SCL: GPIO22", "Hoạt động"});

    DeviceItem d2;
    d2.id = "esp32_02";
    d2.name = "ESP32 Giám sát té ngã #2";
    d2.location = "Phòng 102 - Giường 3";
    d2.ipAddress = "192.168.137.46";
    d2.status = "Hoạt động";
    d2.sensors.append({"MPU6050", "Gia tốc & Con quay (Té ngã)", "SDA: GPIO21, SCL: GPIO22", "Hoạt động"});
    d2.sensors.append({"MAX30102", "Nhịp tim & SpO2", "SDA: GPIO21, SCL: GPIO22", "Ngắt kết nối"});

    m_devices.append(d1);
    m_devices.append(d2);
}

void DeviceManagerDialog::buildUi()
{
    auto *mainLayout = new QVBoxLayout(this);
    mainLayout->setContentsMargins(0, 0, 0, 0);

    // Header
    auto *headerStrip = new QWidget(this);
    headerStrip->setObjectName("headerStrip");
    auto *hLayout = new QVBoxLayout(headerStrip);
    hLayout->setContentsMargins(20, 12, 20, 12);
    auto *lblTitle = new QLabel("⚙️ QUẢN LÝ THIẾT BỊ VÀ CẢM BIẾN ESP32", headerStrip);
    lblTitle->setObjectName("lblHeader");
    auto *lblSub = new QLabel(
        m_userRole == UserRole::Admin
            ? "Quyền Admin: Thêm, Sửa, Xóa thiết bị và cấu hình cảm biến"
            : "Quyền Xem: Chỉ có thể xem danh sách thiết bị và trạng thái cảm biến", headerStrip);
    lblSub->setStyleSheet("color: #64748b; font-size: 11px;");
    hLayout->addWidget(lblTitle);
    hLayout->addWidget(lblSub);
    mainLayout->addWidget(headerStrip);

    // Body
    auto *body = new QWidget(this);
    auto *bodyLayout = new QVBoxLayout(body);
    bodyLayout->setContentsMargins(15, 10, 15, 15);

    // Form Panel (Thêm/Sửa) - Chỉ Admin
    m_formPanel = new QWidget(body);
    auto *formGrid = new QGridLayout(m_formPanel);
    formGrid->setContentsMargins(10, 10, 10, 10);

    formGrid->addWidget(new QLabel("Mã thiết bị ID:"), 0, 0);
    m_edtId = new QLineEdit(m_formPanel);
    formGrid->addWidget(m_edtId, 0, 1);

    formGrid->addWidget(new QLabel("Tên thiết bị:"), 0, 2);
    m_edtName = new QLineEdit(m_formPanel);
    formGrid->addWidget(m_edtName, 0, 3);

    formGrid->addWidget(new QLabel("Vị trí lắp đặt:"), 1, 0);
    m_edtLocation = new QLineEdit(m_formPanel);
    formGrid->addWidget(m_edtLocation, 1, 1);

    formGrid->addWidget(new QLabel("Địa chỉ IP:"), 1, 2);
    m_edtIp = new QLineEdit(m_formPanel);
    formGrid->addWidget(m_edtIp, 1, 3);

    formGrid->addWidget(new QLabel("Trạng thái:"), 2, 0);
    m_cmbStatus = new QComboBox(m_formPanel);
    m_cmbStatus->addItems({"Hoạt động", "Ngắt kết nối", "Bảo trì"});
    formGrid->addWidget(m_cmbStatus, 2, 1);

    auto *btnBox = new QHBoxLayout();
    m_btnSave = new QPushButton("💾 Lưu thiết bị", m_formPanel);
    m_btnCancel = new QPushButton("❌ Hủy", m_formPanel);
    m_btnCancel->setObjectName("btnCancel");
    btnBox->addWidget(m_btnSave);
    btnBox->addWidget(m_btnCancel);
    formGrid->addLayout(btnBox, 2, 2, 1, 2);

    m_formPanel->setVisible(false);
    bodyLayout->addWidget(m_formPanel);

    // Bảng thiết bị
    auto *boxDev = new QGroupBox("Danh Sách Thiết Bị ESP32 Trong Hệ Thống", body);
    auto *boxDevLayout = new QVBoxLayout(boxDev);

    m_deviceTable = new QTableWidget(boxDev);
    m_deviceTable->setColumnCount(5);
    m_deviceTable->setHorizontalHeaderLabels({"Device ID", "Tên thiết bị", "Vị trí", "IP WiFi", "Trạng thái"});
    m_deviceTable->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    m_deviceTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_deviceTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    boxDevLayout->addWidget(m_deviceTable);

    // Action buttons
    auto *actRow = new QHBoxLayout();
    m_btnAdd = new QPushButton("➕ Thêm thiết bị", boxDev);
    m_btnEdit = new QPushButton("✏️ Sửa thiết bị", boxDev);
    m_btnDelete = new QPushButton("🗑️ Xóa thiết bị", boxDev);
    m_btnDelete->setObjectName("btnDelete");
    m_lblStatus = new QLabel("", boxDev);

    actRow->addWidget(m_btnAdd);
    actRow->addWidget(m_btnEdit);
    actRow->addWidget(m_btnDelete);
    actRow->addWidget(m_lblStatus, 1);
    boxDevLayout->addLayout(actRow);

    bodyLayout->addWidget(boxDev);

    // Bảng Cảm biến của thiết bị chọn
    auto *boxSensor = new QGroupBox("Chi Tiết Cảm Biến Kết Nối Với Thiết Bị Được Chọn", body);
    auto *boxSensorLayout = new QVBoxLayout(boxSensor);

    m_sensorTable = new QTableWidget(boxSensor);
    m_sensorTable->setColumnCount(4);
    m_sensorTable->setHorizontalHeaderLabels({"Tên Cảm Biến", "Chức năng / Đo đạc", "Chân Pin I2C / GPIO", "Trạng thái"});
    m_sensorTable->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    m_sensorTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    boxSensorLayout->addWidget(m_sensorTable);

    bodyLayout->addWidget(boxSensor);
    mainLayout->addWidget(body);

    if (m_userRole != UserRole::Admin) {
        m_btnAdd->setVisible(false);
        m_btnEdit->setVisible(false);
        m_btnDelete->setVisible(false);
    }

    connect(m_deviceTable, &QTableWidget::itemSelectionChanged, this, &DeviceManagerDialog::onTableSelectionChanged);
    connect(m_btnAdd, &QPushButton::clicked, this, &DeviceManagerDialog::onAddDeviceClicked);
    connect(m_btnEdit, &QPushButton::clicked, this, &DeviceManagerDialog::onEditDeviceClicked);
    connect(m_btnDelete, &QPushButton::clicked, this, &DeviceManagerDialog::onDeleteDeviceClicked);
    connect(m_btnSave, &QPushButton::clicked, this, &DeviceManagerDialog::onSaveDeviceClicked);
    connect(m_btnCancel, &QPushButton::clicked, this, [this]() { showForm(false); });

    refreshDeviceTable();
}

void DeviceManagerDialog::refreshDeviceTable()
{
    m_deviceTable->setRowCount(0);
    for (int i = 0; i < m_devices.size(); ++i) {
        const auto &d = m_devices[i];
        m_deviceTable->insertRow(i);
        m_deviceTable->setItem(i, 0, new QTableWidgetItem(d.id));
        m_deviceTable->setItem(i, 1, new QTableWidgetItem(d.name));
        m_deviceTable->setItem(i, 2, new QTableWidgetItem(d.location));
        m_deviceTable->setItem(i, 3, new QTableWidgetItem(d.ipAddress));
        m_deviceTable->setItem(i, 4, new QTableWidgetItem(d.status));
    }
    if (!m_devices.isEmpty()) {
        m_deviceTable->selectRow(0);
    }
}

void DeviceManagerDialog::onTableSelectionChanged()
{
    int row = m_deviceTable->currentRow();
    if (row >= 0 && row < m_devices.size()) {
        refreshSensorTable(m_devices[row].id);
    }
}

void DeviceManagerDialog::refreshSensorTable(const QString &deviceId)
{
    m_sensorTable->setRowCount(0);
    for (const auto &d : m_devices) {
        if (d.id == deviceId) {
            for (int i = 0; i < d.sensors.size(); ++i) {
                const auto &s = d.sensors[i];
                m_sensorTable->insertRow(i);
                m_sensorTable->setItem(i, 0, new QTableWidgetItem(s.name));
                m_sensorTable->setItem(i, 1, new QTableWidgetItem(s.type));
                m_sensorTable->setItem(i, 2, new QTableWidgetItem(s.pinout));
                m_sensorTable->setItem(i, 3, new QTableWidgetItem(s.status));
            }
            break;
        }
    }
}

void DeviceManagerDialog::showForm(bool show, bool editMode)
{
    m_formPanel->setVisible(show);
    m_isEditing = editMode;
    m_edtId->setEnabled(!editMode);
    if (!show) {
        m_edtId->clear();
        m_edtName->clear();
        m_edtLocation->clear();
        m_edtIp->clear();
    }
}

void DeviceManagerDialog::onAddDeviceClicked()
{
    showForm(true, false);
    m_edtId->setFocus();
}

void DeviceManagerDialog::onEditDeviceClicked()
{
    int row = m_deviceTable->currentRow();
    if (row < 0 || row >= m_devices.size()) {
        setStatus("Vui lòng chọn thiết bị cần sửa", false);
        return;
    }
    const auto &d = m_devices[row];
    m_editingId = d.id;
    m_edtId->setText(d.id);
    m_edtName->setText(d.name);
    m_edtLocation->setText(d.location);
    m_edtIp->setText(d.ipAddress);
    m_cmbStatus->setCurrentText(d.status);
    showForm(true, true);
}

void DeviceManagerDialog::onDeleteDeviceClicked()
{
    int row = m_deviceTable->currentRow();
    if (row < 0 || row >= m_devices.size()) {
        setStatus("Vui lòng chọn thiết bị cần xóa", false);
        return;
    }
    QString id = m_devices[row].id;
    if (QMessageBox::question(this, "Xác nhận", QString("Bạn có chắc muốn xóa thiết bị '%1'?").arg(id)) == QMessageBox::Yes) {
        m_devices.removeAt(row);
        refreshDeviceTable();
        setStatus("Đã xóa thiết bị thành công!", true);
    }
}

void DeviceManagerDialog::onSaveDeviceClicked()
{
    QString id = m_edtId->text().trimmed();
    QString name = m_edtName->text().trimmed();
    if (id.isEmpty() || name.isEmpty()) {
        setStatus("ID và Tên thiết bị không được để trống", false);
        return;
    }

    if (m_isEditing) {
        for (auto &d : m_devices) {
            if (d.id == m_editingId) {
                d.name = name;
                d.location = m_edtLocation->text().trimmed();
                d.ipAddress = m_edtIp->text().trimmed();
                d.status = m_cmbStatus->currentText();
                break;
            }
        }
        setStatus("Đã cập nhật thiết bị!", true);
    } else {
        DeviceItem d;
        d.id = id;
        d.name = name;
        d.location = m_edtLocation->text().trimmed();
        d.ipAddress = m_edtIp->text().trimmed();
        d.status = m_cmbStatus->currentText();
        d.sensors.append({"MPU6050", "Gia tốc & Con quay (Té ngã)", "SDA: GPIO21, SCL: GPIO22", "Hoạt động"});
        d.sensors.append({"MAX30102", "Nhịp tim & SpO2", "SDA: GPIO21, SCL: GPIO22", "Hoạt động"});
        m_devices.append(d);
        setStatus("Đã thêm thiết bị mới!", true);
    }
    showForm(false);
    refreshDeviceTable();
}

void DeviceManagerDialog::setStatus(const QString &msg, bool ok)
{
    m_lblStatus->setText(msg);
    m_lblStatus->setStyleSheet(ok ? "color: #166534; font-weight: bold;" : "color: #dc2626; font-weight: bold;");
}
