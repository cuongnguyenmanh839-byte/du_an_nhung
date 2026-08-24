#include "logindialog.h"
#include "userstore.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QFrame>
#include <QApplication>
#include <QGuiApplication>
#include <QScreen>
#include <QTimer>
#include <QGraphicsDropShadowEffect>
#include <QNetworkInterface>
#include <QHostAddress>
#include <QRegularExpression>
#include <QPainter>
#include <QPainterPath>
#include <QLinearGradient>
#include <QPixmap>
#include <QBitmap>

// ============================================================
//  STYLE — Dark Professional Split Layout
// ============================================================
static const char *LOGIN_STYLE = R"(
QDialog {
    background: transparent;
    font-family: 'Segoe UI', 'SF Pro Display', Arial, sans-serif;
}

/* ── Tấm nền tối bên ngoài ─────────────────────────────── */
QFrame#outerBg {
    background-color: #0a0f1e;
    border-radius: 16px;
}

/* ── Panel bên trái (gradient xanh/tím) ───────────────── */
QFrame#leftPanel {
    background: qlineargradient(x1:0,y1:0,x2:1,y2:1,
        stop:0 #0f2460, stop:0.5 #1a3a8f, stop:1 #312e81);
    border-top-left-radius: 16px;
    border-bottom-left-radius: 16px;
}

/* ── Card bên phải (trắng) ─────────────────────────────── */
QFrame#rightPanel {
    background-color: #ffffff;
    border-top-right-radius: 16px;
    border-bottom-right-radius: 16px;
}

/* ── Labels trên left panel ────────────────────────────── */
QLabel#lblBrand {
    font-size: 11px;
    font-weight: 700;
    letter-spacing: 3px;
    color: #93c5fd;
}
QLabel#lblMainTitle {
    font-size: 22px;
    font-weight: 800;
    color: #ffffff;
    line-height: 1.3;
}
QLabel#lblDesc {
    font-size: 12px;
    color: #a5b4fc;
    line-height: 1.6;
}
QLabel#lblBullet {
    font-size: 12px;
    color: #bfdbfe;
    padding: 3px 0;
}

/* ── Form bên phải ─────────────────────────────────────── */
QLabel#lblWelcome {
    font-size: 24px;
    font-weight: 800;
    color: #0f172a;
    letter-spacing: -0.5px;
}
QLabel#lblWelcomeSub {
    font-size: 13px;
    color: #64748b;
}
QLabel#lblFieldName {
    font-size: 11px;
    font-weight: 700;
    letter-spacing: 0.8px;
    color: #374151;
}

/* ── Input fields ──────────────────────────────────────── */
QLineEdit {
    background-color: #f8fafc;
    color: #0f172a;
    border: 1.5px solid #e2e8f0;
    border-radius: 8px;
    padding: 10px 14px;
    font-size: 13px;
    selection-background-color: #3b82f6;
}
QLineEdit:focus {
    border: 2px solid #3b82f6;
    background-color: #eff6ff;
}
QLineEdit:hover:!focus {
    border: 1.5px solid #94a3b8;
    background-color: #f1f5f9;
}

/* ── IP Badge ───────────────────────────────────────────── */
QLabel#lblIpBadge {
    font-size: 11px;
    font-weight: 600;
    border-radius: 6px;
    padding: 5px 10px;
}

/* ── Toggle password ───────────────────────────────────── */
QPushButton#btnToggle {
    background: transparent;
    border: none;
    color: #94a3b8;
    font-size: 12px;
    font-weight: 600;
    padding: 0 8px;
}
QPushButton#btnToggle:hover { color: #3b82f6; }

/* ── Login Button ──────────────────────────────────────── */
QPushButton#btnLogin {
    background: qlineargradient(x1:0,y1:0,x2:1,y2:0,
        stop:0 #2563eb, stop:1 #4f46e5);
    color: #ffffff;
    border: none;
    border-radius: 9px;
    padding: 12px 0;
    font-size: 14px;
    font-weight: 800;
    letter-spacing: 1.5px;
}
QPushButton#btnLogin:hover {
    background: qlineargradient(x1:0,y1:0,x2:1,y2:0,
        stop:0 #1d4ed8, stop:1 #4338ca);
}
QPushButton#btnLogin:pressed {
    background: qlineargradient(x1:0,y1:0,x2:1,y2:0,
        stop:0 #1e40af, stop:1 #3730a3);
}
QPushButton#btnLogin:disabled {
    background: #e2e8f0;
    color: #94a3b8;
}

