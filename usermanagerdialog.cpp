#include "usermanagerdialog.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QGridLayout>
#include <QHeaderView>
#include <QMessageBox>
#include <QFrame>
#include <QScreen>
#include <QGuiApplication>
#include <QGroupBox>

static const char *LIGHT_STYLE = R"(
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
QLineEdit:focus, QComboBox:focus {
    border: 1.5px solid #2563eb;
}
QCheckBox {
    color: #334155;
    font-weight: 600;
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
    min-height: 30px;
}
QPushButton:hover { background-color: #1d4ed8; }
QPushButton:disabled { background-color: #e2e8f0; color: #94a3b8; }
QPushButton#btnDelete { background-color: #dc2626; }
QPushButton#btnDelete:hover { background-color: #b91c1c; }
QPushButton#btnCancel { background-color: #64748b; }
QPushButton#btnCancel:hover { background-color: #475569; }
)";

UserManagerDialog::UserManagerDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle("Quản Lý Người Dùng & Gán Quyền Hạn");
    resize(900, 600);
    setStyleSheet(LIGHT_STYLE);

    buildUi();
    refreshTable();

    if (auto *scr = QGuiApplication::primaryScreen()) {
        QRect g = scr->geometry();
        move((g.width() - width()) / 2, (g.height() - height()) / 2);
    }
}

void UserManagerDialog::buildUi()
{
    auto *mainLayout = new QVBoxLayout(this);
    mainLayout->setContentsMargins(0, 0, 0, 0);

    // Header
    auto *headerStrip = new QWidget(this);
    headerStrip->setObjectName("headerStrip");
    auto *hLayout = new QVBoxLayout(headerStrip);
    hLayout->setContentsMargins(20, 14, 20, 14);
    auto *lblTitle = new QLabel("👤 QUẢN LÝ TÀI KHOẢN & GÁN QUYỀN HẠN", headerStrip);
    lblTitle->setObjectName("lblHeader");
    auto *lblSub = new QLabel("Quản trị viên có thể Thêm, Sửa, Xóa tài khoản và Gán các quyền chi tiết", headerStrip);
    lblSub->setStyleSheet("color: #64748b; font-size: 11px;");
    hLayout->addWidget(lblTitle);
    hLayout->addWidget(lblSub);
    mainLayout->addWidget(headerStrip);

    // Body
    auto *body = new QWidget(this);
    auto *bodyLayout = new QVBoxLayout(body);
    bodyLayout->setContentsMargins(15, 12, 15, 15);

    // Form Panel
    m_formPanel = new QWidget(body);
    auto *formLayout = new QVBoxLayout(m_formPanel);

    auto *grid = new QGridLayout();
    grid->addWidget(new QLabel("Tên đăng nhập:"), 0, 0);
    m_edtUsername = new QLineEdit(m_formPanel);
    grid->addWidget(m_edtUsername, 0, 1);

    grid->addWidget(new QLabel("Mật khẩu:"), 0, 2);
    m_edtPassword = new QLineEdit(m_formPanel);
    m_edtPassword->setEchoMode(QLineEdit::Password);
    grid->addWidget(m_edtPassword, 0, 3);

    grid->addWidget(new QLabel("Họ và tên:"), 1, 0);
    m_edtFullName = new QLineEdit(m_formPanel);
    grid->addWidget(m_edtFullName, 1, 1);

    grid->addWidget(new QLabel("Vai trò:"), 1, 2);
    m_cmbRole = new QComboBox(m_formPanel);
    m_cmbRole->addItem("Quản Trị Viên (Admin)", static_cast<int>(UserRole::Admin));
    m_cmbRole->addItem("Nhân Viên (NhanVien)", static_cast<int>(UserRole::NhanVien));
    m_cmbRole->addItem("Chỉ Xem (Viewer)", static_cast<int>(UserRole::Viewer));
    grid->addWidget(m_cmbRole, 1, 3);

    formLayout->addLayout(grid);

    // Group Gán quyền chi tiết
    auto *boxPerm = new QGroupBox("Gán Quyền Chi Tiết Cho Tài Khoản Này", m_formPanel);
    auto *permLayout = new QHBoxLayout(boxPerm);

    m_chkControl       = new QCheckBox("🎛️ Bật/Tắt Còi & Reset Alarm", boxPerm);
    m_chkManageDevices  = new QCheckBox("⚙️ Thêm/Sửa/Xóa Thiết Bị", boxPerm);
    m_chkManageUsers    = new QCheckBox("👤 Quản Lý User & Gán Quyền", boxPerm);
    m_chkViewStats      = new QCheckBox("📊 Xem & Thống Kê Dữ Liệu", boxPerm);

    permLayout->addWidget(m_chkControl);
    permLayout->addWidget(m_chkManageDevices);
    permLayout->addWidget(m_chkManageUsers);
    permLayout->addWidget(m_chkViewStats);
    formLayout->addWidget(boxPerm);

    auto *btnRow = new QHBoxLayout();
    m_btnSaveUser = new QPushButton("💾 Lưu tài khoản", m_formPanel);
    m_btnCancelEdit = new QPushButton("❌ Hủy", m_formPanel);
    m_btnCancelEdit->setObjectName("btnCancel");
    btnRow->addStretch();
    btnRow->addWidget(m_btnSaveUser);
    btnRow->addWidget(m_btnCancelEdit);
    formLayout->addLayout(btnRow);

    m_formPanel->setVisible(false);
    bodyLayout->addWidget(m_formPanel);

    // Table Group
    auto *boxTable = new QGroupBox("Danh Sách Tài Khoản Trong Hệ Thống", body);
    auto *boxTableLayout = new QVBoxLayout(boxTable);

    m_table = new QTableWidget(boxTable);
    m_table->setColumnCount(6);
    m_table->setHorizontalHeaderLabels({"Tên Đăng Nhập", "Họ và Tên", "Vai Trò", "ĐK Còi/Đèn", "QL Thiết Bị", "QL User"});
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    boxTableLayout->addWidget(m_table);

    // Action buttons
    auto *actRow = new QHBoxLayout();
    m_btnAdd = new QPushButton("➕ Thêm tài khoản mới", boxTable);
    m_btnEdit = new QPushButton("✏️ Sửa & Gán quyền", boxTable);
    m_btnDelete = new QPushButton("🗑️ Xóa tài khoản", boxTable);
    m_btnDelete->setObjectName("btnDelete");
    m_lblStatus = new QLabel("", boxTable);

    actRow->addWidget(m_btnAdd);
    actRow->addWidget(m_btnEdit);
    actRow->addWidget(m_btnDelete);
    actRow->addWidget(m_lblStatus, 1);
    boxTableLayout->addLayout(actRow);

    bodyLayout->addWidget(boxTable);
    mainLayout->addWidget(body);

    connect(m_table, &QTableWidget::itemSelectionChanged, this, &UserManagerDialog::onTableSelectionChanged);
    connect(m_btnAdd, &QPushButton::clicked, this, &UserManagerDialog::onAddClicked);
    connect(m_btnEdit, &QPushButton::clicked, this, &UserManagerDialog::onEditClicked);
    connect(m_btnDelete, &QPushButton::clicked, this, &UserManagerDialog::onDeleteClicked);
    connect(m_btnSaveUser, &QPushButton::clicked, this, &UserManagerDialog::onSaveUserClicked);
    connect(m_btnCancelEdit, &QPushButton::clicked, this, [this]() { showForm(false); });
    connect(m_cmbRole, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &UserManagerDialog::onRoleChanged);
}

