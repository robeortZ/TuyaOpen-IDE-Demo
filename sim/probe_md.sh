#!/bin/sh
# Build the Markdown renderer probe on top of the objects sim/build.sh produced.
#   ./sim/build.sh && ./sim/probe_md.sh && ./sim/dist/ki_md_probe /tmp/ki-md
set -eu

APP_DIR=$(cd "$(dirname "$0")/.." && pwd)
ROOT=$(cd "$APP_DIR/../.." && pwd)
LVGL_DIR="$ROOT/src/liblvgl/v9/lvgl"
OUT="$APP_DIR/sim/.build"
BIN="$APP_DIR/sim/dist/ki_md_probe"

CC=${CC:-clang}
CFLAGS="-std=gnu11 -O1 -g -Wno-unused-parameter -Wno-sign-compare"
DEFS='-DLVGL_PC_SIMULATOR -DLV_CONF_INCLUDE_SIMPLE -DLV_LVGL_H_INCLUDE_SIMPLE -DPROJECT_VERSION="1.0.3" -DKI_QIANWEN_DEMO=1'
INCS="-I$APP_DIR/sim -I$LVGL_DIR -I$APP_DIR/include -I$APP_DIR/src/ki_ui \
-I$APP_DIR/src/ki_board -I$APP_DIR/sim/inc"

# sim_main.o owns main(); ki_ui*.o pull the whole UI in, keep them out so the
# probe stays a single screen plus the renderer.
OBJS=$(ls "$OUT"/*.o | grep -v 'sim_main\.o$' | grep -v 'ki_ui_ki_ui\.o$' | grep -v 'ki_ui_ki_home\.o$' \
       | grep -v 'ki_ui_ki_dock\.o$' | grep -v 'ki_ui_ki_chat\.o$' | grep -v 'ki_ui_ki_taskview\.o$' \
       | grep -v 'ki_ui_ki_pool\.o$' | grep -v 'ki_ui_ki_pool_sim\.o$' | grep -v 'ki_ui_ki_snake\.o$' \
       | grep -v 'ki_ui_ki_dog_assets\.o$' | grep -v 'ki_ui_ki_2048\.o$' | grep -v 'ki_ui_ki_calendar\.o$' \
       | grep -v 'ki_ui_ki_weather\.o$' | grep -v 'ki_ui_ki_mcp_tools\.o$' | grep -v 'sim_stubs\.o$')

$CC $CFLAGS $DEFS $INCS -o "$BIN" "$APP_DIR/sim/md_probe.c" $OBJS -lm
echo "built $BIN"
