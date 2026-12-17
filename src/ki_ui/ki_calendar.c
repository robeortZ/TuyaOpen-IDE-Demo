/**
 * @file ki_calendar.c
 * @brief Month calendar using the device local clock (cloud-synced when online).
 */

#include <stdio.h>
#include <string.h>

#include "ki_ui.h"
#include "ki_lang.h"
#include "ki_theme.h"
#include "tal_time_service.h"

static lv_obj_t *s_scr;
static lv_obj_t *s_title;
static lv_obj_t *s_grid;
static lv_obj_t *s_wd_lab[7];
static lv_obj_t *s_hint;
static lv_obj_t *s_cells[42];
static int       s_year;
static int       s_month; /* 1..12 */

static int days_in_month(int y, int m)
{
    static const int mdays[] = {0, 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (m == 2) {
        bool leap = ((y % 4 == 0) && (y % 100 != 0)) || (y % 400 == 0);
        return leap ? 29 : 28;
    }
    if (m < 1 || m > 12) {
        return 30;
    }
    return mdays[m];
}

/* Sakamoto: 0=Sunday .. 6=Saturday */
static int weekday(int y, int m, int d)
{
    static int t[] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
    if (m < 3) {
        y -= 1;
    }
    return (y + y / 4 - y / 100 + y / 400 + t[m - 1] + d) % 7;
}

static void redraw(void)
{
    char buf[32];
    snprintf(buf, sizeof(buf), KI_TR("%d 年 %d 月", "%d-%02d"), s_year, s_month);
    lv_label_set_text(s_title, buf);
    lv_obj_set_style_text_color(s_title, ki_col(KI_C_TEXT), 0);

    POSIX_TM_S now = {0};
    tal_time_get_local_time_custom(0, &now);
    int today = (now.tm_year + 1900 == s_year && now.tm_mon + 1 == s_month) ? now.tm_mday : -1;

    int first = weekday(s_year, s_month, 1);
    int dim   = days_in_month(s_year, s_month);

    for (int i = 0; i < 42; i++) {
        int day = i - first + 1;
        if (day < 1 || day > dim) {
            lv_label_set_text(s_cells[i], "");
            lv_obj_set_style_bg_opa(lv_obj_get_parent(s_cells[i]), LV_OPA_TRANSP, 0);
        } else {
            snprintf(buf, sizeof(buf), "%d", day);
            lv_label_set_text(s_cells[i], buf);
            lv_obj_t *cell = lv_obj_get_parent(s_cells[i]);
            if (day == today) {
                lv_obj_set_style_bg_color(cell, ki_col(KI_C_PURPLE), 0);
                lv_obj_set_style_bg_opa(cell, LV_OPA_COVER, 0);
                lv_obj_set_style_text_color(s_cells[i], ki_col(0xFFFFFF), 0);
            } else {
                lv_obj_set_style_bg_opa(cell, LV_OPA_TRANSP, 0);
                lv_obj_set_style_text_color(s_cells[i], ki_col(KI_C_TEXT), 0);
            }
        }
    }
}

static void shift_month(int delta)
{
    s_month += delta;
    if (s_month < 1) {
        s_month = 12;
        s_year--;
    } else if (s_month > 12) {
        s_month = 1;
        s_year++;
    }
    redraw();
}

static void on_enter(void)
{
    static const char *wd_zh[7] = {"日", "一", "二", "三", "四", "五", "六"};
    static const char *wd_en[7] = {"S", "M", "T", "W", "T", "F", "S"};
    const char **wd = ki_lang_is_en() ? wd_en : wd_zh;
    for (int i = 0; i < 7; i++) {
        if (s_wd_lab[i]) {
            lv_label_set_text(s_wd_lab[i], wd[i]);
        }
    }
    if (s_hint) {
        lv_label_set_text(s_hint, KI_TR("旋钮 / K4 K6 换月 · K1 返回", "Knob / K4 K6 Month · K1 Back"));
    }
    POSIX_TM_S tm = {0};
    tal_time_get_local_time_custom(0, &tm);
    s_year  = tm.tm_year + 1900;
    s_month = tm.tm_mon + 1;
    if (s_year < 2020) {
        s_year  = 2026;
        s_month = 3;
    }
    lv_obj_set_style_bg_color(s_scr, ki_col(KI_C_BG), 0);
    redraw();
}

static void on_event(const KI_EVENT_T *ev)
{
    if (ev->type == KI_EVT_KEY_LONG && ev->id == KI_EVT_ID_ENC) {
        ki_ui_show(KI_VIEW_DOCK);
        return;
    }
    if (ev->type == KI_EVT_KEY_DOWN && ev->id == 0) {
        ki_ui_show(KI_VIEW_DOCK);
        return;
    }
    if (ev->type == KI_EVT_ENCODER) {
        shift_month(ev->delta > 0 ? 1 : -1);
        return;
    }
    if (ev->type == KI_EVT_KEY_DOWN && ev->id == 3) {
        shift_month(-1);
    } else if (ev->type == KI_EVT_KEY_DOWN && ev->id == 5) {
        shift_month(1);
    }
}

static void build(void)
{
    s_scr = ki_ui_screen_create();
    ki_ui_status_bar(s_scr, KI_VIEW_CALENDAR);

    s_title = lv_label_create(s_scr);
    lv_obj_set_style_text_font(s_title, KI_FONT_BODY, 0);
    lv_obj_set_style_text_color(s_title, ki_col(KI_C_TEXT), 0);
    lv_label_set_text(s_title, "");
    lv_obj_align(s_title, LV_ALIGN_TOP_MID, 0, KI_STATUS_H + 4);

    static const char *wd[] = {"日", "一", "二", "三", "四", "五", "六"};
    for (int i = 0; i < 7; i++) {
        lv_obj_t *h = lv_label_create(s_scr);
        lv_obj_set_style_text_font(h, KI_FONT_SMALL, 0);
        lv_obj_set_style_text_color(h, ki_col(KI_C_DIM), 0);
        lv_label_set_text(h, wd[i]);
        lv_obj_set_pos(h, 18 + i * 42, KI_STATUS_H + 26);
        s_wd_lab[i] = h;
    }

    s_grid = lv_obj_create(s_scr);
    lv_obj_remove_style_all(s_grid);
    lv_obj_set_pos(s_grid, 8, KI_STATUS_H + 44);
    lv_obj_set_size(s_grid, 304, 150);
    lv_obj_set_style_bg_opa(s_grid, LV_OPA_TRANSP, 0);
    lv_obj_clear_flag(s_grid, LV_OBJ_FLAG_SCROLLABLE);

    for (int i = 0; i < 42; i++) {
        int col = i % 7;
        int row = i / 7;
        lv_obj_t *cell = lv_obj_create(s_grid);
        lv_obj_remove_style_all(cell);
        lv_obj_set_pos(cell, col * 42 + 2, row * 24);
        lv_obj_set_size(cell, 38, 22);
        lv_obj_set_style_radius(cell, 4, 0);
        lv_obj_clear_flag(cell, LV_OBJ_FLAG_SCROLLABLE);

        s_cells[i] = lv_label_create(cell);
        lv_obj_set_style_text_font(s_cells[i], KI_FONT_SMALL, 0);
        lv_obj_set_style_text_color(s_cells[i], ki_col(KI_C_TEXT), 0);
        lv_label_set_text(s_cells[i], "");
        lv_obj_center(s_cells[i]);
    }

    s_hint = ki_ui_hint(s_scr, KI_TR("旋钮 / K4 K6 换月 · K1 返回", "Knob / K4 K6 Month · K1 Back"), 226);
}

static KI_VIEW_DESC_T s_desc = {
    .scr = NULL, .title = "日历", .on_event = on_event, .on_enter = on_enter, .on_tick = NULL,
};

void ki_calendar_init(void)
{
    build();
    s_desc.scr = s_scr;
    ki_ui_register(KI_VIEW_CALENDAR, &s_desc);
}
