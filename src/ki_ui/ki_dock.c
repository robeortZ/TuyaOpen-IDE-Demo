/**
 * @file ki_dock.c
 * @brief Program dock (设置 / 聊天 / 游戏 / 日历 / 天气) and the settings screen.
 */

#include <stdio.h>
#include <string.h>

#include "ki_ui.h"
#include "ki_theme.h"
#include "ki_qianwen.h"
#include "ki_leds.h"
#include "ai_chat_main.h"
#include "tuya_iot.h"


/* ---- dock ---- */

#define DOCK_N      8
#define DOCK_CARD_W 88
#define DOCK_CARD_H 58
#define DOCK_GAP_X  10
#define DOCK_GAP_Y  4

static lv_obj_t *s_dock_scr;
static lv_obj_t *s_dock_cards[DOCK_N];
static int       s_dock_sel;

static const char *const s_dock_names[DOCK_N] = {
    "待办", "设置", "聊天", "贪吃蛇", "2048", "日历", "天气", "台球",
};

static const KI_VIEW_E s_dock_views[DOCK_N] = {
    KI_VIEW_TODO, KI_VIEW_SETTINGS, KI_VIEW_CHAT, KI_VIEW_SNAKE,
    KI_VIEW_2048, KI_VIEW_CALENDAR, KI_VIEW_WEATHER, KI_VIEW_POOL,
};

static void dock_row_style(int i)
{
    lv_obj_t *c = s_dock_cards[i];
    lv_obj_set_style_bg_color(c, ki_col(i == s_dock_sel ? KI_C_SEL : KI_C_CARD), 0);
    lv_obj_set_style_border_width(c, i == s_dock_sel ? 1 : 0, 0);
    if (i == s_dock_sel) {
        lv_obj_set_style_border_color(c, ki_col(KI_C_PURPLE), 0);
    }
}

static void icon_block(lv_obj_t *parent, int x, int y, int w, int h, uint32_t color)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_pos(o, x, y);
    lv_obj_set_size(o, w, h);
    lv_obj_set_style_bg_color(o, ki_col(color), 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(o, 2, 0);
}

static void icon_knob(lv_obj_t *parent, int x, int y)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_pos(o, x, y);
    lv_obj_set_size(o, 6, 6);
    lv_obj_set_style_bg_color(o, ki_col(KI_C_PURPLE), 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(o, LV_RADIUS_CIRCLE, 0);
}

static lv_obj_t *icon_box(lv_obj_t *card)
{
    lv_obj_t *box = lv_obj_create(card);
    lv_obj_remove_style_all(box);
    lv_obj_set_size(box, 40, 32);
    lv_obj_set_pos(box, 24, 2);
    lv_obj_set_style_bg_opa(box, LV_OPA_TRANSP, 0);
    lv_obj_clear_flag(box, LV_OBJ_FLAG_SCROLLABLE);
    return box;
}

static void build_settings_icon(lv_obj_t *card)
{
    lv_obj_t *box = icon_box(card);
    for (int i = 0; i < 3; i++) {
        icon_block(box, 4, 4 + i * 8, 32, 3, KI_C_DIM);
    }
    icon_knob(box, 14, 2);
    icon_knob(box, 24, 10);
    icon_knob(box, 9, 18);
}

static void build_chat_icon(lv_obj_t *card)
{
    lv_obj_t *box = icon_box(card);
    lv_obj_t *b = lv_obj_create(box);
    lv_obj_remove_style_all(b);
    lv_obj_set_pos(b, 6, 6);
    lv_obj_set_size(b, 28, 18);
    lv_obj_set_style_border_width(b, 2, 0);
    lv_obj_set_style_border_color(b, ki_col(KI_C_DIM), 0);
    lv_obj_set_style_radius(b, 5, 0);
    for (int i = 0; i < 3; i++) {
        lv_obj_t *d = lv_obj_create(box);
        lv_obj_remove_style_all(d);
        lv_obj_set_pos(d, 13 + i * 6, 12);
        lv_obj_set_size(d, 4, 4);
        lv_obj_set_style_bg_color(d, ki_col(KI_C_DIM), 0);
        lv_obj_set_style_bg_opa(d, LV_OPA_COVER, 0);
        lv_obj_set_style_radius(d, LV_RADIUS_CIRCLE, 0);
    }
}

