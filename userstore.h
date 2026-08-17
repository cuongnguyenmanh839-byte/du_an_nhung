#ifndef USERSTORE_H
#define USERSTORE_H

#include "logindialog.h"
#include <QString>
#include <QList>

// =====================================================================
//  Một bản ghi người dùng lưu trữ
// =====================================================================
struct UserRecord {
    QString  username;
    QString  password;
    QString  fullName;
    UserRole role;

    // Quyền hạn chi tiết được gán
    bool canControlDevices = false;
    bool canManageDevices  = false;
    bool canManageUsers    = false;
    bool canViewStats      = true;
};

// =====================================================================
//  UserStore – singleton quản lý danh sách tài khoản
// =====================================================================
class UserStore
{
public:
    static UserStore &instance();

    // --- CRUD ---
    bool addUser(const UserRecord &rec, QString &outError);
    bool updateUser(const QString &username, const UserRecord &newData, QString &outError);
    bool deleteUser(const QString &username, QString &outError);

    // --- Tra cứu ---
    bool findUser(const QString &username, UserRecord &out) const;
    bool authenticate(const QString &username, const QString &pass, LoginInfo &outInfo) const;
    QList<UserRecord> allUsers() const;
    bool usernameExists(const QString &username) const;
    int  count() const;

    // --- Lưu / tải ---
    bool load();
    bool save() const;

    QString filePath() const;

private:
    UserStore();
    ~UserStore() = default;
    UserStore(const UserStore &)            = delete;
    UserStore &operator=(const UserStore &) = delete;

    void ensureDefaults();

    QList<UserRecord> m_users;
    QString           m_filePath;
};

#endif // USERSTORE_H
