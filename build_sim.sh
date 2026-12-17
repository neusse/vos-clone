#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BUILD_DIR="${SCRIPT_DIR}/build-sim"

cmake -S "${SCRIPT_DIR}" -B "${BUILD_DIR}" -DVOS_TARGET_SIM=ON
cmake --build "${BUILD_DIR}" -j"$(nproc)"

echo "Built simulator: ${BUILD_DIR}/vos_sim"
