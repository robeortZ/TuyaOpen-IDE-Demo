/**
 * @file sim_main.c
 * @brief Headless LVGL harness: renders the ki-board UI into a 320x240 RGB565
 *        framebuffer, drives a scripted input sequence and dumps BMP stills.
 *
 * Build + run (see sim/build.sh):
 *   ./build.sh && ./dist/ki_ui_sim /tmp/ki-shots
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>

#include "lvgl.h"
#include "ki_board.h"
#include "ki_ui.h"
#include "ki_theme.h"
#include "ki_theme.h"

#define W 320
#define H 240

static uint16_t s_fb[W * H];
static uint32_t s_ms;
static const char *s_out;

void sim_push_event(uint8_t type, uint8_t id, int8_t delta);
void sim_set_battery(uint8_t pct, bool charging);
void sim_set_network(bool up);

static uint32_t tick_cb(void)
{
    return s_ms;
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

static void save_bmp(const char *tag)
{
    char path[512];
    snprintf(path, sizeof(path), "%s/%s.bmp", s_out, tag);

    FILE *f = fopen(path, "wb");
    if (!f) {
        perror(path);
        return;
    }

    int row = (W * 3 + 3) & ~3;
    uint32_t img_size = (uint32_t)row * H;
    uint8_t hdr[54] = {0};
    hdr[0] = 'B';
    hdr[1] = 'M';
    uint32_t file_size = 54 + img_size;
    memcpy(&hdr[2], &file_size, 4);
    uint32_t off = 54;
    memcpy(&hdr[10], &off, 4);
    uint32_t hdr_size = 40;
    memcpy(&hdr[14], &hdr_size, 4);
    int32_t w = W, h = H;
    memcpy(&hdr[18], &w, 4);
    memcpy(&hdr[22], &h, 4);
    uint16_t planes = 1, bpp = 24;
    memcpy(&hdr[26], &planes, 2);
    memcpy(&hdr[28], &bpp, 2);
    memcpy(&hdr[34], &img_size, 4);
    fwrite(hdr, 1, 54, f);

    uint8_t *line = calloc(1, (size_t)row);
    for (int y = H - 1; y >= 0; y--) {
        for (int x = 0; x < W; x++) {
            uint16_t v = s_fb[y * W + x];
            uint8_t r = (uint8_t)(((v >> 11) & 0x1F) * 255 / 31);
            uint8_t g = (uint8_t)(((v >> 5) & 0x3F) * 255 / 63);
            uint8_t b = (uint8_t)((v & 0x1F) * 255 / 31);
            line[x * 3 + 0] = b;
            line[x * 3 + 1] = g;
            line[x * 3 + 2] = r;
        }
        fwrite(line, 1, (size_t)row, f);
    }
    free(line);
    fclose(f);
    printf("[sim] %s @%ums\n", path, s_ms);
}

/* ---- script ---- */

typedef struct {
    uint32_t ms;
    const char *tag;   /* capture after the events at this timestamp */
    uint8_t type;
    uint8_t id;
    int8_t delta;
} step_t;

/* argv[2] == "dark" renders the same flow on the dark palette (a theme switch
 * happens after the screens are built, exactly like ki_theme_request does). */
