#ifndef REALTIMECHARTWIDGET_H
#define REALTIMECHARTWIDGET_H

#include <QWidget>
#include <QList>
#include <QDateTime>
#include <QPainter>

struct ChartDataPoint {
    QDateTime timestamp;
    double heartRate;
    double spo2;
    double accel;
};

class RealtimeChartWidget : public QWidget
{
    Q_OBJECT

public:
    explicit RealtimeChartWidget(QWidget *parent = nullptr);

    void addDataPoint(double heartRate, double spo2, double accel, const QDateTime &time = QDateTime::currentDateTime());
    void clearData();

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QList<ChartDataPoint> m_points;
    int m_maxPoints = 40; // Hiển thị 40 điểm dữ liệu thời gian thực gần nhất
    qint64 m_lastRepaintMs = 0;
};

#endif // REALTIMECHARTWIDGET_H
