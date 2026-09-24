#ifndef DEVICEMANAGERDIALOG_H
#define DEVICEMANAGERDIALOG_H

#include "logindialog.h"
#include <QDialog>
#include <QTableWidget>
#include <QLineEdit>
#include <QComboBox>
#include <QPushButton>
#include <QLabel>
#include <QList>

struct SensorInfo {
    QString name;       // MPU6050, MAX30102
    QString type;       // Motion/Fall, HeartRate/SpO2
    QString pinout;     // SDA:21, SCL:22
    QString status;     // Hoạt động, Lỗi I2C
};

struct DeviceItem {
    QString id;         // esp32_01
    QString name;       // ESP32 #1 - Tầng 1
    QString location;   // Phòng bệnh 101
    QString ipAddress;  // 192.168.137.45
    QString status;     // Online, Offline
    QList<SensorInfo> sensors;
};

class DeviceManagerDialog : public QDialog
{
    Q_OBJECT

public:
    explicit DeviceManagerDialog(UserRole role, QWidget *parent = nullptr);

    friend class ScreenshotGenerator;

private slots:
    void onAddDeviceClicked();
    void onEditDeviceClicked();
    void onDeleteDeviceClicked();
    void onSaveDeviceClicked();
    void onTableSelectionChanged();

private:
    UserRole m_userRole;

    QTableWidget *m_deviceTable;
    QTableWidget *m_sensorTable;

    QPushButton  *m_btnAdd;
    QPushButton  *m_btnEdit;
    QPushButton  *m_btnDelete;
    QLabel       *m_lblStatus;

    // Form
    QWidget      *m_formPanel;
    QLineEdit    *m_edtId;
    QLineEdit    *m_edtName;
    QLineEdit    *m_edtLocation;
    QLineEdit    *m_edtIp;
    QComboBox    *m_cmbStatus;
    QPushButton  *m_btnSave;
    QPushButton  *m_btnCancel;

    bool         m_isEditing = false;
    QString      m_editingId;

    QList<DeviceItem> m_devices;

    void buildUi();
    void loadSampleDevices();
    void refreshDeviceTable();
    void refreshSensorTable(const QString &deviceId);
    void showForm(bool show, bool editMode = false);
    void setStatus(const QString &msg, bool ok = true);
};

#endif // DEVICEMANAGERDIALOG_H
