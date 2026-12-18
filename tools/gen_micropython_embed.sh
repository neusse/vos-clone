#!/usr/bin/env bash
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "$0")/.." && pwd)"
MPY_SRC="${1:-/tmp/micropython-src}"

if [ ! -d "$MPY_SRC/ports/embed" ]; then
    echo "Cloning MicroPython v1.24.1 into $MPY_SRC ..."
    git clone --depth 1 --branch v1.24.1 https://github.com/micropython/micropython.git "$MPY_SRC"
fi

WORK_DIR="/tmp/mp-vos-gen"
rm -rf "$WORK_DIR"
mkdir -p "$WORK_DIR"
cp "$REPO_ROOT/src/python/mpconfigport.h" "$WORK_DIR/mpconfigport.h"

cat > "$WORK_DIR/micropython_embed.mk" <<EOF
MICROPYTHON_TOP = $MPY_SRC
PACKAGE_DIR = $REPO_ROOT/third_party/micropython_embed
SRC_QSTR += \$(MICROPYTHON_TOP)/extmod/modjson.c \$(MICROPYTHON_TOP)/extmod/modrandom.c $REPO_ROOT/src/python/modvos.c
CFLAGS += -I$REPO_ROOT/src -DVOS_TESTS=1
include \$(MICROPYTHON_TOP)/ports/embed/embed.mk
EOF

cd "$WORK_DIR"
make -f micropython_embed.mk

cp "$MPY_SRC/extmod/modjson.c" "$MPY_SRC/extmod/modrandom.c" "$REPO_ROOT/third_party/micropython_embed/extmod/"
cp "$REPO_ROOT/src/python/mpconfigport.h" "$REPO_ROOT/third_party/micropython_embed/mpconfigport.h"

echo "Generated headers:"
ls -la "$REPO_ROOT/third_party/micropython_embed/genhdr/"
echo "Registered modules:"
cat "$REPO_ROOT/third_party/micropython_embed/genhdr/moduledefs.h"
