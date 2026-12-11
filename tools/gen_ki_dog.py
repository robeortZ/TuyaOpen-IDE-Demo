#!/usr/bin/env python3
"""Render the ki-board home dog from SVG into LVGL RGB565A8 images.

The artwork is the same Shiba as docs/ui-prototype.html. Every animated part is
a separate layer so the firmware can rotate the tail, tilt the head and swap
the face without carrying a dozen full frames:

    tail        -- rotates around its base for the "wag" action
    body        -- body + paws + collar
    head_idle   -- head with open eyes and a closed mouth
    head_blink  -- eyes closed
    head_tongue -- tongue out
    head_bark   -- mouth open

Run from the app directory:  python3 tools/gen_ki_dog.py
Requires Chrome (headless screenshot) and Pillow.
"""

import os
import subprocess
import sys
import tempfile

from PIL import Image

CHROME = "/Applications/Google Chrome.app/Contents/MacOS/Google Chrome"
W, H = 166, 151          # on-screen dog box (CSS px in the prototype)
VIEW_W, VIEW_H = 220, 200
OUT_C = "src/ki_ui/ki_dog_assets.c"
OUT_H = "src/ki_ui/ki_dog_assets.h"

DEFS = """
<defs>
  <linearGradient id="furG" x1="0" y1="0" x2="0" y2="1">
    <stop offset="0" stop-color="#F8B96F"/><stop offset="1" stop-color="#DE8838"/>
  </linearGradient>
  <linearGradient id="creamG" x1="0" y1="0" x2="0" y2="1">
    <stop offset="0" stop-color="#FFF7E7"/><stop offset="1" stop-color="#FBE2C0"/>
  </linearGradient>
</defs>
"""

TAIL = """
<g id="tail">
  <path d="M74 158C48 156 36 132 50 116c10-12 28-6 28 10" fill="none"
        stroke="url(#furG)" stroke-width="17" stroke-linecap="round"/>
</g>
"""

BODY = """
<g id="body">
  <ellipse cx="110" cy="150" rx="50" ry="40" fill="url(#furG)"/>
  <ellipse cx="110" cy="160" rx="31" ry="26" fill="url(#creamG)"/>
  <rect x="78" y="172" width="24" height="16" rx="8" fill="url(#creamG)"/>
  <rect x="118" y="172" width="24" height="16" rx="8" fill="url(#creamG)"/>
  <path d="M74 132q36 14 72 0v8q-36 14-72 0z" fill="#8A48FF"/>
  <circle cx="110" cy="150" r="5.4" fill="#FFD54A"/>
</g>
"""

HEAD_BASE = """
<g id="head">
  <path d="M72 66 64 20l36 24z" fill="url(#furG)"/>
  <path d="M148 66l8-46-36 24z" fill="url(#furG)"/>
  <path d="M78 58 72 34l22 14z" fill="#FFDCC0"/>
  <path d="M142 58l6-24-22 14z" fill="#FFDCC0"/>
  <ellipse cx="110" cy="86" rx="46" ry="42" fill="url(#furG)"/>
  <ellipse cx="110" cy="102" rx="25" ry="15" fill="url(#creamG)"/>
  <ellipse cx="83" cy="98" rx="11" ry="9" fill="url(#creamG)" opacity=".9"/>
  <ellipse cx="137" cy="98" rx="11" ry="9" fill="url(#creamG)" opacity=".9"/>
  <ellipse cx="93" cy="73" rx="6" ry="2.5" fill="#FFF3DF" opacity=".85"/>
  <ellipse cx="127" cy="73" rx="6" ry="2.5" fill="#FFF3DF" opacity=".85"/>
  <ellipse cx="78" cy="96" rx="6" ry="3.4" fill="#FF9BA8" opacity=".5"/>
  <ellipse cx="142" cy="96" rx="6" ry="3.4" fill="#FF9BA8" opacity=".5"/>
  {eyes}
  <path d="M103 94q7-4 14 0-1 7-7 8-6-1-7-8z" fill="#33241C"/>
  {mouth}
</g>
"""

