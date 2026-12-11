#!/bin/sh
# Build the pool probe on top of the objects sim/build.sh already produced.
#   ./sim/build.sh && ./sim/probe_pool.sh && ./sim/dist/ki_pool_probe /tmp/ki-pool
set -eu

APP_DIR=$(cd "$(dirname "$0")/.." && pwd)
ROOT=$(cd "$APP_DIR/../.." && pwd)
LVGL_DIR="$ROOT/src/liblvgl/v9/lvgl"
OUT="$APP_DIR/sim/.build"
BIN="$APP_DIR/sim/dist/ki_pool_probe"

CC=${CC:-clang}
CFLAGS="-std=gnu11 -O1 -g -Wno-unused-parameter -Wno-sign-compare"
DEFS='-DLVGL_PC_SIMULATOR -DLV_CONF_INCLUDE_SIMPLE -DLV_LVGL_H_INCLUDE_SIMPLE -DPROJECT_VERSION="1.0.3"'
INCS="-I$APP_DIR/sim -I$LVGL_DIR -I$APP_DIR/include -I$APP_DIR/src/ki_ui \
-I$APP_DIR/src/ki_board -I$APP_DIR/sim/inc"

# pool_probe.c pulls in ki_pool.c, so drop the separately built copy and the
# normal harness main to avoid duplicate symbols.
OBJS=$(ls "$OUT"/*.o | grep -v 'sim_main.o' | grep -v 'ki_ui_ki_pool\.o$')

$CC $CFLAGS $DEFS $INCS -o "$BIN" "$APP_DIR/sim/pool_probe.c" $OBJS -lm
echo "built $BIN"
