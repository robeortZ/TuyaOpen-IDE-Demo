/**
 * @file pool_probe.c
 * @brief Host harness for the pool screen: aim math + overlay states.
 *
 * Build (see sim/probe_pool.sh):
 *   ./sim/build.sh && ./sim/probe_pool.sh && ./sim/dist/ki_pool_probe /tmp/ki-pool
 *
 * ki_pool.c is included into this translation unit on purpose: the aim
 * prediction has no public entry point, and the screens the probe wants to
 * photograph (end-of-match card, "are you sure" card) live behind module
 * statics. Nothing here is compiled into the firmware.
 */

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "lvgl.h"
#include "ki_board.h"
#include "ki_ui.h"
#include "ki_pool.c"

#define W 320
#define H 240

static uint16_t s_fb[W * H];
static uint32_t s_ms;
static const char *s_out = "/tmp/ki-pool";

static uint32_t probe_tick(void)
{
    return s_ms;
}

static void flush_cb(lv_display_t *disp, const lv_area_t *area, uint8_t *px)
{
    int32_t w = lv_area_get_width(area);
    for (int32_t y = area->y1; y <= area->y2; y++) {
        memcpy(&s_fb[(size_t)y * W + area->x1], px + (size_t)(y - area->y1) * w * 2, (size_t)w * 2);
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
            line[x * 3 + 0] = (uint8_t)(((v & 0x1F) * 255) / 31);
            line[x * 3 + 1] = (uint8_t)((((v >> 5) & 0x3F) * 255) / 63);
            line[x * 3 + 2] = (uint8_t)((((v >> 11) & 0x1F) * 255) / 31);
        }
        fwrite(line, 1, (size_t)row, f);
    }
    free(line);
    fclose(f);
    printf("[probe] %s\n", path);
}

static void settle(int n)
{
    for (int i = 0; i < n; i++) {
        s_ms += 10;
        lv_timer_handler();
    }
}

/* ---- 1. prediction vs physics ---------------------------------------- */

static void check_aim(void)
{
    static const float off[5] = {-10.0f, -6.0f, 0.0f, 6.0f, 10.0f};
    printf("[probe] aim prediction vs measured object-ball direction\n");
    for (int k = 0; k < 5; k++) {
        pool_state_t sh;
        memset(&sh, 0, sizeof(sh));
        sh.role = POOL_ROLE_SOLO;
        sh.phase = POOL_PH_AIM;
        sh.turn = 0;
        sh.b[0].x = 60.0f;
        sh.b[0].y = 110.0f;
        for (int i = 1; i < POOL_BALLS; i++) {
            sh.b[i].pocketed = 1;
        }
        sh.b[1].pocketed = 0;
        sh.b[1].x = 200.0f;
        sh.b[1].y = 110.0f + off[k];

        s_st = sh;
        s_st.angle = 0.0f;
        float ex, ey, ox, oy;
        int hit = aim_target(&ex, &ey, &ox, &oy);
        float pred = atan2f(oy, ox) * 57.29578f;
        /* what the old code did: line from the cue ball's start centre */
        float old = atan2f(sh.b[1].y - sh.b[0].y, sh.b[1].x - sh.b[0].x) * 57.29578f;

        sh.power = 100;
        pool_sim_shoot(&sh, 1);
        int steps = 0;
        while (sh.first_hit < 0 && steps < 4000) {
            pool_sim_step(&sh, 0.001f);
            steps++;
        }
        float meas = atan2f(sh.b[1].vy, sh.b[1].vx) * 57.29578f;
        printf("  offset %+5.1f  hit=%2d  predicted %7.2f  measured %7.2f  "
               "err %5.2f (old code %7.2f, err %5.2f)\n",
               off[k], hit, pred, meas, meas - pred, old, meas - old);
    }
}

/* ---- 2. screens ------------------------------------------------------- */

static void probe_menu(void)
{
    go_menu();
    settle(8);
    save_bmp("p1-menu");
}

static void probe_aim(void)
{
    memset(&s_st, 0, sizeof(s_st));
    s_st.role = POOL_ROLE_SOLO;
    s_st.phase = POOL_PH_AIM;
    s_st.turn = 0;
    s_st.group[0] = s_st.group[1] = -1;
    s_st.winner = -1;
    for (int i = 1; i < POOL_BALLS; i++) {
        s_st.b[i].pocketed = 1;
    }
    s_st.b[0].x = 70.0f;
    s_st.b[0].y = 150.0f;
    s_st.b[5].pocketed = 0;
    s_st.b[5].x = 180.0f;
    s_st.b[5].y = 90.0f;
    s_st.b[3].pocketed = 0;
    s_st.b[3].x = 255.0f;
    s_st.b[3].y = 145.0f;
    s_st.angle = atan2f(-60.0f, 110.0f) - 0.062f; /* a real cut, not head-on */
    s_st.power = 58;
    s_st.charging = 0;
    show_menu(0);
    settle(8);
    save_bmp("p2-aim");
}

