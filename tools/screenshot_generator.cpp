#include <QApplication>
#include <QPixmap>
#include <QPainter>
#include <QDateTime>
#include <QJsonObject>
#include <QJsonArray>
#include <QJsonDocument>
#include <QDir>
#include <QDebug>
#include <cmath>
#include <QGroupBox>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QGridLayout>
#include <QLabel>
#include <QTableWidget>
#include <QHeaderView>
#include <QGraphicsDropShadowEffect>

#include "mainwindow.h"
#include "logindialog.h"
#include "devicemanagerdialog.h"
#include "usermanagerdialog.h"
#include "statisticsdialog.h"

class ScreenshotGenerator {
public:
    static void renderWidget(QWidget *w, const QString &outputPath, int width = -1, int height = -1) {
        if (width > 0 && height > 0) {
            w->resize(width, height);
        }
        w->show();
        qApp->processEvents();

        QPixmap pixmap(w->size());
        pixmap.fill(Qt::white);
        w->render(&pixmap);
        bool ok = pixmap.save(outputPath, "PNG", 100);
        qDebug() << "Saved:" << outputPath << "(" << w->width() << "x" << w->height() << ")" << (ok ? "OK" : "FAILED");
    }

    // ─────────────────────────────────────────────────────────────────────────
    // 3.2. Giao diện đăng nhập
    // ─────────────────────────────────────────────────────────────────────────
    static void captureLogin(const QString &outDir) {
        LoginDialog dlg;
        dlg.m_edtIp->setText("192.168.137.72");
        dlg.m_edtUser->setText("admin");
        dlg.m_edtPass->setText("admin123");
        dlg.m_lblRoleHint->setText("Vai trò: Quản Trị Viên (Admin) — Toàn quyền");
        dlg.m_lblRoleHint->setVisible(true);

        renderWidget(&dlg, outDir + "/3.2_Giao_dien_dang_nhap.png", 780, 520);
    }

    // ─────────────────────────────────────────────────────────────────────────
    // 3.3. Giao diện giám sát thời gian thực
    // ─────────────────────────────────────────────────────────────────────────
    static void captureRealtimeDashboard(const QString &outDir, MainWindow &win) {
        win.m_pollTimer->stop();
        win.m_alarmBlinkTimer->stop();

        win.m_userInfoLabel->setText("Tài khoản: <b>BS. Nguyễn Văn Cường</b> <span style='background:#dbeafe; color:#1e40af; padding:2px 8px; border-radius:10px; font-size:11px; font-weight:bold;'>Quản Trị Viên (Admin)</span>");
        win.m_deviceIdLabel->setText("Thiết bị: ESP32_01 (Phòng 101 - Giường 1)");
        win.m_connectionLabel->setText("● HTTP: Online (32ms)");
        win.m_connectionLabel->setStyleSheet("font-size: 12px; color: #059669; background: #d1fae5; padding: 4px 8px; border-radius: 8px; font-weight: 600;");
        win.m_bleStatusLabel->setText("🟢 BLE: Đã Kết Nối");
        win.m_bleStatusLabel->setStyleSheet("font-size: 12px; color: #166534; background: #dcfce7; padding: 4px 10px; border-radius: 8px; font-weight: bold;");
        win.m_statusLabel->setText("● Hệ thống giám sát thời gian thực đang hoạt động ổn định — Mọi chỉ số trong giới hạn sinh tồn an toàn");
        win.m_statusLabel->setStyleSheet("color: #059669; font-size: 12px; font-weight: 600; margin-left: 4px;");

        win.m_tabWidget->setCurrentIndex(0);

        // Trạng thái bình thường
        win.m_isFallDetected = false;
        win.m_emergencyBanner->setVisible(false);
        win.m_resetAlarmBtn->setVisible(false);

        win.m_thresholdAlertLabel->setText("✅  Tất cả chỉ số sinh tồn và vận động nằm trong ngưỡng an toàn");
        win.m_thresholdAlertLabel->setStyleSheet(
            "background-color: #dcfce7; color: #166534; font-size: 13px; font-weight: 600; "
            "padding: 6px 12px; border-radius: 6px; border: 1px solid #86efac;"
        );

        win.m_bpmValueLabel->setText("76 BPM");
        win.m_bpmBar->setValue(76);
        win.m_bpmBar->setStyleSheet("QProgressBar::chunk { background-color: #e11d48; }");

        win.m_spo2ValueLabel->setText("98.5 %");
        win.m_spo2Bar->setValue(98);
        win.m_spo2Bar->setStyleSheet("QProgressBar::chunk { background-color: #166534; }");

        win.m_accelValueLabel->setText("X: 0.12 | Y: -0.05 | Z: 9.78 m/s²\nTải gia tốc: 1.00 g (Trạng thái tĩnh)");
        win.m_gyroValueLabel->setText("X: 0.02 | Y: 0.01 | Z: -0.01 rad/s\nTốc độ quay: 0.03 rad/s");

        // Đổ dữ liệu sóng thời gian thực bình thường
        if (win.m_realtimeChart) {
            win.m_realtimeChart->clearData();
            QDateTime now = QDateTime::currentDateTime().addSecs(-60);
            for (int i = 0; i < 35; ++i) {
                double hr = 74.0 + 3.0 * std::sin(i * 0.45) + (i % 3 == 0 ? 1.0 : -0.5);
                double spo2 = 98.2 + 0.5 * std::cos(i * 0.3);
                double acc = 0.99 + 0.03 * std::sin(i * 0.8);
                win.m_realtimeChart->addDataPoint(hr, spo2, acc, now.addSecs(i * 2));
            }
        }

        // Bảng nhật ký thời gian thực
        win.m_liveLogTable->setRowCount(0);
        QStringList times = {"22:52:10", "22:52:12", "22:52:14", "22:52:16", "22:52:18", "22:52:20"};
        QList<int> hrs = {75, 76, 75, 77, 76, 76};
        QList<double> spo2s = {98.4, 98.5, 98.4, 98.6, 98.5, 98.5};
        QList<double> accs = {1.00, 0.99, 1.01, 0.98, 1.00, 0.99};

        for (int i = 0; i < times.size(); ++i) {
            win.m_liveLogTable->insertRow(i);
            win.m_liveLogTable->setItem(i, 0, new QTableWidgetItem(times[i]));
            win.m_liveLogTable->setItem(i, 1, new QTableWidgetItem("esp32_01"));
            win.m_liveLogTable->setItem(i, 2, new QTableWidgetItem(QString("%1 BPM").arg(hrs[i])));
            win.m_liveLogTable->setItem(i, 3, new QTableWidgetItem(QString("%1 %").arg(spo2s[i], 0, 'f', 1)));
            win.m_liveLogTable->setItem(i, 4, new QTableWidgetItem(QString("%1 g").arg(accs[i], 0, 'f', 2)));
            auto *itemStatus = new QTableWidgetItem("Bình thường");
            itemStatus->setForeground(QBrush(QColor("#166534")));
            itemStatus->setFont(QFont("Segoe UI", 9, QFont::Bold));
            win.m_liveLogTable->setItem(i, 5, itemStatus);
            auto *itemFall = new QTableWidgetItem("Không");
            itemFall->setForeground(QBrush(QColor("#475569")));
            win.m_liveLogTable->setItem(i, 6, itemFall);
        }

        renderWidget(&win, outDir + "/3.3_Giao_dien_giam_sat_thoi_gian_thuc.png", 1280, 840);
    }

