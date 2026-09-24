#ifndef STATISTICSDIALOG_H
#define STATISTICSDIALOG_H

#include <QDialog>
#include <QTableWidget>
#include <QComboBox>
#include <QPushButton>
#include <QLabel>
#include <QJsonObject>
#include <QJsonArray>
#include <QNetworkAccessManager>
#include <QNetworkReply>

class StatisticsDialog : public QDialog
{
    Q_OBJECT

public:
    explicit StatisticsDialog(const QJsonArray &recentData, QWidget *parent = nullptr);

    friend class ScreenshotGenerator;

private slots:
    void onFilterChanged();
    void onRefreshClicked();
    void onNetworkReply(QNetworkReply *reply);

private:
    QComboBox    *m_cmbDevice;
    QComboBox    *m_cmbSensor;
    QComboBox    *m_cmbStatusFilter;
    QPushButton  *m_btnRefresh;

    QLabel       *m_lblTotalRecords;
    QLabel       *m_lblFallCount;
    QLabel       *m_lblHeartRateStats;
    QLabel       *m_lblSpo2Stats;
    QLabel       *m_lblMaxAccel;

    QTableWidget *m_table;

    QNetworkAccessManager *m_netManager;
    QJsonArray    m_rawData;

    void buildUi();
    void updateStatisticsAndTable();
};

#endif // STATISTICSDIALOG_H
