#!/bin/bash

# ==============================================================================
# SCRIPT TỰ ĐỘNG BIÊN DỊCH CHÉO VÀ TRIỂN KHAI ỨNG DỤNG QT LÊN RASPBERRY PI
# ==============================================================================

# Cấu hình IP và tài khoản Raspberry Pi thực tế
PI_IP="192.168.137.66"
PI_USER="cuongpi"
PI_APP_DIR="/home/cuongpi/app"
APP_NAME="HealthMonitoringQtApp"

echo "======================================================================"
echo "🚀 BẮT ĐẦU QUY TRÌNH TRIỂN KHAI ỨNG DỤNG QT LÊN RASPBERRY PI (${PI_USER}@${PI_IP})"
echo "======================================================================"

# Ensure we are in project directory
cd /home/cuong/Nhung || exit 1

# 0. Kiểm tra bộ biên dịch chéo aarch64-linux-gnu-g++
if ! command -v aarch64-linux-gnu-g++ &> /dev/null; then
    echo "⚠️ THÔNG BÁO: Chưa tìm thấy trình biên dịch chéo 'aarch64-linux-gnu-g++' trên máy Host Ubuntu."
    echo "📌 Bạn cần cài đặt bộ biên dịch chéo ARM64 bằng cách mở Terminal Ubuntu và chạy lệnh sau:"
    echo ""
    echo "    sudo apt update && sudo apt install -y g++-aarch64-linux-gnu gcc-aarch64-linux-gnu libc6-dev-arm64-cross"
    echo ""
    exit 1
fi

# Clear old build cache
rm -rf build-arm64

# 1. Cấu hình CMake cho Biên Dịch Chéo
echo "1. Cấu hình CMake cho Biên Dịch Chéo (ARM64 aarch64)..."
mkdir -p build-arm64
cd build-arm64 || exit 1

cmake -DCMAKE_TOOLCHAIN_FILE=../toolchain-arm64.cmake ..

if [ $? -ne 0 ]; then
    echo "❌ LỖI: Cấu hình CMake thất bại!"
    exit 1
fi

# 2. Biên dịch ứng dụng
echo "2. Đang tiến hành biên dịch chéo ứng dụng Qt C++..."
make -j$(nproc)

if [ $? -ne 0 ]; then
    echo "❌ LỖI: Quá trình biên dịch chéo gặp lỗi!"
    exit 1
fi

echo "✅ Biên dịch chéo hoàn tất! File binary: build-arm64/$APP_NAME"

# 3. Tạo thư mục chứa ứng dụng trên Raspberry Pi
echo "3. Tạo thư mục chứa ứng dụng trên Raspberry Pi..."
ssh ${PI_USER}@${PI_IP} "mkdir -p ${PI_APP_DIR}"

# 4. Truyền file thực thi sang Raspberry Pi qua SCP
echo "4. Đang chép file thực thi sang Raspberry Pi qua SCP..."
scp ${APP_NAME} ${PI_USER}@${PI_IP}:${PI_APP_DIR}/

if [ $? -ne 0 ]; then
    echo "❌ LỖI: Không thể truyền file qua SCP! Kiểm tra kết nối mạng Wi-Fi hoặc SSH IP $PI_IP."
    exit 1
fi

# 5. Dừng tiến trình cũ, cấp quyền và khởi chạy tiến trình mới trên Raspberry Pi
echo "5. Đang dừng ứng dụng cũ và khởi chạy bản mới trên Raspberry Pi qua SSH..."
ssh ${PI_USER}@${PI_IP} "pkill ${APP_NAME} || true; chmod +x ${PI_APP_DIR}/${APP_NAME}; DISPLAY=:0 nohup ${PI_APP_DIR}/${APP_NAME} > ${PI_APP_DIR}/app.log 2>&1 &"

echo "======================================================================"
echo "🎉 TẤT CẢ HOÀN TẤT! ỨNG DỤNG QT ĐÃ ĐƯỢC CẬP NHẬT VÀ KHỞI CHẠY TRÊN RASPBERRY PI (${PI_IP})."
echo "======================================================================"