static const step_t s_script[] = {
    {600, "01-splash", 0, 0, 0},
    {1200, "02-home", 0, 0, 0},
    {1250, NULL, KI_EVT_ENCODER, KI_EVT_ID_ENC, 1},
    {1270, NULL, KI_EVT_ENCODER, KI_EVT_ID_ENC, 1},
    {1320, "03-home-selected", 0, 0, 0},
    {1360, NULL, KI_EVT_KEY_DOWN, KI_EVT_ID_ENC, 0},
    {1380, NULL, KI_EVT_KEY_UP, KI_EVT_ID_ENC, 0}, /* click: open detail */
    {1450, "04-task-detail", 0, 0, 0},
    {1470, NULL, KI_EVT_KEY_DOWN, 4, 0}, /* K5: start the question */
    {1490, NULL, KI_EVT_KEY_LONG, 4, 0}, /* hold threshold => listening */
    {1560, "05-task-listening", 0, 0, 0},
    {1590, NULL, KI_EVT_KEY_UP, 4, 0},
    {1610, NULL, 0xFE, 0, 0},            /* ASR text arrives (see handler) */
    {1720, "06-task-answer", 0, 0, 0},
    {1740, NULL, 0xFD, 0, 0},        /* second question */
    {1860, "06b-task-second", 0, 0, 0},
    {1868, NULL, KI_EVT_ENCODER, KI_EVT_ID_ENC, 1}, /* knob: older messages */
    {1872, NULL, KI_EVT_ENCODER, KI_EVT_ID_ENC, 1},
    {1876, NULL, KI_EVT_ENCODER, KI_EVT_ID_ENC, 1},
    {1885, "06c-task-scroll-up", 0, 0, 0},
    {1890, NULL, KI_EVT_ENCODER, KI_EVT_ID_ENC, -1},
    {1894, NULL, KI_EVT_ENCODER, KI_EVT_ID_ENC, -1},
    {1898, "06d-task-scroll-back", 0, 0, 0},
    {1935, NULL, KI_EVT_KEY_LONG, KI_EVT_ID_ENC, 0}, /* task detail -> dock */
    {1980, "07-dock", 0, 0, 0},
    {2020, NULL, KI_EVT_KEY_DOWN, KI_EVT_ID_ENC, 0},
    {2040, NULL, KI_EVT_KEY_UP, KI_EVT_ID_ENC, 0}, /* settings */
    {2100, "08-settings", 0, 0, 0},
    {2140, NULL, KI_EVT_KEY_DOWN, KI_EVT_ID_ENC, 0},
    {2160, NULL, KI_EVT_KEY_UP, KI_EVT_ID_ENC, 0}, /* edit volume */
    {2190, NULL, KI_EVT_ENCODER, KI_EVT_ID_ENC, 1},
    {2240, "09-settings-edit", 0, 0, 0},
    {2280, NULL, KI_EVT_KEY_DOWN, KI_EVT_ID_ENC, 0},
    {2300, NULL, KI_EVT_KEY_UP, KI_EVT_ID_ENC, 0}, /* stop volume edit */
    {2320, NULL, KI_EVT_ENCODER, KI_EVT_ID_ENC, 1},  /* brightness */
    {2360, NULL, KI_EVT_KEY_DOWN, KI_EVT_ID_ENC, 0},
    {2380, NULL, KI_EVT_KEY_UP, KI_EVT_ID_ENC, 0}, /* edit brightness */
    {2410, NULL, KI_EVT_ENCODER, KI_EVT_ID_ENC, -1}, /* 95% */
    {2460, "09b-settings-dim", 0, 0, 0},
    {2500, NULL, KI_EVT_KEY_DOWN, KI_EVT_ID_ENC, 0},
    {2520, NULL, KI_EVT_KEY_UP, KI_EVT_ID_ENC, 0}, /* stop brightness edit */
    {2560, NULL, KI_EVT_KEY_LONG, KI_EVT_ID_ENC, 0}, /* settings -> dock */
    {2620, NULL, KI_EVT_KEY_LONG, KI_EVT_ID_ENC, 0}, /* dock -> home */
    {2680, NULL, KI_EVT_KEY_LONG, KI_EVT_ID_ENC, 0}, /* home -> dock */
    {2720, NULL, KI_EVT_ENCODER, KI_EVT_ID_ENC, 1},  /* chat card */
    {2760, NULL, KI_EVT_KEY_DOWN, KI_EVT_ID_ENC, 0},
    {2780, NULL, KI_EVT_KEY_UP, KI_EVT_ID_ENC, 0}, /* open chat */
    {2860, "10-chat", 0, 0, 0},
    {2900, NULL, 0xFC, 0, 0}, /* feed one real ASR + streamed agent answer */
    {2960, "10b-chat-real", 0, 0, 0},
    {3000, NULL, KI_EVT_KEY_LONG, KI_EVT_ID_ENC, 0}, /* chat -> dock */
    {3060, NULL, KI_EVT_KEY_LONG, KI_EVT_ID_ENC, 0}, /* dock -> home */
    {3100, NULL, KI_EVT_KEY_DOWN, 2, 0},             /* K3 bark */
    {3160, "11-home-bark", 0, 0, 0},
    {3220, NULL, KI_EVT_KEY_LONG, KI_EVT_ID_ENC, 0}, /* home -> dock */
    {3280, NULL, KI_EVT_ENCODER, KI_EVT_ID_ENC, 1},  /* snake card */
    {3320, NULL, KI_EVT_KEY_DOWN, KI_EVT_ID_ENC, 0},
    {3340, NULL, KI_EVT_KEY_UP, KI_EVT_ID_ENC, 0}, /* open snake */
    {3440, "12-snake-start", 0, 0, 0},
    {3480, NULL, KI_EVT_KEY_DOWN, 1, 0}, /* K2 up */
    {3620, "13-snake-play", 0, 0, 0},
    {3680, NULL, KI_EVT_KEY_LONG, KI_EVT_ID_ENC, 0}, /* snake -> dock */
    {3740, NULL, KI_EVT_KEY_LONG, KI_EVT_ID_ENC, 0}, /* dock -> home */
    {3800, NULL, KI_EVT_KEY_DOWN, 0, 0},             /* K1 wag */
    {4060, "14-dog-wag", 0, 0, 0},
    {4100, NULL, KI_EVT_KEY_DOWN, 3, 0},             /* K4 circle */
    {4340, "15-dog-circle", 0, 0, 0},
    {4380, NULL, KI_EVT_KEY_DOWN, 5, 0},             /* K6 jump */
    {4620, "16-dog-jump", 0, 0, 0},
};

