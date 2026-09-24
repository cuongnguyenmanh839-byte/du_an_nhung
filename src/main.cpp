#include "mainwindow.h"
#include "logindialog.h"
#include <QApplication>
#include <QFont>

int main(int argc, char *argv[]) {
    // Raspberry Pi thường dùng màn hình DPI thấp; cố định 96 DPI để tránh
    // Qt scale phân số làm chữ và đường viền bị nhòe.
    QApplication::setAttribute(Qt::AA_Use96Dpi, true);
    QApplication a(argc, argv);
    a.setFont(QFont("DejaVu Sans", 10));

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
