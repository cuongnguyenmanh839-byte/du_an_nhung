#include "userstore.h"

#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QFile>
#include <QDir>
#include <QStandardPaths>
#include <QDebug>

static QString roleToStr(UserRole r)
{
    switch (r) {
    case UserRole::Admin:    return "admin";
    case UserRole::NhanVien: return "nhanvien";
    case UserRole::Viewer:   return "viewer";
    }
    return "viewer";
}

static UserRole strToRole(const QString &s)
{
    if (s == "admin")    return UserRole::Admin;
    if (s == "nhanvien") return UserRole::NhanVien;
    return UserRole::Viewer;
}

UserStore &UserStore::instance()
{
    static UserStore inst;
    return inst;
}

UserStore::UserStore()
{
    QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QDir().mkpath(dir);
    m_filePath = dir + "/users.json";

    if (!load()) {
        ensureDefaults();
        save();
    }
}

void UserStore::ensureDefaults()
{
    if (!m_users.isEmpty()) return;

    m_users = {
        { "admin",     "admin123",  "Quản Trị Viên",       UserRole::Admin,    true,  true,  true,  true  },
        { "nhanvien1", "nv001",     "Nguyễn Văn A",        UserRole::NhanVien, true,  false, false, true  },
        { "nhanvien2", "nv002",     "Trần Thị B",          UserRole::NhanVien, true,  false, false, true  },
        { "viewer1",   "view001",   "Khách Xem Báo Cáo",   UserRole::Viewer,   false, false, false, true  },
    };
}

bool UserStore::load()
{
    QFile f(m_filePath);
    if (!f.open(QIODevice::ReadOnly)) return false;

    QJsonParseError err;
    QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &err);
    if (err.error != QJsonParseError::NoError || !doc.isArray()) return false;

    m_users.clear();
    for (const QJsonValue &v : doc.array()) {
        QJsonObject o = v.toObject();
        UserRecord rec;
        rec.username          = o["username"].toString();
        rec.password          = o["password"].toString();
        rec.fullName          = o["fullName"].toString();
        rec.role              = strToRole(o["role"].toString());
        rec.canControlDevices = o.value("canControlDevices").toBool(rec.role != UserRole::Viewer);
        rec.canManageDevices  = o.value("canManageDevices").toBool(rec.role == UserRole::Admin);
        rec.canManageUsers    = o.value("canManageUsers").toBool(rec.role == UserRole::Admin);
        rec.canViewStats      = o.value("canViewStats").toBool(true);

        if (!rec.username.isEmpty())
            m_users.append(rec);
    }
    return !m_users.isEmpty();
}

bool UserStore::save() const
{
    QJsonArray arr;
    for (const UserRecord &r : m_users) {
        QJsonObject o;
        o["username"]          = r.username;
        o["password"]          = r.password;
        o["fullName"]          = r.fullName;
        o["role"]              = roleToStr(r.role);
        o["canControlDevices"] = r.canControlDevices;
        o["canManageDevices"]  = r.canManageDevices;
        o["canManageUsers"]    = r.canManageUsers;
        o["canViewStats"]      = r.canViewStats;
        arr.append(o);
    }

    QFile f(m_filePath);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
    f.write(QJsonDocument(arr).toJson(QJsonDocument::Indented));
    return true;
}

bool UserStore::addUser(const UserRecord &rec, QString &outError)
{
    if (rec.username.trimmed().isEmpty()) {
        outError = "Tên đăng nhập không được để trống.";
        return false;
    }
    if (rec.password.length() < 4) {
        outError = "Mật khẩu phải có ít nhất 4 ký tự.";
        return false;
    }
    if (usernameExists(rec.username.trimmed())) {
        outError = "Tên đăng nhập đã tồn tại.";
        return false;
    }

    UserRecord r = rec;
    r.username = r.username.trimmed();
    m_users.append(r);
    return save();
}

bool UserStore::updateUser(const QString &username, const UserRecord &newData, QString &outError)
{
    for (int i = 0; i < m_users.size(); ++i) {
        if (m_users[i].username == username) {
            if (newData.username != username && usernameExists(newData.username)) {
                outError = "Tên đăng nhập mới đã tồn tại.";
                return false;
            }
            if (newData.password.length() < 4) {
                outError = "Mật khẩu phải có ít nhất 4 ký tự.";
                return false;
            }
            m_users[i] = newData;
            return save();
        }
    }
    outError = "Không tìm thấy người dùng.";
    return false;
}

bool UserStore::deleteUser(const QString &username, QString &outError)
{
    int adminCount = 0;
    for (const auto &r : m_users)
        if (r.role == UserRole::Admin) adminCount++;

    for (int i = 0; i < m_users.size(); ++i) {
        if (m_users[i].username == username) {
            if (m_users[i].role == UserRole::Admin && adminCount <= 1) {
                outError = "Không thể xóa tài khoản admin duy nhất.";
                return false;
            }
            m_users.removeAt(i);
            return save();
        }
    }
    outError = "Không tìm thấy người dùng.";
    return false;
}

bool UserStore::findUser(const QString &username, UserRecord &out) const
{
    for (const auto &r : m_users) {
        if (r.username == username) { out = r; return true; }
    }
    return false;
}

bool UserStore::authenticate(const QString &username, const QString &pass, LoginInfo &outInfo) const
{
    for (const auto &r : m_users) {
        if (r.username == username && r.password == pass) {
            outInfo.username          = r.username;
            outInfo.fullName          = r.fullName;
            outInfo.role              = r.role;
            outInfo.canControlDevices = r.canControlDevices;
            outInfo.canManageDevices  = r.canManageDevices;
            outInfo.canManageUsers    = r.canManageUsers;
            outInfo.canViewStats      = r.canViewStats;
            return true;
        }
    }
    return false;
}

QList<UserRecord> UserStore::allUsers() const
{
    return m_users;
}

bool UserStore::usernameExists(const QString &username) const
{
    for (const auto &r : m_users)
        if (r.username == username) return true;
    return false;
}

int UserStore::count() const
{
    return m_users.size();
}

QString UserStore::filePath() const
{
    return m_filePath;
}
