#!/bin/bash
# ==============================================================================
# SCRIPT CHẠY TOÀN BỘ TEST CASES VÀ XUẤT NHẬT KÝ KẾT QUẢ
# ==============================================================================
set -e

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$SCRIPT_DIR"

echo "=========================================================="
echo "      HỆ THỐNG KIỂM THỬ EMBEDDED C/C++ (UNITY TEST)       "
echo "=========================================================="
echo "📁 Thư mục Test Data: $SCRIPT_DIR/test_data"
echo "📁 Thư mục Reports:   $SCRIPT_DIR/reports"
echo ""

echo "🔨 [1/2] Đang biên dịch mã nguồn kiểm thử..."
gcc -I./unity -I. -o run_tests_bin unit_tests/test_sensor_unity.c unity/unity.c -lm

echo "🚀 [2/2] Thực thi các Test Cases..."
./run_tests_bin | tee reports/test_results.log

echo ""
echo "✅ Đã hoàn thành toàn bộ Test Cases! Kết quả lưu tại: tests/reports/test_results.log"
