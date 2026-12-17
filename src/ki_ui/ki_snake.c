/**
 * @file ki_snake.c
 * @brief Snake on the home dock: K2 up, K5 down, K4 left, K6 right.
 */

#include <stdio.h>
#include <string.h>

#include "ki_ui.h"
#include "ki_lang.h"
#include "ki_theme.h"


#define SN_COLS   24
#define SN_ROWS   14
#define SN_CELL   12
#define SN_MAX    64
#define SN_TICK   150

#define SN_BOARD_W (SN_COLS * SN_CELL)
#define SN_BOARD_H (SN_ROWS * SN_CELL)

static lv_obj_t *s_scr;
static lv_obj_t *s_board;
static lv_obj_t *s_score;
static lv_obj_t *s_best;
static lv_obj_t *s_segs[SN_MAX];
static lv_obj_t *s_food;
static lv_obj_t *s_over;
static lv_obj_t *s_over_title;
static lv_obj_t *s_over_sub;
static lv_obj_t *s_hint;

static int8_t  s_sx[SN_MAX];
static int8_t  s_sy[SN_MAX];
static int     s_len;
static int8_t  s_dx, s_dy;
static int8_t  s_next_dx, s_next_dy;
static int8_t  s_fx, s_fy;
static int     s_points;
static int     s_best_points;
static bool    s_running;
static bool    s_over_flag;
static lv_timer_t *s_tick;

static void place(int x, int y, lv_obj_t *o)
{
    lv_obj_set_pos(o, x * SN_CELL + 1, y * SN_CELL + 1);
    lv_obj_clear_flag(o, LV_OBJ_FLAG_HIDDEN);
}

static void spawn_food(void)
{
    for (int tries = 0; tries < 200; tries++) {
        int x = (int)(lv_tick_get() * 7 + tries * 13) % SN_COLS;
        int y = (int)(lv_tick_get() * 3 + tries * 29) % SN_ROWS;
        bool hit = false;
        for (int i = 0; i < s_len; i++) {
            if (s_sx[i] == x && s_sy[i] == y) {
                hit = true;
                break;
            }
        }
        if (!hit) {
            s_fx = (int8_t)x;
            s_fy = (int8_t)y;
            place(s_fx, s_fy, s_food);
            return;
        }
    }
}

static void snake_draw(void)
{
    for (int i = 0; i < SN_MAX; i++) {
        if (i < s_len) {
            place(s_sx[i], s_sy[i], s_segs[i]);
            lv_obj_set_style_bg_color(s_segs[i], ki_col(i == 0 ? 0x7CFFB2 : KI_C_GREEN), 0);
        } else {
            lv_obj_add_flag(s_segs[i], LV_OBJ_FLAG_HIDDEN);
        }
    }
    char buf[24];
    snprintf(buf, sizeof(buf), KI_TR("分数 %d", "Score %d"), s_points);
    lv_label_set_text(s_score, buf);
    snprintf(buf, sizeof(buf), KI_TR("最高 %d", "Best %d"), s_best_points);
    lv_label_set_text(s_best, buf);
}

static void game_over(void)
{
    s_running  = false;
    s_over_flag = true;
    if (s_points > s_best_points) {
        s_best_points = s_points;
    }
    char buf[48];
    snprintf(buf, sizeof(buf), KI_TR("得分 %d · 短按旋钮重来", "Score %d · Knob to retry"), s_points);
    lv_label_set_text(s_over_title, KI_TR("游戏结束", "Game Over"));
    lv_label_set_text(s_over_sub, buf);
    lv_obj_clear_flag(s_over, LV_OBJ_FLAG_HIDDEN);
    snake_draw();
}

static void snake_reset(void)
{
    s_len     = 3;
    s_sx[0]   = 6;
    s_sy[0]   = 7;
    s_sx[1]   = 5;
    s_sy[1]   = 7;
    s_sx[2]   = 4;
    s_sy[2]   = 7;
    s_dx      = 1;
    s_dy      = 0;
    s_next_dx = 1;
    s_next_dy = 0;
    s_points  = 0;
    s_over_flag = false;
    s_running = false;
    lv_obj_add_flag(s_over, LV_OBJ_FLAG_HIDDEN);
    lv_label_set_text(s_over_sub, KI_TR("按 K2 / K4 / K5 / K6 开始", "Press K2 / K4 / K5 / K6"));
    lv_label_set_text(s_over_title, KI_TR("准备开始", "Ready"));
    lv_obj_clear_flag(s_over, LV_OBJ_FLAG_HIDDEN);
    spawn_food();
    snake_draw();
    /* Keep the board clear until the first direction key starts the game. */
    for (int i = 0; i < SN_MAX; i++) {
        lv_obj_add_flag(s_segs[i], LV_OBJ_FLAG_HIDDEN);
    }
    lv_obj_add_flag(s_food, LV_OBJ_FLAG_HIDDEN);
}

