#include "realtimechartwidget.h"
#include <QPainterPath>
#include <QFontMetrics>

RealtimeChartWidget::RealtimeChartWidget(QWidget *parent)
    : QWidget(parent)
{
    setMinimumHeight(220);
    // Tự vẽ toàn bộ nền trong paintEvent. Không kết hợp stylesheet/opaque
    // painting vì Qt5/X11 trên Pi có thể để rò stack save/restore QPainter.
    setAttribute(Qt::WA_OpaquePaintEvent, true);
}

void RealtimeChartWidget::addDataPoint(double heartRate, double spo2, double accel, const QDateTime &time)
{
    ChartDataPoint pt;
    pt.timestamp = time;
    pt.heartRate = heartRate;
    pt.spo2 = spo2;
    pt.accel = accel;

    m_points.append(pt);
    while (m_points.size() > m_maxPoints) {
        m_points.removeFirst();
    }

    // Tối ưu mượt mà: Giới hạn repaint tối đa 30 FPS (~33ms) để không gây giật lag CPU Raspberry Pi
    qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    if (nowMs - m_lastRepaintMs >= 33) {
        m_lastRepaintMs = nowMs;
        update();
    }
}

void RealtimeChartWidget::clearData()
{
    m_points.clear();
    update();
}

void RealtimeChartWidget::paintEvent(QPaintEvent * /*event*/)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);

    int w = width();
    int h = height();

    // Nền trắng tĩnh nét
    painter.fillRect(rect(), QColor("#ffffff"));
    painter.setPen(QPen(QColor("#94a3b8"), 1));
    painter.setBrush(Qt::NoBrush);
    painter.drawRect(rect().adjusted(0, 0, -1, -1));

    // Lề
    int leftMargin = 45;
    int rightMargin = 20;
    int topMargin = 35;
    int bottomMargin = 30;

    int plotWidth = w - leftMargin - rightMargin;
    int plotHeight = h - topMargin - bottomMargin;

    if (plotWidth <= 0 || plotHeight <= 0) return;

    // Kẻ lưới tọa độ (Grid lines)
    painter.setPen(QPen(QColor("#f1f5f9"), 1, Qt::SolidLine));
    int gridRows = 4;
    for (int i = 0; i <= gridRows; ++i) {
        int y = topMargin + (plotHeight * i) / gridRows;
        painter.drawLine(leftMargin, y, leftMargin + plotWidth, y);
    }
    int gridCols = 6;
    for (int i = 0; i <= gridCols; ++i) {
        int x = leftMargin + (plotWidth * i) / gridCols;
        painter.drawLine(x, topMargin, x, topMargin + plotHeight);
    }

    // Vẽ Khung biểu đồ
    painter.setPen(QPen(QColor("#cbd5e1"), 1.5));
    painter.drawRect(leftMargin, topMargin, plotWidth, plotHeight);

    // Chú thích (Legend Header)
    QFont headerFont("DejaVu Sans", 9, QFont::Bold);
    painter.setFont(headerFont);

    // Nhịp tim (Đỏ hồng)
    painter.setPen(QColor("#e11d48"));
    painter.drawText(leftMargin + 10, topMargin - 12, "● Nhịp tim (BPM)");

    // SpO2 (Xanh lá)
    painter.setPen(QColor("#166534"));
    painter.drawText(leftMargin + 160, topMargin - 12, "● SpO2 (%)");

    // Gia tốc (Xanh dương)
    painter.setPen(QColor("#0284c7"));
    painter.drawText(leftMargin + 270, topMargin - 12, "● Gia tốc MPU6050 (g)");

    // Nếu chưa có dữ liệu
    if (m_points.isEmpty()) {
        painter.setPen(QColor("#94a3b8"));
        QFont hintFont("DejaVu Sans", 11);
        painter.setFont(hintFont);
        painter.drawText(rect(), Qt::AlignCenter, "Đang chờ dữ liệu thời gian thực từ ESP32...");
        return;
    }

    // Vẽ đường đồ thị cho Nhịp Tim (BPM: scale 0 - 180)
    QPainterPath pathHr;
    QPainterPath pathSpo2;
    QPainterPath pathAccel;

    int numPoints = m_points.size();
    for (int i = 0; i < numPoints; ++i) {
        double xRatio = (numPoints > 1) ? (double)i / (numPoints - 1) : 1.0;
        double px = leftMargin + xRatio * plotWidth;

        const auto &pt = m_points[i];

        // BPM Y scale (0 - 180)
        double hrVal = qBound(0.0, pt.heartRate, 180.0);
        double pyHr = topMargin + plotHeight - (hrVal / 180.0) * plotHeight;

        // SpO2 Y scale (70 - 100)
        double spo2Val = pt.spo2 > 0 ? qBound(70.0, pt.spo2, 100.0) : 70.0;
        double pySpo2 = topMargin + plotHeight - ((spo2Val - 70.0) / 30.0) * plotHeight;

        // Accel Y scale (0 - 5g)
        double accelVal = qBound(0.0, pt.accel, 5.0);
        double pyAccel = topMargin + plotHeight - (accelVal / 5.0) * plotHeight;

        if (i == 0) {
            pathHr.moveTo(px, pyHr);
            pathSpo2.moveTo(px, pySpo2);
            pathAccel.moveTo(px, pyAccel);
        } else {
            pathHr.lineTo(px, pyHr);
            pathSpo2.lineTo(px, pySpo2);
            pathAccel.lineTo(px, pyAccel);
        }

        // Điểm tròn thời gian thực trên điểm cuối
        if (i == numPoints - 1) {
            painter.setBrush(QColor("#e11d48"));
            painter.setPen(Qt::NoPen);
            painter.drawEllipse(QPointF(px, pyHr), 4, 4);

            if (pt.spo2 > 0) {
                painter.setBrush(QColor("#166534"));
                painter.drawEllipse(QPointF(px, pySpo2), 4, 4);
            }

            painter.setBrush(QColor("#0284c7"));
            painter.drawEllipse(QPointF(px, pyAccel), 4, 4);
        }
    }

    // Vẽ nét Gia tốc MPU6050
    painter.setPen(QPen(QColor("#0369a1"), 2.0, Qt::SolidLine));
    painter.drawPath(pathAccel);

    // Vẽ nét SpO2
    painter.setPen(QPen(QColor("#15803d"), 2.2, Qt::SolidLine));
    painter.drawPath(pathSpo2);

    // Vẽ nét Nhịp Tim
    painter.setPen(QPen(QColor("#be123c"), 2.4, Qt::SolidLine));
    painter.drawPath(pathHr);

    // Trục Y nhãn
    QFont axisFont("DejaVu Sans", 8);
    painter.setFont(axisFont);
    painter.setPen(QColor("#64748b"));
    painter.drawText(5, topMargin + 10, "180 BPM");
    painter.drawText(5, topMargin + plotHeight / 2, "90 BPM");
    painter.drawText(5, topMargin + plotHeight - 5, "0 BPM");

    // Trục X thời gian (Điểm đầu và điểm cuối)
    QString startTimeStr = m_points.first().timestamp.toString("hh:mm:ss");
    QString endTimeStr = m_points.last().timestamp.toString("hh:mm:ss");

    painter.drawText(leftMargin, topMargin + plotHeight + 18, startTimeStr);
    painter.drawText(leftMargin + plotWidth - 50, topMargin + plotHeight + 18, endTimeStr);
}
