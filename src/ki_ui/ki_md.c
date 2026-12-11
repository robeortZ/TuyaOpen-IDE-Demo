/**
 * @file ki_md.c
 * @brief Minimal Markdown renderer for the 千问办公 answer bubbles.
 *
 * Design notes:
 *  - Block level only. One label per visual line; inline ** __ ` ~~ markers and
 *    [text](url) links are reduced to plain text. There is no bold face in the
 *    firmware (single puhui 18 px), so emphasis is shown with colour/spacing.
 *  - Headings, bullets, quotes, fenced code, `|` tables and `---` rules get a
 *    distinct look, because those are the constructs 千问办公 actually emits for
 *    reports. Everything else falls through as body text.
 *  - The widget count is capped (KI_MD_MAX_LINES) so a pathological answer can
 *    never exhaust the LVGL heap.
 */

#include "ki_md.h"

#include <stdio.h>
#include <string.h>

#include "ki_theme.h"

/* A line is 8 px + 18 px of glyphs on this panel; keep the gaps small. */
#define MD_ROW_GAP     1
#define MD_HEAD_PAD    3
#define MD_INDENT      8

static bool is_space(char c)
{
    return c == ' ' || c == '\t';
}

static void rstrip(char *s)
{
    size_t n = strlen(s);
    while (n > 0 && (s[n - 1] == ' ' || s[n - 1] == '\t' || s[n - 1] == '\r')) {
        s[--n] = '\0';
    }
}

static const char *skip_spaces(const char *s)
{
    while (is_space(*s)) {
        s++;
    }
    return s;
}

/* ---- small widgets ------------------------------------------------------ */

static void spacer(lv_obj_t *parent, int w, int h)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_size(o, w, h);
    lv_obj_clear_flag(o, LV_OBJ_FLAG_SCROLLABLE);
}

static void rule(lv_obj_t *parent, int w, uint32_t color)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_size(o, w, 1);
    lv_obj_set_style_bg_color(o, ki_col(color), 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_50, 0);
    lv_obj_clear_flag(o, LV_OBJ_FLAG_SCROLLABLE);
}

static lv_obj_t *md_label(lv_obj_t *parent, const char *txt, const lv_font_t *font, uint32_t color,
                         int w, int indent, int pad_top, int letter_space)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, ki_col(color), 0);
    lv_obj_set_style_text_line_space(l, 1, 0);
    lv_obj_set_style_text_letter_space(l, letter_space, 0);
    lv_obj_set_style_pad_left(l, indent, 0);
    lv_obj_set_style_pad_top(l, pad_top, 0);
    lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(l, w - indent);
    lv_obj_set_height(l, LV_SIZE_CONTENT);
    lv_label_set_text(l, txt);
    return l;
}

/* ---- inline normalisation ---------------------------------------------- */

/* Drop `[text](url)` -> text, `![alt](url)` -> alt, `**`/`__`/backticks/`~~`,
 * and paired single `*`. Underscores inside words (file names) are kept. */
static void inline_clean(const char *src, char *dst, size_t max)
{
    size_t o = 0;

    while (*src && o + 1 < max) {
        /* images and links: keep the visible label only */
        if ((src[0] == '!' && src[1] == '[') ||
            (src[0] == '[' && strchr(src, ']') != NULL)) {
            const char *open  = strchr(src, '[');
            const char *close = open ? strchr(open, ']') : NULL;
            if (open && close) {
                const char *q = close + 1;
                if (*q == '(') {
                    const char *end = strchr(q, ')');
                    if (end) {
                        for (const char *t = open + 1; t < close && o + 1 < max; t++) {
                            dst[o++] = *t;
                        }
                        src = end + 1;
                        continue;
                    }
                }
            }
        }
        if (src[0] == '*' && src[1] == '*') {
            src += 2;
            continue;
        }
        if (src[0] == '_' && src[1] == '_') {
            src += 2;
            continue;
        }
        if (src[0] == '~' && src[1] == '~') {
            src += 2;
            continue;
        }
        if (src[0] == '`') {
            src++;
            continue;
        }
        if (src[0] == '&') {
            if (strncmp(src, "&nbsp;", 6) == 0) {
                dst[o++] = ' ';
                src += 6;
                continue;
            }
            if (strncmp(src, "&amp;", 5) == 0) {
                dst[o++] = '&';
                src += 5;
                continue;
            }
        }
        dst[o++] = *src++;
    }
    dst[o] = '\0';

    /* Paired single asterisks, e.g. *斜体*: only strip when they are balanced
     * and sit on a word boundary, so "3*4" survives. */
    size_t n = strlen(dst);
    int    stars = 0;
    for (size_t i = 0; i < n; i++) {
        if (dst[i] == '*') {
            stars++;
        }
    }
    if (stars >= 2 && (stars % 2) == 0) {
        bool drop = true;
        for (size_t i = 0; i < n && drop; i++) {
            if (dst[i] == '*' && i > 0 && i + 1 < n && dst[i - 1] != ' ' && dst[i + 1] != ' ') {
                drop = false; /* inside a word: keep it */
            }
        }
        if (drop) {
            size_t k = 0;
            for (size_t i = 0; i < n; i++) {
                if (dst[i] != '*') {
                    dst[k++] = dst[i];
                }
            }
            dst[k] = '\0';
        }
    }
}

