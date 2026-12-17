/**
 * @file ki_ui.c
 * @brief Screen manager, status bar, splash and the input pump.
 *
 * All widgets are touched from the LVGL task only: the input pump is an
 * lv_timer, and the AI text reaches the chat screen through a small ring
 * buffer that the same timer drains.
 */

#include "ki_ui.h"

#include <stdio.h>
#include <string.h>

#include "ki_dog_assets.h"
#include "ki_theme.h"
#include "ki_lang.h"
#include "ki_tasks.h"
#include "ki_todo.h"
#include "ki_qianwen.h"
#include "ki_leds.h"
#include "ai_manage_mode.h"
#include "netmgr.h"
#include "tuya_iot.h"
#include "tal_time_service.h"
#if defined(ENABLE_WIFI) && (ENABLE_WIFI == 1)
#include "netconn_wifi.h"
#endif

#define KI_PAIR_HINT KI_TR("请用涂鸦智能 App 添加设备配网", "Pair via Tuya Smart App")


#define KI_BAR_COUNT KI_VIEW_COUNT

typedef struct {
    lv_obj_t *bar;
    lv_obj_t *clock; /* HH:MM pinned on the left */
    lv_obj_t *title;
    lv_obj_t *now_playing; /* song title marquee in the middle */
    lv_obj_t *bat_fill;
    lv_obj_t *bat_body;
    lv_obj_t *bat_nub;
    lv_obj_t *bat_pct;
    lv_obj_t *bolt; /* green lightning while charging */
    lv_obj_t *wifi_arcs[3];
    lv_obj_t *wifi_dot;
} ki_sbar_t;

static ki_sbar_t s_bars[KI_BAR_COUNT];
static bool      s_bar_used[KI_BAR_COUNT];
static char      s_titles[KI_VIEW_COUNT][24];

static const KI_VIEW_DESC_T *s_views[KI_VIEW_COUNT];
static KI_VIEW_E             s_current = KI_VIEW_SPLASH;
static volatile uint8_t      s_cloud_online;

#define KI_NP_LEN 64
static char             s_np_pending[KI_NP_LEN];
static volatile uint8_t s_np_dirty;
static volatile uint8_t s_np_clear;
static char             s_np_shown[KI_NP_LEN];

static lv_obj_t *s_splash;
static lv_obj_t *s_splash_bar;
static lv_obj_t *s_splash_head;
static lv_timer_t *s_splash_bar_timer;

/* Encoder click bookkeeping: a click is a release without a long press. */
static bool s_enc_down;

/* ---- chat ring buffer (AI thread -> LVGL thread) ---- */
#define KI_CHAT_MSG_N   10
#define KI_CHAT_MSG_LEN 160

typedef struct {
    uint8_t  who;
    uint8_t  new_bubble;
    uint16_t len;
    char     text[KI_CHAT_MSG_LEN];
} ki_chat_msg_t;

static ki_chat_msg_t    s_chat_q[KI_CHAT_MSG_N];
static volatile uint8_t s_chat_head;
static volatile uint8_t s_chat_tail;

/* ---- 千问办公 voice ring (AI thread -> LVGL thread) ---- */
#define KI_OFFICE_MSG_N   4
#define KI_OFFICE_MSG_LEN 192

static char             s_office_q[KI_OFFICE_MSG_N][KI_OFFICE_MSG_LEN];
static volatile uint8_t s_office_head;
static volatile uint8_t s_office_tail;
static volatile uint8_t s_office_flag;
static volatile uint32_t s_office_deadline;

void ki_ui_chat_post(uint8_t who, const char *text, uint16_t len, bool new_bubble)
{
    uint8_t next = (uint8_t)((s_chat_head + 1U) % KI_CHAT_MSG_N);
    if (next == s_chat_tail || text == NULL) {
        return;
    }
    ki_chat_msg_t *m = &s_chat_q[s_chat_head];
    if (len >= KI_CHAT_MSG_LEN) {
        len = KI_CHAT_MSG_LEN - 1;
    }
    m->who        = who;
    m->new_bubble = new_bubble ? 1U : 0U;
    m->len        = len;
    memcpy(m->text, text, len);
    m->text[len]  = '\0';
    s_chat_head   = next;
}

