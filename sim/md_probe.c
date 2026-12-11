/**
 * @file md_probe.c
 * @brief Host harness for ki_md.c: renders a Markdown answer off-screen.
 *
 * Build (see sim/probe_md.sh):
 *   ./sim/build.sh && ./sim/probe_md.sh && ./sim/dist/ki_md_probe /tmp/ki-md
 *
 * Nothing here is compiled into the firmware; it exists so the block styles
 * (heading / bullets / table / quote / code / rule) can be checked on the real
 * 320x240 panel without flashing a board.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "lvgl.h"
#include "ki_md.h"
#include "ki_theme.h"

#define W 320
#define H 240

static uint32_t s_ms;
static uint16_t s_fb[W * H];

static uint32_t tick_cb(void)
{
    return s_ms;
}

static void save_bmp(const char *dir, const char *tag)
{
    char path[256];
    snprintf(path, sizeof(path), "%s/%s.bmp", dir, tag);

    FILE *f = fopen(path, "wb");
    if (!f) {
        return;
    }
    int            row  = (W * 3 + 3) & ~3;
    uint8_t       *line = calloc(1, (size_t)row);
    const uint8_t *fb   = (const uint8_t *)s_fb;
    unsigned char  hdr[54] = {0};

    hdr[0] = 'B';
    hdr[1] = 'M';
    uint32_t size = 54 + (uint32_t)row * H;
    memcpy(hdr + 2, &size, 4);
    uint32_t off = 54;
    memcpy(hdr + 10, &off, 4);
    uint32_t ih = 40;
    memcpy(hdr + 14, &ih, 4);
    int32_t w = W, h = H;
    memcpy(hdr + 18, &w, 4);
    memcpy(hdr + 22, &h, 4);
    uint16_t planes = 1, bpp = 24;
    memcpy(hdr + 26, &planes, 2);
    memcpy(hdr + 28, &bpp, 2);
    fwrite(hdr, 1, 54, f);

    for (int y = H - 1; y >= 0; y--) {
        for (int x = 0; x < W; x++) {
            uint16_t v = ((const uint16_t *)fb)[y * W + x];
            uint8_t  r = (uint8_t)(((v >> 11) & 0x1F) * 255 / 31);
            uint8_t  g = (uint8_t)(((v >> 5) & 0x3F) * 255 / 63);
            uint8_t  b = (uint8_t)((v & 0x1F) * 255 / 31);
            line[x * 3 + 0] = b;
            line[x * 3 + 1] = g;
            line[x * 3 + 2] = r;
        }
        fwrite(line, 1, (size_t)row, f);
    }
    free(line);
    fclose(f);
    printf("[md_probe] %s\n", path);
}

static void flush_cb(lv_display_t *disp, const lv_area_t *area, uint8_t *px)
{
    int32_t w = lv_area_get_width(area);
    for (int32_t y = area->y1; y <= area->y2; y++) {
        memcpy(&s_fb[(size_t)y * W + area->x1], px + (size_t)(y - area->y1) * w * 2,
               (size_t)w * 2);
    }
    lv_display_flush_ready(disp);
}

static void settle(int frames)
{
    for (int i = 0; i < frames; i++) {
        s_ms += 16;
        lv_timer_handler();
    }
}

static const char *SAMPLE =
    "# 本周风险清单\n"
    "\n"
    "共 6 个项目，**2 个有延期风险**，1 个已上线。\n"
    "\n"
    "## 需要立刻处理\n"
    "\n"
    "- 华北渠道库存积压，预计影响 8% 回款\n"
    "  - 与经销商核对 3 个 SKU 的在途单\n"
    "- C 项目测试资源不足，缺口 2 人\n"
    "\n"
    "## 数据一览\n"
    "\n"
    "| 区域 | 销售额 | 同比 |\n"
    "|---|---|---|\n"
    "| 华东 | 1.28 亿 | +18% |\n"
    "| 华北 | 8,120 万 | -3% |\n"
    "\n"
    "> 华北下滑主要来自渠道库存，不是需求问题。\n"
    "\n"
    "```\n"
    "risk_score = 0.6 * delay + 0.4 * budget\n"
    "```\n"
    "\n"
    "---\n"
    "\n"
    "下一步：\n"
    "1. 复核华北经销商库存\n"
    "2. 把华东的促销节奏复制到华南\n";

int main(int argc, char **argv)
{
    const char *dir = argc > 1 ? argv[1] : "/tmp/ki-md";
    setvbuf(stdout, NULL, _IONBF, 0);

    printf("[md_probe] lv_init\n");
    lv_init();
    lv_tick_set_cb(tick_cb);

    lv_display_t *disp = lv_display_create(W, H);
    lv_display_set_color_format(disp, LV_COLOR_FORMAT_RGB565);
    static uint16_t buf1[W * 60];
    static uint16_t buf2[W * 60];
    lv_display_set_buffers(disp, buf1, buf2, sizeof(buf1), LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(disp, flush_cb);

    printf("[md_probe] theme\n");
    ki_theme_init();
    printf("[md_probe] theme ok\n");

    for (int mode = 0; mode < 2; mode++) {
        if (mode == 1) {
            ki_theme_set_mode(KI_THEME_DARK);
        }

        lv_obj_t *scr = lv_obj_create(NULL);
        lv_obj_remove_style_all(scr);
        lv_obj_set_size(scr, W, H);
        lv_obj_set_style_bg_color(scr, ki_col(KI_C_BG), 0);
        lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
        lv_obj_clear_flag(scr, LV_OBJ_FLAG_SCROLLABLE);

        lv_obj_t *card = lv_obj_create(scr);
        lv_obj_remove_style_all(card);
        lv_obj_set_pos(card, 8, 10);
        lv_obj_set_size(card, 246, 220);
        lv_obj_set_style_bg_color(card, ki_col(KI_C_CARD), 0);
        lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
        lv_obj_set_style_radius(card, 8, 0);
        lv_obj_set_style_pad_all(card, 6, 0);
        lv_obj_set_style_pad_hor(card, 8, 0);
        lv_obj_set_style_pad_row(card, 1, 0);
        lv_obj_set_scroll_dir(card, LV_DIR_VER);
        lv_obj_set_scrollbar_mode(card, LV_SCROLLBAR_MODE_OFF);
        lv_obj_set_flex_flow(card, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_flex_align(card, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);

        printf("[md_probe] render\n");
        ki_md_render(card, SAMPLE, KI_FONT_BODY, KI_C_TEXT);
        printf("[md_probe] load\n");
        lv_screen_load(scr);
        settle(6);
        printf("[md_probe] settled\n");

        if (mode == 0) {
            save_bmp(dir, "m1-top");
        } else {
            save_bmp(dir, "m6-dark-top");
        }

        lv_obj_scroll_to_y(card, 150, LV_ANIM_OFF);
        settle(6);
        save_bmp(dir, mode == 0 ? "m2-mid" : "m4-dark-mid");

        lv_obj_scroll_to_y(card, 400, LV_ANIM_OFF);
        settle(6);
        save_bmp(dir, mode == 0 ? "m3-bottom" : "m5-dark-bottom");

        /* Leave the screen alive: LVGL deletes the active screen on load of
         * the next one in some builds, and a probe does not need the memory. */
        settle(1);
    }

    printf("[md_probe] done\n");
    return 0;
}
