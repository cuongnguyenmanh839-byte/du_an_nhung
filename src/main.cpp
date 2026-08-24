#include "mainwindow.h"
#include "logindialog.h"
#include <QApplication>

int main(int argc, char *argv[]) {
    QApplication a(argc, argv);

    while (true) {
        LoginDialog loginDlg;
        if (loginDlg.exec() != QDialog::Accepted) {
            // Người dùng bấm Hủy hoặc đóng cửa sổ đăng nhập -> Thoát ứng dụng
            break;
        }

        LoginInfo info = loginDlg.loginInfo();

        MainWindow w(info);
        w.show();
        a.exec(); // Chạy event loop cho MainWindow

        if (!w.isLogoutRequested()) {
            // Người dùng đóng ứng dụng bình thường (không bấm Đăng xuất) -> Thoát
            break;
        }
        // Nếu người dùng bấm Đăng xuất (isLogoutRequested == true) -> Vòng lặp while quay lại mở LoginDialog
    }

    return 0;
}
