/**
 * @file ki_todo_view.c
 * @brief Full-screen Todo list app launched from the Dock.
 *
 * Light-green card layout showing task content, time, and completion state.
 * Supports knob selection, K6/knob toggle done, K4 delete, and long-press K5
 * voice chat (MCP add/update/delete/list/clear).
 */

#include <stdio.h>
#include <string.h>

#include "ki_ui.h"
#include "ki_lang.h"
#include "ki_theme.h"
#include "ki_todo.h"
#include "ai_manage_mode.h"

#define TODO_ROW_H     34
#define TODO_ROW_GAP   4
#define TODO_ROW_PITCH (TODO_ROW_H + TODO_ROW_GAP)

#define TODO_BG_L      0xFBF6EE
#define TODO_HEAD_L    0xFCE8D5
#define TODO_HTXT_L    0x8A3F12
#define TODO_CARD_L    0xFFFFFF
#define TODO_SEL_L     0xFDE9D6
#define TODO_TXT_L     0x3A2618
#define TODO_ACC_L     0xE87A2E
#define TODO_BG_D      0x1B1612
#define TODO_HEAD_D    0x342419
#define TODO_HTXT_D    0xFAD7B8
#define TODO_CARD_D    0x2A221C
#define TODO_SEL_D     0x3E2E21
#define TODO_TXT_D     0xF5ECE2
#define TODO_ACC_D     0xF0944D

typedef struct {
    lv_obj_t *row;
    lv_obj_t *dot;
    lv_obj_t *content;
    lv_obj_t *meta;
} todo_row_ui_t;

static lv_obj_t     *s_scr;
static lv_obj_t     *s_head;
static lv_obj_t     *s_head_title;
static lv_obj_t     *s_head_stat;
static lv_obj_t     *s_list;
static lv_obj_t     *s_empty;
static lv_obj_t     *s_foot;
static todo_row_ui_t s_rows[KI_TODO_MAX];

static int      s_sel;
static uint32_t s_ver;
static bool     s_talking;

static void set_foot(const char *text)
{
    if (s_foot) {
        lv_label_set_text(s_foot, text);
    }
}

static void apply_colors(void)
{
    bool dark = ki_theme_is_dark();
    if (s_scr) {
        lv_obj_set_style_bg_color(s_scr, ki_col(dark ? TODO_BG_D : TODO_BG_L), 0);
    }
    if (s_head) {
        lv_obj_set_style_bg_color(s_head, ki_col(dark ? TODO_HEAD_D : TODO_HEAD_L), 0);
    }
    if (s_head_title) {
        lv_obj_set_style_text_color(s_head_title, ki_col(dark ? TODO_HTXT_D : TODO_HTXT_L), 0);
    }
    if (s_head_stat) {
        lv_obj_set_style_text_color(s_head_stat, ki_col(dark ? TODO_HTXT_D : TODO_HTXT_L), 0);
    }
    if (s_empty) {
        lv_obj_set_style_text_color(s_empty, ki_col(KI_C_DIM), 0);
    }
    if (s_foot) {
        lv_obj_set_style_text_color(s_foot, ki_col(dark ? TODO_TXT_D : TODO_TXT_L), 0);
    }
}

static void refresh_selection(int count)
{
    bool dark = ki_theme_is_dark();
    for (int i = 0; i < KI_TODO_MAX; i++) {
        if (s_rows[i].row == NULL) {
            continue;
        }
        bool sel = (i == s_sel && i < count);
        uint32_t bg = sel ? (dark ? TODO_SEL_D : TODO_SEL_L)
                          : (dark ? TODO_CARD_D : TODO_CARD_L);
        uint32_t acc = dark ? TODO_ACC_D : TODO_ACC_L;
        lv_obj_set_style_bg_color(s_rows[i].row, ki_col(bg), 0);
        lv_obj_set_style_border_width(s_rows[i].row, sel ? 1 : 0, 0);
        if (sel) {
            lv_obj_set_style_border_color(s_rows[i].row, ki_col(acc), 0);
        }
        lv_label_set_long_mode(s_rows[i].content,
                               sel ? LV_LABEL_LONG_SCROLL_CIRCULAR : LV_LABEL_LONG_DOT);
    }
    if (count > 0 && s_sel >= 0 && s_sel < count && s_rows[s_sel].row) {
        lv_obj_scroll_to_view(s_rows[s_sel].row, LV_ANIM_ON);
    }
}