int main(int argc, char **argv)
{
    s_out = argc > 1 ? argv[1] : "/tmp/ki-shots";

    lv_init();
    lv_tick_set_cb(tick_cb);

    lv_display_t *disp = lv_display_create(W, H);
    lv_display_set_color_format(disp, LV_COLOR_FORMAT_RGB565);
    static uint16_t buf1[W * 60];
    static uint16_t buf2[W * 60];
    lv_display_set_buffers(disp, buf1, buf2, sizeof(buf1), LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(disp, flush_cb);

    sim_set_battery(76, true);
    sim_set_network(true);

    ki_ui_init();

    size_t step = 0;
    const size_t n = sizeof(s_script) / sizeof(s_script[0]);

    if (argc > 2 && strcmp(argv[2], "dark") == 0) {
        ki_theme_set_mode(KI_THEME_DARK);
        ki_ui_apply_theme();
    }

    for (s_ms = 0; s_ms <= 4750; s_ms += 10) {
        while (step < n && s_script[step].ms <= s_ms) {
            const step_t *st = &s_script[step];
            if (st->type && st->type != 0xFE && st->type != 0xFD) {
                sim_push_event(st->type, st->id, st->delta);
            }
            if (st->type == 0xFD) {
                const char *asr = "风险最高的两项是什么";
                ki_ui_office_post(asr, (uint16_t)strlen(asr));
                ki_ui_office_listen(false);
                for (int i = 0; i < 3; i++) {
                    s_ms += 20;
                    lv_timer_handler();
                }
            }
            if (st->type == 0xFE) {
                /* What app_chat_bot does when the Tuya ASR result arrives while
                 * the task screen owns the microphone. */
                const char *asr = "帮我看看这周有哪些风险";
                ki_ui_office_post(asr, (uint16_t)strlen(asr));
                ki_ui_office_listen(false);
                for (int i = 0; i < 3; i++) {
                    s_ms += 20;
                    lv_timer_handler();
                }
            }
            if (st->type == 0xFC) {
                /* Exactly what app_chat_bot posts: ASR user bubble, then the
                 * agent's streamed answer and its stream-end marker. */
                static const char *u  = "帮我看看今天的任务";
                static const char *a1 = "收到，已经整理好 5 个会话，";
                static const char *a2 = "其中一个刚刚完成，主页会亮绿点。";
                ki_ui_chat_post(KI_CHAT_USER, u, (uint16_t)strlen(u), true);
                ki_ui_chat_post(KI_CHAT_AI, a1, (uint16_t)strlen(a1), true);
                ki_ui_chat_post(KI_CHAT_AI, a2, (uint16_t)strlen(a2), false);
                ki_ui_chat_post(KI_CHAT_DONE, "", 0, false);
            }
            if (st->tag) {
                /* Let the event/render settle before the snapshot. */
                for (int i = 0; i < 6; i++) {
                    lv_timer_handler();
                }
                save_bmp(st->tag);
            }
            step++;
        }
        lv_timer_handler();
    }

    printf("[sim] done\n");
    return 0;
}