/* ── Error ──────────────────────────────────────────────── */
QLabel#lblError {
    background-color: #fff1f2;
    color: #be123c;
    border: 1px solid #fecdd3;
    border-left: 3px solid #e11d48;
    border-radius: 6px;
    padding: 8px 12px;
    font-size: 12px;
    font-weight: 500;
}
QLabel#lblRoleHint {
    background-color: #f0fdf4;
    color: #15803d;
    border: 1px solid #bbf7d0;
    border-radius: 6px;
    padding: 8px 12px;
    font-size: 12px;
    font-weight: 600;
}

/* ── Footer ─────────────────────────────────────────────── */
QLabel#lblFooter {
    font-size: 10px;
    color: #94a3b8;
    letter-spacing: 0.3px;
}
)";

// ============================================================
LoginDialog::LoginDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle("Đăng Nhập Hệ Thống Giám Sát");
    setWindowFlags(Qt::Dialog | Qt::FramelessWindowHint);
    setAttribute(Qt::WA_TranslucentBackground);
    setFixedSize(780, 520);
    setStyleSheet(LOGIN_STYLE);

    buildUi();

    if (auto *scr = QGuiApplication::primaryScreen()) {
        QRect g = scr->geometry();
        move((g.width() - width()) / 2, (g.height() - height()) / 2);
    }
}

// ============================================================
QString LoginDialog::detectLocalIp()
{
    for (const QHostAddress &addr : QNetworkInterface::allAddresses()) {
        if (addr.protocol() == QAbstractSocket::IPv4Protocol && !addr.isLoopback()) {
            return addr.toString();
        }
    }
    return "192.168.137.66";
}

bool LoginDialog::validateIpAddress(const QString &ip)
{
    QRegularExpression regex("^((25[0-5]|(2[0-4]|1\\d|[1-9]|)\\d)\\.){3}(25[0-5]|(2[0-4]|1\\d|[1-9]|)\\d)$");
    if (!regex.match(ip).hasMatch()) return false;
    return ip.startsWith("192.168.") || ip.startsWith("10.") ||
           ip.startsWith("172.")     || ip == "127.0.0.1";
}