void UserManagerDialog::onRoleChanged(int index)
{
    UserRole role = static_cast<UserRole>(m_cmbRole->itemData(index).toInt());
    updateCheckboxesFromRole(role);
}

void UserManagerDialog::updateCheckboxesFromRole(UserRole role)
{
    switch (role) {
    case UserRole::Admin:
        m_chkControl->setChecked(true);
        m_chkManageDevices->setChecked(true);
        m_chkManageUsers->setChecked(true);
        m_chkViewStats->setChecked(true);
        break;
    case UserRole::NhanVien:
        m_chkControl->setChecked(true);
        m_chkManageDevices->setChecked(false);
        m_chkManageUsers->setChecked(false);
        m_chkViewStats->setChecked(true);
        break;
    case UserRole::Viewer:
        m_chkControl->setChecked(false);
        m_chkManageDevices->setChecked(false);
        m_chkManageUsers->setChecked(false);
        m_chkViewStats->setChecked(true);
        break;
    }
}

void UserManagerDialog::refreshTable()
{
    m_table->setRowCount(0);
    const auto users = UserStore::instance().allUsers();
    for (int i = 0; i < users.size(); ++i) {
        const auto &u = users[i];
        m_table->insertRow(i);
        m_table->setItem(i, 0, new QTableWidgetItem(u.username));
        m_table->setItem(i, 1, new QTableWidgetItem(u.fullName));
        m_table->setItem(i, 2, new QTableWidgetItem(roleDisplayName(u.role)));

        m_table->setItem(i, 3, new QTableWidgetItem(u.canControlDevices ? "✅ Có" : "❌ Không"));
        m_table->setItem(i, 4, new QTableWidgetItem(u.canManageDevices  ? "✅ Có" : "❌ Không"));
        m_table->setItem(i, 5, new QTableWidgetItem(u.canManageUsers    ? "✅ Có" : "❌ Không"));
    }
    if (!users.isEmpty()) {
        m_table->selectRow(0);
    }
}

