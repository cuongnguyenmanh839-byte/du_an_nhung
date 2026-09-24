#ifndef LOGINDIALOG_H
#define LOGINDIALOG_H

#include <QDialog>
#include <QLineEdit>
#include <QPushButton>
#include <QLabel>
#include <QString>

enum class UserRole {
    Admin,
    NhanVien,
    Viewer
};

struct LoginInfo {
    QString  username;
    QString  fullName;
    UserRole role;
    bool     canControlDevices = false;
    bool     canManageDevices  = false;
    bool     canManageUsers    = false;
    bool     canViewStats      = true;
    QString  loginIp;
};

class LoginDialog : public QDialog
{
    Q_OBJECT

public:
    explicit LoginDialog(QWidget *parent = nullptr);
    LoginInfo loginInfo() const;

    friend class ScreenshotGenerator;

private slots:
    void onLoginClicked();
    void onTogglePassword();
    void onIpChanged(const QString &ipText);

private:
    QLineEdit   *m_edtIp;
    QLineEdit   *m_edtUser;
    QLineEdit   *m_edtPass;
    QPushButton *m_btnLogin;
    QPushButton *m_btnToggle;
    QLabel      *m_lblIpStatus;
    QLabel      *m_lblError;
    QLabel      *m_lblRoleHint;

    LoginInfo    m_loginInfo;
    bool         m_isIpValid = true;

    void buildUi();
    QString detectLocalIp();
    bool validateIpAddress(const QString &ip);
    bool tryLogin(const QString &user, const QString &pass);
    void showError(const QString &msg);
    void clearError();
};

#endif // LOGINDIALOG_H
