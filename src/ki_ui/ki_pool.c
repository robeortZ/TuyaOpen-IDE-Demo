/**
 * @file ki_pool.c
 * @brief Chinese 8-ball on the ki-board.
 *
 * Knob turns the cue angle. Hold the knob to charge, release to shoot.
 * Solo is hot-seat. Versus uses one Wi-Fi LAN: the host simulates and
 * streams UDP snapshots; the guest sends only its input.
 */

#include "ki_pool_sim.h"
#include "ki_pool_net.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "ki_theme.h"
#include "ki_lang.h"
#include "ki_ui.h"

#if defined(ENABLE_COMP_AI_AUDIO) && (ENABLE_COMP_AI_AUDIO == 1)
#include "ai_audio_player.h"
#endif

#define AIM_DOTS  24
#define GHOST_DOTS 6

/* Confirm dialog targets: leaving a match, or leaving the whole game. */
#define POOL_OK_NONE  0
#define POOL_OK_MATCH 1
#define POOL_OK_APP   2

static pool_state_t s_st;
static lv_obj_t *s_scr;
static lv_obj_t *s_felt;
static lv_obj_t *s_rail;
static lv_obj_t *s_ball[POOL_BALLS];
static lv_obj_t *s_dot[AIM_DOTS];
static lv_obj_t *s_ghost[GHOST_DOTS];
static lv_obj_t *s_mark;
static lv_obj_t *s_shaft;
static lv_obj_t *s_tip;
static lv_point_precise_t s_shaft_pt[2];
static lv_point_precise_t s_tip_pt[2];
static lv_obj_t *s_power;
static lv_obj_t *s_info;
static lv_obj_t *s_pair;
static lv_obj_t *s_pair_title;
static lv_obj_t *s_pair_ip;
static lv_obj_t *s_pair_hint;
static lv_obj_t *s_menu;
static lv_obj_t *s_menu_row[4];
static lv_obj_t *s_menu_lab[4];
static lv_obj_t *s_set;
static lv_obj_t *s_set_row[2];
static lv_obj_t *s_set_lab[2];
static lv_obj_t *s_over_scr;
static lv_obj_t *s_over;
static lv_obj_t *s_over_title;
static lv_obj_t *s_over_sub;
static lv_obj_t *s_over_row[2];
static lv_obj_t *s_over_lab[2];
static int s_over_sel;
static int s_over_vis;
static lv_obj_t *s_ok_scr;
static lv_obj_t *s_ok;
static lv_obj_t *s_ok_msg;
static lv_obj_t *s_ok_row[2];
static lv_obj_t *s_ok_lab[2];
static int s_ok_sel;
static int s_ok_vis;
static int s_ok_kind;
static lv_timer_t *s_timer;
static int s_charge_dir;
static uint32_t s_charge_t0;
static uint32_t s_sfx_ms;
static volatile int s_sfx_guard;
static uint32_t s_net_ms;
static int s_peer_arm;
static int s_opt;
static int s_set_sel;
static int s_power_lv = 3;
static int s_sfx_on = 1;
static bool s_pair_direct;
static bool s_pair_edit;
static bool s_pair_bad_ip;
static uint8_t s_pair_octets[4];
static int s_pair_field;

static const uint32_t s_color[8] = {
    0xF7F4EE, 0xF5D90A, 0x3A74F2, 0xE23B3B, 0x8A5CC2, 0xF08A24, 0x2E9B57, 0x8C2F39,
};

static int local_turn(void)
{
    if (s_st.role == POOL_ROLE_SOLO) {
        return 1;
    }
    return s_st.turn == s_st.seat;
}

int ki_pool_sfx_guarded(void)
{
    return s_sfx_guard;
}

static void play_sfx(uint8_t mask)
{
    if (!s_sfx_on) {
        return;
    }
#if defined(ENABLE_COMP_AI_AUDIO) && (ENABLE_COMP_AI_AUDIO == 1)
    uint32_t now = lv_tick_get();
    int freq = 0;
    int ms = 0;
    int vol = 6000;
    if (mask & POOL_SFX_WIN) {
        freq = 660;
        ms = 160;
        vol = 9000;
    } else if (mask & POOL_SFX_SHOT) {
        freq = 130;
        ms = 70;
        vol = 9000;
    } else if (mask & POOL_SFX_POCKET) {
        freq = 480;
        ms = 90;
    } else if (mask & POOL_SFX_FOUL) {
        freq = 200;
        ms = 130;
        vol = 8000;
    } else if (mask & (POOL_SFX_HIT | POOL_SFX_RAIL)) {
        /* A break sets this every frame. play_data() stops the player on the
         * UI thread, so a click per frame freezes the table. Keep one click
         * when the speaker is already idle. */
        if (ai_audio_player_is_playing() || (uint32_t)(now - s_sfx_ms) < 250U) {
            return;
        }
        freq = (mask & POOL_SFX_HIT) ? 880 : 360;
        ms = 28;
        vol = 4500;
    }
    if (freq == 0) {
        return;
    }
    s_sfx_ms = now;
    enum { RATE = 16000, MAXN = 1600 };
    static uint8_t wav[44 + MAXN * 2];
    int n = RATE * ms / 1000;
    if (n > MAXN) {
        n = MAXN;
    }
    memset(wav, 0, 44);
    memcpy(wav, "RIFF", 4);
    uint32_t chunk = 36u + (uint32_t)n * 2u;
    memcpy(wav + 4, &chunk, 4);
    memcpy(wav + 8, "WAVEfmt ", 8);
    uint32_t sixteen = 16;
    memcpy(wav + 16, &sixteen, 4);
    wav[20] = 1;
    wav[22] = 1;
    uint32_t rate = RATE;
    memcpy(wav + 24, &rate, 4);
    uint32_t bps = RATE * 2;
    memcpy(wav + 28, &bps, 4);
    wav[32] = 2;
    wav[34] = 16;
    memcpy(wav + 36, "data", 4);
    uint32_t dsz = (uint32_t)n * 2u;
    memcpy(wav + 40, &dsz, 4);
    int16_t *pcm = (int16_t *)(wav + 44);
    for (int i = 0; i < n; i++) {
        float env = 1.0f - (float)i / (float)n;
        float w = sinf(2.0f * 3.14159f * (float)freq * ((float)i / (float)RATE));
        pcm[i] = (int16_t)(w * env * (float)vol);
    }
    s_sfx_guard = 1;
    (void)ai_audio_play_data(AI_AUDIO_CODEC_WAV, wav, 44u + dsz);
    s_sfx_guard = 0;
#else
    (void)mask;
#endif
}

