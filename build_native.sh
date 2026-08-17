#!/bin/bash

# ==============================================================================
# SCRIPT BIÊN DỊCH NỘI TẠI (NATIVE BUILD) TRÊN MÁY HOST UBUNTU ĐỂ CHẠY MÔ PHỎNG / TEST
# ==============================================================================

echo "======================================================================"
echo "🖥️ BẮT ĐẦU BIÊN DỊCH NATIVE ỨNG DỤNG QT TRÊN UBUNTU HOST"
echo "======================================================================"

mkdir -p build-native
cd build-native || exit 1

cmake ..
if [ $? -ne 0 ]; then
    echo "❌ LỖI: Cấu hình CMake Native thất bại!"
    echo "💡 Gợi ý: Nếu chưa có Qt5/Qt6 dev, chạy: sudo apt install -y qtbase5-dev"
    exit 1
fi

make -j$(nproc)
if [ $? -ne 0 ]; then
    echo "❌ LỖI: Biên dịch Native thất bại!"
    exit 1
fi

echo "======================================================================"
echo "🎉 BIÊN DỊCH THÀNH CÔNG! File thực thi Native: build-native/HealthMonitoringQtApp"
echo "👉 Bạn có thể chạy thử giao diện ngay bằng lệnh: ./build-native/HealthMonitoringQtApp"
echo "======================================================================"
