# Toolchain file cho biên dịch chéo từ x86_64 Ubuntu Host sang Raspberry Pi ARM64 (aarch64)

set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR aarch64)

# Cấu hình Trình biên dịch chéo GCC/G++ ARM64
set(CMAKE_C_COMPILER aarch64-linux-gnu-gcc)
set(CMAKE_CXX_COMPILER aarch64-linux-gnu-g++)

# Sử dụng bộ Qt6 Cross-compile dành riêng cho Raspberry Pi tại /home/cuong/Qt6Cross
set(Qt6_DIR /home/cuong/Qt6Cross/qt6/pi/lib/cmake/Qt6)
set(CMAKE_PREFIX_PATH /home/cuong/Qt6Cross/qt6/pi)

set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY BOTH)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE BOTH)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE BOTH)