static void style_ball(int id)
{
    lv_obj_t *o = s_ball[id];
    uint32_t col = (id == 8) ? 0x1A1A1A : s_color[id == 0 ? 0 : ((id - 1) % 7) + 1];
    lv_obj_set_style_bg_color(o, ki_col(col), 0);
    int stripe = (id >= 9);
    lv_obj_set_style_border_width(o, (id == 0 || id == 8 || stripe) ? 2 : 0, 0);
    lv_obj_set_style_border_color(o, ki_col(stripe || id == 8 ? 0xF7F4EE : 0xC8C2B8), 0);
}

static void show_menu(int on)
{
    if (on) {
        lv_obj_clear_flag(s_menu, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(s_menu, LV_OBJ_FLAG_HIDDEN);
    }
}

static const char *side_name(int player)
{
    if (s_st.group[player] < 0) {
        return player == 0 ? KI_TR("甲", "P1") : KI_TR("乙", "P2");
    }
    return s_st.group[player] == 0 ? KI_TR("全色", "Solids") : KI_TR("花色", "Stripes");
}

static void set_label_text(lv_obj_t *label, const char *text)
{
    if (strcmp(lv_label_get_text(label), text) != 0) {
        lv_label_set_text(label, text);
    }
}

static void format_pair_ip(char *buf, size_t size, int active_field)
{
    snprintf(buf, size, "%s%u%s.%s%u%s.%s%u%s.%s%u%s",
             active_field == 0 ? "[" : "", (unsigned)s_pair_octets[0], active_field == 0 ? "]" : "",
             active_field == 1 ? "[" : "", (unsigned)s_pair_octets[1], active_field == 1 ? "]" : "",
             active_field == 2 ? "[" : "", (unsigned)s_pair_octets[2], active_field == 2 ? "]" : "",
             active_field == 3 ? "[" : "", (unsigned)s_pair_octets[3], active_field == 3 ? "]" : "");
}

static void write_pair_info(void)
{
    if (s_st.phase != POOL_PH_HOST && s_st.phase != POOL_PH_SCAN) {
        lv_obj_add_flag(s_pair, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    if (lv_obj_has_flag(s_pair, LV_OBJ_FLAG_HIDDEN)) {
        lv_obj_clear_flag(s_pair, LV_OBJ_FLAG_HIDDEN);
        lv_obj_move_foreground(s_pair);
    }
    char title_buf[40], ip_buf[24];
    const char *title = title_buf;
    const char *ip = ki_pool_net_local_ip();
    const char *hint;
    pool_join_status_t status = ki_pool_net_join_status();

    if (s_st.phase == POOL_PH_HOST) {
        const char *ap = ki_pool_net_ap_ssid();
        if (ap && ap[0]) {
            snprintf(title_buf, sizeof(title_buf), KI_TR("热点 %s", "AP %s"), ap);
        } else {
            snprintf(title_buf, sizeof(title_buf), KI_TR("房间 %u", "Room %u"),
                     (unsigned)ki_pool_net_joined_room());
        }
        hint = KI_TR("等待对手扫描加入", "Waiting for opponent");
    } else if (s_pair_edit) {
        title = s_pair_bad_ip ? KI_TR("主机 IP 无效", "Invalid Host IP")
                              : KI_TR("输入主机 IP", "Enter Host IP");
        format_pair_ip(ip_buf, sizeof(ip_buf), s_pair_field);
        ip = ip_buf;
        hint = s_pair_field == 3 ? KI_TR("K3+10 K5-10  K6连接", "K3+10 K5-10  K6 Join")
                                 : KI_TR("K3+10 K5-10  K6下一段", "K3+10 K5-10  K6 Next");
    } else if (status == POOL_JOIN_WAITING || status == POOL_JOIN_TIMEOUT) {
        title = status == POOL_JOIN_WAITING ? KI_TR("正在连接房间", "Connecting...")
                                            : KI_TR("连接超时", "Timed Out");
        hint = status == POOL_JOIN_WAITING ? KI_TR("K1 取消", "K1 Cancel")
                                           : KI_TR("K2 改IP · K6 重试", "K2 IP · K6 Retry");
        if (s_pair_direct) {
            format_pair_ip(ip_buf, sizeof(ip_buf), -1);
            ip = ip_buf;
        }
    } else {
        int n = ki_pool_net_room_count();
        if (n <= 0) {
            title = KI_TR("正在搜索热点/房间", "Scanning rooms...");
            hint = KI_TR("K2 输入主机 IP", "K2 Enter Host IP");
        } else {
            if (s_st.scan_sel >= n) {
                s_st.scan_sel = n - 1;
            }
            if (ki_pool_net_room_is_ap(s_st.scan_sel)) {
                snprintf(title_buf, sizeof(title_buf), KI_TR("房间 %u (热点直连)", "Room %u (AP)"),
                         (unsigned)ki_pool_net_room_code(s_st.scan_sel));
            } else {
                snprintf(title_buf, sizeof(title_buf), KI_TR("房间 %u", "Room %u"),
                         (unsigned)ki_pool_net_room_code(s_st.scan_sel));
            }
            hint = KI_TR("K6 加入 · K2 直连 IP", "K6 Join · K2 Direct IP");
        }
    }
    set_label_text(s_pair_title, title);
    set_label_text(s_pair_ip, ip);
    set_label_text(s_pair_hint, hint);
}

static void write_info(void)
{
    char buf[128];
    if (s_st.phase == POOL_PH_MENU) {
        snprintf(buf, sizeof(buf), "%s", KI_TR("中式八球", "8-Ball Pool"));
    } else if (s_st.phase == POOL_PH_HOST || s_st.phase == POOL_PH_SCAN) {
        buf[0] = '\0';
    } else if (s_st.phase == POOL_PH_OVER) {
        /* The result and the next-step choices live on the centre card. */
        snprintf(buf, sizeof(buf), "%s", KI_TR("旋钮选择 · K6 确认", "Knob select · K6 OK"));
    } else if (s_st.phase == POOL_PH_PLACE && local_turn()) {
        snprintf(buf, sizeof(buf), "%s",
                 KI_TR("自由球  旋钮左右 · K2/K5 上下 · K6 放好",
                       "Ball in hand  Knob X · K2/K5 Y · K6 Place"));
    } else if (s_st.phase == POOL_PH_MOVE) {
        snprintf(buf, sizeof(buf), "%s", KI_TR("球在滚动", "Rolling..."));
    } else if (!local_turn()) {
        snprintf(buf, sizeof(buf), KI_TR("等待%s瞄准", "Waiting for %s"), side_name(s_st.turn));
    } else if (s_st.charging) {
        snprintf(buf, sizeof(buf), KI_TR("%s 蓄力 %d  松开击球", "%s Power %d  Release"),
                 side_name(s_st.turn), s_st.power);
    } else {
        snprintf(buf, sizeof(buf),
                 KI_TR("%s 击球  旋钮调角度 · 按住旋钮蓄力后松开",
                       "%s Turn  Knob aim · Hold knob & release"),
                 side_name(s_st.turn));
    }
    set_label_text(s_info, buf);
    lv_bar_set_value(s_power, s_st.charging ? s_st.power : 0, LV_ANIM_OFF);
    write_pair_info();
}

/** First ball the cue ray will touch, or -1 if the ray hits a cushion first. */
static int aim_target(float *end_x, float *end_y, float *out_x, float *out_y)
{
    float dx = cosf(s_st.angle);
    float dy = sinf(s_st.angle);
    float cx = s_st.b[0].x;
    float cy = s_st.b[0].y;
    float best = 1.0e9f;
    int hit = -1;
    float reach = POOL_R * 2.0f;

    for (int i = 1; i < POOL_BALLS; i++) {
        float vx, vy, proj, side2, t;
        if (s_st.b[i].pocketed) {
            continue;
        }
        vx = s_st.b[i].x - cx;
        vy = s_st.b[i].y - cy;
        proj = vx * dx + vy * dy;
        if (proj <= 0.0f) {
            continue;
        }
        side2 = vx * vx + vy * vy - proj * proj;
        if (side2 >= reach * reach) {
            continue;
        }
        t = proj - sqrtf(reach * reach - side2);
        if (t > 0.0f && t < best) {
            best = t;
            hit = i;
        }
    }

    float rail = 1.0e9f;
    if (dx > 0.001f) {
        rail = (POOL_TX + POOL_TW - cx) / dx;
    } else if (dx < -0.001f) {
        rail = (POOL_TX - cx) / dx;
    }
    if (dy > 0.001f) {
        float ty = (POOL_TY + POOL_TH - cy) / dy;
        if (ty < rail) {
            rail = ty;
        }
    } else if (dy < -0.001f) {
        float ty = (POOL_TY - cy) / dy;
        if (ty < rail) {
            rail = ty;
        }
    }

    if (hit >= 0 && best < rail) {
        float end = best - POOL_R;
        float gx, gy, ox, oy, od;
        if (end < POOL_R + 3.0f) {
            end = POOL_R + 3.0f;
        }
        *end_x = cx + dx * end;
        *end_y = cy + dy * end;
        /* Equal-mass balls: the struck ball leaves along the line of centres at
         * the moment of contact, i.e. from the cue ball's position AT contact,
         * not from where the cue ball started. Using the start position twists
         * the prediction by the cut angle, so thin cuts looked badly wrong. */
        gx = cx + dx * best;
        gy = cy + dy * best;
        ox = s_st.b[hit].x - gx;
        oy = s_st.b[hit].y - gy;
        od = sqrtf(ox * ox + oy * oy);
        if (od > 0.1f) {
            ox /= od;
            oy /= od;
        }
        *out_x = ox;
        *out_y = oy;
        return hit;
    }

    if (rail > POOL_R + 4.0f) {
        rail -= 3.0f;
    }
    *end_x = cx + dx * rail;
    *end_y = cy + dy * rail;
    *out_x = dx;
    *out_y = dy;
    return -1;
}

static void hide_aim(void)
{
    for (int i = 0; i < AIM_DOTS; i++) {
        lv_obj_add_flag(s_dot[i], LV_OBJ_FLAG_HIDDEN);
    }
    for (int i = 0; i < GHOST_DOTS; i++) {
        lv_obj_add_flag(s_ghost[i], LV_OBJ_FLAG_HIDDEN);
    }
    lv_obj_add_flag(s_mark, LV_OBJ_FLAG_HIDDEN);
}

static void draw_aim(void)
{
    float x0 = s_st.b[0].x + cosf(s_st.angle) * (POOL_R + 3.0f);
    float y0 = s_st.b[0].y + sinf(s_st.angle) * (POOL_R + 3.0f);
    float x1, y1, ox, oy;
    int hit = aim_target(&x1, &y1, &ox, &oy);
    float span = sqrtf((x1 - x0) * (x1 - x0) + (y1 - y0) * (y1 - y0));
    int n = (int)(span / 8.0f);
    if (n < 2) {
        n = 2;
    }
    if (n > AIM_DOTS) {
        n = AIM_DOTS;
    }
    for (int i = 0; i < AIM_DOTS; i++) {
        float t, x, y;
        if (i >= n) {
            lv_obj_add_flag(s_dot[i], LV_OBJ_FLAG_HIDDEN);
            continue;
        }
        t = (n == 1) ? 0.0f : (float)i / (float)(n - 1);
        x = x0 + (x1 - x0) * t;
        y = y0 + (y1 - y0) * t;
        lv_obj_clear_flag(s_dot[i], LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_pos(s_dot[i], (int)x - 1, (int)y - 1);
    }
    if (hit < 0) {
        lv_obj_add_flag(s_mark, LV_OBJ_FLAG_HIDDEN);
        for (int i = 0; i < GHOST_DOTS; i++) {
            lv_obj_add_flag(s_ghost[i], LV_OBJ_FLAG_HIDDEN);
        }
        return;
    }
    lv_obj_clear_flag(s_mark, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_pos(s_mark, (int)(s_st.b[hit].x - POOL_R - 4.0f), (int)(s_st.b[hit].y - POOL_R - 4.0f));
    lv_obj_move_foreground(s_mark);
    for (int i = 0; i < GHOST_DOTS; i++) {
        float d = POOL_R + 6.0f + (float)i * 8.0f;
        lv_obj_clear_flag(s_ghost[i], LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_pos(s_ghost[i], (int)(s_st.b[hit].x + ox * d) - 1, (int)(s_st.b[hit].y + oy * d) - 1);
    }
}

static void write_over_overlay(void);
static void write_ok_overlay(void);

static void render(void)
{
    int aiming = (s_st.phase == POOL_PH_AIM || s_st.phase == POOL_PH_PLACE) && !s_st.b[0].pocketed;
    for (int i = 0; i < POOL_BALLS; i++) {
        if (s_st.b[i].pocketed || s_st.phase == POOL_PH_MENU || s_st.phase == POOL_PH_HOST ||
            s_st.phase == POOL_PH_SCAN) {
            lv_obj_add_flag(s_ball[i], LV_OBJ_FLAG_HIDDEN);
            continue;
        }
        lv_obj_clear_flag(s_ball[i], LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_pos(s_ball[i], (int)(s_st.b[i].x - POOL_R), (int)(s_st.b[i].y - POOL_R));
    }
    if (aiming && s_st.phase == POOL_PH_AIM) {
        draw_aim();
    } else {
        hide_aim();
    }
    if (aiming && s_st.phase == POOL_PH_AIM) {
        float ux = cosf(s_st.angle);
        float uy = sinf(s_st.angle);
        float pull = s_st.charging ? 3.0f + (float)s_st.power * 0.16f : 2.0f;
        float len = 34.0f + (float)s_st.power * 1.05f;
        float tip_x = s_st.b[0].x - ux * (POOL_R + pull);
        float tip_y = s_st.b[0].y - uy * (POOL_R + pull);
        float butt_x = tip_x - ux * len;
        float butt_y = tip_y - uy * len;
        float ferrule = 8.0f;
        s_shaft_pt[0].x = (lv_value_precise_t)butt_x;
        s_shaft_pt[0].y = (lv_value_precise_t)butt_y;
        s_shaft_pt[1].x = (lv_value_precise_t)(tip_x - ux * ferrule);
        s_shaft_pt[1].y = (lv_value_precise_t)(tip_y - uy * ferrule);
        s_tip_pt[0].x = s_shaft_pt[1].x;
        s_tip_pt[0].y = s_shaft_pt[1].y;
        s_tip_pt[1].x = (lv_value_precise_t)tip_x;
        s_tip_pt[1].y = (lv_value_precise_t)tip_y;
        lv_line_set_points(s_shaft, s_shaft_pt, 2);
        lv_line_set_points(s_tip, s_tip_pt, 2);
        lv_obj_clear_flag(s_shaft, LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(s_tip, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(s_shaft, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(s_tip, LV_OBJ_FLAG_HIDDEN);
    }
    write_info();
    for (int i = 0; i < 4; i++) {
        lv_obj_set_style_bg_color(s_menu_row[i], ki_col(i == s_st.menu_sel ? KI_C_SEL : KI_C_CARD), 0);
    }
    if (s_opt) {
        static const char *lv_name_zh[] = {"弱", "中", "强", "最强"};
        static const char *lv_name_en[] = {"Low", "Med", "High", "Max"};
        const char **lv_name = ki_lang_is_en() ? lv_name_en : lv_name_zh;
        char buf[32];
        snprintf(buf, sizeof(buf), KI_TR("蓄力  %s", "Power  %s"), lv_name[s_power_lv - 1]);
        set_label_text(s_set_lab[0], buf);
        set_label_text(s_set_lab[1],
                       s_sfx_on ? KI_TR("音效  开", "SFX  On") : KI_TR("音效  关", "SFX  Off"));
        for (int i = 0; i < 2; i++) {
            lv_obj_set_style_bg_color(s_set_row[i], ki_col(i == s_set_sel ? KI_C_SEL : KI_C_CARD), 0);
        }
    }
    write_over_overlay();
    write_ok_overlay();
}

static void begin_match(int role)
{
    s_st.role = role;
    s_st.seat = (role == POOL_ROLE_CLIENT) ? 1 : 0;
    pool_sim_rack(&s_st);
    s_st.role = role;
    s_st.seat = (role == POOL_ROLE_CLIENT) ? 1 : 0;
    s_charge_dir = 1;
    show_menu(0);
    if (role == POOL_ROLE_HOST) {
        ki_pool_net_send_state(&s_st);
    }
}

static void go_menu(void)
{
    ki_pool_net_close();
    memset(&s_st, 0, sizeof(s_st));
    s_st.phase = POOL_PH_MENU;
    s_st.winner = -1;
    s_st.group[0] = s_st.group[1] = -1;
    s_peer_arm = 0;
    s_opt = 0;
    s_ok_kind = POOL_OK_NONE;
    lv_obj_add_flag(s_set, LV_OBJ_FLAG_HIDDEN);
    s_pair_direct = false;
    s_pair_edit = false;
    s_pair_bad_ip = false;
    show_menu(1);
    render();
}

/* ---- end-of-match card ------------------------------------------------
 * Shown centred on the table when POOL_PH_OVER: the result, then a choice
 * between another rack and the menu. The guest cannot re-rack on its own
 * (the host owns the physics), so it only gets "back to menu". */

static int over_rows(void)
{
    return s_st.role == POOL_ROLE_CLIENT ? 1 : 2;
}

static void write_over_overlay(void)
{
    if (s_st.phase != POOL_PH_OVER) {
        if (s_over_vis) {
            lv_obj_add_flag(s_over, LV_OBJ_FLAG_HIDDEN);
            lv_obj_add_flag(s_over_scr, LV_OBJ_FLAG_HIDDEN);
            s_over_vis = 0;
        }
        return;
    }
    if (!s_over_vis) {
        s_over_vis = 1;
        s_over_sel = 0;
        lv_obj_clear_flag(s_over_scr, LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(s_over, LV_OBJ_FLAG_HIDDEN);
        lv_obj_move_foreground(s_over_scr);
        lv_obj_move_foreground(s_over);
    }

    int win = (s_st.role == POOL_ROLE_SOLO) ? 1 : (s_st.winner == s_st.seat);
    int n = over_rows();
    char title[24];
    if (s_st.role == POOL_ROLE_SOLO) {
        snprintf(title, sizeof(title), KI_TR("%s 获胜", "%s Wins"),
                 (s_st.winner == 0) ? KI_TR("甲", "P1") : KI_TR("乙", "P2"));
    } else {
        snprintf(title, sizeof(title), "%s", win ? KI_TR("你赢了", "You Win") : KI_TR("你输了", "You Lose"));
    }
    set_label_text(s_over_title, title);
    lv_obj_set_style_text_color(s_over_title, ki_col(win ? KI_C_RED : KI_C_DIM), 0);
    set_label_text(s_over_sub, (n == 1) ? KI_TR("等主机开新局", "Waiting for host")
                                        : KI_TR("再来一局？", "Play again?"));
    set_label_text(s_over_lab[0], (n == 2) ? KI_TR("再来一局", "Play Again")
                                           : KI_TR("返回菜单", "Main Menu"));
    set_label_text(s_over_lab[1], KI_TR("返回菜单", "Main Menu"));
    if (s_over_sel >= n) {
        s_over_sel = n - 1;
    }
    /* One row only for the guest: centre it instead of leaving a hole. */
    lv_obj_set_pos(s_over_row[0], 10, (n == 1) ? 78 : 66);
    for (int i = 0; i < 2; i++) {
        if (i >= n) {
            lv_obj_add_flag(s_over_row[i], LV_OBJ_FLAG_HIDDEN);
            continue;
        }
        lv_obj_clear_flag(s_over_row[i], LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_style_bg_color(s_over_row[i], ki_col(i == s_over_sel ? KI_C_SEL : KI_C_CARD), 0);
    }
}

/* ---- "are you sure" card ---------------------------------------------
 * K1 is the corner key people brush by accident, so leaving a live match (or
 * the game itself) asks first. The safe option is preselected. */

static void open_ok(int kind)
{
    s_ok_kind = kind;
    s_ok_sel = 0;
    if (kind == POOL_OK_APP) {
        set_label_text(s_ok_msg, KI_TR("退出台球？", "Exit Pool?"));
        set_label_text(s_ok_lab[0], KI_TR("取消", "Cancel"));
        set_label_text(s_ok_lab[1], KI_TR("退出", "Exit"));
    } else {
        set_label_text(s_ok_msg, KI_TR("退出当前对局？", "Leave match?"));
        set_label_text(s_ok_lab[0], KI_TR("继续游戏", "Resume"));
        set_label_text(s_ok_lab[1], KI_TR("确认退出", "Leave"));
    }
    if (s_st.phase == POOL_PH_MENU) {
        show_menu(0); /* the dialog stands in for the menu card */
    }
    render();
}

static void write_ok_overlay(void)
{
    if (s_ok_kind == POOL_OK_NONE) {
        if (s_ok_vis) {
            lv_obj_add_flag(s_ok, LV_OBJ_FLAG_HIDDEN);
            lv_obj_add_flag(s_ok_scr, LV_OBJ_FLAG_HIDDEN);
            s_ok_vis = 0;
        }
        return;
    }
    if (!s_ok_vis) {
        s_ok_vis = 1;
        lv_obj_clear_flag(s_ok_scr, LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(s_ok, LV_OBJ_FLAG_HIDDEN);
        lv_obj_move_foreground(s_ok_scr);
        lv_obj_move_foreground(s_ok);
    }
    for (int i = 0; i < 2; i++) {
        lv_obj_set_style_bg_color(s_ok_row[i], ki_col(i == s_ok_sel ? KI_C_SEL : KI_C_CARD), 0);
    }
}

static void close_ok(void)
{
    s_ok_kind = POOL_OK_NONE;
    if (s_st.phase == POOL_PH_MENU) {
        show_menu(1);
    }
}

static void ok_event(const KI_EVENT_T *ev)
{
    if (ev->type == KI_EVT_ENCODER) {
        s_ok_sel ^= 1;
    } else if (ev->type == KI_EVT_KEY_DOWN && ev->id == 0) {
        close_ok(); /* K1 again = keep playing */
    } else if (ev->type == KI_EVT_KEY_DOWN && (ev->id == 5 || ev->id == KI_EVT_ID_ENC)) {
        int kind = s_ok_kind;
        if (s_ok_sel == 0) {
            close_ok(); /* keep playing / stay in the game */
        } else if (kind == POOL_OK_APP) {
            close_ok();
            ki_ui_show(KI_VIEW_DOCK);
        } else {
            go_menu();
            return;
        }
    }
    render();
}

static void over_event(const KI_EVENT_T *ev)
{
    int n = over_rows();
    if (ev->type == KI_EVT_ENCODER) {
        s_over_sel = (s_over_sel + (ev->delta > 0 ? 1 : n - 1)) % n;
    } else if (ev->type == KI_EVT_KEY_DOWN && (ev->id == 5 || ev->id == KI_EVT_ID_ENC)) {
        if (s_over_sel == 1 || n == 1) {
            go_menu();
            return;
        }
        begin_match(s_st.role); /* rack again; the host re-sends the state */
    }
    render();
}

static void apply_guest_input(void)
{
    float angle, px, py;
    int power, charging, shoot, place_ok;
    if (s_st.role != POOL_ROLE_HOST || s_st.turn != 1) {
        return;
    }
    if (!ki_pool_net_take_input(&angle, &power, &charging, &shoot, &px, &py, &place_ok)) {
        return;
    }
    if (s_st.phase == POOL_PH_PLACE) {
        (void)pool_sim_place(&s_st, px, py);
        if (place_ok) {
            s_st.phase = POOL_PH_AIM;
            s_st.foul = 0;
        }
        return;
    }
    if (s_st.phase != POOL_PH_AIM) {
        return;
    }
    s_st.angle = angle;
    s_st.power = power;
    s_st.charging = charging;
    if (shoot && power > 0) {
        pool_sim_shoot(&s_st, s_power_lv);
    }
}

static void tick_cb(lv_timer_t *t)
{
    (void)t;
    if (ki_ui_current() != KI_VIEW_POOL) {
        return;
    }
    uint32_t now = lv_tick_get();
    ki_pool_net_poll(now);

    if (s_st.phase == POOL_PH_HOST && ki_pool_net_peer() && !s_peer_arm) {
        s_peer_arm = 1;
        begin_match(POOL_ROLE_HOST);
    }
    if (s_st.phase == POOL_PH_SCAN && ki_pool_net_peer() && !s_peer_arm) {
        s_peer_arm = 1;
        s_st.role = POOL_ROLE_CLIENT;
        s_st.seat = 1;
        show_menu(0);
        s_st.phase = POOL_PH_AIM;
    }
    if (s_st.role == POOL_ROLE_CLIENT && s_st.phase != POOL_PH_MENU && s_st.phase != POOL_PH_SCAN) {
        float keep_angle = s_st.angle;
        int keep_power = s_st.power;
        int keep_charge = s_st.charging;
        int keep_phase = s_st.phase;
        (void)ki_pool_net_take_state(&s_st);
        s_st.role = POOL_ROLE_CLIENT;
        s_st.seat = 1;
        if (local_turn() && (keep_phase == POOL_PH_AIM || keep_phase == POOL_PH_PLACE)) {
            s_st.angle = keep_angle;
            s_st.power = keep_power;
            s_st.charging = keep_charge;
        }
    } else if (s_st.phase == POOL_PH_MOVE && s_st.role != POOL_ROLE_CLIENT) {
        pool_sim_step(&s_st, 0.016f);
        if (!pool_sim_moving(&s_st)) {
            pool_sim_end_shot(&s_st);
        }
    }
    /* Guest used to miss this branch: its state sync occupied the else-if,
     * so player B's power stayed at the initial 8. */
    if (s_st.phase == POOL_PH_AIM && s_st.charging && local_turn()) {
        s_st.power += s_charge_dir * 4;
        if (s_st.power >= 100) {
            s_st.power = 100;
            s_charge_dir = -1;
        } else if (s_st.power <= 8) {
            s_st.power = 8;
            s_charge_dir = 1;
        }
    }

    apply_guest_input();

    if (s_st.role == POOL_ROLE_HOST && s_st.phase >= POOL_PH_AIM && (uint32_t)(now - s_net_ms) > 32U) {
        s_net_ms = now;
        ki_pool_net_send_state(&s_st);
    }
    if (s_st.role == POOL_ROLE_CLIENT && local_turn() && (uint32_t)(now - s_net_ms) > 40U) {
        s_net_ms = now;
        ki_pool_net_send_input(&s_st, 0, 0);
    }

    if (s_st.sfx) {
        play_sfx(s_st.sfx);
        s_st.sfx = 0;
    }
    render();
}

static void scan_event(const KI_EVENT_T *ev)
{
    bool key = ev->type == KI_EVT_KEY_DOWN;
    bool confirm = key && (ev->id == 5 || ev->id == KI_EVT_ID_ENC);
    pool_join_status_t status = ki_pool_net_join_status();
    if (key && ev->id == 0) {
        if (s_pair_edit || status != POOL_JOIN_IDLE) {
            s_pair_edit = false;
            s_pair_direct = false;
            ki_pool_net_cancel_join();
        } else {
            go_menu();
        }
    } else if (s_pair_edit) {
        int delta = ev->type == KI_EVT_ENCODER ? ev->delta : 0;
        if (key && (ev->id == 2 || ev->id == 4)) {
            delta = ev->id == 2 ? 10 : -10;
        }
        if (delta != 0) {
            s_pair_octets[s_pair_field] = (uint8_t)(s_pair_octets[s_pair_field] + delta);
            s_pair_bad_ip = false;
        } else if (confirm) {
            if (s_pair_field < 3) {
                s_pair_field++;
            } else if (ki_pool_net_join_ip(s_pair_octets, lv_tick_get()) == 0) {
                s_pair_edit = false;
            } else {
                s_pair_field = 0;
                s_pair_bad_ip = true;
            }
        }
    } else if (status != POOL_JOIN_WAITING) {
        if (key && ev->id == 1) {
            if (!s_pair_direct) {
                /* Default directly to SoftAP host IP 192.168.4.1 so user never has to dial it. */
                s_pair_octets[0] = 192;
                s_pair_octets[1] = 168;
                s_pair_octets[2] = 4;
                s_pair_octets[3] = 1;
            }
            ki_pool_net_cancel_join();
            s_pair_direct = true;
            s_pair_edit = true;
            s_pair_bad_ip = false;
            s_pair_field = 0;
        } else if (confirm) {
            if (s_pair_direct) {
                (void)ki_pool_net_join_ip(s_pair_octets, lv_tick_get());
            } else {
                int n = ki_pool_net_room_count();
                if (n > 0) {
                    ki_pool_net_join_sel(s_st.scan_sel < n ? s_st.scan_sel : n - 1, lv_tick_get());
                } else {
                    ki_pool_net_cancel_join(); /* The host stopped advertising; go back to discovery. */
                }
            }
        } else if (ev->type == KI_EVT_ENCODER && status == POOL_JOIN_IDLE) {
            int n = ki_pool_net_room_count();
            if (n > 0) {
                s_st.scan_sel = (s_st.scan_sel + (ev->delta > 0 ? 1 : n - 1)) % n;
            }
        }
    }
    render();
}

static void on_event(const KI_EVENT_T *ev)
{
    if (s_ok_kind != POOL_OK_NONE) {
        ok_event(ev);
        return;
    }
    if (s_st.phase == POOL_PH_SCAN) {
        scan_event(ev);
        return;
    }
    if (ev->type == KI_EVT_KEY_DOWN && ev->id == 0) {
        if (s_st.phase == POOL_PH_MENU && s_opt) {
            s_opt = 0;
            lv_obj_add_flag(s_set, LV_OBJ_FLAG_HIDDEN);
            show_menu(1);
            render();
        } else if (s_st.phase == POOL_PH_MENU) {
            ki_pool_net_close();
            ki_ui_show(KI_VIEW_DOCK);
        } else if (s_st.phase == POOL_PH_HOST) {
            go_menu(); /* only a waiting room: nothing to lose */
        } else {
            open_ok(POOL_OK_MATCH);
        }
        return;
    }

    if (s_st.phase == POOL_PH_OVER) {
        over_event(ev);
        return;
    }

    if (s_st.phase == POOL_PH_MENU && s_opt) {
        if (ev->type == KI_EVT_ENCODER) {
            s_set_sel ^= 1;
        } else if (ev->type == KI_EVT_KEY_DOWN && (ev->id == 5 || ev->id == KI_EVT_ID_ENC)) {
            if (s_set_sel == 0) {
                s_power_lv = s_power_lv % 4 + 1;
            } else {
                s_sfx_on = !s_sfx_on;
            }
        }
        render();
        return;
    }
    if (s_st.phase == POOL_PH_MENU && ev->type == KI_EVT_ENCODER) {
        int n = 4;
        s_st.menu_sel = (s_st.menu_sel + (ev->delta > 0 ? 1 : n - 1)) % n;
        render();
        return;
    }
    if (s_st.phase == POOL_PH_MENU && ev->type == KI_EVT_KEY_DOWN && (ev->id == 5 || ev->id == KI_EVT_ID_ENC)) {
        if (s_st.menu_sel == 3) {
            s_opt = 1;
            s_set_sel = 0;
            show_menu(0);
            lv_obj_clear_flag(s_set, LV_OBJ_FLAG_HIDDEN);
            render();
            return;
        }
        if (s_st.menu_sel == 0) {
            begin_match(POOL_ROLE_SOLO);
        } else if (s_st.menu_sel == 1) {
            uint16_t room = (uint16_t)(1000 + (lv_tick_get() % 9000));
            if (ki_pool_net_host(room) == 0) {
                s_st.phase = POOL_PH_HOST;
                s_st.role = POOL_ROLE_HOST;
                s_peer_arm = 0;
                show_menu(0);
            }
        } else if (ki_pool_net_scan() == 0) {
            s_st.phase = POOL_PH_SCAN;
            s_st.scan_sel = 0;
            s_peer_arm = 0;
            show_menu(0);
        }
        render();
        return;
    }

    if (!local_turn()) {
        return;
    }

    if (s_st.phase == POOL_PH_PLACE) {
        if (ev->type == KI_EVT_ENCODER) {
            (void)pool_sim_place(&s_st, s_st.b[0].x + (float)ev->delta * 3.0f, s_st.b[0].y);
        } else if (ev->type == KI_EVT_KEY_DOWN && ev->id == 1) {
            (void)pool_sim_place(&s_st, s_st.b[0].x, s_st.b[0].y - 3.0f);
        } else if (ev->type == KI_EVT_KEY_DOWN && ev->id == 4) {
            (void)pool_sim_place(&s_st, s_st.b[0].x, s_st.b[0].y + 3.0f);
        } else if (ev->type == KI_EVT_KEY_DOWN && (ev->id == 5 || ev->id == KI_EVT_ID_ENC)) {
            s_st.phase = POOL_PH_AIM;
            s_st.foul = 0;
            if (s_st.role == POOL_ROLE_CLIENT) {
                ki_pool_net_send_input(&s_st, 0, 1);
            }
        }
        render();
        return;
    }

    if (s_st.phase != POOL_PH_AIM) {
        return;
    }
    if (ev->type == KI_EVT_ENCODER) {
        s_st.angle += (float)ev->delta * 0.04f;
        if (s_st.role == POOL_ROLE_CLIENT) {
            ki_pool_net_send_input(&s_st, 0, 0);
        }
    } else if (ev->type == KI_EVT_KEY_DOWN && ev->id == KI_EVT_ID_ENC) {
        s_st.charging = 1;
        s_st.power = 8;
        s_charge_dir = 1;
        s_charge_t0 = lv_tick_get();
        if (s_st.role == POOL_ROLE_CLIENT) {
            ki_pool_net_send_input(&s_st, 0, 0);
        }
    } else if (ev->type == KI_EVT_KEY_UP && ev->id == KI_EVT_ID_ENC && s_st.charging) {
        uint32_t held = lv_tick_get() - s_charge_t0;
        s_st.charging = 0;
        /* A tap is not a shot. Charge only counts while the knob is held. */
        if (held < 280U) {
            s_st.power = 0;
        } else if (s_st.role == POOL_ROLE_CLIENT) {
            ki_pool_net_send_input(&s_st, 1, 0);
        } else {
            pool_sim_shoot(&s_st, s_power_lv);
        }
    }
    render();
}

static void on_enter(void)
{
    static const char *items_zh[4] = {"单机对打", "对战开房", "加入房间", "游戏设置"};
    static const char *items_en[4] = {"Solo Play", "Host Match", "Join Room", "Options"};
    const char **items = ki_lang_is_en() ? items_en : items_zh;
    for (int i = 0; i < 4; i++) {
        if (s_menu_lab[i]) {
            set_label_text(s_menu_lab[i], items[i]);
        }
    }
    lv_obj_set_style_bg_color(s_scr, ki_col(KI_C_BG), 0);
    go_menu();
}

static lv_obj_t *dot_make(lv_obj_t *parent, int size, uint32_t color)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_size(o, size, size);
    lv_obj_set_style_radius(o, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(o, ki_col(color), 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
    return o;
}

static void build(void)
{
    s_scr = ki_ui_screen_create();
    ki_ui_status_bar(s_scr, KI_VIEW_POOL);

    s_rail = lv_obj_create(s_scr);
    lv_obj_remove_style_all(s_rail);
    lv_obj_set_pos(s_rail, (int)POOL_TX - 8, (int)POOL_TY - 8);
    lv_obj_set_size(s_rail, (int)POOL_TW + 16, (int)POOL_TH + 16);
    lv_obj_set_style_bg_color(s_rail, ki_col(0x6B3A1F), 0);
    lv_obj_set_style_bg_opa(s_rail, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(s_rail, 8, 0);

    s_felt = lv_obj_create(s_scr);
    lv_obj_remove_style_all(s_felt);
    lv_obj_set_pos(s_felt, (int)POOL_TX, (int)POOL_TY);
    lv_obj_set_size(s_felt, (int)POOL_TW, (int)POOL_TH);
    lv_obj_set_style_bg_color(s_felt, ki_col(0x1F7A45), 0);
    lv_obj_set_style_bg_opa(s_felt, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(s_felt, 4, 0);

    for (int i = 0; i < 6; i++) {
        lv_obj_t *p = dot_make(s_scr, 14, 0x111111);
        float x = (i % 3 == 0) ? POOL_TX : (i % 3 == 1) ? POOL_TX + POOL_TW * 0.5f : POOL_TX + POOL_TW;
        float y = (i < 3) ? POOL_TY : POOL_TY + POOL_TH;
        lv_obj_set_pos(p, (int)x - 7, (int)y - 7);
        lv_obj_clear_flag(p, LV_OBJ_FLAG_HIDDEN);
    }

    for (int i = 0; i < AIM_DOTS; i++) {
        s_dot[i] = dot_make(s_scr, 3, 0xF7F4EE);
    }
    for (int i = 0; i < GHOST_DOTS; i++) {
        s_ghost[i] = dot_make(s_scr, 3, 0xFFE14A);
    }
    s_mark = lv_obj_create(s_scr);
    lv_obj_remove_style_all(s_mark);
    lv_obj_set_size(s_mark, (int)(POOL_R * 2.0f + 8.0f), (int)(POOL_R * 2.0f + 8.0f));
    lv_obj_set_style_radius(s_mark, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(s_mark, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(s_mark, 2, 0);
    lv_obj_set_style_border_color(s_mark, ki_col(0xFFE14A), 0);
    lv_obj_add_flag(s_mark, LV_OBJ_FLAG_HIDDEN);
    s_shaft = lv_line_create(s_scr);
    s_tip = lv_line_create(s_scr);
    lv_obj_set_style_line_width(s_shaft, 4, 0);
    lv_obj_set_style_line_color(s_shaft, ki_col(0xC4A574), 0);
    lv_obj_set_style_line_rounded(s_shaft, true, 0);
    lv_obj_set_style_line_width(s_tip, 4, 0);
    lv_obj_set_style_line_color(s_tip, ki_col(0xF4F1EA), 0);
    lv_obj_set_style_line_rounded(s_tip, true, 0);
    lv_obj_add_flag(s_shaft, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(s_tip, LV_OBJ_FLAG_HIDDEN);

    int dia = (int)(POOL_R * 2.0f);
    for (int i = 0; i < POOL_BALLS; i++) {
        s_ball[i] = lv_obj_create(s_scr);
        lv_obj_remove_style_all(s_ball[i]);
        lv_obj_set_size(s_ball[i], dia, dia);
        lv_obj_set_style_radius(s_ball[i], LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_opa(s_ball[i], LV_OPA_COVER, 0);
        style_ball(i);
        lv_obj_add_flag(s_ball[i], LV_OBJ_FLAG_HIDDEN);
    }

    s_power = lv_bar_create(s_scr);
    lv_obj_set_pos(s_power, 18, 214);
    lv_obj_set_size(s_power, 120, 8);
    lv_bar_set_range(s_power, 0, 100);
    lv_obj_set_style_bg_color(s_power, ki_col(KI_C_LINE), 0);
    lv_obj_set_style_bg_color(s_power, ki_col(0xF5D90A), LV_PART_INDICATOR);

    s_info = lv_label_create(s_scr);
    lv_obj_set_style_text_font(s_info, KI_FONT_SMALL, 0);
    lv_obj_set_style_text_color(s_info, ki_col(KI_C_TEXT), 0);
    lv_obj_set_width(s_info, 170);
    lv_label_set_long_mode(s_info, LV_LABEL_LONG_SCROLL_CIRCULAR);
    lv_obj_set_pos(s_info, 146, 208);
    lv_label_set_text(s_info, "");

    s_pair = ki_ui_card(s_scr, 30, 70, 260, 100, KI_C_CARD, KI_C_LINE);
    s_pair_title = lv_label_create(s_pair);
    s_pair_ip = lv_label_create(s_pair);
    s_pair_hint = lv_label_create(s_pair);
    lv_obj_t *pair_lab[3] = {s_pair_title, s_pair_ip, s_pair_hint};
    for (int i = 0; i < 3; i++) {
        lv_obj_set_width(pair_lab[i], 240);
        lv_obj_set_style_text_font(pair_lab[i], KI_FONT_BODY, 0);
        lv_obj_set_style_text_color(pair_lab[i], ki_col(KI_C_TEXT), 0);
        lv_obj_set_style_text_align(pair_lab[i], LV_TEXT_ALIGN_CENTER, 0);
        lv_label_set_long_mode(pair_lab[i], LV_LABEL_LONG_CLIP);
        lv_obj_align(pair_lab[i], LV_ALIGN_TOP_MID, 0, 10 + i * 28);
    }
    lv_obj_add_flag(s_pair, LV_OBJ_FLAG_HIDDEN);

    s_menu = ki_ui_card(s_scr, 36, 52, 248, 156, KI_C_CARD, KI_C_LINE);
    static const char *items[4] = {"单机对打", "对战开房", "加入房间", "游戏设置"};
    for (int i = 0; i < 4; i++) {
        lv_obj_t *row = ki_ui_card(s_menu, 8, 8 + i * 36, 232, 32, KI_C_CARD, 0);
        s_menu_row[i] = row;
        lv_obj_t *l = lv_label_create(row);
        lv_obj_set_style_text_font(l, KI_FONT_BODY, 0);
        lv_obj_set_style_text_color(l, ki_col(KI_C_TEXT), 0);
        lv_label_set_text(l, items[i]);
        lv_obj_align(l, LV_ALIGN_LEFT_MID, 10, 0);
        s_menu_lab[i] = l;
    }

    s_set = ki_ui_card(s_scr, 36, 78, 248, 92, KI_C_CARD, KI_C_LINE);
    for (int i = 0; i < 2; i++) {
        s_set_row[i] = ki_ui_card(s_set, 8, 8 + i * 40, 232, 34, KI_C_CARD, 0);
        s_set_lab[i] = lv_label_create(s_set_row[i]);
        lv_obj_set_style_text_font(s_set_lab[i], KI_FONT_BODY, 0);
        lv_obj_set_style_text_color(s_set_lab[i], ki_col(KI_C_TEXT), 0);
        lv_obj_align(s_set_lab[i], LV_ALIGN_LEFT_MID, 10, 0);
    }
    lv_obj_add_flag(s_set, LV_OBJ_FLAG_HIDDEN);

    /* End-of-match card: result in the middle of the table, plus the choice
     * between another rack and the menu. */
    s_over_scr = lv_obj_create(s_scr);
    lv_obj_remove_style_all(s_over_scr);
    lv_obj_set_pos(s_over_scr, 0, KI_STATUS_H);
    lv_obj_set_size(s_over_scr, KI_SCREEN_W, KI_SCREEN_H - KI_STATUS_H);
    lv_obj_set_style_bg_color(s_over_scr, ki_col(0x000000), 0);
    lv_obj_set_style_bg_opa(s_over_scr, LV_OPA_30, 0);
    lv_obj_add_flag(s_over_scr, LV_OBJ_FLAG_HIDDEN);

    s_over = ki_ui_card(s_scr, 30, 52, 260, 132, KI_C_CARD, KI_C_LINE);
    s_over_title = lv_label_create(s_over);
    lv_obj_set_width(s_over_title, 240);
    lv_obj_set_style_text_font(s_over_title, KI_FONT_BODY, 0);
    lv_obj_set_style_text_color(s_over_title, ki_col(KI_C_RED), 0);
    lv_obj_set_style_text_align(s_over_title, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(s_over_title, LV_ALIGN_TOP_MID, 0, 8);
    lv_label_set_text(s_over_title, "");
    s_over_sub = lv_label_create(s_over);
    lv_obj_set_width(s_over_sub, 240);
    lv_obj_set_style_text_font(s_over_sub, KI_FONT_SMALL, 0);
    lv_obj_set_style_text_color(s_over_sub, ki_col(KI_C_DIM), 0);
    lv_obj_set_style_text_align(s_over_sub, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(s_over_sub, LV_ALIGN_TOP_MID, 0, 36);
    lv_label_set_text(s_over_sub, "");
    for (int i = 0; i < 2; i++) {
        s_over_row[i] = ki_ui_card(s_over, 10, 66 + i * 32, 240, 28, KI_C_CARD, 0);
        s_over_lab[i] = lv_label_create(s_over_row[i]);
        lv_obj_set_style_text_font(s_over_lab[i], KI_FONT_BODY, 0);
        lv_obj_set_style_text_color(s_over_lab[i], ki_col(KI_C_TEXT), 0);
        lv_obj_set_width(s_over_lab[i], 220);
        lv_obj_set_style_text_align(s_over_lab[i], LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_align(s_over_lab[i], LV_ALIGN_CENTER, 0, 0);
        lv_label_set_text(s_over_lab[i], "");
    }
    lv_obj_add_flag(s_over, LV_OBJ_FLAG_HIDDEN);

    /* "Are you sure" card for K1, so the corner key cannot drop a match. */
    s_ok_scr = lv_obj_create(s_scr);
    lv_obj_remove_style_all(s_ok_scr);
    lv_obj_set_pos(s_ok_scr, 0, KI_STATUS_H);
    lv_obj_set_size(s_ok_scr, KI_SCREEN_W, KI_SCREEN_H - KI_STATUS_H);
    lv_obj_set_style_bg_color(s_ok_scr, ki_col(0x000000), 0);
    lv_obj_set_style_bg_opa(s_ok_scr, LV_OPA_40, 0);
    lv_obj_add_flag(s_ok_scr, LV_OBJ_FLAG_HIDDEN);

    s_ok = ki_ui_card(s_scr, 46, 62, 228, 118, KI_C_CARD, KI_C_LINE);
    s_ok_msg = lv_label_create(s_ok);
    lv_obj_set_width(s_ok_msg, 208);
    lv_obj_set_style_text_font(s_ok_msg, KI_FONT_BODY, 0);
    lv_obj_set_style_text_color(s_ok_msg, ki_col(KI_C_TEXT), 0);
    lv_obj_set_style_text_align(s_ok_msg, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(s_ok_msg, LV_ALIGN_TOP_MID, 0, 8);
    lv_label_set_text(s_ok_msg, "");
    for (int i = 0; i < 2; i++) {
        s_ok_row[i] = ki_ui_card(s_ok, 10, 46 + i * 32, 208, 28, KI_C_CARD, 0);
        s_ok_lab[i] = lv_label_create(s_ok_row[i]);
        lv_obj_set_style_text_font(s_ok_lab[i], KI_FONT_BODY, 0);
        lv_obj_set_style_text_color(s_ok_lab[i], ki_col(KI_C_TEXT), 0);
        lv_obj_set_width(s_ok_lab[i], 188);
        lv_obj_set_style_text_align(s_ok_lab[i], LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_align(s_ok_lab[i], LV_ALIGN_CENTER, 0, 0);
        lv_label_set_text(s_ok_lab[i], "");
    }
    lv_obj_add_flag(s_ok, LV_OBJ_FLAG_HIDDEN);
}

static KI_VIEW_DESC_T s_desc = {
    .scr = NULL, .title = "台球", .on_event = on_event, .on_enter = on_enter, .on_tick = NULL,
};

void ki_pool_init(void)
{
    build();
    s_desc.scr = s_scr;
    ki_ui_register(KI_VIEW_POOL, &s_desc);
    s_timer = lv_timer_create(tick_cb, 16, NULL);
    go_menu();
}
