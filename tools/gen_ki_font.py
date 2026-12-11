#!/usr/bin/env python3
"""Generate the two LVGL fonts used by the ki-board UI.

ki_font_10 (small): fixed UI chrome. The glyph set is scraped from the UI
sources (every non-ASCII character used in a string literal) plus printable
ASCII and the arrow/quote symbols used in hints; 4 bpp, so it stays tiny.

ki_font_12 (body): also renders text that does not come from our own strings -
ASR results, streamed AI replies and future BFF task names - so it carries all
of GB2312 level 1 (3755 hanzi) plus ASCII at 4 bpp (about 360 KB of flash).

    python3 tools/gen_ki_font.py
"""

import glob
import os
import subprocess
import sys

FONT = "/Users/wuchang/TuyaOpenIDE/TuyaOpenSDK/src/liblvgl/v9/lvgl/tests/src/test_files/fonts/noto/NotoSansSC-Regular.ttf"
OUT_DIR = "src/ki_ui/fonts"
SOURCES = ["src/ki_ui/*.c", "src/ki_board/*.c"]

EXTRA = "↑↓←→·…›–—「」"

def charset():
    chars = set(chr(c) for c in range(0x20, 0x7F))
    chars.update(EXTRA)
    for pattern in SOURCES:
        for path in glob.glob(pattern):
            with open(path, encoding="utf-8") as f:
                for ch in f.read():
                    if ord(ch) > 0x7E:
                        chars.add(ch)
    # Drop control-ish whitespace, keep the space itself.
    chars = {c for c in chars if ord(c) >= 0x20}
    return "".join(sorted(chars))

def gb2312_level1():
    """ASCII + GB2312 punctuation/full-width block + the 3755 level-1 hanzi.

    Rows 0xA1 (CJK punctuation) and 0xA3 (full-width ASCII) are needed by the
    chat and task text; the hanzi live in rows 0xB0..0xD7.
    """
    chars = set(chr(c) for c in range(0x20, 0x7F))
    chars.update(EXTRA)
    for hi in list(range(0xA1, 0xA2)) + [0xA3] + list(range(0xB0, 0xD8)):
        for lo in range(0xA1, 0xFF):
            try:
                chars.add(bytes([hi, lo]).decode("gb2312"))
            except UnicodeDecodeError:
                continue
    return "".join(sorted(chars))

def build(size, out, syms, bpp=4):
    print("%s: %d glyphs, %d bpp" % (out, len(syms), bpp))
    subprocess.run(
        [
            "npx",
            "--yes",
            "lv_font_conv",
            "--font",
            FONT,
            "--size",
            str(size),
            "--bpp",
            str(bpp),
            "--format",
            "lvgl",
            "--lv-include",
            "lvgl.h",
            "--no-compress",
            "-o",
            out,
            "--symbols",
            syms,
        ],
        check=True,
        stdout=subprocess.DEVNULL,
    )

def main():
    os.makedirs(OUT_DIR, exist_ok=True)
    build(10, os.path.join(OUT_DIR, "ki_font_10.c"), charset(), bpp=4)
    build(12, os.path.join(OUT_DIR, "ki_font_12.c"), gb2312_level1(), bpp=4)

if __name__ == "__main__":
    main()