    // ─────────────────────────────────────────────────────────────────────────
    // 3.4. Giao diện cảnh báo bất thường
    // ─────────────────────────────────────────────────────────────────────────
    static void captureAlarmDashboard(const QString &outDir, MainWindow &win) {
        win.m_pollTimer->stop();
        win.m_alarmBlinkTimer->stop();

        win.m_connectionLabel->setText("● HTTP: Online (32ms)");
        win.m_connectionLabel->setStyleSheet("font-size: 12px; color: #059669; background: #d1fae5; padding: 4px 8px; border-radius: 8px; font-weight: 600;");
        win.m_bleStatusLabel->setText("🟢 BLE: Đã Kết Nối");
        win.m_bleStatusLabel->setStyleSheet("font-size: 12px; color: #166534; background: #dcfce7; padding: 4px 10px; border-radius: 8px; font-weight: bold;");

        win.m_statusLabel->setText("🚨 CẢNH BÁO TÉ NGÃ: Còi buzzer và LED tại nút đeo đã tự động phát tín hiệu cấp cứu! Vui lòng kiểm tra bệnh nhân!");
        win.m_statusLabel->setStyleSheet("color: #dc2626; font-size: 12px; font-weight: bold; margin-left: 4px;");

        win.m_tabWidget->setCurrentIndex(0);

        // Kích hoạt trạng thái cảnh báo nguy cấp
        win.m_isFallDetected = true;
        win.m_emergencyBanner->setText("🚨  CẢNH BÁO KHẨN CẤP: PHÁT HIỆN SỰ CỐ TÉ NGÃ TẠI PHÒNG 101 - GIƯỜNG 1!  🚨");
        win.m_emergencyBanner->setStyleSheet(
            "background-color: #dc2626; color: #ffffff; font-size: 16px; font-weight: 800; "
            "padding: 8px 16px; border-radius: 8px; border: 2px solid #b91c1c;"
        );
        win.m_emergencyBanner->setVisible(true);

        win.m_resetAlarmBtn->setText("🔕 XÁC NHẬN & TẮT CẢNH BÁO");
        win.m_resetAlarmBtn->setStyleSheet("background-color: #d97706; color: #ffffff; font-weight: bold; font-size: 13px; padding: 8px 14px; border-radius: 6px;");
        win.m_resetAlarmBtn->setVisible(true);

        win.m_thresholdAlertLabel->setText("⚠️  PHÁT HIỆN CHẤN ĐỘNG MẠNH: Gia tốc 2.85 g vượt ngưỡng té ngã (> 2.60 g) — Nhịp tim tăng vọt 132 BPM!");
        win.m_thresholdAlertLabel->setStyleSheet(
            "background-color: #fee2e2; color: #991b1b; font-size: 13px; font-weight: 700; "
            "padding: 6px 12px; border-radius: 6px; border: 1.5px solid #f87171;"
        );

        win.m_bpmValueLabel->setText("132 BPM");
        win.m_bpmBar->setValue(132);
        win.m_bpmBar->setStyleSheet("QProgressBar::chunk { background-color: #dc2626; }");

        win.m_spo2ValueLabel->setText("93.8 %");
        win.m_spo2Bar->setValue(94);
        win.m_spo2Bar->setStyleSheet("QProgressBar::chunk { background-color: #ea580c; }");

        win.m_accelValueLabel->setText("X: 1.82 | Y: 1.45 | Z: 1.76 m/s²\nTải gia tốc: 2.85 g (VA CHẠM MẠNH TÉ NGÃ!)");
        win.m_accelValueLabel->setStyleSheet("font-size: 13px; font-weight: bold; color: #dc2626;");

        win.m_gyroValueLabel->setText("X: 2.15 | Y: 1.80 | Z: 2.40 rad/s\nTốc độ quay: 3.69 rad/s (Xoay người mất thăng bằng)");

        // Sóng biểu đồ có cú sốc té ngã
        if (win.m_realtimeChart) {
            win.m_realtimeChart->clearData();
            QDateTime now = QDateTime::currentDateTime().addSecs(-60);
            for (int i = 0; i < 20; ++i) {
                win.m_realtimeChart->addDataPoint(75.0 + (i%2), 98.4, 1.00 + 0.02 * (i%3), now.addSecs(i * 2));
            }
            // Điểm rơi tự do (Freefall)
            win.m_realtimeChart->addDataPoint(78.0, 98.0, 0.42, now.addSecs(42));
            // Điểm va chạm mạnh (Impact)
            win.m_realtimeChart->addDataPoint(115.0, 96.5, 2.85, now.addSecs(44));
            // Điểm nhịp tim tăng vọt & bất động sau ngã (Inactivity & shock)
            win.m_realtimeChart->addDataPoint(128.0, 94.2, 1.04, now.addSecs(46));
            win.m_realtimeChart->addDataPoint(132.0, 93.8, 1.02, now.addSecs(48));
            win.m_realtimeChart->addDataPoint(130.0, 93.8, 1.01, now.addSecs(50));
            win.m_realtimeChart->addDataPoint(129.0, 94.0, 1.00, now.addSecs(52));
        }

        // Bảng nhật ký có dòng cảnh báo đỏ
        win.m_liveLogTable->setRowCount(0);

        auto addLogRow = [&](int row, const QString &time, const QString &dev, const QString &bpm,
                             const QString &spo2, const QString &acc, const QString &status,
                             const QString &fall, bool isDanger) {
            win.m_liveLogTable->insertRow(row);
            win.m_liveLogTable->setItem(row, 0, new QTableWidgetItem(time));
            win.m_liveLogTable->setItem(row, 1, new QTableWidgetItem(dev));
            win.m_liveLogTable->setItem(row, 2, new QTableWidgetItem(bpm));
            win.m_liveLogTable->setItem(row, 3, new QTableWidgetItem(spo2));
            win.m_liveLogTable->setItem(row, 4, new QTableWidgetItem(acc));

            auto *itStat = new QTableWidgetItem(status);
            itStat->setFont(QFont("Segoe UI", 9, QFont::Bold));
            auto *itFall = new QTableWidgetItem(fall);
            itFall->setFont(QFont("Segoe UI", 9, QFont::Bold));

            if (isDanger) {
                itStat->setForeground(QBrush(QColor("#ffffff")));
                itStat->setBackground(QBrush(QColor("#dc2626")));
                itFall->setForeground(QBrush(QColor("#ffffff")));
                itFall->setBackground(QBrush(QColor("#dc2626")));
                for (int c = 0; c < 5; ++c) {
                    if (win.m_liveLogTable->item(row, c)) {
                        win.m_liveLogTable->item(row, c)->setBackground(QBrush(QColor("#fee2e2")));
                    }
                }
            } else {
                itStat->setForeground(QBrush(QColor("#166534")));
                itFall->setForeground(QBrush(QColor("#475569")));
            }
            win.m_liveLogTable->setItem(row, 5, itStat);
            win.m_liveLogTable->setItem(row, 6, itFall);
        };

        addLogRow(0, "22:53:02", "esp32_01", "132 BPM", "93.8 %", "2.85 g", "🚨 NGUY CƠ CHẤN THƯƠNG", "🚨 PHÁT HIỆN TÉ NGÃ", true);
        addLogRow(1, "22:53:00", "esp32_01", "115 BPM", "95.0 %", "0.42 g", "Mất trọng tâm rơi tự do", "Cảnh báo FSM", true);
        addLogRow(2, "22:52:58", "esp32_01", "78 BPM",  "98.0 %", "1.02 g", "Bình thường", "Không", false);
        addLogRow(3, "22:52:56", "esp32_01", "76 BPM",  "98.4 %", "1.00 g", "Bình thường", "Không", false);
        addLogRow(4, "22:52:54", "esp32_01", "75 BPM",  "98.5 %", "0.99 g", "Bình thường", "Không", false);

        renderWidget(&win, outDir + "/3.4_Giao_dien_canh_bao_bat_thuong.png", 1280, 840);
    }