static void refresh_list(void)
{
    ki_todo_item_t items[KI_TODO_MAX];
    int n = ki_todo_list_copy(items, KI_TODO_MAX);
    int pending = ki_todo_pending_count();
    bool dark = ki_theme_is_dark();

    s_ver = ki_todo_version();
    if (s_sel >= n) {
        s_sel = n > 0 ? n - 1 : 0;
    }

    if (s_head_stat) {
        char buf[32];
        snprintf(buf, sizeof(buf), KI_TR("待办 %d / 共 %d", "%d left / %d"), pending, n);
        lv_label_set_text(s_head_stat, buf);
    }

    for (int i = 0; i < KI_TODO_MAX; i++) {
        todo_row_ui_t *r = &s_rows[i];
        if (r->row == NULL) {
            continue;
        }
        if (i >= n) {
            lv_obj_add_flag(r->row, LV_OBJ_FLAG_HIDDEN);
            continue;
        }
        lv_obj_clear_flag(r->row, LV_OBJ_FLAG_HIDDEN);
        bool overdue = ki_todo_is_overdue(&items[i]);
        uint32_t acc = dark ? TODO_ACC_D : TODO_ACC_L;
        uint32_t dot_col = overdue ? KI_C_DIM : acc;
        if (items[i].done) {
            lv_obj_set_style_bg_color(r->dot, ki_col(acc), 0);
            lv_obj_set_style_bg_opa(r->dot, LV_OPA_COVER, 0);
            lv_obj_set_style_border_width(r->dot, 0, 0);
        } else {
            lv_obj_set_style_bg_opa(r->dot, LV_OPA_TRANSP, 0);
            lv_obj_set_style_border_width(r->dot, 2, 0);
            lv_obj_set_style_border_color(r->dot, ki_col(dot_col), 0);
        }

        lv_label_set_text(r->content, items[i].content);
        lv_obj_set_style_text_decor(r->content,
                                    items[i].done ? LV_TEXT_DECOR_STRIKETHROUGH : LV_TEXT_DECOR_NONE,
                                    0);
        lv_obj_set_style_text_color(
            r->content,
            ki_col((items[i].done || overdue) ? KI_C_DIM : (dark ? TODO_TXT_D : TODO_TXT_L)),
            0);

        char short_t[16];
        if (strlen(items[i].time) == 8 && items[i].time[2] == ':' && items[i].time[5] == ':') {
            snprintf(short_t, sizeof(short_t), "%.5s", items[i].time);
        } else {
            snprintf(short_t, sizeof(short_t), "%s", items[i].time);
        }
        char meta[40];
        if (items[i].done) {
            snprintf(meta, sizeof(meta), KI_TR("%s · 完成", "%s · Done"), short_t);
            lv_obj_set_style_text_color(r->meta, ki_col(acc), 0);
        } else if (overdue) {
            snprintf(meta, sizeof(meta), KI_TR("%s · 超时", "%s · Overdue"), short_t);
            lv_obj_set_style_text_color(r->meta, ki_col(KI_C_DIM), 0);
        } else {
            snprintf(meta, sizeof(meta), KI_TR("%s · 待办", "%s · Todo"), short_t);
            lv_obj_set_style_text_color(r->meta, ki_col(KI_C_DIM), 0);
        }
        lv_label_set_text(r->meta, meta);
    }

    if (s_empty) {
        if (n == 0) {
            lv_obj_clear_flag(s_empty, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(s_empty, LV_OBJ_FLAG_HIDDEN);
        }
    }

    refresh_selection(n);
}

static void todo_on_enter(void)
{
    s_talking = false;
    if (s_head_title) {
        lv_label_set_text(s_head_title, KI_TR("待办清单", "Todo List"));
    }
    if (s_empty) {
        lv_label_set_text(s_empty,
                          KI_TR("暂无待办事项\n长按 K5 语音说「帮我添加待办…」",
                                "No todos yet\nHold K5 and say \"Add a todo...\""));
    }
    apply_colors();
    refresh_list();
    set_foot(KI_TR("长按K5语音创建/管理 · K6完成 · K4删除 · K1返回",
                   "Hold K5 voice · K6 done · K4 del · K1 back"));
}

static void todo_on_tick(uint32_t now_ms)
{
    static uint32_t last_refresh;
    if (ki_todo_version() != s_ver || (uint32_t)(now_ms - last_refresh) >= 5000U) {
        last_refresh = now_ms;
        refresh_list();
    }
}

static void todo_on_event(const KI_EVENT_T *ev)
{
    if (ev->type == KI_EVT_ENCODER) {
        int n = ki_todo_count();
        if (n > 0) {
            s_sel = (s_sel + (ev->delta > 0 ? 1 : n - 1)) % n;
            refresh_selection(n);
        }
        return;
    }

    if (ev->type == KI_EVT_KEY_LONG && ev->id == KI_EVT_ID_ENC) {
        if (s_talking) {
            s_talking = false;
            ai_mode_handle_key(TDL_BUTTON_PRESS_SINGLE_CLICK, NULL);
        }
        ki_ui_show(KI_VIEW_DOCK);
        return;
    }

    if (ev->type == KI_EVT_KEY_DOWN && ev->id == 0) {
        if (s_talking) {
            s_talking = false;
            ai_mode_handle_key(TDL_BUTTON_PRESS_SINGLE_CLICK, NULL);
        }
        ki_ui_show(KI_VIEW_DOCK);
        return;
    }

    /* Long-press K5: voice conversation to add/update/delete/clear todos via MCP. */
    if (ev->id == 4 && ev->type == KI_EVT_KEY_LONG) {
        if (!s_talking) {
            s_talking = true;
            set_foot(KI_TR("正在聆听… 松开发送", "Listening... Release to send"));
            ki_ui_ensure_hold_mode();
            ai_mode_handle_key(TDL_BUTTON_LONG_PRESS_START, NULL);
        }
        return;
    }
    if (ev->id == 4 && ev->type == KI_EVT_KEY_UP) {
        if (s_talking) {
            s_talking = false;
            set_foot(KI_TR("识别中… 稍候自动刷新", "Recognizing... Auto refresh"));
            ai_mode_handle_key(TDL_BUTTON_PRESS_UP, NULL);
        }
        return;
    }

    /* K4: delete selected todo item. */
    if (ev->type == KI_EVT_KEY_DOWN && ev->id == 3) {
        if (ki_todo_delete_index(s_sel)) {
            refresh_list();
        }
        return;
    }

    /* K6 / Encoder click: toggle done status. */
    if (ev->type == KI_EVT_KEY_DOWN && (ev->id == 5 || ev->id == KI_EVT_ID_ENC)) {
        if (ki_todo_toggle_index(s_sel)) {
            refresh_list();
        }
        return;
    }
}

static void build_todo_view(void)
{
    s_scr = ki_ui_screen_create();
    ki_ui_status_bar(s_scr, KI_VIEW_TODO);

    s_head = lv_obj_create(s_scr);
    lv_obj_remove_style_all(s_head);
    lv_obj_set_pos(s_head, 0, KI_STATUS_H);
    lv_obj_set_size(s_head, KI_SCREEN_W, 26);
    lv_obj_set_style_bg_color(s_head, ki_col(KI_C_HEAD), 0);
    lv_obj_set_style_bg_opa(s_head, LV_OPA_COVER, 0);
    lv_obj_clear_flag(s_head, LV_OBJ_FLAG_SCROLLABLE);

    s_head_title = lv_label_create(s_head);
    lv_obj_set_style_text_font(s_head_title, KI_FONT_BODY, 0);
    lv_obj_set_style_text_color(s_head_title, ki_col(KI_C_HEAD_TXT), 0);
    lv_label_set_text(s_head_title, "待办清单");
    lv_obj_set_pos(s_head_title, 10, 2);

    s_head_stat = lv_label_create(s_head);
    lv_obj_set_style_text_font(s_head_stat, KI_FONT_SMALL, 0);
    lv_obj_set_style_text_color(s_head_stat, ki_col(KI_C_HEAD_TXT), 0);
    lv_label_set_text(s_head_stat, "待办 0 / 共 0");
    lv_obj_align(s_head_stat, LV_ALIGN_RIGHT_MID, -10, 0);

    s_list = lv_obj_create(s_scr);
    lv_obj_remove_style_all(s_list);
    lv_obj_set_pos(s_list, 8, KI_STATUS_H + 30);
    lv_obj_set_size(s_list, KI_SCREEN_W - 16, KI_SCREEN_H - KI_STATUS_H - 30 - 22);
    lv_obj_set_scroll_dir(s_list, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(s_list, LV_SCROLLBAR_MODE_OFF);
    lv_obj_set_style_bg_opa(s_list, LV_OPA_TRANSP, 0);

    s_empty = lv_label_create(s_list);
    lv_obj_set_style_text_font(s_empty, KI_FONT_BODY, 0);
    lv_obj_set_style_text_color(s_empty, ki_col(KI_C_DIM), 0);
    lv_obj_set_style_text_align(s_empty, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_width(s_empty, KI_SCREEN_W - 32);
    lv_label_set_long_mode(s_empty, LV_LABEL_LONG_WRAP);
    lv_label_set_text(s_empty, "暂无待办事项\n长按 K5 语音说「帮我添加待办…」");
    lv_obj_align(s_empty, LV_ALIGN_CENTER, 0, -4);

    for (int i = 0; i < KI_TODO_MAX; i++) {
        todo_row_ui_t *r = &s_rows[i];
        r->row = lv_obj_create(s_list);
        lv_obj_remove_style_all(r->row);
        lv_obj_set_pos(r->row, 0, i * TODO_ROW_PITCH);
        lv_obj_set_size(r->row, KI_SCREEN_W - 16, TODO_ROW_H);
        lv_obj_set_style_radius(r->row, 7, 0);
        lv_obj_set_style_bg_opa(r->row, LV_OPA_COVER, 0);
        lv_obj_clear_flag(r->row, LV_OBJ_FLAG_SCROLLABLE);

        r->dot = lv_obj_create(r->row);
        lv_obj_remove_style_all(r->dot);
        lv_obj_set_size(r->dot, 10, 10);
        lv_obj_set_pos(r->dot, 8, 12);
        lv_obj_set_style_radius(r->dot, LV_RADIUS_CIRCLE, 0);

        r->content = lv_label_create(r->row);
        lv_obj_set_style_text_font(r->content, KI_FONT_BODY, 0);
        lv_obj_set_width(r->content, 168);
        lv_obj_set_pos(r->content, 24, 6);
        lv_label_set_long_mode(r->content, LV_LABEL_LONG_DOT);
        lv_label_set_text(r->content, "");

        r->meta = lv_label_create(r->row);
        lv_obj_set_style_text_font(r->meta, KI_FONT_SMALL, 0);
        lv_obj_set_width(r->meta, 104);
        lv_obj_set_style_text_align(r->meta, LV_TEXT_ALIGN_RIGHT, 0);
        lv_obj_align(r->meta, LV_ALIGN_RIGHT_MID, -8, 0);
        lv_label_set_long_mode(r->meta, LV_LABEL_LONG_CLIP);
        lv_label_set_text(r->meta, "");

        lv_obj_add_flag(r->row, LV_OBJ_FLAG_HIDDEN);
    }

    s_foot = lv_label_create(s_scr);
    lv_obj_set_style_text_font(s_foot, KI_FONT_SMALL, 0);
    lv_obj_set_width(s_foot, KI_SCREEN_W - 16);
    lv_obj_set_pos(s_foot, 8, KI_SCREEN_H - 20);
    lv_label_set_long_mode(s_foot, LV_LABEL_LONG_SCROLL_CIRCULAR);
    lv_label_set_text(s_foot, "长按K5语音创建/管理 · K6完成 · K4删除 · K1返回");
}

static KI_VIEW_DESC_T s_desc = {
    .scr      = NULL,
    .title    = "待办",
    .on_event = todo_on_event,
    .on_enter = todo_on_enter,
    .on_tick  = todo_on_tick,
};

void ki_todo_view_init(void)
{
    build_todo_view();
    s_desc.scr = s_scr;
    ki_ui_register(KI_VIEW_TODO, &s_desc);
}
