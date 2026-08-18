#!/usr/bin/env python3
"""Generate the subset CJK LVGL font used by the multi-tool UI."""

from __future__ import annotations

import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

CHARS = (
    "工具箱电压通断舵机已联网配网中云端断开未连续次复位可清"
    "回路导开路探针量程角度循环扫周期手动演示数据模拟蜂鸣档"
    "返回首页直流信号占用释放准备一二三四五六日周年月"
    "点按圆可激励采样双向检测万用表多功能桌面状态触摸"
    "测试开关英·°←→↔"
)

CANDIDATE_FONTS = [
    "/System/Library/Fonts/STHeiti Medium.ttc",
    "/System/Library/Fonts/STHeiti Light.ttc",
    "/Library/Fonts/Arial Unicode.ttf",
]


def find_font() -> Path:
    for path in CANDIDATE_FONTS:
        if os.path.isfile(path):
            return Path(path)
    raise SystemExit("No CJK source font found. Edit CANDIDATE_FONTS in this script.")


def extract_sc_face(src: Path, dest: Path) -> Path:
    if src.suffix.lower() != ".ttc":
        shutil.copyfile(src, dest)
        return dest
    from fontTools.ttLib import TTCollection

    ttc = TTCollection(str(src))
    idx = 1 if len(ttc.fonts) > 1 else 0
    ttc.fonts[idx].save(str(dest))
    return dest


def main() -> None:
    root = Path(__file__).resolve().parents[1]
    out = root / "src" / "app_ui_font_18.c"
    src_font = find_font()
    with tempfile.TemporaryDirectory() as tmp:
        ttf = extract_sc_face(src_font, Path(tmp) / "cjk.ttf")
        cmd = [
            "npx",
            "--yes",
            "lv_font_conv",
            "--font",
            str(ttf),
            "--size",
            "18",
            "--bpp",
            "2",
            "--no-compress",
            "--no-kerning",
            "--format",
            "lvgl",
            "--lv-include",
            "lvgl.h",
            "--lv-font-name",
            "app_ui_font_18",
            "--lv-fallback",
            "lv_font_montserrat_16",
            "--symbols",
            CHARS,
            "-o",
            str(out),
        ]
        print(" ".join(cmd))
        subprocess.check_call(cmd)
    text = out.read_text(encoding="utf-8")
    text = text.replace(
        ".line_height = 18,          /*The maximum line height required by the font*/",
        ".line_height = 22,          /*The maximum line height required by the font*/",
    )
    out.write_text(text, encoding="utf-8")
    print(f"wrote {out}")


if __name__ == "__main__":
    sys.exit(main())