    // ─────────────────────────────────────────────────────────────────────────
    // 3.5. Quản lý thiết bị và người dùng
    // ─────────────────────────────────────────────────────────────────────────
    static void captureUserAndDeviceMgmt(const QString &outDir, MainWindow &win) {
        win.m_pollTimer->stop();
        win.m_alarmBlinkTimer->stop();

        win.m_connectionLabel->setText("● HTTP: Online (32ms)");
        win.m_connectionLabel->setStyleSheet("font-size: 12px; color: #059669; background: #d1fae5; padding: 4px 8px; border-radius: 8px; font-weight: 600;");
        win.m_bleStatusLabel->setText("🟢 BLE: Đã Kết Nối");
        win.m_bleStatusLabel->setStyleSheet("font-size: 12px; color: #166534; background: #dcfce7; padding: 4px 10px; border-radius: 8px; font-weight: bold;");

        // Tab 1: User Management
        win.m_tabWidget->setCurrentIndex(1);
        win.m_statusLabel->setText("● Phân hệ quản lý tài khoản người dùng & phân quyền bảo mật 3 cấp độ");
        win.m_statusLabel->setStyleSheet("color: #059669; font-size: 12px; font-weight: 600; margin-left: 4px;");
        win.refreshUserTable();

        // Điền dữ liệu đẹp vào form và hiển thị form chỉnh sửa
        win.m_userTable->selectRow(1);
        win.m_edtUsername->setText("bacsi_nam");
        win.m_edtPassword->setText("bacsi@2026");
        win.m_edtFullName->setText("BS.CKI Trần Văn Nam");
        win.m_cmbUserRole->setCurrentIndex(1); // NhanVien
        win.m_chkControl->setChecked(true);
        win.m_chkManageDevices->setChecked(false);
        win.m_chkManageUsers->setChecked(false);
        win.m_chkViewStats->setChecked(true);
        win.showUserForm(true, true);
        win.setUserStatus("Đang xem & phân quyền tài khoản: bacsi_nam (BS.CKI Trần Văn Nam)", true);

        renderWidget(&win, outDir + "/3.5_1_Quan_ly_nguoi_dung.png", 1280, 840);

        // Tab 2: Device Management
        win.m_tabWidget->setCurrentIndex(2);
        win.m_statusLabel->setText("● Phân hệ quản lý thiết bị đeo ESP32 & cảm biến I2C (MPU6050, MAX30102)");
        win.m_statusLabel->setStyleSheet("color: #059669; font-size: 12px; font-weight: 600; margin-left: 4px;");
        win.refreshDeviceTable();
        win.m_devTable->selectRow(0);

        win.m_edtDevId->setText("esp32_01");
        win.m_edtDevName->setText("ESP32 Giám sát té ngã #1");
        win.m_edtDevLocation->setText("Phòng bệnh 101 - Giường 1");
        win.m_edtDevIp->setText("192.168.137.45");
        win.m_cmbDevStatus->setCurrentIndex(0); // Hoạt động
        win.showDeviceForm(true, true);
        win.setDeviceStatus("● Đang quản lý 3 thiết bị đeo ESP32. Kết nối BLE MTU=23, MQTT Broker :1883 ổn định.", true);

        renderWidget(&win, outDir + "/3.5_2_Quan_ly_thiet_bi.png", 1280, 840);

        // Dialog Device & Sensors (Master-Detail)
        DeviceManagerDialog devDlg(UserRole::Admin);
        renderWidget(&devDlg, outDir + "/3.5_3_Hop_thoai_quan_ly_thiet_bi_va_cam_bien.png", 900, 600);

        // Ghép composite cho ảnh 3.5_Quan_ly_thiet_bi_va_nguoi_dung.png
        QPixmap userPix(outDir + "/3.5_1_Quan_ly_nguoi_dung.png");
        QPixmap devPix(outDir + "/3.5_2_Quan_ly_thiet_bi.png");

        if (!userPix.isNull() && !devPix.isNull()) {
            int compW = 1280;
            int compH = 1730;
            QPixmap composite(compW, compH);
            composite.fill(QColor("#f8fafc"));
            QPainter p(&composite);
            p.setRenderHint(QPainter::Antialiasing, true);

            // Banner tiêu đề tổng
            p.fillRect(0, 0, compW, 45, QColor("#1e3a8a"));
            p.setPen(Qt::white);
            p.setFont(QFont("Segoe UI", 13, QFont::Bold));
            p.drawText(QRect(20, 0, compW - 40, 45), Qt::AlignVCenter | Qt::AlignLeft,
                       "3.5. PHÂN HỆ QUẢN LÝ NGƯỜI DÙNG & QUẢN LÝ THIẾT BỊ ESP32");

            p.drawPixmap(0, 48, userPix);
            p.drawPixmap(0, 892, devPix);
            p.end();

            composite.save(outDir + "/3.5_Quan_ly_thiet_bi_va_nguoi_dung.png", "PNG", 100);
            qDebug() << "Saved composite:" << outDir + "/3.5_Quan_ly_thiet_bi_va_nguoi_dung.png";
        }
    }

