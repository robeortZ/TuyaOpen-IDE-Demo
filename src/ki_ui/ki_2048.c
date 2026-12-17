/**
 * @file ki_2048.c
 * @brief Compact 2048 for the dock. K2/K5/K4/K6 = up/down/left/right.
 */

#include <stdio.h>
#include <string.h>

#include "ki_ui.h"
#include "ki_lang.h"
#include "ki_theme.h"

#define G4 4
#define CELL 40
#define GAP 4

static lv_obj_t *s_scr;
static lv_obj_t *s_cells[G4][G4];
static lv_obj_t *s_labels[G4][G4];
static lv_obj_t *s_score;
static lv_obj_t *s_over;
static lv_obj_t *s_over_lbl;
static lv_obj_t *s_hint;
static int       s_grid[G4][G4];
static int       s_pts;
static bool      s_dead;

static uint32_t tile_color(int v)
{
    switch (v) {
    case 2:    return 0xF3E6D4;
    case 4:    return 0xEED7B8;
    case 8:    return 0xE8B84A;
    case 16:   return 0xE8955A;
    case 32:   return 0xE07A3D;
    case 64:   return 0xD45A3A;
    case 128:  return 0x3CB371;
    case 256:  return 0x2E9E6A;
    case 512:  return 0x2A7C9E;
    case 1024: return 0x6B5AE0;
    case 2048: return 0xC44AD6;
    default:   return KI_C_CARD;
    }
}

static void spawn(void)
{
    int empty[G4 * G4][2];
    int n = 0;
    for (int y = 0; y < G4; y++) {
        for (int x = 0; x < G4; x++) {
            if (s_grid[y][x] == 0) {
                empty[n][0] = x;
                empty[n][1] = y;
                n++;
            }
        }
    }
    if (n == 0) {
        return;
    }
    int pick = (int)(lv_tick_get() % (uint32_t)n);
    s_grid[empty[pick][1]][empty[pick][0]] = ((lv_tick_get() / 7) % 10 == 0) ? 4 : 2;
}

static bool can_move(void)
{
    for (int y = 0; y < G4; y++) {
        for (int x = 0; x < G4; x++) {
            if (s_grid[y][x] == 0) {
                return true;
            }
            if (x + 1 < G4 && s_grid[y][x] == s_grid[y][x + 1]) {
                return true;
            }
            if (y + 1 < G4 && s_grid[y][x] == s_grid[y + 1][x]) {
                return true;
            }
        }
    }
    return false;
}