static void build_snake_icon(lv_obj_t *card)
{
    lv_obj_t *box = icon_box(card);
    static const uint8_t pts[5][2] = {{4, 20}, {10, 20}, {10, 13}, {17, 13}, {17, 6}};
    for (int i = 0; i < 5; i++) {
        icon_block(box, pts[i][0], pts[i][1], 6, 6, KI_C_GREEN);
    }
    icon_block(box, 26, 4, 6, 6, KI_C_RED);
    lv_obj_set_style_radius(lv_obj_get_child(box, (int32_t)lv_obj_get_child_count(box) - 1),
                            LV_RADIUS_CIRCLE, 0);
}

static void build_2048_icon(lv_obj_t *card)
{
    lv_obj_t *box = icon_box(card);
    static const uint32_t cells[4] = {0xF2E0C8, 0xE8B84A, 0xE07A3D, 0x3CB371};
    for (int i = 0; i < 4; i++) {
        icon_block(box, 4 + (i % 2) * 16, 2 + (i / 2) * 14, 14, 12, cells[i]);
        lv_obj_set_style_radius(lv_obj_get_child(box, (int32_t)lv_obj_get_child_count(box) - 1), 3, 0);
    }
}

static void build_calendar_icon(lv_obj_t *card)
{
    lv_obj_t *box = icon_box(card);
    icon_block(box, 6, 4, 28, 24, KI_C_CARD);
    lv_obj_t *top = lv_obj_get_child(box, 0);
    lv_obj_set_style_border_width(top, 1, 0);
    lv_obj_set_style_border_color(top, ki_col(KI_C_PURPLE), 0);
    lv_obj_set_style_radius(top, 3, 0);
    icon_block(box, 6, 4, 28, 6, KI_C_PURPLE);
    for (int i = 0; i < 3; i++) {
        icon_block(box, 10 + i * 7, 14, 4, 4, KI_C_DIM);
    }
}

static void build_weather_icon(lv_obj_t *card)
{
    lv_obj_t *box = icon_box(card);
    icon_block(box, 18, 4, 14, 14, KI_C_YELLOW);
    lv_obj_set_style_radius(lv_obj_get_child(box, 0), LV_RADIUS_CIRCLE, 0);
    icon_block(box, 6, 12, 22, 12, 0xD8E8F5);
    lv_obj_set_style_radius(lv_obj_get_child(box, 1), 6, 0);
}

static void build_pool_icon(lv_obj_t *card)
{
    lv_obj_t *box = icon_box(card);
    icon_block(box, 4, 10, 32, 16, 0x1F7A45);
    lv_obj_set_style_radius(lv_obj_get_child(box, 0), 3, 0);
    icon_block(box, 8, 14, 6, 6, 0xF7F4EE);
    lv_obj_set_style_radius(lv_obj_get_child(box, 1), LV_RADIUS_CIRCLE, 0);
    icon_block(box, 18, 13, 6, 6, 0x1A1A1A);
    lv_obj_set_style_radius(lv_obj_get_child(box, 2), LV_RADIUS_CIRCLE, 0);
    icon_block(box, 26, 15, 6, 6, 0xE23B3B);
    lv_obj_set_style_radius(lv_obj_get_child(box, 3), LV_RADIUS_CIRCLE, 0);
}

