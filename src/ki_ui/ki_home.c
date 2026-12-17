/**
 * @file ki_home.c
 * @brief Home screen: 千问办公 task rail on the left, the animated dog on the
 *        right, six key actions, encoder for the rail and the dock on a long
 *        press.
 */

#include <stdio.h>
#include <string.h>

#include "ki_ui.h"
#include "ki_lang.h"
#include "ki_theme.h"
#include "ki_tasks.h"
#include "ki_todo.h"
#include "ki_dog_assets.h"
#include "ki_qianwen.h"
#include "ai_manage_mode.h"
#include "netmgr.h"


#define KI_RAIL_W    120
#define KI_HOME_ROWS_MAX KI_TODO_MAX
/* Warm orange + white/off-white palette for the default Todo sidebar. */
#define KI_TODO_RAIL_L  0xFBF6EE
#define KI_TODO_ROW_L   0xFFFFFF
#define KI_TODO_SEL_L   0xFDE9D6
#define KI_TODO_TXT_L   0x3A2618
#define KI_TODO_ACC_L   0xE87A2E
#define KI_TODO_RAIL_D  0x221B15
#define KI_TODO_ROW_D   0x2B231C
#define KI_TODO_SEL_D   0x3D2D20
#define KI_TODO_TXT_D   0xF5ECE2
#define KI_TODO_ACC_D   0xF0944D
/* puhui 18 has a 22 px line height: one compact row per task so five still fit
 * on a 320x240 screen. */
#define KI_ROW_H     30
#define KI_ROW_GAP   4
#define KI_ROW_PITCH (KI_ROW_H + KI_ROW_GAP)

#define KI_DOG_W 166
#define KI_DOG_H 151
#define KI_DOG_X 129
#define KI_DOG_Y 48

typedef struct {
    lv_obj_t *row;
    lv_obj_t *name;
    lv_obj_t *time;
    char      time_buf[12];
    lv_obj_t *dot;
    lv_obj_t *pill;
    lv_obj_t *pill_spin;
} ki_row_t;

/* "23 分钟前" does not fit the 104 px rail with an 18 px font. */
static void rail_time(const char *src, char *out, size_t n)
{
    int v = 0;
    if (src == NULL || src[0] == '\0') {
        snprintf(out, n, "%s", KI_TR("已完成", "Done"));
        return;
    }
    if (strstr(src, "分钟") != NULL || strstr(src, "m ago") != NULL) {
        sscanf(src, "%d", &v);
        snprintf(out, n, KI_TR("%d分", "%dm"), v);
    } else if (strstr(src, "小时") != NULL || strstr(src, "h ago") != NULL) {
        sscanf(src, "%d", &v);
        snprintf(out, n, KI_TR("%d时", "%dh"), v);
    } else if (strstr(src, "天") != NULL || strstr(src, "d ago") != NULL) {
        sscanf(src, "%d", &v);
        snprintf(out, n, KI_TR("%d天", "%dd"), v);
    } else {
        snprintf(out, n, "%s", src);
    }
}

static lv_obj_t *s_scr;
static lv_obj_t *s_rail;
static lv_obj_t *s_list;
static lv_obj_t *s_badge;
static lv_obj_t *s_rail_title;
static lv_obj_t *s_rail_foot; /* scrolling tip + Wi-Fi SSID */
static lv_obj_t *s_hint;
static ki_row_t  s_rows[KI_HOME_ROWS_MAX];
static lv_obj_t *s_empty;
static int       s_sel;
static bool      s_k5_talking;
static bool      s_k5_long;
static bool      s_last_qw_mode;
static uint32_t  s_last_todo_ver;

static void home_refresh_rail_foot(void)
{
    char ssid[36];
    char ep[40];
    char buf[128];

    if (s_rail_foot == NULL) {
        return;
    }
    if (!ki_qianwen_is_enabled()) {
        lv_label_set_text(s_rail_foot,
                          KI_TR("长按K5对话创建待办 · 旋钮切换 · 短按标记完成",
                                "Hold K5 voice todo · Knob select · Tap done"));
        return;
    }
    ki_ui_wifi_ssid(ssid, sizeof(ssid));
    ki_qianwen_get_endpoint(ep, sizeof(ep));

    if (ssid[0] && ep[0]) {
        snprintf(buf, sizeof(buf),
                 KI_TR("旋转切换 · 短按查看 · WiFi %s · BFF %s",
                       "Knob select · Tap open · WiFi %s · BFF %s"),
                 ssid, ep);
    } else if (ssid[0]) {
        snprintf(buf, sizeof(buf),
                 KI_TR("旋转切换 · 短按查看 · WiFi %s",
                       "Knob select · Tap open · WiFi %s"),
                 ssid);
    } else if (ep[0]) {
        snprintf(buf, sizeof(buf),
                 KI_TR("旋转切换 · 短按查看 · BFF %s · 未连 WiFi",
                       "Knob select · Tap open · BFF %s · No WiFi"),
                 ep);
    } else {
        snprintf(buf, sizeof(buf),
                 KI_TR("旋转切换 · 短按查看 · 未连 WiFi",
                       "Knob select · Tap open · No WiFi"));
    }
    lv_label_set_text(s_rail_foot, buf);
}

