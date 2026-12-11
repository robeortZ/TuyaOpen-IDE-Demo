/**
 * @file ki_theme.h
 * @brief Warm light / soft dark palette shared by the ki-board screens.
 *
 * KI_C_* are runtime values (default: warm daylight). Screens keep calling
 * ki_col(KI_C_BG); theme switches update the variables and refresh widgets.
 */

#ifndef __KI_THEME_H__
#define __KI_THEME_H__

#include <stdbool.h>
#include <stdint.h>

#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    KI_THEME_LIGHT = 0,
    KI_THEME_DARK  = 1,
} KI_THEME_MODE_E;

/* Palette slots — assigned by ki_theme_set_mode(). */
extern uint32_t KI_C_PURPLE; /* accent (warm coral / soft violet) */
extern uint32_t KI_C_GREEN;
extern uint32_t KI_C_YELLOW;
extern uint32_t KI_C_RED;
extern uint32_t KI_C_BG;
extern uint32_t KI_C_RAIL;
extern uint32_t KI_C_CARD;
extern uint32_t KI_C_RAIL2;
extern uint32_t KI_C_LINE;
extern uint32_t KI_C_TEXT;
extern uint32_t KI_C_DIM;
extern uint32_t KI_C_FUR;
extern uint32_t KI_C_SEL;     /* selected row / card */
extern uint32_t KI_C_STATUS;  /* top status bar */
extern uint32_t KI_C_USER_BUB;
extern uint32_t KI_C_USER_TXT;
extern uint32_t KI_C_HEAD;     /* task-detail header band (soft green) */
extern uint32_t KI_C_HEAD_TXT; /* title on that band */
extern uint32_t KI_C_PANEL;    /* conversation well behind the bubbles */

/* 复用 your_chat_bot 的普黑 18px 字体；固件只编译这一份字库。 */
LV_FONT_DECLARE(ui_font_puhui_18_2);
#define KI_FONT_SMALL (&ui_font_puhui_18_2)
#define KI_FONT_BODY  (&ui_font_puhui_18_2)

static inline lv_color_t ki_col(uint32_t rgb)
{
    return lv_color_hex(rgb);
}

void           ki_theme_init(void);
void           ki_theme_set_mode(KI_THEME_MODE_E mode);
KI_THEME_MODE_E ki_theme_get_mode(void);
void           ki_theme_toggle(void);
bool           ki_theme_is_dark(void);

/** Request a mode change from a non-LVGL thread (e.g. MCP). Drained on tick. */
void ki_theme_request(KI_THEME_MODE_E mode);
void ki_theme_request_toggle(void);
/** Apply a pending MCP/settings request; returns true if mode changed. */
bool ki_theme_poll_request(void);

#ifdef __cplusplus
}
#endif

#endif /* __KI_THEME_H__ */