static bool chat_pop(ki_chat_msg_t *out)
{
    if (s_chat_tail == s_chat_head) {
        return false;
    }
    *out      = s_chat_q[s_chat_tail];
    s_chat_tail = (uint8_t)((s_chat_tail + 1U) % KI_CHAT_MSG_N);
    return true;
}

void ki_ui_office_listen(bool on)
{
    if (on) {
        s_office_deadline = lv_tick_get() + 15000U;
        s_office_flag     = 1;
    } else {
        s_office_flag = 0;
    }
}

bool ki_ui_office_active(void)
{
    if (!s_office_flag) {
        return false;
    }
    if ((int32_t)(lv_tick_get() - s_office_deadline) > 0) {
        s_office_flag = 0;
        return false;
    }
    return true;
}

void ki_ui_office_post(const char *text, uint16_t len)
{
    uint8_t next = (uint8_t)((s_office_head + 1U) % KI_OFFICE_MSG_N);
    if (next == s_office_tail || text == NULL) {
        return;
    }
    if (len >= KI_OFFICE_MSG_LEN) {
        len = KI_OFFICE_MSG_LEN - 1;
    }
    memcpy(s_office_q[s_office_head], text, len);
    s_office_q[s_office_head][len] = '\0';
    s_office_head = next;
}

static bool office_pop(char *out, uint16_t max)
{
    if (s_office_tail == s_office_head) {
        return false;
    }
    snprintf(out, max, "%s", s_office_q[s_office_tail]);
    s_office_tail = (uint8_t)((s_office_tail + 1U) % KI_OFFICE_MSG_N);
    return true;
}

/* ---- shared widgets ---- */

lv_obj_t *ki_ui_screen_create(void)
{
    lv_obj_t *scr = lv_obj_create(NULL);
    lv_obj_remove_style_all(scr);
    lv_obj_set_size(scr, KI_SCREEN_W, KI_SCREEN_H);
    lv_obj_set_style_bg_color(scr, ki_col(KI_C_BG), 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    lv_obj_clear_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
    return scr;
}

static lv_obj_t *status_label(lv_obj_t *parent, const lv_font_t *font, uint32_t color)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, ki_col(color), 0);
    return l;
}

static lv_obj_t *sbar_block(lv_obj_t *parent, int x, int y, int w, int h, uint32_t color)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_pos(o, x, y);
    lv_obj_set_size(o, w, h);
    lv_obj_set_style_bg_color(o, ki_col(color), 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(o, 1, 0);
    lv_obj_clear_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    return o;
}

/** Green lightning bolt drawn from small rectangles (no emoji font needed). */
static lv_obj_t *build_bolt(lv_obj_t *bar)
{
    lv_obj_t *bolt = lv_obj_create(bar);
    lv_obj_remove_style_all(bolt);
    lv_obj_set_size(bolt, 8, 12);
    lv_obj_align(bolt, LV_ALIGN_TOP_RIGHT, -50, 5);
    lv_obj_set_style_bg_opa(bolt, LV_OPA_TRANSP, 0);
    lv_obj_clear_flag(bolt, LV_OBJ_FLAG_SCROLLABLE);
    /* Zigzag silhouette approximating ⚡ */
    sbar_block(bolt, 3, 0, 4, 3, KI_C_GREEN);
    sbar_block(bolt, 1, 3, 5, 2, KI_C_GREEN);
    sbar_block(bolt, 0, 5, 5, 2, KI_C_GREEN);
    sbar_block(bolt, 2, 7, 5, 2, KI_C_GREEN);
    sbar_block(bolt, 1, 9, 4, 3, KI_C_GREEN);
    lv_obj_add_flag(bolt, LV_OBJ_FLAG_HIDDEN);
    return bolt;
}