static void redraw(void)
{
    char buf[24];
    for (int y = 0; y < G4; y++) {
        for (int x = 0; x < G4; x++) {
            int v = s_grid[y][x];
            lv_obj_set_style_bg_color(s_cells[y][x], ki_col(v ? tile_color(v) : KI_C_RAIL2), 0);
            if (v) {
                snprintf(buf, sizeof(buf), "%d", v);
                lv_label_set_text(s_labels[y][x], buf);
                lv_obj_set_style_text_color(s_labels[y][x],
                                           ki_col(v >= 8 ? 0xFFFFFF : KI_C_TEXT), 0);
                lv_obj_clear_flag(s_labels[y][x], LV_OBJ_FLAG_HIDDEN);
            } else {
                lv_obj_add_flag(s_labels[y][x], LV_OBJ_FLAG_HIDDEN);
            }
        }
    }
    snprintf(buf, sizeof(buf), KI_TR("分 %d", "Score %d"), s_pts);
    lv_label_set_text(s_score, buf);
    if (s_dead) {
        lv_obj_clear_flag(s_over, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(s_over, LV_OBJ_FLAG_HIDDEN);
    }
}

static bool slide_line(int *line)
{
    int tmp[G4] = {0};
    int w = 0;
    bool moved = false;
    for (int i = 0; i < G4; i++) {
        if (line[i]) {
            tmp[w++] = line[i];
        }
    }
    for (int i = 0; i < w - 1; i++) {
        if (tmp[i] && tmp[i] == tmp[i + 1]) {
            tmp[i] *= 2;
            s_pts += tmp[i];
            tmp[i + 1] = 0;
            i++;
        }
    }
    int out[G4] = {0};
    w = 0;
    for (int i = 0; i < G4; i++) {
        if (tmp[i]) {
            out[w++] = tmp[i];
        }
    }
    for (int i = 0; i < G4; i++) {
        if (line[i] != out[i]) {
            moved = true;
        }
        line[i] = out[i];
    }
    return moved;
}

static void move(int dx, int dy)
{
    if (s_dead) {
        return;
    }
    bool moved = false;
    if (dx != 0) {
        for (int y = 0; y < G4; y++) {
            int line[G4];
            for (int x = 0; x < G4; x++) {
                line[x] = s_grid[y][dx > 0 ? (G4 - 1 - x) : x];
            }
            if (slide_line(line)) {
                moved = true;
            }
            for (int x = 0; x < G4; x++) {
                s_grid[y][dx > 0 ? (G4 - 1 - x) : x] = line[x];
            }
        }
    } else {
        for (int x = 0; x < G4; x++) {
            int line[G4];
            for (int y = 0; y < G4; y++) {
                line[y] = s_grid[dy > 0 ? (G4 - 1 - y) : y][x];
            }
            if (slide_line(line)) {
                moved = true;
            }
            for (int y = 0; y < G4; y++) {
                s_grid[dy > 0 ? (G4 - 1 - y) : y][x] = line[y];
            }
        }
    }
    if (moved) {
        spawn();
        if (!can_move()) {
            s_dead = true;
        }
        redraw();
    }
}

static void reset_game(void)
{
    memset(s_grid, 0, sizeof(s_grid));
    s_pts  = 0;
    s_dead = false;
    spawn();
    spawn();
    redraw();
}

static void on_enter(void)
{
    lv_obj_set_style_bg_color(s_scr, ki_col(KI_C_BG), 0);
    if (s_over_lbl) {
        lv_label_set_text(s_over_lbl, KI_TR("游戏结束 · K6 再来", "Game Over · K6 Retry"));
    }
    if (s_hint) {
        lv_label_set_text(s_hint, KI_TR("K2↑ K5↓ K4← K6→ · K1 退出", "K2↑ K5↓ K4← K6→ · K1 Exit"));
    }
    reset_game();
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
    if (s_dead && ev->type == KI_EVT_KEY_DOWN && (ev->id == 5 || ev->id == KI_EVT_ID_ENC)) {
        reset_game();
        return;
    }
    if (ev->type == KI_EVT_KEY_DOWN) {
        if (ev->id == 1) {
            move(0, -1); /* K2 up */
        } else if (ev->id == 4) {
            move(0, 1); /* K5 down */
        } else if (ev->id == 3) {
            move(-1, 0); /* K4 left */
        } else if (ev->id == 5) {
            move(1, 0); /* K6 right */
        }
    }
    if (ev->type == KI_EVT_ENCODER) {
        move(ev->delta > 0 ? 1 : -1, 0);
    }
}

static void build(void)
{
    s_scr = ki_ui_screen_create();
    ki_ui_status_bar(s_scr, KI_VIEW_2048);

    s_score = lv_label_create(s_scr);
    lv_obj_set_style_text_font(s_score, KI_FONT_BODY, 0);
    lv_obj_set_style_text_color(s_score, ki_col(KI_C_TEXT), 0);
    lv_label_set_text(s_score, "分 0");
    lv_obj_set_pos(s_score, 12, KI_STATUS_H + 6);

    int board = G4 * CELL + (G4 + 1) * GAP;
    int x0 = (KI_SCREEN_W - board) / 2;
    int y0 = KI_STATUS_H + 28;

    lv_obj_t *bg = ki_ui_card(s_scr, x0, y0, board, board, KI_C_RAIL, 0);
    for (int y = 0; y < G4; y++) {
        for (int x = 0; x < G4; x++) {
            s_cells[y][x] = ki_ui_card(bg, GAP + x * (CELL + GAP), GAP + y * (CELL + GAP),
                                       CELL, CELL, KI_C_RAIL2, 0);
            s_labels[y][x] = lv_label_create(s_cells[y][x]);
            lv_obj_set_style_text_font(s_labels[y][x], KI_FONT_BODY, 0);
            lv_obj_center(s_labels[y][x]);
            lv_obj_add_flag(s_labels[y][x], LV_OBJ_FLAG_HIDDEN);
        }
    }

    s_over = ki_ui_card(s_scr, 60, 90, 200, 60, KI_C_CARD, KI_C_PURPLE);
    s_over_lbl = lv_label_create(s_over);
    lv_obj_set_style_text_font(s_over_lbl, KI_FONT_BODY, 0);
    lv_obj_set_style_text_color(s_over_lbl, ki_col(KI_C_TEXT), 0);
    lv_label_set_text(s_over_lbl, KI_TR("游戏结束 · K6 再来", "Game Over · K6 Retry"));
    lv_obj_center(s_over_lbl);
    lv_obj_add_flag(s_over, LV_OBJ_FLAG_HIDDEN);

    s_hint = ki_ui_hint(s_scr, KI_TR("K2↑ K5↓ K4← K6→ · K1 退出", "K2↑ K5↓ K4← K6→ · K1 Exit"), 226);
}

static KI_VIEW_DESC_T s_desc = {
    .scr = NULL, .title = "2048", .on_event = on_event, .on_enter = on_enter, .on_tick = NULL,
};

void ki_game2048_init(void)
{
    build();
    s_desc.scr = s_scr;
    ki_ui_register(KI_VIEW_2048, &s_desc);
}