// ============================================================
void LoginDialog::buildUi()
{
    // ── Outer layout (toàn dialog) ────────────────────────
    auto *outerLayout = new QHBoxLayout(this);
    outerLayout->setContentsMargins(20, 20, 20, 20);
    outerLayout->setSpacing(0);

    // ── Tấm nền tối bao ngoài ────────────────────────────
    auto *outerBg = new QFrame(this);
    outerBg->setObjectName("outerBg");
    outerBg->setFixedSize(740, 480);

    auto *outerShadow = new QGraphicsDropShadowEffect(outerBg);
    outerShadow->setBlurRadius(50);
    outerShadow->setOffset(0, 12);
    outerShadow->setColor(QColor(0, 0, 0, 120));
    outerBg->setGraphicsEffect(outerShadow);

    outerLayout->addWidget(outerBg, 0, Qt::AlignCenter);

    auto *splitLayout = new QHBoxLayout(outerBg);
    splitLayout->setContentsMargins(0, 0, 0, 0);
    splitLayout->setSpacing(0);

    // =====================================================
    //  LEFT PANEL — Branding
    // =====================================================
    auto *leftPanel = new QFrame(outerBg);
    leftPanel->setObjectName("leftPanel");
    leftPanel->setFixedWidth(290);

    auto *leftLayout = new QVBoxLayout(leftPanel);
    leftLayout->setContentsMargins(36, 40, 36, 36);
    leftLayout->setSpacing(0);

    // Logo ICTU — tải từ Qt resource, hiển thị trong vòng tròn
    auto *iconLabel = new QLabel(leftPanel);
    iconLabel->setFixedSize(72, 72);
    iconLabel->setAlignment(Qt::AlignCenter);
    {
        QPixmap raw(":/images/resources/ictu_logo.jpg");
        if (!raw.isNull()) {
            // Bo tròn pixmap
            QPixmap rounded(72, 72);
            rounded.fill(Qt::transparent);
            QPainter p(&rounded);
            p.setRenderHint(QPainter::Antialiasing);
            QPainterPath path;
            path.addEllipse(0, 0, 72, 72);
            p.setClipPath(path);
            // Nền trắng để logo không bị trong suốt
            p.fillRect(0, 0, 72, 72, Qt::white);
            p.drawPixmap(0, 0, 72, 72, raw.scaled(72, 72, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation));
            p.end();
            iconLabel->setPixmap(rounded);
        } else {
            // Fallback nếu không load được resource
            iconLabel->setText("🏛️");
            iconLabel->setStyleSheet(
                "background: rgba(255,255,255,0.15); border-radius: 36px; "
                "font-size: 30px; border: 2px solid rgba(255,255,255,0.25);"
            );
        }
    }
    iconLabel->setStyleSheet(
        "border: 3px solid rgba(255,255,255,0.35); border-radius: 36px;"
    );

    leftLayout->addWidget(iconLabel);
    leftLayout->addSpacing(20);

    auto *lblBrand = new QLabel("HỆ THỐNG GIÁM SÁT", leftPanel);
    lblBrand->setObjectName("lblBrand");
    leftLayout->addWidget(lblBrand);

    leftLayout->addSpacing(8);

    auto *lblMainTitle = new QLabel("ESP32\nHealth\nMonitor", leftPanel);
    lblMainTitle->setObjectName("lblMainTitle");
    leftLayout->addWidget(lblMainTitle);

    leftLayout->addSpacing(20);

    // Đường kẻ phân cách
    auto *divider = new QFrame(leftPanel);
    divider->setFrameShape(QFrame::HLine);
    divider->setStyleSheet("background: rgba(255,255,255,0.15); border:none; max-height:1px;");
    leftLayout->addWidget(divider);
    leftLayout->addSpacing(20);

    auto *lblDesc = new QLabel("Nền tảng giám sát sức khỏe\nthời gian thực với AI cảnh\nbáo té ngã thông minh.", leftPanel);
    lblDesc->setObjectName("lblDesc");
    lblDesc->setWordWrap(true);
    leftLayout->addWidget(lblDesc);

    leftLayout->addSpacing(24);

    // Feature bullets
    struct { const char *icon; const char *text; } bullets[] = {
        { "❤️", "Theo dõi nhịp tim & SpO2" },
        { "🔔", "Cảnh báo té ngã tức thì"  },
        { "📊", "Thống kê & lịch sử dữ liệu"},
        { "🔒", "Bảo mật đa lớp IP + tài khoản" },
    };
    for (auto &b : bullets) {
        auto *row = new QHBoxLayout();
        row->setSpacing(8);
        auto *ic = new QLabel(QString(b.icon), leftPanel);
        ic->setFixedWidth(20);
        ic->setStyleSheet("font-size: 14px;");
        auto *tx = new QLabel(QString(b.text), leftPanel);
        tx->setObjectName("lblBullet");
        row->addWidget(ic);
        row->addWidget(tx);
        row->addStretch();
        leftLayout->addLayout(row);
        leftLayout->addSpacing(4);
    }

    leftLayout->addStretch();

    // Version badge
    auto *verLabel = new QLabel("v2.0  •  2025", leftPanel);
    verLabel->setStyleSheet("font-size: 10px; color: rgba(165,180,252,0.7); letter-spacing:1px;");
    leftLayout->addWidget(verLabel);

    splitLayout->addWidget(leftPanel);

    // =====================================================
    //  RIGHT PANEL — Login Form
    // =====================================================
    auto *rightPanel = new QFrame(outerBg);
    rightPanel->setObjectName("rightPanel");

    auto *rightLayout = new QVBoxLayout(rightPanel);
    rightLayout->setContentsMargins(44, 36, 44, 28);
    rightLayout->setSpacing(0);

    // Welcome
    auto *lblWelcome = new QLabel("Chào mừng trở lại", rightPanel);
    lblWelcome->setObjectName("lblWelcome");
    rightLayout->addWidget(lblWelcome);
    rightLayout->addSpacing(4);

    auto *lblWelcomeSub = new QLabel("Đăng nhập để tiếp tục quản lý hệ thống", rightPanel);
    lblWelcomeSub->setObjectName("lblWelcomeSub");
    rightLayout->addWidget(lblWelcomeSub);

    rightLayout->addSpacing(28);

    // ── IP Address ────────────────────────────────────────
    auto *lblIpField = new QLabel("ĐỊA CHỈ IP HỆ THỐNG", rightPanel);
    lblIpField->setObjectName("lblFieldName");
    rightLayout->addWidget(lblIpField);
    rightLayout->addSpacing(6);

    m_edtIp = new QLineEdit(rightPanel);
    m_edtIp->setText(detectLocalIp());
    m_edtIp->setFixedHeight(42);
    m_edtIp->setPlaceholderText("192.168.x.x");
    rightLayout->addWidget(m_edtIp);

    rightLayout->addSpacing(6);

    m_lblIpStatus = new QLabel("", rightPanel);
    m_lblIpStatus->setObjectName("lblIpBadge");
    m_lblIpStatus->setFixedHeight(30);
    rightLayout->addWidget(m_lblIpStatus);

    rightLayout->addSpacing(16);

    // ── Username ──────────────────────────────────────────
    auto *lblUserField = new QLabel("TÀI KHOẢN", rightPanel);
    lblUserField->setObjectName("lblFieldName");
    rightLayout->addWidget(lblUserField);
    rightLayout->addSpacing(6);

    m_edtUser = new QLineEdit(rightPanel);
    m_edtUser->setPlaceholderText("Nhập tên đăng nhập...");
    m_edtUser->setFixedHeight(42);
    rightLayout->addWidget(m_edtUser);

    rightLayout->addSpacing(14);

    // ── Password ──────────────────────────────────────────
    auto *lblPassField = new QLabel("MẬT KHẨU", rightPanel);
    lblPassField->setObjectName("lblFieldName");
    rightLayout->addWidget(lblPassField);
    rightLayout->addSpacing(6);

    auto *passRow = new QHBoxLayout();
    passRow->setSpacing(0);

    m_edtPass = new QLineEdit(rightPanel);
    m_edtPass->setPlaceholderText("Nhập mật khẩu...");
    m_edtPass->setEchoMode(QLineEdit::Password);
    m_edtPass->setFixedHeight(42);
    m_edtPass->setStyleSheet(
        "QLineEdit { border-top-right-radius:0; border-bottom-right-radius:0; border-right: none; }"
        "QLineEdit:focus { border-top-right-radius:0; border-bottom-right-radius:0; border-right: none; }"
    );
    passRow->addWidget(m_edtPass, 1);

    m_btnToggle = new QPushButton("👁", rightPanel);
    m_btnToggle->setObjectName("btnToggle");
    m_btnToggle->setFixedSize(44, 42);
    m_btnToggle->setCursor(Qt::PointingHandCursor);
    m_btnToggle->setStyleSheet(
        "QPushButton { background:#f8fafc; border:1.5px solid #e2e8f0; border-left:none; "
        "border-top-right-radius:8px; border-bottom-right-radius:8px; font-size:16px; }"
        "QPushButton:hover { background:#eff6ff; border-color:#3b82f6; }"
    );
    passRow->addWidget(m_btnToggle);
    rightLayout->addLayout(passRow);

    rightLayout->addSpacing(14);

    // ── Error / Role hint ─────────────────────────────────
    m_lblError = new QLabel("", rightPanel);
    m_lblError->setObjectName("lblError");
    m_lblError->setWordWrap(true);
    m_lblError->setVisible(false);
    rightLayout->addWidget(m_lblError);

    m_lblRoleHint = new QLabel("", rightPanel);
    m_lblRoleHint->setObjectName("lblRoleHint");
    m_lblRoleHint->setVisible(false);
    rightLayout->addWidget(m_lblRoleHint);

    rightLayout->addSpacing(18);

    // ── Login Button ──────────────────────────────────────
    m_btnLogin = new QPushButton("ĐĂNG NHẬP  →", rightPanel);
    m_btnLogin->setObjectName("btnLogin");
    m_btnLogin->setFixedHeight(46);
    m_btnLogin->setCursor(Qt::PointingHandCursor);
    rightLayout->addWidget(m_btnLogin);

    rightLayout->addStretch();

    // ── Footer ────────────────────────────────────────────
    auto *lblFooter = new QLabel("© 2025 ESP32 Health Monitor  •  Bảo Mật Đa Lớp IP & Mã Hóa", rightPanel);
    lblFooter->setObjectName("lblFooter");
    lblFooter->setAlignment(Qt::AlignCenter);
    rightLayout->addWidget(lblFooter);

    splitLayout->addWidget(rightPanel, 1);

    // ── Signals ───────────────────────────────────────────
    connect(m_edtIp,     &QLineEdit::textChanged,   this, &LoginDialog::onIpChanged);
    connect(m_btnLogin,  &QPushButton::clicked,     this, &LoginDialog::onLoginClicked);
    connect(m_btnToggle, &QPushButton::clicked,     this, &LoginDialog::onTogglePassword);
    connect(m_edtUser,   &QLineEdit::returnPressed, this, &LoginDialog::onLoginClicked);
    connect(m_edtPass,   &QLineEdit::returnPressed, this, &LoginDialog::onLoginClicked);

    onIpChanged(m_edtIp->text());
}