/** Classic Wi-Fi fan: three nested arcs + center dot (not a face/mascot). */
static void build_wifi_icon(ki_sbar_t *sb, lv_obj_t *bar)
{
    lv_obj_t *box = lv_obj_create(bar);
    lv_obj_remove_style_all(box);
    lv_obj_set_pos(box, 236, 3);
    lv_obj_set_size(box, 18, 16);
    lv_obj_set_style_bg_opa(box, LV_OPA_TRANSP, 0);
    lv_obj_clear_flag(box, LV_OBJ_FLAG_SCROLLABLE);

    /* Approximate arcs with short horizontal bars that widen upward. */
    sb->wifi_arcs[0] = sbar_block(box, 1, 2, 16, 2, 0xFFFFFF);
    lv_obj_set_style_radius(sb->wifi_arcs[0], 2, 0);
    sb->wifi_arcs[1] = sbar_block(box, 3, 6, 12, 2, 0xFFFFFF);
    lv_obj_set_style_radius(sb->wifi_arcs[1], 2, 0);
    sb->wifi_arcs[2] = sbar_block(box, 5, 10, 8, 2, 0xFFFFFF);
    lv_obj_set_style_radius(sb->wifi_arcs[2], 2, 0);
    sb->wifi_dot = sbar_block(box, 7, 13, 4, 3, 0xFFFFFF);
    lv_obj_set_style_radius(sb->wifi_dot, LV_RADIUS_CIRCLE, 0);
}