static void snake_step(void)
{
    if (!s_running) {
        return;
    }

    s_dx = s_next_dx;
    s_dy = s_next_dy;

    int8_t nx = (int8_t)(s_sx[0] + s_dx);
    int8_t ny = (int8_t)(s_sy[0] + s_dy);

    if (nx < 0 || nx >= SN_COLS || ny < 0 || ny >= SN_ROWS) {
        game_over();
        return;
    }
    for (int i = 0; i < s_len - 1; i++) {
        if (s_sx[i] == nx && s_sy[i] == ny) {
            game_over();
            return;
        }
    }

    bool ate = (nx == s_fx && ny == s_fy);
    int  last_x = s_sx[s_len - 1];
    int  last_y = s_sy[s_len - 1];

    for (int i = s_len - 1; i > 0; i--) {
        s_sx[i] = s_sx[i - 1];
        s_sy[i] = s_sy[i - 1];
    }
    s_sx[0] = nx;
    s_sy[0] = ny;

    if (ate) {
        if (s_len < SN_MAX) {
            s_sx[s_len] = (int8_t)last_x;
            s_sy[s_len] = (int8_t)last_y;
            s_len++;
        }
        s_points += 10;
        spawn_food();
    }
    snake_draw();
}

static void tick_cb(lv_timer_t *t)
{
    (void)t;
    if (ki_ui_current() != KI_VIEW_SNAKE) {
        return;
    }
    snake_step();
}

static void start_if_needed(void)
{
    if (!s_running && !s_over_flag) {
        s_running = true;
        lv_obj_add_flag(s_over, LV_OBJ_FLAG_HIDDEN);
        snake_draw();
        place(s_fx, s_fy, s_food);
    }
}

static void snake_on_enter(void)
{
    if (s_hint) {
        lv_label_set_text(s_hint, KI_TR("K2 ↑ · K5 ↓ · K4 ← · K6 → · K1 退出",
                                        "K2 ↑ · K5 ↓ · K4 ← · K6 → · K1 Exit"));
    }
    /* While the "ready" overlay is up the board stays empty; a finished game
     * keeps its final snake visible behind the overlay. */
    if (s_running || s_over_flag) {
        snake_draw();
        if (s_over_flag) {
            char buf[48];
            snprintf(buf, sizeof(buf), KI_TR("得分 %d · 短按旋钮重来", "Score %d · Knob to retry"), s_points);
            lv_label_set_text(s_over_title, KI_TR("游戏结束", "Game Over"));
            lv_label_set_text(s_over_sub, buf);
        }
    } else {
        char buf[24];
        snprintf(buf, sizeof(buf), KI_TR("分数 %d", "Score %d"), s_points);
        lv_label_set_text(s_score, buf);
        snprintf(buf, sizeof(buf), KI_TR("最高 %d", "Best %d"), s_best_points);
        lv_label_set_text(s_best, buf);
        lv_label_set_text(s_over_title, KI_TR("准备开始", "Ready"));
        lv_label_set_text(s_over_sub, KI_TR("按 K2 / K4 / K5 / K6 开始", "Press K2 / K4 / K5 / K6"));
    }
}

static void snake_on_event(const KI_EVENT_T *ev)
{
    if (ev->type == KI_EVT_KEY_LONG && ev->id == KI_EVT_ID_ENC) {
        ki_ui_show(KI_VIEW_DOCK);
        return;
    }
    /* K1 is the global back key: game -> dock. Works at any time. */
    if (ev->type == KI_EVT_KEY_DOWN && ev->id == 0) {
        ki_ui_show(KI_VIEW_DOCK);
        return;
    }
    /* K6 doubles as the global confirm key when the game is idle: it starts
     * the game (confirm). While running it keeps its right-arrow meaning. */
    if (ev->type == KI_EVT_KEY_DOWN && ev->id == 5 && !s_running && !s_over_flag) {
        snake_reset();
        start_if_needed();
        return;
    }
    if (ev->type == KI_EVT_KEY_DOWN && ev->id == KI_EVT_ID_ENC) {
        snake_reset();
        return;
    }
    if (ev->type == KI_EVT_KEY_DOWN && ev->id < KI_KEY_COUNT) {
        switch (ev->id) {
        case 1: /* K2 up */
            if (s_dy == 0) {
                s_next_dx = 0;
                s_next_dy = -1;
            }
            break;
        case 4: /* K5 down */
            if (s_dy == 0) {
                s_next_dx = 0;
                s_next_dy = 1;
            }
            break;
        case 3: /* K4 left */
            if (s_dx == 0) {
                s_next_dx = -1;
                s_next_dy = 0;
            }
            break;
        case 5: /* K6 right */
            if (s_dx == 0) {
                s_next_dx = 1;
                s_next_dy = 0;
            }
            break;
        default:
            break;
        }
        start_if_needed();
    }
}