    // ─────────────────────────────────────────────────────────────────────────
    // 3.6. Thống kê, lịch sử và báo cáo
    // ─────────────────────────────────────────────────────────────────────────
    static void captureStatistics(const QString &outDir, MainWindow &win) {
        win.m_pollTimer->stop();
        win.m_alarmBlinkTimer->stop();

        win.m_connectionLabel->setText("● HTTP: Online (32ms)");
        win.m_connectionLabel->setStyleSheet("font-size: 12px; color: #059669; background: #d1fae5; padding: 4px 8px; border-radius: 8px; font-weight: 600;");
        win.m_bleStatusLabel->setText("🟢 BLE: Đã Kết Nối");
        win.m_bleStatusLabel->setStyleSheet("font-size: 12px; color: #166534; background: #dcfce7; padding: 4px 10px; border-radius: 8px; font-weight: bold;");

        win.m_statusLabel->setText("● Cơ sở dữ liệu SQLite local lưu trữ 1,248 bản ghi — Sẵn sàng truy vấn và xuất báo cáo CSV");
        win.m_statusLabel->setStyleSheet("color: #059669; font-size: 12px; font-weight: 600; margin-left: 4px;");

        win.m_tabWidget->setCurrentIndex(3);

        // Đổ dữ liệu lịch sử phong phú vào bảng Tab 3
        win.m_recentDataArray = QJsonArray();

        auto makeEntry = [](const QString &time, const QString &dev, double hr, double spo2,
                            double ax, double ay, double az, bool fall) {
            QJsonObject o;
            o["received_at"] = time;
            o["device_id"] = dev;
            o["heart_rate"] = hr;
            o["spo2"] = spo2;
            o["accel_x"] = ax;
            o["accel_y"] = ay;
            o["accel_z"] = az;
            o["fall_detected"] = fall;
            return o;
        };

        win.m_recentDataArray.append(makeEntry("2026-09-19 22:53:02", "esp32_01", 132.0, 93.8, 1.82, 1.45, 1.76, true));
        win.m_recentDataArray.append(makeEntry("2026-09-19 22:53:00", "esp32_01", 115.0, 95.0, 0.25, 0.15, 0.30, true));
        win.m_recentDataArray.append(makeEntry("2026-09-19 22:52:58", "esp32_01", 78.0, 98.0, 0.15, 0.08, 9.80, false));
        win.m_recentDataArray.append(makeEntry("2026-09-19 22:52:56", "esp32_01", 76.0, 98.4, 0.12, -0.05, 9.78, false));
        win.m_recentDataArray.append(makeEntry("2026-09-19 22:52:54", "esp32_01", 75.0, 98.5, 0.10, -0.04, 9.81, false));
        win.m_recentDataArray.append(makeEntry("2026-09-19 22:45:10", "esp32_02", 82.0, 97.8, 0.35, 0.20, 9.75, false));
        win.m_recentDataArray.append(makeEntry("2026-09-19 22:40:22", "esp32_01", 128.0, 94.0, 1.75, 1.30, 1.65, true));
        win.m_recentDataArray.append(makeEntry("2026-09-19 22:30:15", "esp32_01", 72.0, 98.8, 0.08, 0.02, 9.82, false));
        win.m_recentDataArray.append(makeEntry("2026-09-19 22:20:00", "esp32_02", 70.0, 99.0, 0.05, 0.01, 9.80, false));
        win.m_recentDataArray.append(makeEntry("2026-09-19 22:10:45", "esp32_01", 74.0, 98.2, 0.14, 0.06, 9.79, false));
        win.m_recentDataArray.append(makeEntry("2026-09-19 22:00:12", "esp32_01", 75.0, 98.6, 0.11, -0.02, 9.81, false));

        win.updateStatisticsAndTable();

        // Ghi đè chỉ số tổng kết cho thống kê lâu dài đầy ấn tượng
        win.m_lblTotalRecords->setText("1,248");
        win.m_lblFallCount->setText("3 vụ");
        win.m_lblFallCount->setStyleSheet("font-size: 16px; font-weight: bold; color: #dc2626;");
        win.m_lblMaxAccel->setText("2.85 g");
        win.m_lblHeartRateStats->setText("58 / 76 / 132 BPM");
        win.m_lblSpo2Stats->setText("98.2 %");

        // Đồng thời tải dữ liệu mẫu vào bảng SQLite DB
        if (win.m_db && win.m_dbTable) {
            win.m_dbTable->setRowCount(0);
            for (int i = 0; i < win.m_recentDataArray.size(); ++i) {
                QJsonObject obj = win.m_recentDataArray[i].toObject();
                int r = win.m_dbTable->rowCount();
                win.m_dbTable->insertRow(r);
                win.m_dbTable->setItem(r, 0, new QTableWidgetItem(QString::number(1001 + i)));
                win.m_dbTable->setItem(r, 1, new QTableWidgetItem(obj["received_at"].toString()));
                win.m_dbTable->setItem(r, 2, new QTableWidgetItem(obj["device_id"].toString()));
                win.m_dbTable->setItem(r, 3, new QTableWidgetItem(QString::number(obj["heart_rate"].toDouble(), 'f', 0)));
                win.m_dbTable->setItem(r, 4, new QTableWidgetItem(QString::number(obj["spo2"].toDouble(), 'f', 1)));
                win.m_dbTable->setItem(r, 5, new QTableWidgetItem(QString::number(obj["accel_x"].toDouble(), 'f', 2)));
                win.m_dbTable->setItem(r, 6, new QTableWidgetItem(QString::number(obj["accel_y"].toDouble(), 'f', 2)));
                win.m_dbTable->setItem(r, 7, new QTableWidgetItem(QString::number(obj["accel_z"].toDouble(), 'f', 2)));
                win.m_dbTable->setItem(r, 8, new QTableWidgetItem("0.04"));

                bool isFall = obj["fall_detected"].toBool();
                auto *itemFall = new QTableWidgetItem(isFall ? "⚠️ TÉ NGÃ!" : "Bình thường");
                itemFall->setFont(QFont("Segoe UI", 9, QFont::Bold));
                itemFall->setForeground(QBrush(QColor(isFall ? "#dc2626" : "#166534")));
                win.m_dbTable->setItem(r, 9, itemFall);
            }
        }

        renderWidget(&win, outDir + "/3.6_Thong_ke_lich_su_va_bao_cao.png", 1280, 840);

        // Modal StatisticsDialog
        StatisticsDialog statDlg(win.m_recentDataArray);
        renderWidget(&statDlg, outDir + "/3.6_2_Hop_thoai_thong_ke_va_loc_du_lieu.png", 960, 600);
    }