lv_obj_t *ki_ui_status_bar(lv_obj_t *parent, KI_VIEW_E view)
{
    ki_sbar_t *sb = &s_bars[view];

    lv_obj_t *bar = lv_obj_create(parent);
    lv_obj_remove_style_all(bar);
    lv_obj_set_pos(bar, 0, 0);
    lv_obj_set_size(bar, KI_SCREEN_W, KI_STATUS_H);
    lv_obj_set_style_bg_color(bar, ki_col(KI_C_STATUS), 0);
    lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
    lv_obj_clear_flag(bar, LV_OBJ_FLAG_SCROLLABLE);

    sb->bar = bar;
    sb->clock = status_label(bar, KI_FONT_BODY, 0xFFFFFF);
    lv_label_set_text(sb->clock, "--:--");
    lv_obj_set_pos(sb->clock, 6, 5);

    sb->title = status_label(bar, KI_FONT_BODY, 0xFFFFFF);
    lv_label_set_text(sb->title, s_titles[view][0] ? s_titles[view] : "");
    lv_obj_set_pos(sb->title, 58, 5);

    sb->now_playing = lv_label_create(bar);
    lv_obj_set_style_text_font(sb->now_playing, KI_FONT_SMALL, 0);
    lv_obj_set_style_text_color(sb->now_playing, ki_col(0xFFFFFF), 0);
    lv_obj_set_width(sb->now_playing, 114);
    lv_obj_set_pos(sb->now_playing, 116, 5);
    lv_label_set_long_mode(sb->now_playing, LV_LABEL_LONG_SCROLL_CIRCULAR);
    lv_label_set_text(sb->now_playing, "");
    lv_obj_add_flag(sb->now_playing, LV_OBJ_FLAG_HIDDEN);

    build_wifi_icon(sb, bar);

    /* Battery: body, fill, nub, percent, charging bolt. */
    sb->bat_body = lv_obj_create(bar);
    lv_obj_remove_style_all(sb->bat_body);
    lv_obj_set_pos(sb->bat_body, 296, 6);
    lv_obj_set_size(sb->bat_body, 20, 10);
    lv_obj_set_style_border_width(sb->bat_body, 1, 0);
    lv_obj_set_style_border_color(sb->bat_body, ki_col(0xFFFFFF), 0);
    lv_obj_set_style_border_opa(sb->bat_body, LV_OPA_80, 0);
    lv_obj_set_style_radius(sb->bat_body, 2, 0);

    sb->bat_fill = lv_obj_create(sb->bat_body);
    lv_obj_remove_style_all(sb->bat_fill);
    lv_obj_set_pos(sb->bat_fill, 1, 1);
    lv_obj_set_size(sb->bat_fill, 10, 6);
    lv_obj_set_style_bg_color(sb->bat_fill, ki_col(KI_C_GREEN), 0);
    lv_obj_set_style_bg_opa(sb->bat_fill, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(sb->bat_fill, 1, 0);

    sb->bat_nub = lv_obj_create(bar);
    lv_obj_remove_style_all(sb->bat_nub);
    lv_obj_set_pos(sb->bat_nub, 316, 9);
    lv_obj_set_size(sb->bat_nub, 2, 4);
    lv_obj_set_style_bg_color(sb->bat_nub, ki_col(0xFFFFFF), 0);
    lv_obj_set_style_bg_opa(sb->bat_nub, LV_OPA_80, 0);
    lv_obj_set_style_radius(sb->bat_nub, 1, 0);

    sb->bat_pct = status_label(bar, KI_FONT_SMALL, 0xFFFFFF);
    lv_label_set_text(sb->bat_pct, "---");
    lv_obj_align(sb->bat_pct, LV_ALIGN_TOP_RIGHT, -26, 5);

    sb->bolt = build_bolt(bar);

    s_bar_used[view] = true;
    return bar;
}

void ki_ui_set_title(const char *title)
{
    if (title == NULL) {
        return;
    }
    snprintf(s_titles[s_current], sizeof(s_titles[s_current]), "%s", title);
    if (s_bar_used[s_current]) {
        lv_label_set_text(s_bars[s_current].title, title);
    }
}

void ki_ui_status_refresh(void)
{
    uint8_t pct      = ki_board_battery_percent();
    bool    charging = ki_board_battery_charging();
    netmgr_status_e net = NETMGR_LINK_DOWN;
    netmgr_conn_get(NETCONN_AUTO, NETCONN_CMD_STATUS, &net);
    bool linked = (net == NETMGR_LINK_UP);
    tuya_iot_client_t *iot = tuya_iot_client_get();
    bool need_pair = (iot == NULL) || !tuya_iot_activated(iot);

    char clk_buf[8];
    POSIX_TM_S tm;
    memset(&tm, 0, sizeof(tm));
    if (tal_time_get_local_time_custom(0, &tm) == OPRT_OK && tm.tm_year >= 120) {
        snprintf(clk_buf, sizeof(clk_buf), "%02d:%02d", tm.tm_hour, tm.tm_min);
    } else {
        snprintf(clk_buf, sizeof(clk_buf), "--:--");
    }

    for (int i = 0; i < KI_BAR_COUNT; i++) {
        if (!s_bar_used[i]) {
            continue;
        }
        ki_sbar_t *sb = &s_bars[i];
        if (sb->clock) {
            lv_label_set_text(sb->clock, clk_buf);
        }

        uint32_t color = KI_C_GREEN;
        if (pct < 30) {
            color = KI_C_RED;
        } else if (pct < 60) {
            color = KI_C_YELLOW;
        }
        lv_obj_set_style_bg_color(sb->bat_fill, ki_col(color), 0);
        int w = pct <= 5 ? 1 : (int)((pct * 14) / 100);
        if (w < 1) {
            w = 1;
        }
        if (w > 14) {
            w = 14;
        }
        lv_obj_set_width(sb->bat_fill, w);

        char buf[8];
        snprintf(buf, sizeof(buf), "%u", (unsigned)pct);
        lv_label_set_text(sb->bat_pct, buf);

        if (charging) {
            lv_obj_clear_flag(sb->bolt, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(sb->bolt, LV_OBJ_FLAG_HIDDEN);
        }

        lv_opa_t opa = linked ? LV_OPA_COVER : LV_OPA_30;
        for (int a = 0; a < 3; a++) {
            lv_obj_set_style_bg_color(sb->wifi_arcs[a], ki_col(0xFFFFFF), 0);
            lv_obj_set_style_bg_opa(sb->wifi_arcs[a], opa, 0);
        }
        lv_obj_set_style_bg_color(sb->wifi_dot, ki_col(0xFFFFFF), 0);
        lv_obj_set_style_bg_opa(sb->wifi_dot, opa, 0);

        if (sb->now_playing == NULL) {
            continue;
        }
        if (s_np_shown[0]) {
            lv_label_set_text(sb->now_playing, s_np_shown);
            lv_obj_clear_flag(sb->now_playing, LV_OBJ_FLAG_HIDDEN);
        } else if (need_pair) {
            lv_label_set_text(sb->now_playing, KI_PAIR_HINT);
            lv_obj_clear_flag(sb->now_playing, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(sb->now_playing, LV_OBJ_FLAG_HIDDEN);
        }
    }
}

void ki_ui_set_now_playing(const char *title)
{
    if (title == NULL || !title[0]) {
        s_np_clear = 1;
        return;
    }
    snprintf(s_np_pending, sizeof(s_np_pending), "%s", title);
    s_np_dirty = 1;
    s_np_clear = 0;
}

void ki_ui_clear_now_playing(void)
{
    s_np_clear = 1;
}

void ki_ui_wifi_ssid(char *out, size_t n)
{
    if (out == NULL || n == 0) {
        return;
    }
    out[0] = '\0';
#if defined(ENABLE_WIFI) && (ENABLE_WIFI == 1)
    {
        netconn_wifi_info_t info;
        memset(&info, 0, sizeof(info));
        if (netmgr_conn_get(NETCONN_WIFI, NETCONN_CMD_SSID_PSWD, &info) == OPRT_OK && info.ssid[0]) {
            snprintf(out, n, "%s", info.ssid);
        }
    }
#endif
}

void ki_ui_apply_theme(void)
{
    for (int i = 0; i < KI_BAR_COUNT; i++) {
        if (!s_bar_used[i]) {
            continue;
        }
        ki_sbar_t *sb = &s_bars[i];
        lv_obj_set_style_bg_color(sb->bar, ki_col(KI_C_STATUS), 0);
        lv_obj_set_style_text_color(sb->title, ki_col(0xFFFFFF), 0);
    }
    for (int v = 0; v < KI_VIEW_COUNT; v++) {
        if (s_views[v] && s_views[v]->scr) {
            lv_obj_set_style_bg_color(s_views[v]->scr, ki_col(KI_C_BG), 0);
        }
    }
    if (s_views[s_current] && s_views[s_current]->on_enter) {
        s_views[s_current]->on_enter();
    }
    ki_ui_status_refresh();
}

bool ki_ui_cloud_online(void)
{
    return s_cloud_online != 0;
}

void ki_ui_ensure_hold_mode(void)
{
    AI_CHAT_MODE_E mode = AI_CHAT_MODE_HOLD;
    if (ai_mode_get_curr_mode(&mode) == OPRT_OK && mode != AI_CHAT_MODE_HOLD) {
        PR_NOTICE("ki_ui: switching AI chat mode %d -> HOLD for K5 PTT", (int)mode);
        ai_mode_switch(AI_CHAT_MODE_HOLD);
    }
}

void ki_ui_set_cloud_online(bool online)
{
    s_cloud_online = online ? 1U : 0U;
}

lv_obj_t *ki_ui_hint(lv_obj_t *parent, const char *text, int y)
{
    lv_obj_t *h = status_label(parent, KI_FONT_SMALL, KI_C_DIM);
    lv_label_set_text(h, text);
    lv_obj_set_width(h, KI_SCREEN_W - 16);
    lv_obj_set_style_text_align(h, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_pos(h, 8, y);
    return h;
}

lv_obj_t *ki_ui_card(lv_obj_t *parent, int x, int y, int w, int h, uint32_t bg, uint32_t border)
{
    lv_obj_t *c = lv_obj_create(parent);
    lv_obj_remove_style_all(c);
    lv_obj_set_pos(c, x, y);
    lv_obj_set_size(c, w, h);
    lv_obj_set_style_bg_color(c, ki_col(bg), 0);
    lv_obj_set_style_bg_opa(c, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(c, 8, 0);
    lv_obj_set_style_border_width(c, border ? 1 : 0, 0);
    lv_obj_set_style_border_color(c, ki_col(border), 0);
    lv_obj_set_style_pad_all(c, 0, 0);
    lv_obj_clear_flag(c, LV_OBJ_FLAG_SCROLLABLE);
    return c;
}

/* ---- screen manager ---- */

void ki_ui_register(KI_VIEW_E view, const KI_VIEW_DESC_T *desc)
{
    if (view < 0 || view >= KI_VIEW_COUNT) {
        return;
    }
    s_views[view] = desc;
}

static uint8_t led_guide_for_view(KI_VIEW_E view)
{
    switch (view) {
    case KI_VIEW_SPLASH:
        return 0;
    case KI_VIEW_HOME:
        /* Home: K6 confirm/open task, K5 green blink for hold-to-talk; no back. */
        return KI_LED_GUIDE_CONFIRM | KI_LED_GUIDE_VOICE;
    case KI_VIEW_TASK:
    case KI_VIEW_CHAT:
        /* Task detail & chat: K1 back (white), K6 confirm (pink), K5 voice (green blink). */
        return KI_LED_GUIDE_BACK | KI_LED_GUIDE_CONFIRM | KI_LED_GUIDE_VOICE;
    default:
        /* Dock, settings, games, calendar, weather, todo: K1 back + K6 confirm. */
        return KI_LED_GUIDE_BACK | KI_LED_GUIDE_CONFIRM;
    }
}

static const char *view_title(KI_VIEW_E view)
{
    switch (view) {
    case KI_VIEW_SPLASH:   return KI_TR("启动中", "Booting");
    case KI_VIEW_HOME:     return KI_TR("主页", "Home");
    case KI_VIEW_TASK:     return KI_TR("任务详情", "Task");
    case KI_VIEW_DOCK:     return KI_TR("程序坞", "Apps");
    case KI_VIEW_SETTINGS: return KI_TR("设置", "Settings");
    case KI_VIEW_CHAT:     return KI_TR("聊天", "Chat");
    case KI_VIEW_SNAKE:    return KI_TR("贪吃蛇", "Snake");
    case KI_VIEW_2048:     return "2048";
    case KI_VIEW_CALENDAR: return KI_TR("日历", "Calendar");
    case KI_VIEW_WEATHER:  return KI_TR("天气", "Weather");
    case KI_VIEW_POOL:     return KI_TR("台球", "Pool");
    case KI_VIEW_TODO:     return KI_TR("待办", "Todo");
    default:               return s_views[view] && s_views[view]->title ? s_views[view]->title : "";
    }
}

void ki_ui_show(KI_VIEW_E view)
{
    if (view < 0 || view >= KI_VIEW_COUNT || s_views[view] == NULL) {
        return;
    }
    s_current = view;
    lv_screen_load(s_views[view]->scr);
    ki_ui_set_title(view_title(view));
    if (s_views[view]->on_enter) {
        s_views[view]->on_enter();
    }
    ki_leds_set_guide(led_guide_for_view(view));
    ki_ui_status_refresh();
}

KI_VIEW_E ki_ui_current(void)
{
    return s_current;
}

/* ---- splash ---- */

static void splash_boot_cb(lv_timer_t *t)
{
    lv_timer_delete(t);
    ki_ui_show(KI_VIEW_HOME);
}

static void splash_tick_cb(lv_timer_t *t)
{
    if (s_splash_bar == NULL) {
        lv_timer_delete(t);
        return;
    }
    int32_t v = lv_bar_get_value(s_splash_bar) + 4;
    if (v >= 100) {
        v = 100;
        lv_timer_delete(t);
        s_splash_bar_timer = NULL;
    }
    lv_bar_set_value(s_splash_bar, v, LV_ANIM_OFF);
}

static void splash_create(void)
{
    s_splash = ki_ui_screen_create();

    lv_obj_t *bg = lv_obj_create(s_splash);
    lv_obj_remove_style_all(bg);
    lv_obj_set_size(bg, KI_SCREEN_W, KI_SCREEN_H);
    lv_obj_set_style_bg_color(bg, ki_col(KI_C_BG), 0);
    lv_obj_set_style_bg_opa(bg, LV_OPA_COVER, 0);

    /* Accent disc with the dog head inside it. */
    lv_obj_t *disc = lv_obj_create(s_splash);
    lv_obj_remove_style_all(disc);
    lv_obj_set_size(disc, 92, 92);
    lv_obj_align(disc, LV_ALIGN_CENTER, 0, -24);
    lv_obj_set_style_radius(disc, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(disc, ki_col(KI_C_STATUS), 0);
    lv_obj_set_style_bg_opa(disc, LV_OPA_COVER, 0);

    s_splash_head = lv_image_create(disc);
    lv_image_set_src(s_splash_head, &ki_dog_head_idle);
    lv_image_set_scale(s_splash_head, 200); /* ~78% */
    lv_obj_center(s_splash_head);

    lv_obj_t *name = status_label(s_splash, KI_FONT_BODY, KI_C_TEXT);
    lv_label_set_text(name, KI_TR("Kiro 小狗", "Kiro Dog"));
    lv_obj_align(name, LV_ALIGN_CENTER, 0, 40);

    lv_obj_t *sub = status_label(s_splash, KI_FONT_SMALL, KI_C_DIM);
    lv_label_set_text(sub, KI_TR("千问办公 · 桌面伙伴", "Qwen · Desk Buddy"));
    lv_obj_align(sub, LV_ALIGN_CENTER, 0, 56);

    s_splash_bar = lv_bar_create(s_splash);
    lv_obj_set_size(s_splash_bar, 96, 3);
    lv_obj_align(s_splash_bar, LV_ALIGN_BOTTOM_MID, 0, -24);
    lv_bar_set_range(s_splash_bar, 0, 100);
    lv_obj_set_style_bg_color(s_splash_bar, ki_col(KI_C_LINE), 0);
    lv_obj_set_style_bg_color(s_splash_bar, ki_col(KI_C_PURPLE), LV_PART_INDICATOR);
    lv_obj_set_style_radius(s_splash_bar, 2, 0);
    lv_obj_set_style_radius(s_splash_bar, 2, LV_PART_INDICATOR);

    ki_ui_status_bar(s_splash, KI_VIEW_SPLASH);
    ki_ui_set_title(KI_TR("启动中", "Booting"));
    lv_screen_load(s_splash);

    s_splash_bar_timer = lv_timer_create(splash_tick_cb, 40, NULL);
    lv_timer_create(splash_boot_cb, 1100, NULL);
}

/* ---- input pump ---- */

static void input_pump_cb(lv_timer_t *t)
{
    (void)t;

    /* Drive LED marquee / ripple at ~60 Hz (housekeeping is too slow). */
    ki_leds_tick(lv_tick_get());

    KI_EVENT_T ev;
    while (ki_board_poll_event(&ev)) {
        if (ev.type == KI_EVT_KEY_DOWN && ev.id <= KI_EVT_ID_ENC) {
            ki_leds_key_flash(ev.id);
        }
        /* Pool needs the real press and release: hold charges, release shoots.
         * Other screens still see a short click, or a long press. */
        if (ev.type == KI_EVT_KEY_DOWN && ev.id == KI_EVT_ID_ENC) {
            s_enc_down = true;
            if (s_current == KI_VIEW_POOL && s_views[s_current] && s_views[s_current]->on_event) {
                s_views[s_current]->on_event(&ev);
            }
            continue;
        }
        if (ev.type == KI_EVT_KEY_LONG && ev.id == KI_EVT_ID_ENC) {
            if (s_current == KI_VIEW_POOL) {
                continue;
            }
            s_enc_down = false;
            /* fall through to dispatch as an encoder long press */
        }
        if (ev.type == KI_EVT_KEY_UP && ev.id == KI_EVT_ID_ENC) {
            if (s_current == KI_VIEW_POOL && s_views[s_current] && s_views[s_current]->on_event) {
                s_enc_down = false;
                s_views[s_current]->on_event(&ev);
                continue;
            }
            if (s_enc_down) {
                s_enc_down = false;
                KI_EVENT_T click = {.type = KI_EVT_KEY_DOWN, .id = KI_EVT_ID_ENC, .delta = 0};
                if (s_views[s_current] && s_views[s_current]->on_event) {
                    s_views[s_current]->on_event(&click);
                }
            }
            continue;
        }
        if (s_views[s_current] && s_views[s_current]->on_event) {
            s_views[s_current]->on_event(&ev);
        }
    }

    ki_chat_msg_t msg;
    while (chat_pop(&msg)) {
        ki_chat_receive(msg.who, msg.text, msg.len, msg.new_bubble);
    }

    /* Office ASR text is consumed on every non-chat screen. The task detail
     * asks its selected session and shows bubbles; the home screen has no
     * selected session, so it asks the most recent one instead. */
    if (s_current != KI_VIEW_CHAT) {
        char text[KI_OFFICE_MSG_LEN];
        while (office_pop(text, sizeof(text))) {
            if (s_current == KI_VIEW_TASK) {
                ki_taskview_voice_text(text);
            } else {
                ki_qianwen_ask_latest(text, (uint16_t)strlen(text));
                if (s_current == KI_VIEW_HOME) {
                    ki_home_office_sent(text);
                }
            }
        }
    }

    /* Markdown answers are up to 1.2 KB: keep this out of the LVGL task stack
     * (single-threaded here, so a static buffer is safe). */
    static char ans[KI_ANS_LEN_MAX];
    bool ok;
    while (ki_qianwen_answer_pop(ans, sizeof(ans), &ok)) {
        if (s_current == KI_VIEW_TASK) {
            ki_taskview_voice_answer(ans, ok);
        } else if (s_current == KI_VIEW_HOME) {
            ki_home_office_answer(ans, ok);
        }
        /* Other screens: the ASR text was still delivered, answer not shown. */
    }
}

static void housekeeping_cb(lv_timer_t *t)
{
    static uint32_t last;
    uint32_t now = lv_tick_get();

    if (ki_theme_poll_request()) {
        ki_ui_apply_theme();
    }

    if (s_np_clear) {
        s_np_clear = 0;
        s_np_dirty = 0;
        s_np_shown[0] = '\0';
        s_np_pending[0] = '\0';
    } else if (s_np_dirty) {
        s_np_dirty = 0;
        snprintf(s_np_shown, sizeof(s_np_shown), "%s", s_np_pending);
    }

    ki_ui_status_refresh();

    if (s_views[s_current] && s_views[s_current]->on_tick) {
        s_views[s_current]->on_tick(now);
    }

    /* Pull the newest BFF snapshot (does nothing until the version changes). */
    ki_tasks_refresh();

    if ((uint32_t)(now - last) >= 500U) {
        last = now;
        if (s_current == KI_VIEW_HOME) {
            ki_home_refresh_tasks();
        }
    }
}

void ki_ui_init(void)
{
    ki_lang_init();
    ki_theme_init();
    ki_todo_init();

    lv_obj_t *act = lv_screen_active();
    if (act) {
        lv_obj_set_style_bg_color(act, ki_col(KI_C_BG), 0);
    }

    ki_home_init();
    ki_taskview_init();
    ki_dock_init();
    ki_chat_init();
    ki_snake_init();
    ki_game2048_init();
    ki_calendar_init();
    ki_weather_init();
    ki_pool_init();
    ki_todo_view_init();

    splash_create();

    lv_timer_create(input_pump_cb, 16, NULL);
    lv_timer_create(housekeeping_cb, 500, NULL);
}