void UserManagerDialog::onTableSelectionChanged()
{
    bool hasSel = m_table->currentRow() >= 0;
    m_btnEdit->setEnabled(hasSel);
    m_btnDelete->setEnabled(hasSel);
}

void UserManagerDialog::showForm(bool show, bool editMode)
{
    m_formPanel->setVisible(show);
    m_isEditing = editMode;
    m_edtUsername->setEnabled(!editMode);
    if (!show) {
        m_edtUsername->clear();
        m_edtPassword->clear();
        m_edtFullName->clear();
    }
}

void UserManagerDialog::onAddClicked()
{
    m_editingUsername.clear();
    showForm(true, false);
    m_cmbRole->setCurrentIndex(1); // Mặc định Nhân viên
    updateCheckboxesFromRole(UserRole::NhanVien);
    m_edtUsername->setFocus();
}

void UserManagerDialog::onEditClicked()
{
    int row = m_table->currentRow();
    if (row < 0) return;
    QString username = m_table->item(row, 0)->text();

    UserRecord rec;
    if (UserStore::instance().findUser(username, rec)) {
        m_editingUsername = rec.username;
        m_edtUsername->setText(rec.username);
        m_edtPassword->setText(rec.password);
        m_edtFullName->setText(rec.fullName);

        int idx = m_cmbRole->findData(static_cast<int>(rec.role));
        if (idx >= 0) m_cmbRole->setCurrentIndex(idx);

        m_chkControl->setChecked(rec.canControlDevices);
        m_chkManageDevices->setChecked(rec.canManageDevices);
        m_chkManageUsers->setChecked(rec.canManageUsers);
        m_chkViewStats->setChecked(rec.canViewStats);

        showForm(true, true);
    }
}

void UserManagerDialog::onDeleteClicked()
{
    int row = m_table->currentRow();
    if (row < 0) return;
    QString username = m_table->item(row, 0)->text();

    if (QMessageBox::question(this, "Xác nhận", QString("Bạn có chắc chắn muốn xóa tài khoản '%1'?").arg(username)) == QMessageBox::Yes) {
        QString err;
        if (UserStore::instance().deleteUser(username, err)) {
            refreshTable();
            setStatus("Đã xóa tài khoản thành công!", true);
        } else {
            setStatus(err, false);
        }
    }
}

void UserManagerDialog::onSaveUserClicked()
{
    UserRecord rec;
    rec.username          = m_edtUsername->text().trimmed();
    rec.password          = m_edtPassword->text();
    rec.fullName          = m_edtFullName->text().trimmed();
    rec.role              = static_cast<UserRole>(m_cmbRole->currentData().toInt());
    rec.canControlDevices = m_chkControl->isChecked();
    rec.canManageDevices  = m_chkManageDevices->isChecked();
    rec.canManageUsers    = m_chkManageUsers->isChecked();
    rec.canViewStats      = m_chkViewStats->isChecked();

    QString err;
    bool ok = false;
    if (m_isEditing) {
        ok = UserStore::instance().updateUser(m_editingUsername, rec, err);
    } else {
        ok = UserStore::instance().addUser(rec, err);
    }

    if (ok) {
        showForm(false);
        refreshTable();
        setStatus(m_isEditing ? "Đã cập nhật thông tin và gán quyền thành công!" : "Đã thêm tài khoản mới thành công!", true);
    } else {
        setStatus(err, false);
    }
}

void UserManagerDialog::setStatus(const QString &msg, bool ok)
{
    m_lblStatus->setText(msg);
    m_lblStatus->setStyleSheet(ok ? "color: #166534; font-weight: bold;" : "color: #dc2626; font-weight: bold;");
}

QString UserManagerDialog::roleDisplayName(UserRole r)
{
    switch (r) {
    case UserRole::Admin:    return "👑 Quản Trị Viên";
    case UserRole::NhanVien: return "👨‍⚕️ Nhân Viên";
    case UserRole::Viewer:   return "👁️ Chỉ Xem";
    }
    return "";
}