static void build_todo_icon(lv_obj_t *card)
{
    lv_obj_t *box = icon_box(card);
    icon_block(box, 6, 3, 28, 26, 0xFFF6EB);
    lv_obj_t *pg = lv_obj_get_child(box, 0);
    lv_obj_set_style_border_width(pg, 1, 0);
    lv_obj_set_style_border_color(pg, ki_col(0xE87A2E), 0);
    lv_obj_set_style_radius(pg, 4, 0);
    for (int i = 0; i < 3; i++) {
        icon_block(box, 10, 8 + i * 7, 4, 4, 0xE87A2E);
        icon_block(box, 17, 9 + i * 7, 13, 2, 0x6B4423);
    }
}

static void (*const s_icon_builders[DOCK_N])(lv_obj_t *) = {
    build_todo_icon, build_settings_icon, build_chat_icon, build_snake_icon,
    build_2048_icon, build_calendar_icon, build_weather_icon, build_pool_icon,
};

static void dock_enter_sel(void)
{
    ki_ui_show(s_dock_views[s_dock_sel]);
}

static void dock_on_enter(void)
{
    for (int i = 0; i < DOCK_N; i++) {
        dock_row_style(i);
    }
}

static void dock_on_event(const KI_EVENT_T *ev)
{
    if (ev->type == KI_EVT_ENCODER) {
        s_dock_sel = (s_dock_sel + (ev->delta > 0 ? 1 : DOCK_N - 1)) % DOCK_N;
        for (int i = 0; i < DOCK_N; i++) {
            dock_row_style(i);
        }
        return;
    }
    if (ev->type == KI_EVT_KEY_LONG && ev->id == KI_EVT_ID_ENC) {
        ki_ui_show(KI_VIEW_HOME);
        return;
    }
    if (ev->type == KI_EVT_KEY_DOWN && ev->id == 0) {
        ki_ui_show(KI_VIEW_HOME);
        return;
    }
    if (ev->type == KI_EVT_KEY_DOWN && (ev->id == 5 || ev->id == KI_EVT_ID_ENC)) {
        dock_enter_sel();
    }
}

static void build_dock(void)
{
    s_dock_scr = ki_ui_screen_create();
    ki_ui_status_bar(s_dock_scr, KI_VIEW_DOCK);

    int total_w = DOCK_CARD_W * 3 + DOCK_GAP_X * 2;
    int x0 = (KI_SCREEN_W - total_w) / 2;
    int y0 = KI_STATUS_H + 4;

    for (int i = 0; i < DOCK_N; i++) {
        int col = i % 3;
        int row = i / 3;
        lv_obj_t *c = ki_ui_card(s_dock_scr,
                                 x0 + col * (DOCK_CARD_W + DOCK_GAP_X),
                                 y0 + row * (DOCK_CARD_H + DOCK_GAP_Y),
                                 DOCK_CARD_W, DOCK_CARD_H, KI_C_CARD, 0);
        s_dock_cards[i] = c;
        s_icon_builders[i](c);

        lv_obj_t *l = lv_label_create(c);
        lv_obj_set_style_text_font(l, KI_FONT_BODY, 0);
        lv_obj_set_style_text_color(l, ki_col(KI_C_TEXT), 0);
        lv_label_set_text(l, s_dock_names[i]);
        lv_obj_align(l, LV_ALIGN_BOTTOM_MID, 0, -6);
    }

    ki_ui_hint(s_dock_scr, "旋钮切换 · K6 进入 · K1 返回", 214);
}

/* ---- settings ---- */

#define SET_ROW_H 26
#define SET_ROW_GAP 2

typedef struct {
    const char *name;
    uint8_t     type; /* 0 range, 1 info, 2 action, 3 theme, 4 rgb, 5 bff url, 6 qw toggle */
    int         value;
    int         max;
} ki_set_item_t;

