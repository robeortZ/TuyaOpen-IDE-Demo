#!/bin/sh
# Build the headless LVGL harness for the ki-board UI (host, no SDL).
#
#   ./sim/build.sh && ./sim/dist/ki_ui_sim /tmp/ki-shots
#
set -eu

APP_DIR=$(cd "$(dirname "$0")/.." && pwd)
ROOT=$(cd "$APP_DIR/../.." && pwd)
LVGL_DIR="$ROOT/src/liblvgl/v9/lvgl"
OUT="$APP_DIR/sim/.build"
BIN="$APP_DIR/sim/dist/ki_ui_sim"

CC=${CC:-clang}
export CC
export CFLAGS="-std=gnu11 -O1 -g -Wno-unused-parameter -Wno-sign-compare"
export DEFS='-DLVGL_PC_SIMULATOR -DLV_CONF_INCLUDE_SIMPLE -DLV_LVGL_H_INCLUDE_SIMPLE -DPROJECT_VERSION="1.0.3"'
export DEFS="$DEFS -DKI_QIANWEN_DEMO=${KI_QIANWEN_DEMO:-1}"
export INCS="-I$APP_DIR/sim -I$LVGL_DIR -I$APP_DIR/include -I$APP_DIR/src/ki_ui \
-I$APP_DIR/src/ki_board -I$APP_DIR/sim/inc"

mkdir -p "$OUT" "$APP_DIR/sim/dist"

{
    find "$LVGL_DIR/src" -name '*.c'
    echo "$APP_DIR/src/ki_ui/ki_chat.c"
    echo "$APP_DIR/src/ki_ui/ki_dock.c"
    echo "$APP_DIR/src/ki_ui/ki_home.c"
    echo "$APP_DIR/src/ki_ui/ki_snake.c"
    echo "$APP_DIR/src/ki_ui/ki_taskview.c"
    echo "$APP_DIR/src/ki_ui/ki_md.c"
    echo "$APP_DIR/src/ki_ui/ki_ui.c"
    echo "$APP_DIR/src/ki_ui/ki_theme.c"
    echo "$APP_DIR/src/ki_ui/ki_pool.c"
    echo "$APP_DIR/src/ki_ui/ki_pool_sim.c"
    echo "$APP_DIR/src/ki_ui/ki_dog_assets.c"
    echo "$APP_DIR/src/display2/ui_wechat/fonts/ui_font_puhui_18_2.c"
    echo "$APP_DIR/src/ki_board/ki_tasks.c"
    echo "$APP_DIR/src/ki_board/ki_qianwen.c"
    echo "$APP_DIR/sim/sim_main.c"
    echo "$APP_DIR/sim/sim_stubs.c"
} | while read -r f; do
    rel=$(echo "$f" | sed "s|$ROOT/||; s|/|_|g")
    printf '%s\t%s\n' "$OUT/${rel%.c}.o" "$f"
done > "$OUT/objs.tsv"

rm -f "$OUT"/*.o
n=$(sysctl -n hw.ncpu 2>/dev/null || echo 4)
tr '\t' '\n' < "$OUT/objs.tsv" | paste - - | \
    xargs -P"$n" -n2 sh -c '$CC $CFLAGS $DEFS $INCS -c "$1" -o "$0"' \
    > "$OUT/compile.log" 2>&1 || true

if grep -q 'error:' "$OUT/compile.log"; then
    grep 'error:' "$OUT/compile.log" | head -40
    echo "build failed" >&2
    exit 1
fi

$CC -o "$BIN" $(cut -f1 "$OUT/objs.tsv") -lm
echo "built $BIN"