EYES_OPEN = """
  <g class="eye"><circle cx="93" cy="83" r="5.4" fill="#2E2118"/><circle cx="95" cy="81" r="1.7" fill="#fff"/></g>
  <g class="eye"><circle cx="127" cy="83" r="5.4" fill="#2E2118"/><circle cx="129" cy="81" r="1.7" fill="#fff"/></g>
"""

EYES_CLOSED = """
  <path d="M88 83q5 4 10 0" stroke="#2E2118" stroke-width="2" fill="none" stroke-linecap="round"/>
  <path d="M122 83q5 4 10 0" stroke="#2E2118" stroke-width="2" fill="none" stroke-linecap="round"/>
"""

MOUTH_CLOSED = """
  <g stroke="#33241C" stroke-width="1.6" stroke-linecap="round" fill="none">
    <path d="M110 102v4"/><path d="M110 106q-6 6-11 1"/><path d="M110 106q6 6 11 1"/>
  </g>
"""

MOUTH_TONGUE = """
  <g stroke="#33241C" stroke-width="1.6" stroke-linecap="round" fill="none">
    <path d="M110 106q-6 6-11 1"/><path d="M110 106q6 6 11 1"/>
  </g>
  <g>
    <path d="M105 108q5-2 10 0 1 10-5 12-6-2-5-12z" fill="#FF8FA3"/>
    <path d="M110 109v9" stroke="#E86C85" stroke-width="1"/>
  </g>
"""

MOUTH_OPEN = """
  <g>
    <path d="M100 104q10-4 20 0-1 12-10 14-9-2-10-14z" fill="#43201F"/>
    <path d="M105 112q5-4 10 0-1 5-5 6-4-1-5-6z" fill="#FF8FA3"/>
  </g>
"""


def head(eyes, mouth):
    return HEAD_BASE.format(eyes=eyes, mouth=mouth)


LAYERS = {
    # name: (svg fragment, pivot in viewBox coordinates or None)
    "tail": (TAIL, (50, 116)),
    "body": (BODY, None),
    "head_idle": (head(EYES_OPEN, MOUTH_CLOSED), (110, 122)),
    "head_blink": (head(EYES_CLOSED, MOUTH_CLOSED), (110, 122)),
    "head_tongue": (head(EYES_OPEN, MOUTH_TONGUE), (110, 122)),
    "head_bark": (head(EYES_OPEN, MOUTH_OPEN), (110, 122)),
}

PAGE = """<!doctype html><html><head><meta charset="utf-8">
<style>html,body{{margin:0;padding:0;background:transparent;}}
svg{{display:block;}}</style></head><body>
<svg width="{w}" height="{h}" viewBox="0 0 {vw} {vh}">{defs}{frag}</svg>
</body></html>
"""


def render(name, frag, tmp):
    html = os.path.join(tmp, name + ".html")
    png = os.path.join(tmp, name + ".png")
    with open(html, "w", encoding="utf-8") as f:
        f.write(PAGE.format(w=W, h=H, vw=VIEW_W, vh=VIEW_H, defs=DEFS, frag=frag))
    subprocess.run(
        [
            CHROME,
            "--headless=new",
            "--disable-gpu",
            "--hide-scrollbars",
            "--force-device-scale-factor=1",
            "--window-size=%d,%d" % (W, H),
            "--default-background-color=00000000",
            "--virtual-time-budget=1200",
            "--screenshot=" + png,
            "file://" + html,
        ],
        check=True,
        stdout=subprocess.DEVNULL,
        stderr=subprocess.DEVNULL,
    )
    return Image.open(png).convert("RGBA")


def rgb565a8(img):
    """Crop to the alpha bbox and return (w, h, ox, oy, bytes)."""
    bbox = img.getchannel("A").getbbox()
    if bbox is None:
        raise SystemExit("empty layer")
    ox, oy, x1, y1 = bbox
    img = img.crop((ox, oy, x1, y1))
    w, h = img.size
    px = img.load()
    rgb = bytearray()
    alpha = bytearray()
    for y in range(h):
        for x in range(w):
            r, g, b, a = px[x, y]
            v = ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3)
            rgb.append(v & 0xFF)
            rgb.append((v >> 8) & 0xFF)
            alpha.append(a)
    return w, h, ox, oy, bytes(rgb + alpha)