static ki_set_item_t s_items[] = {
    {"音量", 0, 70, 100},
    {"亮度", 0, 100, 100},
    {"主题", 3, 0, 0},
    {"键盘灯", 4, 0, 0},
    {"千问办公", 6, 0, 0},
    {"千问服务器", 5, 0, 0},
    {"关于", 1, 0, 0},
    {"重新配网", 2, 0, 0},
};
#define SET_COUNT (int)(sizeof(s_items) / sizeof(s_items[0]))

static lv_obj_t *s_set_scr;
static lv_obj_t *s_set_list;
static lv_obj_t *s_set_rows[SET_COUNT];
static lv_obj_t *s_set_vals[SET_COUNT];
static lv_obj_t *s_set_bars[SET_COUNT];
static int       s_set_sel;
static bool      s_set_editing;
static uint32_t  s_set_confirm_until;
static lv_obj_t *s_dim_overlay;

/* BFF URL editor: knob edits one IPv4 octet; K6 advances; port stays fixed. */
static bool    s_bff_edit;
static int     s_bff_field; /* 0..3 octet being edited */
static int     s_bff_oct[4];
static int     s_bff_port; /* loaded from URL, not user-editable */

static void bff_load_fields(void)
{
    char url[96];
    unsigned a = 192, b = 168, c = 1, d = 1, p = 3000;
    ki_qianwen_get_url(url, sizeof(url));
    if (sscanf(url, "http://%u.%u.%u.%u:%u", &a, &b, &c, &d, &p) < 4 &&
        sscanf(url, "https://%u.%u.%u.%u:%u", &a, &b, &c, &d, &p) < 4) {
        a = 192;
        b = 168;
        c = 1;
        d = 1;
        p = 3000;
    }
    s_bff_oct[0] = (int)(a > 255 ? 255 : a);
    s_bff_oct[1] = (int)(b > 255 ? 255 : b);
    s_bff_oct[2] = (int)(c > 255 ? 255 : c);
    s_bff_oct[3] = (int)(d > 255 ? 255 : d);
    s_bff_port   = (int)(p > 65535 ? 65535 : (p == 0 ? 3000 : p));
    s_bff_field  = 0;
}

static void bff_format(char *buf, size_t n)
{
    if (s_bff_edit) {
        /* Bracket the active octet so the user sees which field the knob edits. */
        char parts[4][12];
        for (int i = 0; i < 4; i++) {
            if (i == s_bff_field) {
                snprintf(parts[i], sizeof(parts[i]), "[%d]", s_bff_oct[i]);
            } else {
                snprintf(parts[i], sizeof(parts[i]), "%d", s_bff_oct[i]);
            }
        }
        snprintf(buf, n, "%s.%s.%s.%s", parts[0], parts[1], parts[2], parts[3]);
    } else {
        char ep[40];
        ki_qianwen_get_endpoint(ep, sizeof(ep));
        if (ep[0]) {
            snprintf(buf, n, "%s ›", ep);
        } else {
            snprintf(buf, n, "未配置 ›");
        }
    }
}

static bool bff_save(void)
{
    char url[64];
    snprintf(url, sizeof(url), "http://%d.%d.%d.%d:%d", s_bff_oct[0], s_bff_oct[1],
             s_bff_oct[2], s_bff_oct[3], s_bff_port);
    return ki_qianwen_set_url(url);
}

