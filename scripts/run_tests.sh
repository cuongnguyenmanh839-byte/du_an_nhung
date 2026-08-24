#!/bin/bash
# ==============================================================================
# SCRIPT CHẠY TOÀN BỘ TEST DỰ ÁN ESP32
# ==============================================================================
set -e

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$SCRIPT_DIR"

bash tests/run_all_tests.sh