static void build_snake(void)
{
    s_scr = ki_ui_screen_create();
    ki_ui_status_bar(s_scr, KI_VIEW_SNAKE);

    s_score = lv_label_create(s_scr);
    lv_obj_set_style_text_font(s_score, KI_FONT_SMALL, 0);
    lv_obj_set_style_text_color(s_score, ki_col(KI_C_TEXT), 0);
    lv_label_set_text(s_score, "分数 0");
    lv_obj_set_pos(s_score, 16, KI_STATUS_H + 4);

    s_best = lv_label_create(s_scr);
    lv_obj_set_style_text_font(s_best, KI_FONT_SMALL, 0);
    lv_obj_set_style_text_color(s_best, ki_col(KI_C_DIM), 0);
    lv_label_set_text(s_best, "最高 0");
    lv_obj_align(s_best, LV_ALIGN_TOP_RIGHT, -16, KI_STATUS_H + 4);

    s_board = lv_obj_create(s_scr);
    lv_obj_remove_style_all(s_board);
    lv_obj_set_pos(s_board, 16, KI_STATUS_H + 20);
    lv_obj_set_size(s_board, SN_BOARD_W, SN_BOARD_H);
    lv_obj_set_style_bg_color(s_board, ki_col(0x120F1C), 0);
    lv_obj_set_style_bg_opa(s_board, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(s_board, 1, 0);
    lv_obj_set_style_border_color(s_board, ki_col(KI_C_LINE), 0);
    lv_obj_set_style_radius(s_board, 4, 0);
    lv_obj_clear_flag(s_board, LV_OBJ_FLAG_SCROLLABLE);

    for (int i = 0; i < SN_MAX; i++) {
        lv_obj_t *seg = lv_obj_create(s_board);
        lv_obj_remove_style_all(seg);
        lv_obj_set_size(seg, SN_CELL - 2, SN_CELL - 2);
        lv_obj_set_style_radius(seg, 3, 0);
        lv_obj_set_style_bg_color(seg, ki_col(KI_C_GREEN), 0);
        lv_obj_set_style_bg_opa(seg, LV_OPA_COVER, 0);
        lv_obj_add_flag(seg, LV_OBJ_FLAG_HIDDEN);
        s_segs[i] = seg;
    }

    s_food = lv_obj_create(s_board);
    lv_obj_remove_style_all(s_food);
    lv_obj_set_size(s_food, SN_CELL - 3, SN_CELL - 3);
    lv_obj_set_style_radius(s_food, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(s_food, ki_col(KI_C_RED), 0);
    lv_obj_set_style_bg_opa(s_food, LV_OPA_COVER, 0);
    lv_obj_add_flag(s_food, LV_OBJ_FLAG_HIDDEN);

    s_over = lv_obj_create(s_scr);
    lv_obj_remove_style_all(s_over);
    lv_obj_set_pos(s_over, 16, KI_STATUS_H + 20);
    lv_obj_set_size(s_over, SN_BOARD_W, SN_BOARD_H);
    lv_obj_set_style_bg_color(s_over, ki_col(0x000000), 0);
    lv_obj_set_style_bg_opa(s_over, LV_OPA_60, 0);
    lv_obj_set_style_radius(s_over, 4, 0);
    lv_obj_set_flex_flow(s_over, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(s_over, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_clear_flag(s_over, LV_OBJ_FLAG_SCROLLABLE);

    s_over_title = lv_label_create(s_over);
    lv_obj_set_style_text_font(s_over_title, KI_FONT_BODY, 0);
    lv_obj_set_style_text_color(s_over_title, ki_col(0xFFFFFF), 0);
    lv_label_set_text(s_over_title, "准备开始");

    s_over_sub = lv_label_create(s_over);
    lv_obj_set_style_text_font(s_over_sub, KI_FONT_SMALL, 0);
    lv_obj_set_style_text_color(s_over_sub, ki_col(0xD8D1F0), 0);
    lv_label_set_text(s_over_sub, "按 K2 / K4 / K5 / K6 开始");

    s_hint = ki_ui_hint(s_scr, KI_TR("K2 ↑ · K5 ↓ · K4 ← · K6 → · K1 退出",
                                     "K2 ↑ · K5 ↓ · K4 ← · K6 → · K1 Exit"), 228);

    s_tick = lv_timer_create(tick_cb, SN_TICK, NULL);
    snake_reset();
}

static KI_VIEW_DESC_T s_desc = {
    .scr      = NULL,
    .title    = "贪吃蛇",
    .on_event = snake_on_event,
    .on_enter = snake_on_enter,
    .on_tick  = NULL,
};

void ki_snake_init(void)
{
    build_snake();
    s_desc.scr = s_scr;
    ki_ui_register(KI_VIEW_SNAKE, &s_desc);
}