/* ---- table rows --------------------------------------------------------- */

/* `| a | b |` -> "a · b". Separator rows (|---|:--:|) are skipped by the caller. */
static bool is_table_sep(const char *s)
{
    bool has_dash = false;
    for (const char *p = s; *p; p++) {
        if (*p == '|' || *p == ':' || *p == '-' || *p == ' ') {
            if (*p == '-') {
                has_dash = true;
            }
            continue;
        }
        return false;
    }
    return has_dash;
}

static void table_row(const char *row, char *out, size_t max)
{
    size_t o = 0;
    const char *p = row;

    while (*p == '|') {
        p++;
    }
    while (*p && o + 8 < max) {
        const char *end = strchr(p, '|');
        size_t      n   = end ? (size_t)(end - p) : strlen(p);
        while (n > 0 && is_space(p[0])) {
            p++;
            n--;
        }
        while (n > 0 && is_space(p[n - 1])) {
            n--;
        }
        if (n > 0) {
            if (o > 0) {
                out[o++] = ' ';
                out[o++] = 0xE2; /* · as a dim column separator */
                out[o++] = 0x80;
                out[o++] = 0xA2;
                out[o++] = ' ';
            }
            size_t take = n < max - o - 1 ? n : max - o - 1;
            memcpy(out + o, p, take);
            o += take;
        }
        if (!end) {
            break;
        }
        p = end + 1;
    }
    out[o] = '\0';
    if (o == 0) {
        snprintf(out, max, "%s", row);
    }
}

/* ---- block classification ---------------------------------------------- */

static int heading_level(const char *s)
{
    int n = 0;
    while (s[n] == '#') {
        n++;
    }
    if (n >= 1 && n <= 6 && (s[n] == ' ' || s[n] == '\t')) {
        return n;
    }
    return 0;
}

static bool is_fence(const char *s)
{
    return s[0] == '`' && s[1] == '`' && s[2] == '`';
}

static bool is_rule(const char *s)
{
    int n = 0;
    for (const char *p = s; *p; p++) {
        if (*p == '-' || *p == '*' || *p == '_') {
            n++;
        } else if (*p != ' ') {
            return false;
        }
    }
    return n >= 3;
}

/* "- text", "* text", "+ text" -> bullet; returns the body or NULL. */
static const char *bullet_body(const char *s)
{
    const char *p = skip_spaces(s);
    if ((p[0] == '-' || p[0] == '*' || p[0] == '+') && is_space(p[1]) && p[2] != '\0') {
        return skip_spaces(p + 1);
    }
    return NULL;
}

/* "1. text" / "1) text" -> keep the marker, body returned for reference. */
static bool is_numbered(const char *s)
{
    const char *p = skip_spaces(s);
    int         d = 0;
    while (*p >= '0' && *p <= '9' && d < 3) {
        p++;
        d++;
    }
    return d > 0 && (p[0] == '.' || p[0] == ')') && is_space(p[1]);
}

/* ---- entry -------------------------------------------------------------- */

