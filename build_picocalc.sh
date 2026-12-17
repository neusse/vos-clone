#!/usr/bin/env bash
set -euo pipefail

export PATH="$HOME/.local/bin:/opt/arm-toolchain/bin:/opt/arm-toolchain:$PATH"
export PICO_SDK_PATH="${PICO_SDK_PATH:-/home/neusse/cp_pi/sdk}"

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BUILD_DIR="${SCRIPT_DIR}/build-picocalc"

cmake -S "${SCRIPT_DIR}" -B "${BUILD_DIR}" \
    -DVOS_TARGET_SIM=OFF \
    -DPICO_BOARD=pimoroni_pico_plus2_w_rp2350 \
    -DPICO_SDK_PATH="${PICO_SDK_PATH}"

cmake --build "${BUILD_DIR}" -j"$(nproc)"

echo "Built RP2350 firmware: ${BUILD_DIR}/vos_picocalc.uf2"