static void probe_over(void)
{
    memset(&s_st, 0, sizeof(s_st));
    s_st.role = POOL_ROLE_SOLO;
    s_st.phase = POOL_PH_OVER;
    pool_sim_rack(&s_st);
    s_st.phase = POOL_PH_OVER;
    s_st.role = POOL_ROLE_SOLO;
    s_st.winner = 0;
    s_st.group[0] = 0;
    s_st.group[1] = 1;
    s_st.b[8].pocketed = 1;
    s_st.b[2].pocketed = 1;
    s_st.b[9].pocketed = 1;
    show_menu(0);
    settle(10);
    save_bmp("p3-over");
}

static void probe_guest(void)
{
    s_st.role = POOL_ROLE_CLIENT;
    s_st.seat = 1;
    s_st.winner = 0;
    settle(10);
    save_bmp("p4-over-guest");
}

static void probe_ok(void)
{
    s_st.role = POOL_ROLE_SOLO;
    s_st.seat = 0;
    s_st.phase = POOL_PH_AIM;
    s_st.charging = 1;
    s_st.power = 40;
    s_st.angle = 0.25f;
    settle(6);
    save_bmp("p5-aim-charging");
    open_ok(POOL_OK_MATCH);
    settle(6);
    save_bmp("p6-confirm-match");
    s_ok_sel = 1;
    render();
    settle(6);
    save_bmp("p7-confirm-match-exit");
    s_ok_kind = POOL_OK_NONE;
    go_menu();
    settle(6);
    open_ok(POOL_OK_APP);
    settle(6);
    save_bmp("p8-confirm-app");
}

/* ---- 3. key routing through the real input pump ----------------------- */

extern void sim_push_event(uint8_t type, uint8_t id, int8_t delta);

static int s_fail;

static void expect(const char *what, int ok)
{
    printf("  %-46s %s\n", what, ok ? "PASS" : "FAIL");
    if (!ok) {
        s_fail++;
    }
}

static void press(int id)
{
    sim_push_event(KI_EVT_KEY_DOWN, (uint8_t)id, 0);
    settle(3);
}

static void turn(int d)
{
    sim_push_event(KI_EVT_ENCODER, KI_EVT_ID_ENC, (int8_t)d);
    settle(3);
}

static void check_keys(void)
{
    printf("[probe] key routing\n");
    settle(140); /* let the splash hand the screen to Home first */
    ki_ui_show(KI_VIEW_POOL);
    settle(8);

    press(0);
    expect("menu K1 opens the quit-game dialog", s_ok_kind == POOL_OK_APP && s_ok_vis);
    press(0);
    expect("K1 again cancels it", s_ok_kind == POOL_OK_NONE && !s_ok_vis);
    save_bmp("p9-menu-restored");
    press(0);
    turn(1);
    press(5);
    expect("choosing 退出 leaves for the dock", ki_ui_current() == KI_VIEW_DOCK);

    ki_ui_show(KI_VIEW_POOL);
    settle(8);
    press(5);
    expect("menu K6 starts a solo match", s_st.phase == POOL_PH_AIM);
    press(0);
    expect("match K1 only opens the dialog", s_ok_kind == POOL_OK_MATCH && s_st.phase == POOL_PH_AIM);
    press(5);
    expect("default row keeps playing", s_ok_kind == POOL_OK_NONE && s_st.phase == POOL_PH_AIM);
    press(0);
    turn(1);
    press(5);
    expect("second row drops back to the menu", s_st.phase == POOL_PH_MENU);

    press(5);
    s_st.winner = 0;
    s_st.phase = POOL_PH_OVER;
    render();
    settle(3);
    expect("end of match shows the centre card", s_over_vis && s_st.phase == POOL_PH_OVER);
    press(5);
    expect("K6 on 再来一局 racks again", s_st.phase == POOL_PH_AIM && !s_over_vis);
    printf("[probe] %d failure(s)\n", s_fail);
}

int main(int argc, char **argv)
{
    if (argc > 1) {
        s_out = argv[1];
    }
    lv_init();
    lv_tick_set_cb(probe_tick);
    lv_display_t *disp = lv_display_create(W, H);
    lv_display_set_color_format(disp, LV_COLOR_FORMAT_RGB565);
    static uint16_t buf1[W * 60];
    static uint16_t buf2[W * 60];
    lv_display_set_buffers(disp, buf1, buf2, sizeof(buf1), LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(disp, flush_cb);

    ki_ui_init();
    ki_ui_show(KI_VIEW_POOL);
    settle(10);

    check_aim();
    probe_menu();
    probe_aim();
    probe_over();
    probe_guest();
    probe_ok();
    check_keys();
    printf("[probe] done\n");
    return 0;
}