static void settings_update_dim(uint8_t percent)
{
    if (percent > 100U) {
        percent = 100U;
    }
    if (s_dim_overlay == NULL) {
        s_dim_overlay = lv_obj_create(lv_layer_top());
        lv_obj_remove_style_all(s_dim_overlay);
        lv_obj_set_pos(s_dim_overlay, 0, 0);
        lv_obj_set_size(s_dim_overlay, KI_SCREEN_W, KI_SCREEN_H);
        lv_obj_set_style_bg_color(s_dim_overlay, lv_color_black(), 0);
        lv_obj_set_style_border_width(s_dim_overlay, 0, 0);
        lv_obj_set_style_radius(s_dim_overlay, 0, 0);
        lv_obj_set_style_pad_all(s_dim_overlay, 0, 0);
        lv_obj_clear_flag(s_dim_overlay, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_clear_flag(s_dim_overlay, LV_OBJ_FLAG_CLICKABLE);
    }

    lv_obj_set_style_bg_opa(s_dim_overlay,
                            (lv_opa_t)(LV_OPA_COVER - (percent * LV_OPA_COVER) / 100U), 0);
}

static void set_row_render(int i)
{
    bool sel = (i == s_set_sel);
    lv_obj_set_style_bg_color(s_set_rows[i], ki_col(sel ? KI_C_SEL : KI_C_CARD), 0);
    lv_obj_set_style_border_width(s_set_rows[i], sel ? 1 : 0, 0);
    if (sel) {
        lv_obj_set_style_border_color(s_set_rows[i], ki_col(KI_C_PURPLE), 0);
    }

    char buf[48];
    const ki_set_item_t *it = &s_items[i];
    if (it->type == 0) {
        snprintf(buf, sizeof(buf), "%d%%", it->value);
        lv_obj_clear_flag(s_set_bars[i], LV_OBJ_FLAG_HIDDEN);
        lv_bar_set_value(s_set_bars[i], it->value, LV_ANIM_OFF);
    } else if (it->type == 1) {
        snprintf(buf, sizeof(buf), "v%s", PROJECT_VERSION);
        lv_obj_add_flag(s_set_bars[i], LV_OBJ_FLAG_HIDDEN);
    } else if (it->type == 3) {
        snprintf(buf, sizeof(buf), "%s", ki_theme_is_dark() ? "暗色 ›" : "亮色 ›");
        lv_obj_add_flag(s_set_bars[i], LV_OBJ_FLAG_HIDDEN);
    } else if (it->type == 4) {
        snprintf(buf, sizeof(buf), "%s", ki_leds_get_enabled() ? "开 ›" : "关 ›");
        lv_obj_add_flag(s_set_bars[i], LV_OBJ_FLAG_HIDDEN);
    } else if (it->type == 5) {
        bff_format(buf, sizeof(buf));
        lv_obj_add_flag(s_set_bars[i], LV_OBJ_FLAG_HIDDEN);
    } else if (it->type == 6) {
        snprintf(buf, sizeof(buf), "%s", ki_qianwen_is_enabled() ? "开 ›" : "关 ›");
        lv_obj_add_flag(s_set_bars[i], LV_OBJ_FLAG_HIDDEN);
    } else {
        snprintf(buf, sizeof(buf), "%s", "BLE + AP ›");
        lv_obj_add_flag(s_set_bars[i], LV_OBJ_FLAG_HIDDEN);
    }
    lv_label_set_text(s_set_vals[i], buf);
    lv_obj_set_style_text_color(
        s_set_vals[i],
        ki_col((sel && ((s_set_editing && it->type == 0) || (s_bff_edit && it->type == 5))) ? KI_C_YELLOW
                                                                                          : KI_C_DIM),
        0);
    lv_obj_set_style_text_color(lv_obj_get_child(s_set_rows[i], 0), ki_col(KI_C_TEXT), 0);
}

static void settings_render_all(void)
{
    for (int i = 0; i < SET_COUNT; i++) {
        set_row_render(i);
    }
    if (s_set_rows[s_set_sel]) {
        lv_obj_scroll_to_view(s_set_rows[s_set_sel], LV_ANIM_ON);
    }
}

static void settings_apply(int i)
{
    int v;

    if (s_items[i].type != 0) {
        return;
    }
    v = s_items[i].value;
    if (i == 0) {
        OPERATE_RET rt = ai_chat_set_volume(v);
        PR_NOTICE("ki: settings volume %d%%, rt:%d, readback:%d",
                  v, rt, ai_chat_get_volume());
    } else if (i == 1) {
        uint8_t     pct = (uint8_t)v;
        OPERATE_RET rt  = ki_board_set_brightness(pct);
        settings_update_dim(pct);
        PR_NOTICE("ki: settings brightness %d%%, rt:%d, readback:%u",
                  v, rt, (unsigned)ki_board_get_brightness());
    }
}

static void settings_on_enter(void)
{
    int volume = ai_chat_get_volume();

    s_set_editing = false;
    s_bff_edit = false;
    s_set_confirm_until = 0;
    if (volume < 0) {
        volume = 0;
    } else if (volume > 100) {
        volume = 100;
    }
    s_items[0].value = volume;
    s_items[1].value = ki_board_get_brightness();
    settings_update_dim((uint8_t)s_items[1].value);
    lv_obj_set_style_bg_color(s_set_scr, ki_col(KI_C_BG), 0);
    settings_render_all();
}

static void settings_on_event(const KI_EVENT_T *ev)
{
    if (ev->type == KI_EVT_ENCODER) {
        int step = ev->delta > 0 ? 1 : -1;
        if (s_bff_edit && s_items[s_set_sel].type == 5) {
            int v = s_bff_oct[s_bff_field] + step;
            if (v < 0) {
                v = 255;
            }
            if (v > 255) {
                v = 0;
            }
            s_bff_oct[s_bff_field] = v;
        } else if (s_set_editing && s_items[s_set_sel].type == 0) {
            int v = s_items[s_set_sel].value + step * 5;
            if (v < 0) {
                v = 0;
            }
            if (v > s_items[s_set_sel].max) {
                v = s_items[s_set_sel].max;
            }
            s_items[s_set_sel].value = v;
            settings_apply(s_set_sel);
        } else {
            s_set_sel = (s_set_sel + step + SET_COUNT) % SET_COUNT;
        }
        settings_render_all();
        return;
    }

    if (ev->type == KI_EVT_KEY_LONG && ev->id == KI_EVT_ID_ENC) {
        s_set_editing = false;
        s_bff_edit = false;
        s_set_confirm_until = 0;
        ki_ui_show(KI_VIEW_DOCK);
        return;
    }

    if (ev->type == KI_EVT_KEY_DOWN && ev->id == 0) {
        if (s_bff_edit) {
            s_bff_edit = false;
            settings_render_all();
            return;
        }
        s_set_editing = false;
        s_set_confirm_until = 0;
        ki_ui_show(KI_VIEW_DOCK);
        return;
    }

    if (ev->type == KI_EVT_KEY_DOWN && (ev->id == 5 || ev->id == KI_EVT_ID_ENC)) {
        ki_set_item_t *it = &s_items[s_set_sel];
        if (it->type == 0) {
            s_set_editing = !s_set_editing;
            settings_render_all();
        } else if (it->type == 3) {
            ki_theme_toggle();
            ki_ui_apply_theme();
            settings_render_all();
        } else if (it->type == 4) {
            ki_leds_set_enabled(!ki_leds_get_enabled());
            settings_render_all();
        } else if (it->type == 6) {
            ki_qianwen_set_enabled(!ki_qianwen_is_enabled());
            settings_render_all();
        } else if (it->type == 5) {
            if (!s_bff_edit) {
                bff_load_fields();
                s_bff_edit = true;
                ki_ui_hint(s_set_scr, "旋钮调当前段 · K6 下一段/保存 · K1 取消", 214);
            } else if (s_bff_field < 3) {
                s_bff_field++;
            } else if (bff_save()) {
                s_bff_edit = false;
                ki_ui_hint(s_set_scr, "千问服务器已保存，正在重连…", 214);
            } else {
                ki_ui_hint(s_set_scr, "地址无效，请重试", 214);
            }
            settings_render_all();
        } else if (it->type == 2) {
            uint32_t now = lv_tick_get();
            if (s_set_confirm_until && (int32_t)(now - s_set_confirm_until) < 0) {
                int rt;
                ki_ui_hint(s_set_scr, "正在清除配网信息…", 214);
                PR_NOTICE("ki: settings: re-provision confirmed, tuya_iot_reset()");
                rt = tuya_iot_reset(tuya_iot_client_get());
                PR_NOTICE("ki: tuya_iot_reset rt:%d", rt);
                s_set_confirm_until = 0;
            } else {
                s_set_confirm_until = now + 4000;
                lv_label_set_text(s_set_vals[s_set_sel], "再按一次确认");
            }
        }
    }
}

static void build_settings(void)
{
    s_set_scr = ki_ui_screen_create();
    ki_ui_status_bar(s_set_scr, KI_VIEW_SETTINGS);

    s_set_list = lv_obj_create(s_set_scr);
    lv_obj_remove_style_all(s_set_list);
    lv_obj_set_pos(s_set_list, 0, KI_STATUS_H + 2);
    lv_obj_set_size(s_set_list, KI_SCREEN_W, KI_SCREEN_H - KI_STATUS_H - 26);
    lv_obj_set_scroll_dir(s_set_list, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(s_set_list, LV_SCROLLBAR_MODE_OFF);
    lv_obj_set_style_bg_opa(s_set_list, LV_OPA_TRANSP, 0);

    for (int i = 0; i < SET_COUNT; i++) {
        lv_obj_t *row = ki_ui_card(s_set_list, 12, 2 + i * (SET_ROW_H + SET_ROW_GAP),
                                   296, SET_ROW_H, KI_C_CARD, 0);
        s_set_rows[i] = row;

        lv_obj_t *name = lv_label_create(row);
        lv_obj_set_style_text_font(name, KI_FONT_BODY, 0);
        lv_obj_set_style_text_color(name, ki_col(KI_C_TEXT), 0);
        lv_label_set_text(name, s_items[i].name);
        lv_obj_set_pos(name, 10, 4);

        s_set_vals[i] = lv_label_create(row);
        lv_obj_set_style_text_font(s_set_vals[i], KI_FONT_SMALL, 0);
        lv_obj_set_style_text_color(s_set_vals[i], ki_col(KI_C_DIM), 0);
        lv_label_set_text(s_set_vals[i], "");
        lv_obj_align(s_set_vals[i], LV_ALIGN_TOP_RIGHT, -8, 5);

        s_set_bars[i] = lv_bar_create(row);
        lv_obj_set_pos(s_set_bars[i], 10, 20);
        lv_obj_set_size(s_set_bars[i], 276, 3);
        lv_bar_set_range(s_set_bars[i], 0, 100);
        lv_obj_set_style_bg_color(s_set_bars[i], ki_col(KI_C_LINE), 0);
        lv_obj_set_style_bg_color(s_set_bars[i], ki_col(KI_C_PURPLE), LV_PART_INDICATOR);
        lv_obj_set_style_radius(s_set_bars[i], 2, 0);
        lv_obj_set_style_radius(s_set_bars[i], 2, LV_PART_INDICATOR);
    }

    ki_ui_hint(s_set_scr, "旋钮调值 · K6 确认 · K1 返回", 214);
}

static KI_VIEW_DESC_T s_dock_desc = {
    .scr      = NULL,
    .title    = "程序坞",
    .on_event = dock_on_event,
    .on_enter = dock_on_enter,
    .on_tick  = NULL,
};

static KI_VIEW_DESC_T s_set_desc = {
    .scr      = NULL,
    .title    = "设置",
    .on_event = settings_on_event,
    .on_enter = settings_on_enter,
    .on_tick  = NULL,
};

void ki_dock_init(void)
{
    build_dock();
    build_settings();

    s_dock_desc.scr = s_dock_scr;
    s_set_desc.scr  = s_set_scr;
    ki_ui_register(KI_VIEW_DOCK, &s_dock_desc);
    ki_ui_register(KI_VIEW_SETTINGS, &s_set_desc);
}