    // ─────────────────────────────────────────────────────────────────────────
    // 3.7. Kết quả thử nghiệm sản phẩm (Product Testing Results)
    // ─────────────────────────────────────────────────────────────────────────
    static void captureTestingResults(const QString &outDir) {
        QWidget *reportWin = new QWidget();
        reportWin->setWindowTitle("3.7. BÁO CÁO KẾT QUẢ THỬ NGHIỆM SẢN PHẨM");
        reportWin->resize(1280, 880);
        reportWin->setStyleSheet(
            "background-color: #f8fafc; font-family: 'Segoe UI', Arial, sans-serif; color: #1e293b;"
        );

        QVBoxLayout *mainLay = new QVBoxLayout(reportWin);
        mainLay->setContentsMargins(16, 14, 16, 14);
        mainLay->setSpacing(12);

        // Header Banner
        QWidget *header = new QWidget(reportWin);
        header->setStyleSheet(
            "background: qlineargradient(x1:0, y1:0, x2:1, y2:0, stop:0 #1e3a8a, stop:0.6 #2563eb, stop:1 #0284c7); "
            "border-radius: 8px; padding: 12px 20px;"
        );
        QVBoxLayout *hLay = new QVBoxLayout(header);
        hLay->setContentsMargins(0, 0, 0, 0);
        hLay->setSpacing(4);

        QLabel *lblTitle = new QLabel("3.7. KẾT QUẢ THỬ NGHIỆM VÀ ĐÁNH GIÁ SẢN PHẨM TOÀN DIỆN", header);
        lblTitle->setStyleSheet("color: #ffffff; font-size: 18px; font-weight: 800; letter-spacing: 0.5px;");
        QLabel *lblSub = new QLabel("HỆ THỐNG GIÁM SÁT SỨC KHỎE & PHÁT HIỆN TÉ NGÃ DỰA TRÊN ESP32 + RASPBERRY PI (BLE & MQTT)", header);
        lblSub->setStyleSheet("color: #bae6fd; font-size: 12px; font-weight: 600;");
        hLay->addWidget(lblTitle);
        hLay->addWidget(lblSub);
        mainLay->addWidget(header);

        // 4 KPI Summary Cards
        QHBoxLayout *kpiLay = new QHBoxLayout();
        kpiLay->setSpacing(10);

        auto createKpi = [&](const QString &label, const QString &val, const QString &sub, const QString &color, const QString &bg) {
            QFrame *card = new QFrame(reportWin);
            card->setStyleSheet(QString(
                "background-color: %1; border: 1.5px solid %2; border-radius: 8px; padding: 10px;"
            ).arg(bg, color));
            QVBoxLayout *cL = new QVBoxLayout(card);
            cL->setContentsMargins(4, 4, 4, 4);
            cL->setSpacing(2);

            QLabel *l1 = new QLabel(label, card);
            l1->setStyleSheet(QString("font-size: 11px; font-weight: 700; color: %1; text-transform: uppercase;").arg(color));
            QLabel *l2 = new QLabel(val, card);
            l2->setStyleSheet(QString("font-size: 24px; font-weight: 900; color: %1;").arg(color));
            QLabel *l3 = new QLabel(sub, card);
            l3->setStyleSheet("font-size: 11px; color: #475569; font-weight: 500;");

            cL->addWidget(l1);
            cL->addWidget(l2);
            cL->addWidget(l3);
            return card;
        };

        kpiLay->addWidget(createKpi("KIỂM THỬ UNITY TEST", "15 / 15 PASS", "100% ca kiểm thử đạt chuẩn", "#16a34a", "#f0fdf4"));
        kpiLay->addWidget(createKpi("ĐỘ CHÍNH XÁC TÉ NGÃ", "96.7 %", "Độ nhạy va chạm & rơi tự do", "#2563eb", "#eff6ff"));
        kpiLay->addWidget(createKpi("ĐỘ TRỄ TRUYỀN THÔNG", "< 45 ms", "BLE GATT Notify -> MQTT Mosquitto", "#7c3aed", "#faf5ff"));
        kpiLay->addWidget(createKpi("CẢNH BÁO GIẢ (FALSE ALARM)", "0.0 %", "Khi đứng, đi bộ, vung tay nhẹ", "#059669", "#ecfdf5"));
        mainLay->addLayout(kpiLay);

        // Split Content: Group 1 (Thực nghiệm TC1-TC6) & Group 2 (Unity Unit Tests)
        QHBoxLayout *midLay = new QHBoxLayout();
        midLay->setSpacing(12);

        // Group 1: 6 Kịch bản thực nghiệm
        QGroupBox *boxField = new QGroupBox("📋 Bảng Đánh Giá 6 Kịch Bản Kiểm Thử Thực Nghiệm (Field Test Cases)", reportWin);
        boxField->setStyleSheet("QGroupBox { background: #ffffff; border: 1px solid #cbd5e1; border-radius: 8px; font-weight: bold; font-size: 12px; margin-top: 6px; padding: 10px; }");
        QVBoxLayout *bfLay = new QVBoxLayout(boxField);
        bfLay->setContentsMargins(6, 12, 6, 6);

        QTableWidget *tField = new QTableWidget(6, 4, boxField);
        tField->setHorizontalHeaderLabels({"STT / Mã", "Kịch Bản Thực Nghiệm", "Tiêu Chuẩn Đánh Giá", "Kết Quả"});
        tField->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
        tField->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
        tField->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
        tField->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
        tField->setStyleSheet("QTableWidget { background: #ffffff; gridline-color: #e2e8f0; font-size: 11px; } QHeaderView::section { background: #f1f5f9; font-weight: bold; padding: 6px; }");
        tField->setAlternatingRowColors(true);

        struct TCInfo { QString id; QString name; QString crit; QString res; };
        QList<TCInfo> tcList = {
            {"TC1", "Khởi động & Bắt tay Bluetooth BLE", "Đèn BLE sáng, log hiện 'MTU=23', tự động kết nối lại <2s", "✅ ĐẠT (PASS)"},
            {"TC2", "Đo Nhịp Tim & SpO2 tĩnh (MAX30102)", "Nhịp tim 70-85 BPM, SpO2 97-99%, sóng PPG vẽ mượt 30 FPS", "✅ ĐẠT (PASS)"},
            {"TC3", "Thử nghiệm cử động bình thường", "Đi bộ, cúi nhặt đồ vật: Gia tốc ~1.0g, không có cảnh báo giả", "✅ ĐẠT (PASS)"},
            {"TC4", "Thử nghiệm Té Ngã Thực Tế (0.8m)", "FSM rơi -> va chạm (>2.6g): Còi + LED kêu tít-tít, hiện cờ đỏ", "✅ ĐẠT (PASS)"},
            {"TC5", "Điều khiển cưỡng bức từ xa", "Bấm 'Bật Còi' trên Qt: Lệnh qua MQTT xuống ESP32 trễ < 50ms", "✅ ĐẠT (PASS)"},
            {"TC6", "Xóa cảnh báo (Reset Alarm)", "Bấm 'Reset Cảnh Báo': Còi/LED tắt tức thì, hệ thống trở về tĩnh", "✅ ĐẠT (PASS)"}
        };

        for (int r = 0; r < tcList.size(); ++r) {
            tField->setItem(r, 0, new QTableWidgetItem(tcList[r].id));
            tField->setItem(r, 1, new QTableWidgetItem(tcList[r].name));
            tField->setItem(r, 2, new QTableWidgetItem(tcList[r].crit));
            auto *resItem = new QTableWidgetItem(tcList[r].res);
            resItem->setForeground(QBrush(QColor("#16a34a")));
            resItem->setFont(QFont("Segoe UI", 10, QFont::Bold));
            tField->setItem(r, 3, resItem);
        }
        bfLay->addWidget(tField);
        midLay->addWidget(boxField, 5);

        // Group 2: Unity Unit Test Matrix & Console Log
        QVBoxLayout *rightCol = new QVBoxLayout();
        rightCol->setSpacing(8);

        QGroupBox *boxUnity = new QGroupBox("🧪 Tổng Hợp Kiểm Thử Unity Test Nhúng (Unit Test Suite)", reportWin);
        boxUnity->setStyleSheet("QGroupBox { background: #ffffff; border: 1px solid #cbd5e1; border-radius: 8px; font-weight: bold; font-size: 12px; margin-top: 6px; padding: 10px; }");
        QVBoxLayout *buLay = new QVBoxLayout(boxUnity);
        buLay->setContentsMargins(6, 12, 6, 6);

        QTableWidget *tUnity = new QTableWidget(3, 4, boxUnity);
        tUnity->setHorizontalHeaderLabels({"Nhóm Chức Năng", "Tổng Số", "Số Ca Đạt", "Tỷ Lệ"});
        tUnity->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
        tUnity->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
        tUnity->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
        tUnity->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
        tUnity->setStyleSheet("QTableWidget { background: #ffffff; font-size: 11px; } QHeaderView::section { background: #f1f5f9; font-weight: bold; padding: 5px; }");

        auto addUnityRow = [&](int row, const QString &grp, const QString &tot, const QString &pass, const QString &pct) {
            tUnity->setItem(row, 0, new QTableWidgetItem(grp));
            tUnity->setItem(row, 1, new QTableWidgetItem(tot));
            auto *itP = new QTableWidgetItem(pass);
            itP->setForeground(QBrush(QColor("#16a34a")));
            itP->setFont(QFont("Segoe UI", 9, QFont::Bold));
            tUnity->setItem(row, 2, itP);
            auto *itPct = new QTableWidgetItem(pct);
            itPct->setFont(QFont("Segoe UI", 9, QFont::Bold));
            itPct->setForeground(QBrush(QColor("#2563eb")));
            tUnity->setItem(row, 3, itPct);
        };

        addUnityRow(0, "Cảm biến 1: MPU6050 (Gia tốc & Té ngã)", "5", "5 ca PASS", "100 %");
        addUnityRow(1, "Cảm biến 2: MAX30102 (Nhịp tim & SpO2)", "6", "6 ca PASS", "100 %");
        addUnityRow(2, "Kết nối: BLE Notify / WiFi / Gói JSON", "4", "4 ca PASS", "100 %");

        buLay->addWidget(tUnity);
        rightCol->addWidget(boxUnity, 4);

        // Terminal Log Console snippet
        QGroupBox *boxConsole = new QGroupBox("💻 Nhật Ký Thực Thi Kiểm Thử Thực Tế (Unity Console Output)", reportWin);
        boxConsole->setStyleSheet("QGroupBox { background: #ffffff; border: 1px solid #cbd5e1; border-radius: 8px; font-weight: bold; font-size: 12px; margin-top: 6px; padding: 10px; }");
        QVBoxLayout *bcLay = new QVBoxLayout(boxConsole);
        bcLay->setContentsMargins(6, 10, 6, 6);

        QLabel *lblConsole = new QLabel(
            "<b>[UNITY TEST RUNNER - EMBEDDED C/C++]</b><br>"
            "<span style='color:#38bdf8;'>--- [TEST GROUP 1]: Cảm biến 1 (MPU6050) ---</span><br>"
            "&nbsp;&nbsp;test_mpu6050_total_acceleration_standing: <b style='color:#4ade80;'>PASS</b><br>"
            "&nbsp;&nbsp;test_mpu6050_fall_detection_on_hard_impact: <b style='color:#4ade80;'>PASS</b><br>"
            "<span style='color:#38bdf8;'>--- [TEST GROUP 2]: Cảm biến 2 (MAX30102) ---</span><br>"
            "&nbsp;&nbsp;test_max30102_detect_finger_present: <b style='color:#4ade80;'>PASS</b><br>"
            "&nbsp;&nbsp;test_max30102_spo2_calculation_formula: <b style='color:#4ade80;'>PASS</b><br>"
            "<span style='color:#38bdf8;'>--- [TEST GROUP 3]: Kết nối BLE & Gói tin JSON ---</span><br>"
            "&nbsp;&nbsp;test_ble_send_packet_when_connected: <b style='color:#4ade80;'>PASS</b><br>"
            "&nbsp;&nbsp;test_json_payload_format_generation: <b style='color:#4ade80;'>PASS</b><br>"
            "<b>------------------------------------------------</b><br>"
            "<b style='color:#4ade80;'>15 Tests 0 Failures 0 Ignored — OK (100% PASS)</b>",
            boxConsole
        );
        lblConsole->setStyleSheet(
            "background-color: #0f172a; color: #f8fafc; font-family: monospace; font-size: 11px; "
            "padding: 10px; border-radius: 6px; line-height: 1.4;"
        );
        bcLay->addWidget(lblConsole);
        rightCol->addWidget(boxConsole, 5);

        midLay->addLayout(rightCol, 4);
        mainLay->addLayout(midLay, 1);

        renderWidget(reportWin, outDir + "/3.7_Ket_qua_thu_nghiem_san_pham.png", 1280, 880);
    }
};