/* Dog */
static lv_obj_t *s_dog;
static lv_obj_t *s_tail;
static lv_obj_t *s_body;
static lv_obj_t *s_head;
static lv_obj_t *s_bubble;
static lv_obj_t *s_bubble_label;
static lv_obj_t *s_glow;


/* One-shot action state */
static uint8_t  s_act;        /* 0 = idle, 1..6 = K1..K6 */
static uint32_t s_act_start;
static uint32_t s_bubble_until;
static uint32_t s_blink_next; /* ms timestamp */
static uint32_t s_blink_until;
static uint32_t s_last_now;
static bool     s_k6_long;    /* long-press K6 opens chat instead of task */

static const char *const s_act_text[7] = {
    "", "尾巴摇摇~", "吐舌头", "汪！汪！", "转圈圈~", "歪头~", "跳一个！",
};
static const char *const s_act_text_en[7] = {
    "", "Wag tail~", "Blep~", "Woof!", "Spin~", "Head tilt~", "Jump!",
};

/* ---- rail ---- */

static int home_list_count(void)
{
    return ki_qianwen_is_enabled() ? ki_tasks_count() : ki_todo_count();
}

static void row_style(ki_row_t *r, bool selected)
{
    bool todo_mode = !ki_qianwen_is_enabled();
    if (todo_mode) {
        bool dark = ki_theme_is_dark();
        uint32_t bg = selected ? (dark ? KI_TODO_SEL_D : KI_TODO_SEL_L)
                               : (dark ? KI_TODO_ROW_D : KI_TODO_ROW_L);
        uint32_t acc = dark ? KI_TODO_ACC_D : KI_TODO_ACC_L;
        lv_obj_set_style_bg_color(r->row, ki_col(bg), 0);
        lv_obj_set_style_border_width(r->row, selected ? 1 : 0, 0);
        if (selected) {
            lv_obj_set_style_border_color(r->row, ki_col(acc), 0);
        }
    } else {
        lv_obj_set_style_bg_color(r->row, ki_col(selected ? KI_C_SEL : KI_C_RAIL2), 0);
        lv_obj_set_style_border_width(r->row, selected ? 1 : 0, 0);
        if (selected) {
            lv_obj_set_style_border_color(r->row, ki_col(KI_C_PURPLE), 0);
        }
    }
}

static void home_refresh_selection(void)
{
    int count = home_list_count();

    for (int i = 0; i < KI_HOME_ROWS_MAX; i++) {
        row_style(&s_rows[i], i == s_sel && i < count);
    }
    if (count > 0 && s_rows[s_sel].row) {
        lv_obj_scroll_to_view(s_rows[s_sel].row, LV_ANIM_ON);
    }
}

static void home_apply_theme_colors(void);

