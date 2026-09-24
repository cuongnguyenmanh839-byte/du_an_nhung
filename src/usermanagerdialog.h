#ifndef USERMANAGERDIALOG_H
#define USERMANAGERDIALOG_H

#include "userstore.h"
#include <QDialog>
#include <QTableWidget>
#include <QLineEdit>
#include <QComboBox>
#include <QCheckBox>
#include <QPushButton>
#include <QLabel>

class UserManagerDialog : public QDialog
{
    Q_OBJECT

public:
    explicit UserManagerDialog(QWidget *parent = nullptr);

    friend class ScreenshotGenerator;

private slots:
    void onAddClicked();
    void onEditClicked();
    void onDeleteClicked();
    void onTableSelectionChanged();
    void onSaveUserClicked();
    void onRoleChanged(int index);

private:
    QTableWidget *m_table;
    QPushButton  *m_btnAdd;
    QPushButton  *m_btnEdit;
    QPushButton  *m_btnDelete;
    QLabel       *m_lblStatus;

    QWidget      *m_formPanel;
    QLineEdit    *m_edtUsername;
    QLineEdit    *m_edtPassword;
    QLineEdit    *m_edtFullName;
    QComboBox    *m_cmbRole;

    // Checkboxes Gán quyền
    QCheckBox    *m_chkControl;
    QCheckBox    *m_chkManageDevices;
    QCheckBox    *m_chkManageUsers;
    QCheckBox    *m_chkViewStats;

    QPushButton  *m_btnSaveUser;
    QPushButton  *m_btnCancelEdit;

    QString      m_editingUsername;
    bool         m_isEditing = false;

    void buildUi();
    void refreshTable();
    void showForm(bool show, bool editMode = false);
    void setStatus(const QString &msg, bool ok = true);
    void updateCheckboxesFromRole(UserRole role);

    static QString roleDisplayName(UserRole r);
};

#endif // USERMANAGERDIALOG_H