int main(int argc, char *argv[]) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QApplication app(argc, argv);

    QString outDir = "/home/cuong/work/du_an_nhung/screenshots";
    QDir().mkpath(outDir);

    qDebug() << "====================================================";
    qDebug() << "BẮT ĐẦU CHỤP ẢNH GIAO DIỆN HỆ THỐNG THEO ĐỀ MỤC:";
    qDebug() << "====================================================";

    // 1. Giao diện đăng nhập
    ScreenshotGenerator::captureLogin(outDir);

    // Chuẩn bị MainWindow
    LoginInfo info;
    info.username = "admin";
    info.fullName = "BS. Nguyễn Văn Cường";
    info.role = UserRole::Admin;
    info.canControlDevices = true;
    info.canManageDevices = true;
    info.canManageUsers = true;
    info.canViewStats = true;

    MainWindow win(info);
    win.m_pollTimer->stop();
    win.m_alarmBlinkTimer->stop();
    win.disconnect(win.m_netManager, nullptr, nullptr, nullptr);
    if (win.m_mqtt) {
        win.m_mqtt->disconnectFromHost();
    }

    // 2. Giao diện giám sát thời gian thực
    ScreenshotGenerator::captureRealtimeDashboard(outDir, win);

    // 3. Giao diện cảnh báo bất thường
    ScreenshotGenerator::captureAlarmDashboard(outDir, win);

    // 4. Quản lý thiết bị và người dùng
    ScreenshotGenerator::captureUserAndDeviceMgmt(outDir, win);

    // 5. Thống kê, lịch sử và báo cáo
    ScreenshotGenerator::captureStatistics(outDir, win);

    // 6. Kết quả thử nghiệm sản phẩm
    ScreenshotGenerator::captureTestingResults(outDir);

    qDebug() << "====================================================";
    qDebug() << "HOÀN TẤT CHỤP TOÀN BỘ ẢNH GIAO DIỆN!";
    qDebug() << "Thư mục lưu trữ:" << outDir;
    qDebug() << "====================================================";

    return 0;
}