void ki_home_refresh_tasks(void)
{
    bool qw_on = ki_qianwen_is_enabled();
    if (qw_on != s_last_qw_mode) {
        s_last_qw_mode = qw_on;
        s_sel = 0;
        home_apply_theme_colors();
        home_refresh_rail_foot();
    }

    if (!qw_on) {
        uint32_t ver = ki_todo_version();
        if (ver == s_last_todo_ver) {
            return;
        }
        s_last_todo_ver = ver;
        int count = ki_todo_count();
        int pending = ki_todo_pending_count();
        if (s_sel >= count) {
            s_sel = count > 0 ? count - 1 : 0;
        }
        if (s_rail_title) {
            lv_label_set_text(s_rail_title, KI_TR("待办事项", "Todo"));
        }

        ki_todo_item_t items[KI_TODO_MAX];
        int n = ki_todo_list_copy(items, KI_TODO_MAX);
        for (int i = 0; i < KI_HOME_ROWS_MAX; i++) {
            ki_row_t *r = &s_rows[i];
            if (r->row == NULL) {
                continue;
            }
            if (i >= n) {
                lv_obj_add_flag(r->row, LV_OBJ_FLAG_HIDDEN);
                continue;
            }
            lv_obj_clear_flag(r->row, LV_OBJ_FLAG_HIDDEN);
            lv_obj_add_flag(r->pill, LV_OBJ_FLAG_HIDDEN);

            /* Todo layout: status dot on left, content in middle, time on right. */
            bool overdue = ki_todo_is_overdue(&items[i]);
            uint32_t acc = ki_theme_is_dark() ? KI_TODO_ACC_D : KI_TODO_ACC_L;
            uint32_t dot_col = overdue ? KI_C_DIM : acc;
            lv_obj_clear_flag(r->dot, LV_OBJ_FLAG_HIDDEN);
            lv_obj_set_size(r->dot, 7, 7);
            lv_obj_set_pos(r->dot, 4, 11);
            if (items[i].done) {
                lv_obj_set_style_bg_color(r->dot, ki_col(acc), 0);
                lv_obj_set_style_bg_opa(r->dot, LV_OPA_COVER, 0);
                lv_obj_set_style_border_width(r->dot, 0, 0);
            } else {
                lv_obj_set_style_bg_opa(r->dot, LV_OPA_TRANSP, 0);
                lv_obj_set_style_border_width(r->dot, 2, 0);
                lv_obj_set_style_border_color(r->dot, ki_col(dot_col), 0);
            }

            lv_obj_set_pos(r->name, 14, 3);
            lv_obj_set_width(r->name, 54);
            lv_label_set_text(r->name, items[i].content);
            lv_obj_set_style_text_decor(r->name,
                                        items[i].done ? LV_TEXT_DECOR_STRIKETHROUGH : LV_TEXT_DECOR_NONE,
                                        0);
            lv_obj_set_style_text_color(
                r->name,
                ki_col((items[i].done || overdue) ? KI_C_DIM
                                                  : (ki_theme_is_dark() ? KI_TODO_TXT_D : KI_TODO_TXT_L)),
                0);

            char short_t[12];
            if (strlen(items[i].time) == 8 && items[i].time[2] == ':' && items[i].time[5] == ':') {
                snprintf(short_t, sizeof(short_t), "%.5s", items[i].time);
            } else {
                snprintf(short_t, sizeof(short_t), "%s", items[i].time);
            }
            lv_obj_set_pos(r->time, 70, 3);
            lv_obj_set_width(r->time, 36);
            lv_label_set_text(r->time, items[i].done ? KI_TR("完成", "Done") : short_t);
            lv_obj_set_style_text_color(r->time, ki_col(items[i].done ? acc : KI_C_DIM), 0);
        }

        if (s_empty) {
            if (n == 0) {
                lv_label_set_text(s_empty, KI_TR("暂无待办\n长按K5说话创建", "No todos\nHold K5 to add"));
                lv_obj_clear_flag(s_empty, LV_OBJ_FLAG_HIDDEN);
            } else {
                lv_obj_add_flag(s_empty, LV_OBJ_FLAG_HIDDEN);
            }
        }
        home_refresh_selection();

        if (s_badge) {
            if (pending > 0) {
                char buf[8];
                snprintf(buf, sizeof(buf), "%d", pending);
                lv_label_set_text(s_badge, buf);
                lv_obj_clear_flag(s_badge, LV_OBJ_FLAG_HIDDEN);
            } else {
                lv_obj_add_flag(s_badge, LV_OBJ_FLAG_HIDDEN);
            }
        }
        return;
    }

    int unread = ki_tasks_unread_count();
    int count = ki_tasks_count();
    if (s_sel >= count) {
        s_sel = count > 0 ? count - 1 : 0;
    }
    if (s_rail_title) {
        lv_label_set_text(s_rail_title, KI_TR("千问办公", "Qwen"));
    }

    for (int i = 0; i < KI_HOME_ROWS_MAX; i++) {
        const ki_task_t *t = (i < KI_TASK_MAX) ? ki_tasks_get(i) : NULL;
        ki_row_t *r = &s_rows[i];
        if (r->row == NULL) {
            continue;
        }
        if (t == NULL) {
            lv_obj_add_flag(r->row, LV_OBJ_FLAG_HIDDEN);
            continue;
        }
        lv_obj_clear_flag(r->row, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_pos(r->name, 4, 3);
        lv_obj_set_width(r->name, 52);
        lv_obj_set_style_text_decor(r->name, LV_TEXT_DECOR_NONE, 0);
        lv_obj_set_style_text_color(r->name, ki_col(KI_C_TEXT), 0);
        lv_label_set_text(r->name, t->name);

        lv_obj_set_pos(r->time, 58, 3);
        lv_obj_set_width(r->time, 38);
        lv_obj_set_style_text_color(r->time, ki_col(KI_C_DIM), 0);

        lv_obj_set_size(r->dot, 5, 5);
        lv_obj_set_pos(r->dot, KI_RAIL_W - 14, 6);
        lv_obj_set_style_bg_color(r->dot, ki_col(KI_C_GREEN), 0);
        lv_obj_set_style_bg_opa(r->dot, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(r->dot, 0, 0);

        bool running = (t->state == KI_TASK_RUNNING);
        if (running) {
            lv_label_set_text(r->time, KI_TR("处理", "Run"));
            lv_obj_add_flag(r->dot, LV_OBJ_FLAG_HIDDEN);
            lv_obj_clear_flag(r->pill, LV_OBJ_FLAG_HIDDEN);
        } else {
            rail_time(t->time, r->time_buf, sizeof(r->time_buf));
            lv_label_set_text(r->time, r->time_buf);
            lv_obj_add_flag(r->pill, LV_OBJ_FLAG_HIDDEN);
            if (t->unread) {
                lv_obj_clear_flag(r->dot, LV_OBJ_FLAG_HIDDEN);
            } else {
                lv_obj_add_flag(r->dot, LV_OBJ_FLAG_HIDDEN);
            }
        }
    }

    /* Empty rail: say why there are no sessions (auth, config, network). */
    if (s_empty) {
        if (count == 0) {
            lv_label_set_text(s_empty, ki_tasks_hint());
            lv_obj_clear_flag(s_empty, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(s_empty, LV_OBJ_FLAG_HIDDEN);
        }
    }
    home_refresh_selection();

    if (s_badge) {
        if (unread > 0) {
            char buf[8];
            snprintf(buf, sizeof(buf), "%d", unread);
            lv_label_set_text(s_badge, buf);
            lv_obj_clear_flag(s_badge, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(s_badge, LV_OBJ_FLAG_HIDDEN);
        }
    }
}

static void home_apply_theme_colors(void)
{
    bool todo_mode = !ki_qianwen_is_enabled();
    bool dark = ki_theme_is_dark();

    if (s_scr) {
        lv_obj_set_style_bg_color(s_scr, ki_col(KI_C_BG), 0);
    }
    if (s_rail) {
        uint32_t acc = dark ? KI_TODO_ACC_D : KI_TODO_ACC_L;
        lv_obj_set_style_bg_color(
            s_rail,
            ki_col(todo_mode ? (dark ? KI_TODO_RAIL_D : KI_TODO_RAIL_L) : KI_C_RAIL),
            0);
        lv_obj_set_style_border_color(s_rail, ki_col(todo_mode ? acc : KI_C_LINE), 0);
    }
    if (s_rail_title) {
        lv_obj_set_style_text_color(
            s_rail_title,
            ki_col(todo_mode ? (dark ? KI_TODO_TXT_D : KI_TODO_TXT_L) : KI_C_TEXT),
            0);
    }
    if (s_badge) {
        uint32_t acc = dark ? KI_TODO_ACC_D : KI_TODO_ACC_L;
        lv_obj_set_style_bg_color(s_badge, ki_col(todo_mode ? acc : KI_C_PURPLE), 0);
    }
    if (s_empty) {
        lv_obj_set_style_text_color(s_empty, ki_col(KI_C_DIM), 0);
    }
    if (s_hint) {
        lv_obj_set_style_text_color(s_hint, ki_col(KI_C_DIM), 0);
        lv_label_set_text(s_hint,
                          todo_mode ? KI_TR("长按K5 语音对话 · 长按旋钮 程序坞",
                                            "Hold K5 Voice · Hold Knob Dock")
                                    : KI_TR("长按旋钮 程序坞 · 长按K6 聊天 · K6 查看",
                                            "Hold Knob Dock · Hold K6 Chat · K6 Open"));
    }
    if (s_rail_foot) {
        lv_obj_set_style_text_color(
            s_rail_foot,
            ki_col(todo_mode ? (dark ? KI_TODO_TXT_D : KI_TODO_TXT_L) : KI_C_DIM),
            0);
    }
    if (s_bubble) {
        lv_obj_set_style_bg_color(s_bubble, ki_col(KI_C_CARD), 0);
    }
    if (s_bubble_label) {
        lv_obj_set_style_text_color(s_bubble_label, ki_col(KI_C_TEXT), 0);
    }
    for (int i = 0; i < KI_HOME_ROWS_MAX; i++) {
        if (s_rows[i].name) {
            lv_obj_set_style_text_color(s_rows[i].name, ki_col(KI_C_TEXT), 0);
        }
        if (s_rows[i].time) {
            lv_obj_set_style_text_color(s_rows[i].time, ki_col(KI_C_DIM), 0);
        }
    }
}

static void build_rail(lv_obj_t *scr)
{
    s_rail = lv_obj_create(scr);
    lv_obj_remove_style_all(s_rail);
    lv_obj_set_pos(s_rail, 0, KI_STATUS_H);
    lv_obj_set_size(s_rail, KI_RAIL_W, KI_SCREEN_H - KI_STATUS_H);
    lv_obj_set_style_bg_color(s_rail, ki_col(KI_C_RAIL), 0);
    lv_obj_set_style_bg_opa(s_rail, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(s_rail, 1, 0);
    lv_obj_set_style_border_side(s_rail, LV_BORDER_SIDE_RIGHT, 0);
    lv_obj_set_style_border_color(s_rail, ki_col(KI_C_LINE), 0);
    lv_obj_clear_flag(s_rail, LV_OBJ_FLAG_SCROLLABLE);

    s_rail_title = lv_label_create(s_rail);
    lv_obj_set_style_text_font(s_rail_title, KI_FONT_BODY, 0);
    lv_obj_set_style_text_color(s_rail_title, ki_col(KI_C_TEXT), 0);
    lv_label_set_text(s_rail_title, "千问办公");
    lv_obj_set_pos(s_rail_title, 6, 2);

    s_badge = lv_label_create(s_rail);
    lv_obj_set_style_text_font(s_badge, KI_FONT_SMALL, 0);
    lv_obj_set_style_text_color(s_badge, ki_col(0xFFFFFF), 0);
    lv_obj_set_style_text_align(s_badge, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_bg_color(s_badge, ki_col(KI_C_PURPLE), 0);
    lv_obj_set_style_bg_opa(s_badge, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(s_badge, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_pad_top(s_badge, 2, 0);
    lv_obj_set_size(s_badge, 16, 16);
    lv_obj_set_pos(s_badge, 102, 2);
    lv_label_set_text(s_badge, "0");

    s_list = lv_obj_create(s_rail);
    lv_obj_remove_style_all(s_list);
    lv_obj_set_pos(s_list, 4, 26);
    lv_obj_set_size(s_list, KI_RAIL_W - 8, KI_SCREEN_H - KI_STATUS_H - 26 - 18);
    lv_obj_set_scroll_dir(s_list, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(s_list, LV_SCROLLBAR_MODE_OFF);
    lv_obj_set_style_pad_right(s_list, 4, 0);
    lv_obj_set_style_pad_bottom(s_list, 4, 0);
    lv_obj_set_style_bg_opa(s_list, LV_OPA_TRANSP, 0);

    s_empty = lv_label_create(s_list);
    lv_obj_set_style_text_font(s_empty, KI_FONT_SMALL, 0);
    lv_obj_set_style_text_color(s_empty, ki_col(KI_C_DIM), 0);
    lv_label_set_text(s_empty, ki_tasks_hint());
    lv_label_set_long_mode(s_empty, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(s_empty, KI_RAIL_W - 24);
    lv_obj_set_pos(s_empty, 4, 30);

    for (int i = 0; i < KI_HOME_ROWS_MAX; i++) {
        ki_row_t *r = &s_rows[i];
        r->row = lv_obj_create(s_list);
        lv_obj_remove_style_all(r->row);
        lv_obj_set_pos(r->row, 0, i * KI_ROW_PITCH);
        lv_obj_set_size(r->row, KI_RAIL_W - 12, KI_ROW_H);
        lv_obj_set_style_radius(r->row, 6, 0);
        lv_obj_set_style_bg_opa(r->row, LV_OPA_COVER, 0);
        lv_obj_clear_flag(r->row, LV_OBJ_FLAG_SCROLLABLE);

        r->name = lv_label_create(r->row);
        lv_obj_set_style_text_font(r->name, KI_FONT_SMALL, 0);
        lv_obj_set_style_text_color(r->name, ki_col(KI_C_TEXT), 0);
        lv_obj_set_style_text_line_space(r->name, 0, 0);
        lv_label_set_long_mode(r->name, LV_LABEL_LONG_DOT);
        lv_obj_set_width(r->name, 52);
        lv_obj_set_pos(r->name, 4, 3);

        r->time = lv_label_create(r->row);
        lv_obj_set_style_text_font(r->time, KI_FONT_SMALL, 0);
        lv_obj_set_style_text_color(r->time, ki_col(KI_C_DIM), 0);
        lv_label_set_text(r->time, "");
        lv_obj_set_style_text_align(r->time, LV_TEXT_ALIGN_LEFT, 0);
        lv_obj_set_width(r->time, 38);
        lv_obj_set_pos(r->time, 58, 3);

        r->dot = lv_obj_create(r->row);
        lv_obj_remove_style_all(r->dot);
        lv_obj_set_size(r->dot, 5, 5);
        lv_obj_set_style_radius(r->dot, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(r->dot, ki_col(KI_C_GREEN), 0);
        lv_obj_set_style_bg_opa(r->dot, LV_OPA_COVER, 0);
        lv_obj_set_style_shadow_width(r->dot, 6, 0);
        lv_obj_set_style_shadow_color(r->dot, ki_col(KI_C_GREEN), 0);
        lv_obj_set_style_shadow_opa(r->dot, LV_OPA_50, 0);
        lv_obj_set_pos(r->dot, KI_RAIL_W - 14, 6);
        lv_obj_add_flag(r->dot, LV_OBJ_FLAG_HIDDEN);

        /* "处理中" pill with a spinner; the row text already shows the % too. */
        r->pill = lv_obj_create(r->row);
        lv_obj_remove_style_all(r->pill);
        lv_obj_set_size(r->pill, 10, 10);
        lv_obj_set_pos(r->pill, KI_RAIL_W - 20, 19);
        lv_obj_set_style_bg_opa(r->pill, LV_OPA_TRANSP, 0);
        lv_obj_clear_flag(r->pill, LV_OBJ_FLAG_SCROLLABLE);
        r->pill_spin = lv_spinner_create(r->pill);
        lv_obj_set_size(r->pill_spin, 10, 10);
        lv_obj_set_pos(r->pill_spin, 0, 0);
        lv_obj_set_style_arc_width(r->pill_spin, 2, LV_PART_MAIN);
        lv_obj_set_style_arc_width(r->pill_spin, 2, LV_PART_INDICATOR);
        lv_obj_set_style_arc_color(r->pill_spin, ki_col(KI_C_LINE), LV_PART_MAIN);
        lv_obj_set_style_arc_color(r->pill_spin, ki_col(KI_C_YELLOW), LV_PART_INDICATOR);
        lv_spinner_set_anim_params(r->pill_spin, 900, 60);
        lv_obj_add_flag(r->row, LV_OBJ_FLAG_HIDDEN);
    }

    s_rail_foot = lv_label_create(s_rail);
    lv_obj_set_style_text_font(s_rail_foot, KI_FONT_SMALL, 0);
    lv_obj_set_style_text_color(s_rail_foot, ki_col(KI_C_DIM), 0);
    lv_obj_set_width(s_rail_foot, KI_RAIL_W - 8);
    lv_obj_set_pos(s_rail_foot, 4, KI_SCREEN_H - KI_STATUS_H - 18);
    lv_label_set_long_mode(s_rail_foot, LV_LABEL_LONG_SCROLL_CIRCULAR);
    lv_label_set_text(s_rail_foot, "旋转切换 · 短按查看");
    home_refresh_rail_foot();
}

/* ---- dog ---- */

static lv_obj_t *dog_layer(lv_obj_t *parent, const ki_dog_layer_t *l)
{
    lv_obj_t *img = lv_image_create(parent);
    lv_image_set_src(img, l->img);
    lv_obj_set_pos(img, l->ox, l->oy);
    if (l->pivot_x || l->pivot_y) {
        lv_image_set_pivot(img, l->pivot_x, l->pivot_y);
    }
    return img;
}

static void dog_set_face(const lv_image_dsc_t *face)
{
    if (s_head && lv_image_get_src(s_head) != (const void *)face) {
        lv_image_set_src(s_head, face);
    }
}

static void dog_reset_pose(void)
{
    if (s_tail) {
        lv_image_set_pivot(s_tail, ki_dog_layer_tail.pivot_x, ki_dog_layer_tail.pivot_y);
        lv_image_set_rotation(s_tail, 0);
    }
    if (s_head) {
        lv_image_set_pivot(s_head, ki_dog_layer_head_idle.pivot_x, ki_dog_layer_head_idle.pivot_y);
        lv_image_set_rotation(s_head, 0);
        lv_obj_set_y(s_head, ki_dog_layer_head_idle.oy);
    }
    if (s_body) {
        lv_image_set_rotation(s_body, 0);
    }
    if (s_dog) {
        lv_obj_set_pos(s_dog, KI_DOG_X, KI_DOG_Y);
    }
    dog_set_face(&ki_dog_head_idle);
}

static void start_act(uint8_t act)
{
    s_act       = act;
    s_act_start = s_last_now;
    s_blink_until = 0;

    dog_reset_pose();
    if (act == 0) {
        return;
    }

    if (s_bubble) {
        lv_label_set_text(s_bubble_label, ki_lang_is_en() ? s_act_text_en[act] : s_act_text[act]);
        lv_obj_clear_flag(s_bubble, LV_OBJ_FLAG_HIDDEN);
        s_bubble_until = s_last_now + 1300;
    }

    if (act == 2) { /* tongue stays until the action ends */
        dog_set_face(&ki_dog_head_tongue);
    } else if (act == 3) {
        dog_set_face(&ki_dog_head_bark);
    }

}

/* ---- 千问办公 feedback on the home screen ---- */

static void home_bubble(const char *text, uint32_t ms)
{
    if (!s_bubble) {
        return;
    }
    lv_label_set_text(s_bubble_label, text);
    lv_obj_clear_flag(s_bubble, LV_OBJ_FLAG_HIDDEN);
    s_bubble_until = lv_tick_get() + ms;
}

void ki_home_office_sent(const char *text)
{
    (void)text;
    home_bubble(KI_TR("已发送千问办公", "Sent to Qwen"), 1600);
}

void ki_home_office_answer(const char *text, bool ok)
{
    (void)text;
    home_bubble(ok ? KI_TR("千问办公已回复", "Qwen replied")
                   : KI_TR("千问办公未连接", "Qwen offline"),
                2200);
}

static void anim_pi8(uint32_t dt, uint32_t dur, int32_t amp, int32_t *out)
{
    /* one full sine over dur ms */
    int32_t phase = (int32_t)((dt * 360 / dur) % 360);
    int32_t s = lv_trigo_sin((int16_t)phase); /* -32767..32767 */
    *out = (s * amp) / 32767;
}

static void dog_tick(lv_timer_t *t)
{
    (void)t;
    uint32_t now = lv_tick_get();
    s_last_now = now;

    bool idle = (s_act == 0);

    if (s_bubble && s_bubble_until && (int32_t)(now - s_bubble_until) >= 0) {
        lv_obj_add_flag(s_bubble, LV_OBJ_FLAG_HIDDEN);
        s_bubble_until = 0;
    }

    /* Blink only while idle. */
    if (s_blink_until) {
        if ((int32_t)(now - s_blink_until) >= 0) {
            s_blink_until = 0;
            dog_set_face(&ki_dog_head_idle);
        }
    } else if (idle && s_blink_next && (int32_t)(now - s_blink_next) >= 0) {
        dog_set_face(&ki_dog_head_blink);
        s_blink_until = now + 130;
        s_blink_next  = now + 3000 + (now % 3000);
    }
    if (s_blink_next == 0) {
        s_blink_next = now + 4000;
    }

    if (idle) {
        /* Gentle breathing on the head, no per-frame redraw of the body. */
        int32_t off = 0;
        lv_obj_set_y(s_head, ki_dog_layer_head_idle.oy + ((now / 700) % 2));
        (void)off;
        return;
    }

    uint32_t dt = now - s_act_start;
    int32_t v = 0;

    switch (s_act) {
    case 1: { /* wag the tail for 1.2 s */
        if (dt > 1200) {
            start_act(0);
            break;
        }
        anim_pi8(dt % 400, 400, 22, &v);
        lv_image_set_rotation(s_tail, v * 10);
    } break;
    case 2: { /* tongue, small head bob */
        if (dt > 1500) {
            start_act(0);
            break;
        }
        anim_pi8(dt % 600, 600, 2, &v);
        lv_obj_set_y(s_head, ki_dog_layer_head_idle.oy + v);
    } break;
    case 3: { /* bark: shake */
        if (dt > 1000) {
            start_act(0);
            break;
        }
        int32_t dx = ((dt / 60) % 2) ? 3 : -3;
        lv_obj_set_pos(s_dog, KI_DOG_X + dx, KI_DOG_Y);
    } break;
    case 4: { /* run one circle on the rug (900 ms) */
        if (dt > 900) {
            start_act(0);
            break;
        }
        int32_t ang = (int32_t)(dt * 360 / 900);
        int32_t s   = lv_trigo_sin((int16_t)ang);
        int32_t c   = lv_trigo_sin((int16_t)(ang + 90));
        int32_t ox  = (s * 14) / 32767;
        int32_t oy  = (c * 7) / 32767;
        lv_obj_set_pos(s_dog, KI_DOG_X + ox, KI_DOG_Y + oy);
    } break;
    case 5: { /* head tilt */
        if (dt > 1400) {
            start_act(0);
            break;
        }
        int32_t amp = (dt < 200) ? (int32_t)dt * 14 / 200 : 14;
        lv_image_set_rotation(s_head, -amp * 10);
    } break;
    case 6: { /* jump */
        if (dt > 700) {
            start_act(0);
            break;
        }
        int32_t h = 0;
        /* parabola: peak 26 px at the middle of 700 ms */
        int32_t x = (int32_t)dt * 2 - 700;
        h = 26 - (x * x * 26) / (700 * 700 / 4);
        if (h < 0) {
            h = 0;
        }
        lv_obj_set_pos(s_dog, KI_DOG_X, KI_DOG_Y - h);
    } break;
    default:
        start_act(0);
        break;
    }
}

static void build_stage(lv_obj_t *scr)
{
    /* Glow behind the dog. */
    s_glow = lv_obj_create(scr);
    lv_obj_remove_style_all(s_glow);
    lv_obj_set_size(s_glow, 170, 170);
    lv_obj_set_pos(s_glow, 127, 30);
    lv_obj_set_style_radius(s_glow, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(s_glow, ki_col(KI_C_PURPLE), 0);
    lv_obj_set_style_bg_opa(s_glow, LV_OPA_10, 0);

    /* Stars. */
    static const uint8_t stars[6][2] = {{18, 26}, {40, 58}, {150, 34}, {192, 76}, {26, 96}, {168, 18}};
    for (int i = 0; i < 6; i++) {
        lv_obj_t *st = lv_obj_create(scr);
        lv_obj_remove_style_all(st);
        lv_obj_set_size(st, 2, 2);
        lv_obj_set_pos(st, KI_RAIL_W + stars[i][0], KI_STATUS_H + stars[i][1]);
        lv_obj_set_style_radius(st, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(st, ki_col(0xFFFFFF), 0);
        lv_obj_set_style_bg_opa(st, LV_OPA_30, 0);
    }

    /* Rug. */
    lv_obj_t *rug = lv_obj_create(scr);
    lv_obj_remove_style_all(rug);
    lv_obj_set_size(rug, 124, 24);
    lv_obj_set_pos(rug, 152, 180);
    lv_obj_set_style_radius(rug, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(rug, ki_col(0x1B1430), 0);
    lv_obj_set_style_bg_opa(rug, LV_OPA_COVER, 0);

    /* Ball peeking from under the dog. */
    lv_obj_t *ball = lv_obj_create(scr);
    lv_obj_remove_style_all(ball);
    lv_obj_set_size(ball, 13, 13);
    lv_obj_set_pos(ball, 118, 178);
    lv_obj_set_style_radius(ball, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(ball, ki_col(KI_C_FUR), 0);
    lv_obj_set_style_bg_opa(ball, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(ball, 2, 0);
    lv_obj_set_style_border_color(ball, ki_col(0xFFF3DF), 0);

    /* Dog. */
    s_dog = lv_obj_create(scr);
    lv_obj_remove_style_all(s_dog);
    lv_obj_set_pos(s_dog, KI_DOG_X, KI_DOG_Y);
    lv_obj_set_size(s_dog, KI_DOG_W, KI_DOG_H);
    lv_obj_set_style_bg_opa(s_dog, LV_OPA_TRANSP, 0);
    lv_obj_clear_flag(s_dog, LV_OBJ_FLAG_SCROLLABLE);

    s_tail = dog_layer(s_dog, &ki_dog_layer_tail);
    s_body = dog_layer(s_dog, &ki_dog_layer_body);
    s_head = dog_layer(s_dog, &ki_dog_layer_head_idle);

    /* Bubble above the head. */
    s_bubble = lv_obj_create(scr);
    lv_obj_remove_style_all(s_bubble);
    lv_obj_set_style_bg_color(s_bubble, ki_col(KI_C_CARD), 0);
    lv_obj_set_style_bg_opa(s_bubble, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(s_bubble, 8, 0);
    lv_obj_set_style_pad_all(s_bubble, 4, 0);
    lv_obj_set_style_pad_hor(s_bubble, 7, 0);
    lv_obj_clear_flag(s_bubble, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(s_bubble, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    s_bubble_label = lv_label_create(s_bubble);
    lv_obj_set_style_text_font(s_bubble_label, KI_FONT_SMALL, 0);
    lv_obj_set_style_text_color(s_bubble_label, ki_col(KI_C_TEXT), 0);
    lv_label_set_text(s_bubble_label, "汪！");
    lv_obj_center(s_bubble_label);
    lv_obj_align(s_bubble, LV_ALIGN_TOP_MID, 52, 28);
    lv_obj_add_flag(s_bubble, LV_OBJ_FLAG_HIDDEN);

    s_hint = lv_label_create(scr);
    lv_obj_set_style_text_font(s_hint, KI_FONT_SMALL, 0);
    lv_obj_set_style_text_color(s_hint, ki_col(KI_C_DIM), 0);
    lv_label_set_text(s_hint, "长按旋钮 程序坞 · 长按K6 聊天 · K6 查看");
    lv_obj_set_width(s_hint, KI_SCREEN_W - KI_RAIL_W);
    lv_obj_set_style_text_align(s_hint, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_pos(s_hint, KI_RAIL_W, 222);

    lv_timer_create(dog_tick, 33, NULL);
}

/* ---- events ---- */

static void home_on_enter(void)
{
    s_last_todo_ver = 0;
    home_apply_theme_colors();
    ki_home_refresh_tasks();
    home_refresh_selection();
    home_refresh_rail_foot();
    s_bubble_until = 0;
    if (s_bubble) {
        lv_obj_add_flag(s_bubble, LV_OBJ_FLAG_HIDDEN);
    }
}

static void home_on_tick(uint32_t now_ms)
{
    static uint32_t last;
    char rem[96];
    if (ki_todo_pop_reminder(rem, sizeof(rem))) {
        start_act(3); /* excited bark animation on reminder */
        home_bubble(rem, 8000);
    }
    if ((uint32_t)(now_ms - last) >= 2000U) {
        last = now_ms;
        home_refresh_rail_foot();
        if (!ki_qianwen_is_enabled()) {
            /* Force periodic overdue color refresh as time advances. */
            s_last_todo_ver = 0;
            ki_home_refresh_tasks();
        }
    }
}

static void home_on_event(const KI_EVENT_T *ev)
{
    if (ev->type == KI_EVT_ENCODER) {
        int count = home_list_count();
        if (count > 0) {
            if (ev->delta > 0) {
                s_sel = (s_sel + 1) % count;
            } else if (ev->delta < 0) {
                s_sel = (s_sel + count - 1) % count;
            }
        }
        home_refresh_selection();
        return;
    }

    if (ev->type == KI_EVT_KEY_LONG && ev->id == KI_EVT_ID_ENC) {
        ki_ui_show(KI_VIEW_DOCK);
        return;
    }

    /* K5: short tap = dog head-tilt; long press = voice chat (or 千问办公 when enabled). */
    if (ev->id == 4) {
        if (ev->type == KI_EVT_KEY_DOWN) {
            s_k5_long = false;
            return;
        }
        if (ev->type == KI_EVT_KEY_LONG) {
            s_k5_long = true;
            if (!s_k5_talking) {
                s_k5_talking = true;
                if (ki_qianwen_is_enabled()) {
                    ki_ui_office_listen(true);
                    home_bubble(KI_TR("正在聆听(千问)…", "Listening (Qwen)..."), 15000);
                } else {
                    home_bubble(KI_TR("正在聆听… 松开发送", "Listening... Release"), 15000);
                }
                ki_ui_ensure_hold_mode();
                ai_mode_handle_key(TDL_BUTTON_LONG_PRESS_START, NULL);
            }
            return;
        }
        if (ev->type == KI_EVT_KEY_UP) {
            if (s_k5_talking) {
                s_k5_talking = false;
                home_bubble(ki_qianwen_is_enabled() ? KI_TR("发送千问中…", "Sending...")
                                                    : KI_TR("识别中…", "Recognizing..."),
                            3000);
                ai_mode_handle_key(TDL_BUTTON_PRESS_UP, NULL);
            } else if (!s_k5_long) {
                start_act(5);
            }
            return;
        }
        return;
    }

    /* Long-press K6 opens chat; short press toggles todo (or opens task when 千问办公 is ON). */
    if (ev->id == 5) {
        if (ev->type == KI_EVT_KEY_DOWN) {
            s_k6_long = false;
            return;
        }
        if (ev->type == KI_EVT_KEY_LONG) {
            s_k6_long = true;
            ki_ui_show(KI_VIEW_CHAT);
            return;
        }
        if (ev->type == KI_EVT_KEY_UP && !s_k6_long) {
            if (!ki_qianwen_is_enabled()) {
                if (ki_todo_toggle_index(s_sel)) {
                    ki_home_refresh_tasks();
                }
            } else if (ki_tasks_count() > 0) {
                ki_taskview_open(s_sel);
                ki_ui_show(KI_VIEW_TASK);
            }
            return;
        }
        return;
    }

    if (ev->type == KI_EVT_KEY_DOWN) {
        if (ev->id == KI_EVT_ID_ENC) {
            if (!ki_qianwen_is_enabled()) {
                if (ki_todo_toggle_index(s_sel)) {
                    ki_home_refresh_tasks();
                }
            } else if (ki_tasks_count() > 0) {
                ki_taskview_open(s_sel);
                ki_ui_show(KI_VIEW_TASK);
            }
            return;
        }
        if (ev->id == 0) {
            /* K1 is the global back key; home is the root, nothing above. */
            return;
        }
        if (ev->id < KI_KEY_COUNT) {
            start_act((uint8_t)(ev->id + 1));
        }
    }
}

static KI_VIEW_DESC_T s_desc = {
    .scr      = NULL,
    .title    = "主页",
    .on_event = home_on_event,
    .on_enter = home_on_enter,
    .on_tick  = home_on_tick,
};

void ki_home_init(void)
{
    s_scr = ki_ui_screen_create();
    ki_ui_status_bar(s_scr, KI_VIEW_HOME);
    build_rail(s_scr);
    build_stage(s_scr);

    s_desc.scr = s_scr;
    ki_ui_register(KI_VIEW_HOME, &s_desc);

    s_last_qw_mode = !ki_qianwen_is_enabled();
    ki_home_refresh_tasks();
}