def emit(layers):
    lines = [
        "/* GENERATED by tools/gen_ki_dog.py -- do not edit by hand. */",
        '#include "ki_dog_assets.h"',
        "",
    ]
    meta = []
    for name, (w, h, ox, oy, data) in layers.items():
        lines.append("static const uint8_t %s_map[] = {" % name)
        for i in range(0, len(data), 20):
            lines.append("    " + ",".join(str(b) for b in data[i : i + 20]) + ",")
        lines.append("};")
        lines.append("")
        lines.append(
            "const lv_image_dsc_t ki_dog_%s = {\n"
            "    .header.magic = LV_IMAGE_HEADER_MAGIC,\n"
            "    .header.cf = LV_COLOR_FORMAT_RGB565A8,\n"
            "    .header.flags = 0,\n"
            "    .header.w = %d,\n"
            "    .header.h = %d,\n"
            "    .data_size = sizeof(%s_map),\n"
            "    .data = %s_map,\n"
            "};" % (name, w, h, name, name)
        )
        lines.append("")
        meta.append((name, w, h, ox, oy))

    with open(OUT_C, "w", encoding="utf-8") as f:
        f.write("\n".join(lines) + "\n")

    hdr = [
        "/* GENERATED by tools/gen_ki_dog.py -- do not edit by hand. */",
        "#ifndef __KI_DOG_ASSETS_H__",
        "#define __KI_DOG_ASSETS_H__",
        "",
        '#include "lvgl.h"',
        "",
        "#ifdef __cplusplus",
        'extern "C" {',
        "#endif",
        "",
        "/* Dog box is %dx%d px; each layer sits at (ox, oy) inside it. */" % (W, H),
    ]
    for name, w, h, ox, oy in meta:
        hdr.append("extern const lv_image_dsc_t ki_dog_%s;" % name)
    hdr.append("")
    hdr.append("typedef struct {")
    hdr.append("    const lv_image_dsc_t *img;")
    hdr.append("    int16_t ox, oy;   /* top-left inside the dog box */")
    hdr.append("    int16_t pivot_x;  /* rotation pivot, relative to the layer */")
    hdr.append("    int16_t pivot_y;")
    hdr.append("} ki_dog_layer_t;")
    hdr.append("")
    for name, w, h, ox, oy in meta:
        _, piv = LAYERS[name]
        if piv:
            px = int(round(piv[0] * W / VIEW_W)) - ox
            py = int(round(piv[1] * H / VIEW_H)) - oy
        else:
            px = py = 0
        hdr.append(
            "extern const ki_dog_layer_t ki_dog_layer_%s;" % name
        )
        hdr.append(
            "/* %s: %dx%d at (%d,%d), pivot (%d,%d) */" % (name, w, h, ox, oy, px, py)
        )
    hdr += [
        "",
        "#ifdef __cplusplus",
        "}",
        "#endif",
        "",
        "#endif /* __KI_DOG_ASSETS_H__ */",
        "",
    ]
    with open(OUT_H, "w", encoding="utf-8") as f:
        f.write("\n".join(hdr))

    # The layer descriptors need pivots computed at compile time; append them
    # to the C file now that the pivot table is known.
    with open(OUT_C, "a", encoding="utf-8") as f:
        for name, w, h, ox, oy in meta:
            _, piv = LAYERS[name]
            if piv:
                px = int(round(piv[0] * W / VIEW_W)) - ox
                py = int(round(piv[1] * H / VIEW_H)) - oy
            else:
                px = py = 0
            f.write(
                "const ki_dog_layer_t ki_dog_layer_%s = { &ki_dog_%s, %d, %d, %d, %d };\n"
                % (name, name, ox, oy, px, py)
            )


def main():
    if not os.path.exists(CHROME):
        raise SystemExit("Chrome not found: " + CHROME)
    out = {}
    with tempfile.TemporaryDirectory() as tmp:
        for name, (frag, _piv) in LAYERS.items():
            img = render(name, frag, tmp)
            w, h, ox, oy, data = rgb565a8(img)
            print("%-12s %3dx%-3d at (%3d,%3d) %6d bytes" % (name, w, h, ox, oy, len(data)))
            out[name] = (w, h, ox, oy, data)
    emit(out)


if __name__ == "__main__":
    main()
