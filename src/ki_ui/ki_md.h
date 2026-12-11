/**
 * @file ki_md.h
 * @brief Minimal Markdown -> LVGL renderer for 千问办公 answers.
 *
 * 千问办公 returns Markdown (headings, bullets, tables, fenced code). The board
 * has one 18 px face and a 320x240 panel, so the renderer is block level: every
 * visual line becomes one LVGL label inside a column container, headings use
 * the accent colour plus letter spacing, and inline markers (**bold**, `code`,
 * links) are reduced to their text.
 */

#ifndef __KI_MD_H__
#define __KI_MD_H__

#include <stdint.h>

#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Hard caps: a runaway answer must not build an unbounded widget tree. */
#define KI_MD_MAX_LINES 128
#define KI_MD_LINE_MAX  512

/**
 * Render @p md into @p parent.
 *
 * @param parent  column-flex container with a known width (the bubble row).
 * @param md      NUL-terminated Markdown text (may contain \r\n).
 * @param font    face for the body lines.
 * @param color   palette value (KI_C_TEXT / KI_C_RED / ...) for body text.
 */
void ki_md_render(lv_obj_t *parent, const char *md, const lv_font_t *font, uint32_t color);

#ifdef __cplusplus
}
#endif

#endif /* __KI_MD_H__ */