void ki_md_render(lv_obj_t *parent, const char *md, const lv_font_t *font, uint32_t color)
{
    if (parent == NULL || md == NULL || md[0] == '\0') {
        return;
    }

    int w = lv_obj_get_content_width(parent);
    if (w <= 0) {
        lv_obj_update_layout(parent);
        w = lv_obj_get_content_width(parent);
    }
    if (w <= 4) {
        return;
    }

    char        raw[KI_MD_LINE_MAX];
    char        txt[KI_MD_LINE_MAX];
    const char *p          = md;
    bool        in_code    = false;
    lv_obj_t   *code_box   = NULL;
    int         used       = 0;

    while (*p && used < KI_MD_MAX_LINES) {
        /* one source line */
        const char *eol = strchr(p, '\n');
        size_t      n   = eol ? (size_t)(eol - p) : strlen(p);
        if (n >= sizeof(raw)) {
            n = sizeof(raw) - 1;
        }
        memcpy(raw, p, n);
        raw[n] = '\0';
        p      = eol ? eol + 1 : p + n;
        rstrip(raw);
        used++;

        if (is_fence(raw)) {
            in_code = !in_code;
            code_box = NULL;
            if (!in_code) {
                spacer(parent, w, 2);
            }
            continue;
        }

        if (in_code) {
            if (code_box == NULL) {
                code_box = lv_obj_create(parent);
                lv_obj_remove_style_all(code_box);
                lv_obj_set_width(code_box, w);
                lv_obj_set_height(code_box, LV_SIZE_CONTENT);
                lv_obj_set_style_bg_color(code_box, ki_col(color), 0);
                lv_obj_set_style_bg_opa(code_box, LV_OPA_10, 0);
                lv_obj_set_style_radius(code_box, 4, 0);
                lv_obj_set_style_pad_all(code_box, 4, 0);
                lv_obj_set_style_pad_row(code_box, 1, 0);
                lv_obj_clear_flag(code_box, LV_OBJ_FLAG_SCROLLABLE);
                lv_obj_set_flex_flow(code_box, LV_FLEX_FLOW_COLUMN);
                lv_obj_set_flex_align(code_box, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START,
                                      LV_FLEX_ALIGN_START);
            }
            /* Code keeps its own indentation; nothing is stripped here. */
            md_label(code_box, raw[0] ? raw : " ", font, KI_C_DIM, w - 8, 0, 0, 0);
            continue;
        }

        if (raw[0] == '\0') {
            spacer(parent, w, 3);
            continue;
        }

        int hl = heading_level(raw);
        if (hl > 0) {
            inline_clean(skip_spaces(raw + hl), txt, sizeof(txt));
            md_label(parent, txt, font, KI_C_PURPLE, w, 0, MD_HEAD_PAD, 1);
            continue;
        }

        if (is_rule(raw)) {
            spacer(parent, w, 4);
            rule(parent, w, KI_C_LINE);
            spacer(parent, w, 3);
            continue;
        }

        if (raw[0] == '|') {
            if (is_table_sep(raw)) {
                continue; /* |---|---| underline */
            }
            table_row(raw, txt, sizeof(txt));
            md_label(parent, txt, font, color, w, 0, 0, 0);
            continue;
        }

        if (raw[0] == '>') {
            inline_clean(skip_spaces(raw + 1), txt, sizeof(txt));
            char q[KI_MD_LINE_MAX];
            snprintf(q, sizeof(q), "│ %s", txt);
            md_label(parent, q, font, KI_C_DIM, w, 0, 0, 0);
            continue;
        }

        const char *body = bullet_body(raw);
        if (body) {
            inline_clean(body, txt, sizeof(txt));
            char b[KI_MD_LINE_MAX];
            int  depth = (int)(body - raw);
            snprintf(b, sizeof(b), "• %s", txt);
            md_label(parent, b, font, color, w, depth >= 2 ? MD_INDENT : 0, 0, 0);
            continue;
        }

        if (is_numbered(raw)) {
            inline_clean(raw, txt, sizeof(txt));
            md_label(parent, txt, font, color, w, 0, 0, 0);
            continue;
        }

        inline_clean(raw, txt, sizeof(txt));
        if (txt[0]) {
            md_label(parent, txt, font, color, w, 0, 0, 0);
        }
    }

    if (*p) {
        md_label(parent, "…", font, KI_C_DIM, w, 0, 0, 0);
    }
}
