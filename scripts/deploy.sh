#!/bin/bash
# ==============================================================================
# WRAPPER GỌI SANG SCRIPT DEPLOY ĐẦY ĐỦ
# ==============================================================================
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
exec "$SCRIPT_DIR/deploy_to_pi.sh" "$@"
