#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BUILD_DIR="${SCRIPT_DIR}/build-tests"

cmake -S "${SCRIPT_DIR}" -B "${BUILD_DIR}" -DVOS_TARGET_TESTS=ON
cmake --build "${BUILD_DIR}" -j"$(nproc)"
"${BUILD_DIR}/vos_tests"
"${BUILD_DIR}/vos_vscript_tests"
"${BUILD_DIR}/vos_sheet_tests"
"${BUILD_DIR}/vos_python_tests"
"${BUILD_DIR}/vos_cc_tests"
python3 "${SCRIPT_DIR}/tools/check_docs.py"