// ============================================================
void LoginDialog::onIpChanged(const QString &ipText)
{
    m_isIpValid = validateIpAddress(ipText.trimmed());
    if (m_isIpValid) {
        m_lblIpStatus->setText(QString("✅  %1  —  Được phép truy cập").arg(ipText.trimmed()));
        m_lblIpStatus->setStyleSheet(
            "background:#f0fdf4; color:#15803d; border:1px solid #86efac; "
            "border-radius:6px; padding:5px 10px; font-size:11px; font-weight:600;"
        );
        m_btnLogin->setEnabled(true);
        clearError();
    } else {
        m_lblIpStatus->setText("❌  IP không hợp lệ  —  Từ chối truy cập");
        m_lblIpStatus->setStyleSheet(
            "background:#fff1f2; color:#be123c; border:1px solid #fecdd3; "
            "border-radius:6px; padding:5px 10px; font-size:11px; font-weight:600;"
        );
        m_btnLogin->setEnabled(false);
        showError("Địa chỉ IP không thuộc dải mạng nội bộ được phép đăng nhập.");
    }
}

void LoginDialog::onLoginClicked()
{
    if (!m_isIpValid) {
        showError("Lớp bảo mật IP: Địa chỉ IP hiện tại không có quyền truy cập!");
        return;
    }

    QString user = m_edtUser->text().trimmed();
    QString pass = m_edtPass->text();

    if (user.isEmpty() || pass.isEmpty()) {
        showError("Vui lòng nhập đầy đủ tên đăng nhập và mật khẩu.");
        return;
    }

    if (tryLogin(user, pass)) {
        clearError();
        m_loginInfo.loginIp = m_edtIp->text().trimmed();

        QString roleStr;
        switch (m_loginInfo.role) {
        case UserRole::Admin:    roleStr = "Quản Trị Viên"; break;
        case UserRole::NhanVien: roleStr = "Nhân Viên";     break;
        case UserRole::Viewer:   roleStr = "Chỉ Xem";       break;
        }
        m_lblRoleHint->setText(
            QString("✅  Xác thực thành công  •  %1  •  %2")
                .arg(m_loginInfo.fullName, roleStr)
        );
        m_lblRoleHint->setVisible(true);
        m_btnLogin->setEnabled(false);
        m_btnLogin->setText("Đang vào hệ thống...");

        QTimer::singleShot(500, this, &QDialog::accept);

    } else {
        showError("Tên đăng nhập hoặc mật khẩu không chính xác. Vui lòng thử lại.");
        m_edtPass->clear();
        m_edtPass->setFocus();
    }
}

void LoginDialog::onTogglePassword()
{
    if (m_edtPass->echoMode() == QLineEdit::Password) {
        m_edtPass->setEchoMode(QLineEdit::Normal);
        m_btnToggle->setText("🙈");
    } else {
        m_edtPass->setEchoMode(QLineEdit::Password);
        m_btnToggle->setText("👁");
    }
}

bool LoginDialog::tryLogin(const QString &user, const QString &pass)
{
    return UserStore::instance().authenticate(user, pass, m_loginInfo);
}

void LoginDialog::showError(const QString &msg)
{
    m_lblError->setText("⚠️  " + msg);
    m_lblError->setVisible(true);
    m_lblRoleHint->setVisible(false);
}

void LoginDialog::clearError()
{
    m_lblError->setVisible(false);
}

LoginInfo LoginDialog::loginInfo() const
{
    return m_loginInfo;
}
