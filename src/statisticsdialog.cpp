#include "statisticsdialog.h"
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QGridLayout>
#include <QHeaderView>
#include <QGroupBox>
#include <QScreen>
#include <QGuiApplication>
#include <QNetworkRequest>
#include <QJsonDocument>
#include <QUrl>
#include <cmath>

static const char *STAT_DLG_LIGHT_STYLE = R"(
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
QGroupBox {
    color: #0f172a;
    font-weight: bold;
    border: 1px solid #e2e8f0;
    border-radius: 6px;
    margin-top: 8px;
    padding-top: 8px;
    background-color: #ffffff;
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
QComboBox, QPushButton {
    background-color: #ffffff;
    color: #0f172a;
    border: 1px solid #cbd5e1;
    border-radius: 5px;
    padding: 5px 10px;
}
QPushButton {
    background-color: #2563eb;
    color: #ffffff;
    font-weight: bold;
}
QPushButton:hover { background-color: #1d4ed8; }
)";

StatisticsDialog::StatisticsDialog(const QJsonArray &recentData, QWidget *parent)
    : QDialog(parent),
      m_netManager(new QNetworkAccessManager(this)),
      m_rawData(recentData)
{
    setWindowTitle("Thống Kê & Xem Dữ Liệu Cảm Biến");
    resize(960, 630);
    setStyleSheet(STAT_DLG_LIGHT_STYLE);

    buildUi();
    updateStatisticsAndTable();

    if (auto *scr = QGuiApplication::primaryScreen()) {
        QRect g = scr->geometry();
        move((g.width() - width()) / 2, (g.height() - height()) / 2);
    }
}

void StatisticsDialog::buildUi()
{
    auto *mainLayout = new QVBoxLayout(this);
    mainLayout->setContentsMargins(0, 0, 0, 0);

    // Header
    auto *headerStrip = new QWidget(this);
    headerStrip->setObjectName("headerStrip");
    auto *hLayout = new QVBoxLayout(headerStrip);
    hLayout->setContentsMargins(20, 12, 20, 12);
    auto *lblTitle = new QLabel("📊 XEM VÀ THỐNG KÊ DỮ LIỆU CẢM BIẾN TỪNG THIẾT BỊ", headerStrip);
    lblTitle->setObjectName("lblHeader");
    auto *lblSub = new QLabel("Thống kê dữ liệu Gia tốc (MPU6050), Nhịp tim & SpO2 (MAX30102) và Sự cố Té ngã", headerStrip);
    lblSub->setStyleSheet("color: #64748b; font-size: 11px;");
    hLayout->addWidget(lblTitle);
    hLayout->addWidget(lblSub);
    mainLayout->addWidget(headerStrip);

    // Body
    auto *body = new QWidget(this);
    auto *bodyLayout = new QVBoxLayout(body);
    bodyLayout->setContentsMargins(15, 10, 15, 15);

    // Filter Bar
    auto *filterBox = new QHBoxLayout();
    filterBox->addWidget(new QLabel("Chọn Thiết bị:"));
    m_cmbDevice = new QComboBox(body);
    m_cmbDevice->addItems({"Tất cả thiết bị", "esp32_01", "esp32_02"});
    filterBox->addWidget(m_cmbDevice);

    filterBox->addWidget(new QLabel("Chọn Cảm biến:"));
    m_cmbSensor = new QComboBox(body);
    m_cmbSensor->addItems({"Tất cả cảm biến", "MPU6050 (Gia tốc & Té ngã)", "MAX30102 (Nhịp tim & SpO2)"});
    filterBox->addWidget(m_cmbSensor);

    filterBox->addWidget(new QLabel("Lọc trạng thái:"));
    m_cmbStatusFilter = new QComboBox(body);
    m_cmbStatusFilter->addItems({"Tất cả bản ghi", "Chỉ sự cố Té ngã", "Chỉ Nhịp tim có đo đạc (>0 BPM)"});
    filterBox->addWidget(m_cmbStatusFilter);

    m_btnRefresh = new QPushButton("🔄 Làm mới dữ liệu", body);
    filterBox->addWidget(m_btnRefresh);
    bodyLayout->addLayout(filterBox);

    // Cards Thống kê
    auto *statGrid = new QGridLayout();

    auto makeCard = [](const QString &title, QLabel *&valLbl) -> QGroupBox* {
        auto *gb = new QGroupBox(title);
        auto *l = new QVBoxLayout(gb);
        valLbl = new QLabel("0");
        valLbl->setStyleSheet("font-size: 17px; font-weight: bold; color: #2563eb; padding: 4px;");
        valLbl->setAlignment(Qt::AlignCenter);
        l->addWidget(valLbl);
        return gb;
    };

    statGrid->addWidget(makeCard("Tổng Mẫu Dữ Liệu", m_lblTotalRecords), 0, 0);
    statGrid->addWidget(makeCard("Sự Cố Té Ngã", m_lblFallCount), 0, 1);
    statGrid->addWidget(makeCard("Gia Tốc Va Chạm Max", m_lblMaxAccel), 0, 2);
    statGrid->addWidget(makeCard("Nhịp Tim (BPM) [Min / Avg / Max]", m_lblHeartRateStats), 1, 0, 1, 2);
    statGrid->addWidget(makeCard("SpO2 Trung Bình (%)", m_lblSpo2Stats), 1, 2);

    bodyLayout->addLayout(statGrid);

    // Bảng dữ liệu chi tiết
    auto *boxTable = new QGroupBox("Bảng Chi Tiết Dữ Liệu Cảm Biến Theo Thời Gian", body);
    auto *boxTableLayout = new QVBoxLayout(boxTable);

    m_table = new QTableWidget(boxTable);
    m_table->setColumnCount(7);
    m_table->setHorizontalHeaderLabels({"Thời gian", "Thiết bị", "Cảm biến", "Gia tốc (g)", "Nhịp tim (BPM)", "SpO2 (%)", "Té ngã"});
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    boxTableLayout->addWidget(m_table);

    bodyLayout->addWidget(boxTable);
    mainLayout->addWidget(body);

    connect(m_cmbDevice, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &StatisticsDialog::onFilterChanged);
    connect(m_cmbSensor, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &StatisticsDialog::onFilterChanged);
    connect(m_cmbStatusFilter, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &StatisticsDialog::onFilterChanged);
    connect(m_btnRefresh, &QPushButton::clicked, this, &StatisticsDialog::onRefreshClicked);
}

void StatisticsDialog::onRefreshClicked()
{
    m_btnRefresh->setEnabled(false);
    m_btnRefresh->setText("Đang tải...");

    QNetworkRequest req(QUrl("http://127.0.0.1:5000/api/latest"));
    auto *reply = m_netManager->get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        onNetworkReply(reply);
        m_btnRefresh->setEnabled(true);
        m_btnRefresh->setText("🔄 Làm mới dữ liệu");
    });
}

void StatisticsDialog::onNetworkReply(QNetworkReply *reply)
{
    if (reply->error() == QNetworkReply::NoError) {
        QJsonDocument doc = QJsonDocument::fromJson(reply->readAll());
        if (doc.isArray()) {
            m_rawData = doc.array();
            updateStatisticsAndTable();
        }
    }
    reply->deleteLater();
}

void StatisticsDialog::onFilterChanged()
{
    updateStatisticsAndTable();
}

void StatisticsDialog::updateStatisticsAndTable()
{
    QString targetDev = m_cmbDevice->currentText();
    int sensorIdx = m_cmbSensor->currentIndex();
    int statusIdx = m_cmbStatusFilter->currentIndex();

    m_table->setRowCount(0);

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
    for (int i = 0; i < m_rawData.size(); ++i) {
        QJsonObject obj = m_rawData[i].toObject();
        QString dev = obj.value("device_id").toString();
        bool isFall = obj.value("fall_detected").toBool() || obj.value("fall_detected").toInt() == 1;

        double ax = obj.value("accel_x").toDouble();
        double ay = obj.value("accel_y").toDouble();
        double az = obj.value("accel_z").toDouble();
        float accelMag = std::sqrt(ax * ax + ay * ay + az * az) / 9.81f;

        double hr = obj.value("heart_rate").toDouble();
        double spo2 = obj.value("spo2").toDouble();
        QString timeStr = obj.value("received_at").toString();

        if (targetDev != "Tất cả thiết bị" && dev != targetDev) {
            continue;
        }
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

        m_table->insertRow(row);
        m_table->setItem(row, 0, new QTableWidgetItem(timeStr));
        m_table->setItem(row, 1, new QTableWidgetItem(dev));
        m_table->setItem(row, 2, new QTableWidgetItem(sensorIdx == 1 ? "MPU6050" : (sensorIdx == 2 ? "MAX30102" : "MPU6050 + MAX30102")));
        m_table->setItem(row, 3, new QTableWidgetItem(QString::number(accelMag, 'f', 2) + " g"));
        m_table->setItem(row, 4, new QTableWidgetItem(hr > 0 ? QString::number(hr, 'f', 0) + " BPM" : "--"));
        m_table->setItem(row, 5, new QTableWidgetItem(spo2 > 0 ? QString::number(spo2, 'f', 1) + " %" : "--"));

        auto *itemFall = new QTableWidgetItem(isFall ? "⚠️ TÉ NGÃ!" : "Bình thường");
        if (isFall) {
            itemFall->setForeground(QBrush(QColor("#dc2626")));
            itemFall->setFont(QFont("Arial", 9, QFont::Bold));
        } else {
            itemFall->setForeground(QBrush(QColor("#166534")));
        }
        m_table->setItem(row, 6, itemFall);

        row++;
    }

    m_lblTotalRecords->setText(QString::number(count));

    m_lblFallCount->setText(QString::number(fallCount));
    m_lblFallCount->setStyleSheet(fallCount > 0 ? "font-size: 17px; font-weight: bold; color: #dc2626;" : "font-size: 17px; font-weight: bold; color: #166534;");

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
}
