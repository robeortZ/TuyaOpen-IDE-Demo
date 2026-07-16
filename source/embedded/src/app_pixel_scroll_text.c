/**
 * @file app_pixel_scroll_text.c
 * @brief Scrolling rainbow text effect for the pixel matrix
 * @copyright Copyright (c) Tuya Inc.
 */
#include "app_pixel_scroll_text.h"
#include "app_pixel_anim.h"
#include "app_pixel_gravity.h"
#include "board_pixel_api.h"
#include "led_font.h"
#include "led_font_cn.h"
#include "tal_api.h"
#include "cJSON.h"
#include <string.h>
#include <ctype.h>
#include <math.h>
#include <stdio.h>

/* ---------------------------------------------------------------------------
 * Macros
 * --------------------------------------------------------------------------- */
#define SCROLL_COLOR_RESOLUTION  1000u
#define SCROLL_BRIGHTNESS        0.05f
#define SCROLL_MATRIX_SIZE       32
#define SCROLL_TEXT_Y_ASCII      12
#define SCROLL_TEXT_Y_CN         8
#define SCROLL_CN_ADVANCE        16
#define SCROLL_DEFAULT_MESSAGE   "Hi! it's TuyaOpen"
#define SCROLL_FRAME_DELAY_MS    50u

/* ---------------------------------------------------------------------------
 * File scope variables
 * --------------------------------------------------------------------------- */
static char s_display_text[APP_PIXEL_SCROLL_TEXT_MAX_LEN + 1];
static uint32_t s_message_gen = 0;
static uint32_t s_render_gen = 0;
static int32_t s_scroll_pos = SCROLL_MATRIX_SIZE;
static float s_base_hue = 0.0f;
static uint32_t s_text_width = 0;
static MUTEX_HANDLE s_text_mutex = NULL;

/* ---------------------------------------------------------------------------
 * Forward declarations
 * --------------------------------------------------------------------------- */
static void __scroll_reset_anim_state(void);
static void __scroll_render_ascii_char(int32_t x, int32_t y, char ch, float hue);
static void __scroll_render_cn_glyph(int32_t x, int32_t y, const uint8_t *data, float hue);
static int __scroll_utf8_next(const char *s, uint32_t *cp_out);
static bool __scroll_is_led_char(unsigned char ch);
static void __scroll_sanitize_display(const char *in, char *out, size_t out_len);
static void __scroll_strip_display_suffix(char *text);
static void __scroll_finalize_display_text(char *text, size_t text_len);
static uint32_t __scroll_calc_text_width(const char *text);
static const char *__scroll_json_get_string(const cJSON *item);

/* ---------------------------------------------------------------------------
 * Function implementations
 * --------------------------------------------------------------------------- */
/**
 * @brief Reset scroll animation state for a new message
 * @return none
 */
static void __scroll_reset_anim_state(void)
{
    s_scroll_pos = SCROLL_MATRIX_SIZE;
    s_base_hue = 0.0f;
    s_text_width = 0;
}

/**
 * @brief Decode one UTF-8 code point
 * @param[in] s input bytes
 * @param[out] cp_out Unicode scalar
 * @return byte length (>=1), or -1 on invalid lead (caller should skip 1 byte)
 */
static int __scroll_utf8_next(const char *s, uint32_t *cp_out)
{
    unsigned char c0 = 0;
    unsigned char c1 = 0;
    unsigned char c2 = 0;
    unsigned char c3 = 0;

    if (s == NULL || cp_out == NULL || s[0] == '\0') {
        return -1;
    }

    c0 = (unsigned char)s[0];
    if (c0 < 0x80u) {
        *cp_out = c0;
        return 1;
    }

    if ((c0 & 0xE0u) == 0xC0u) {
        c1 = (unsigned char)s[1];
        if ((c1 & 0xC0u) != 0x80u) {
            return -1;
        }
        *cp_out = ((uint32_t)(c0 & 0x1Fu) << 6) | (uint32_t)(c1 & 0x3Fu);
        return 2;
    }

    if ((c0 & 0xF0u) == 0xE0u) {
        c1 = (unsigned char)s[1];
        c2 = (unsigned char)s[2];
        if ((c1 & 0xC0u) != 0x80u || (c2 & 0xC0u) != 0x80u) {
            return -1;
        }
        *cp_out = ((uint32_t)(c0 & 0x0Fu) << 12) | ((uint32_t)(c1 & 0x3Fu) << 6) |
                  (uint32_t)(c2 & 0x3Fu);
        return 3;
    }

    if ((c0 & 0xF8u) == 0xF0u) {
        c1 = (unsigned char)s[1];
        c2 = (unsigned char)s[2];
        c3 = (unsigned char)s[3];
        if ((c1 & 0xC0u) != 0x80u || (c2 & 0xC0u) != 0x80u || (c3 & 0xC0u) != 0x80u) {
            return -1;
        }
        *cp_out = ((uint32_t)(c0 & 0x07u) << 18) | ((uint32_t)(c1 & 0x3Fu) << 12) |
                  ((uint32_t)(c2 & 0x3Fu) << 6) | (uint32_t)(c3 & 0x3Fu);
        return 4;
    }

    return -1;
}

/**
 * @brief Render one 8x8 ASCII character with rainbow hue
 * @param[in] x left x
 * @param[in] y top y
 * @param[in] ch ASCII character
 * @param[in] hue base HSV hue
 * @return none
 */
static void __scroll_render_ascii_char(int32_t x, int32_t y, char ch, float hue)
{
    char upper_ch = (ch >= 'a' && ch <= 'z') ? (char)(ch - 'a' + 'A') : ch;
    const LED_FONT_CHAR_T *font_char = get_font_char(upper_ch);
    int row = 0;
    int col = 0;

    for (row = 0; row < 8; row++) {
        int display_y = y + row;
        uint8_t row_data = 0;

        if (display_y < 0 || display_y >= SCROLL_MATRIX_SIZE) {
            continue;
        }

        row_data = font_char->data[row];
        for (col = 0; col < 8; col++) {
            int display_x = x + col;
            float pixel_hue = 0.0f;
            PIXEL_COLOR_T color;

            if (display_x < 0 || display_x >= SCROLL_MATRIX_SIZE) {
                continue;
            }

            if (row_data & (0x80 >> col)) {
                pixel_hue = fmodf(hue + (float)display_x * 12.0f, 360.0f);
                color = board_pixel_hsv_to_pixel_color(pixel_hue, 1.0f, 1.0f,
                                                         SCROLL_BRIGHTNESS, SCROLL_COLOR_RESOLUTION);
                app_pixel_gravity_fb_set_pixel_color((int16_t)display_x, (int16_t)display_y, &color,
                                                     SCROLL_COLOR_RESOLUTION, SCROLL_BRIGHTNESS);
            }
        }
    }
}

/**
 * @brief Render one 16x16 Chinese glyph with rainbow hue
 * @param[in] x left x
 * @param[in] y top y
 * @param[in] data 32-byte glyph bitmap (row-major, 2 bytes/row)
 * @param[in] hue base HSV hue
 * @return none
 */
static void __scroll_render_cn_glyph(int32_t x, int32_t y, const uint8_t *data, float hue)
{
    int row = 0;
    int col = 0;

    if (data == NULL) {
        return;
    }

    for (row = 0; row < LED_CN_FONT_SIZE; row++) {
        int display_y = y + row;
        uint8_t b0 = data[row * 2];
        uint8_t b1 = data[row * 2 + 1];

        if (display_y < 0 || display_y >= SCROLL_MATRIX_SIZE) {
            continue;
        }

        for (col = 0; col < LED_CN_FONT_SIZE; col++) {
            int display_x = x + col;
            uint8_t bit = 0;
            float pixel_hue = 0.0f;
            PIXEL_COLOR_T color;

            if (display_x < 0 || display_x >= SCROLL_MATRIX_SIZE) {
                continue;
            }

            if (col < 8) {
                bit = (uint8_t)(b0 & (0x80u >> col));
            } else {
                bit = (uint8_t)(b1 & (0x80u >> (col - 8)));
            }

            if (bit != 0) {
                pixel_hue = fmodf(hue + (float)display_x * 12.0f, 360.0f);
                color = board_pixel_hsv_to_pixel_color(pixel_hue, 1.0f, 1.0f,
                                                         SCROLL_BRIGHTNESS, SCROLL_COLOR_RESOLUTION);
                app_pixel_gravity_fb_set_pixel_color((int16_t)display_x, (int16_t)display_y, &color,
                                                     SCROLL_COLOR_RESOLUTION, SCROLL_BRIGHTNESS);
            }
        }
    }
}

/**
 * @brief Check if character can be rendered on the 8x8 LED font
 * @param[in] ch byte to test
 * @return true if supported
 */
static bool __scroll_is_led_char(unsigned char ch)
{
    if (ch == ' ' || ch == '\'' || ch == '"' || ch == '-' || ch == '_' || ch == ':' ||
        ch == '.' || ch == ',' || ch == '!' || ch == '?') {
        return true;
    }

    return isalnum((int)ch) != 0;
}

/**
 * @brief Keep LED-renderable UTF-8: ASCII glyphs + built-in Chinese subset
 * @param[in] in input UTF-8 string
 * @param[out] out sanitized output
 * @param[in] out_len output buffer size
 * @return none
 */
static void __scroll_sanitize_display(const char *in, char *out, size_t out_len)
{
    size_t oi = 0;
    const char *p = NULL;

    if (in == NULL || out == NULL || out_len == 0) {
        return;
    }

    out[0] = '\0';
    p = in;
    while (*p != '\0' && oi + 1 < out_len) {
        uint32_t cp = 0;
        int n = __scroll_utf8_next(p, &cp);

        if (n < 0) {
            p++;
            continue;
        }

        if (cp < 0x80u) {
            if (__scroll_is_led_char((unsigned char)cp) && oi + 1 < out_len) {
                out[oi++] = (char)cp;
            }
        } else if (cp <= 0xFFFFu && led_cn_get_glyph((uint16_t)cp) != NULL) {
            if (oi + (size_t)n < out_len) {
                memcpy(out + oi, p, (size_t)n);
                oi += (size_t)n;
            } else {
                break;
            }
        }

        p += n;
    }
    out[oi] = '\0';
}

/**
 * @brief Trim leading/trailing ASCII whitespace in place
 * @param[in,out] text string to trim
 * @return none
 */
static void __scroll_trim_ascii(char *text)
{
    size_t len = 0;
    size_t start = 0;

    if (text == NULL) {
        return;
    }

    while (text[start] != '\0' && isspace((unsigned char)text[start])) {
        start++;
    }

    if (start > 0) {
        memmove(text, text + start, strlen(text + start) + 1);
    }

    len = strlen(text);
    while (len > 0 && isspace((unsigned char)text[len - 1])) {
        text[len - 1] = '\0';
        len--;
    }
}

/**
 * @brief Remove common Chinese command suffixes from extracted display text
 * @param[in,out] text extracted utterance fragment
 * @return none
 */
static void __scroll_strip_display_suffix(char *text)
{
    static const char *suffixes[] = {
        "这句话", "这句文本", "这段文字", "这些字", "这几个字", "这段文本", NULL
    };
    size_t i = 0;
    size_t len = 0;
    bool changed = true;

    if (text == NULL) {
        return;
    }

    while (changed) {
        changed = false;
        len = strlen(text);

        if (len >= 3 && (unsigned char)text[len - 3] == 0xe3 &&
            (unsigned char)text[len - 2] == 0x80 &&
            (unsigned char)text[len - 1] == 0x82) {
            text[len - 3] = '\0';
            changed = true;
            continue;
        }

        len = strlen(text);
        for (i = 0; suffixes[i] != NULL; i++) {
            size_t slen = strlen(suffixes[i]);
            if (len >= slen && memcmp(text + len - slen, suffixes[i], slen) == 0) {
                text[len - slen] = '\0';
                changed = true;
                break;
            }
        }
    }

    __scroll_trim_ascii(text);
}

/**
 * @brief Normalize extracted display text for LED rendering
 * @param[in,out] text buffer with extracted content
 * @param[in] text_len buffer capacity
 * @return none
 */
static void __scroll_finalize_display_text(char *text, size_t text_len)
{
    char sanitized[APP_PIXEL_SCROLL_TEXT_MAX_LEN + 1];

    if (text == NULL || text_len == 0) {
        return;
    }

    __scroll_strip_display_suffix(text);
    __scroll_sanitize_display(text, sanitized, sizeof(sanitized));
    snprintf(text, text_len, "%s", sanitized);
}

/**
 * @brief Calculate scroll pixel width for mixed ASCII + Chinese text
 * @param[in] text UTF-8 message
 * @return width in pixels
 */
static uint32_t __scroll_calc_text_width(const char *text)
{
    uint32_t width = 0;
    const char *p = NULL;

    if (text == NULL) {
        return 0;
    }

    p = text;
    while (*p != '\0') {
        uint32_t cp = 0;
        int n = __scroll_utf8_next(p, &cp);

        if (n < 0) {
            p++;
            continue;
        }

        if (cp < 0x80u) {
            char ch = (char)cp;
            char upper = (ch >= 'a' && ch <= 'z') ? (char)(ch - 'a' + 'A') : ch;
            const LED_FONT_CHAR_T *fc = get_font_char(upper);
            width += (uint32_t)fc->width;
        } else {
            width += (uint32_t)SCROLL_CN_ADVANCE;
        }

        p += n;
    }

    return width;
}

/**
 * @brief Get JSON string field safely
 * @param[in] item JSON item
 * @return string pointer or NULL
 */
static const char *__scroll_json_get_string(const cJSON *item)
{
    if (item == NULL || !cJSON_IsString(item) || item->valuestring == NULL) {
        return NULL;
    }

    return item->valuestring;
}

/**
 * @brief Extract substring between UTF-8 prefix and suffix
 * @param[in] asr source utterance
 * @param[in] prefix leading keyword
 * @param[in] suffix trailing keyword
 * @param[out] out output buffer
 * @param[in] out_len output size
 * @return true if extracted
 */
static bool __scroll_extract_between(const char *asr, const char *prefix, const char *suffix,
                                     char *out, size_t out_len)
{
    const char *start = NULL;
    const char *end = NULL;
    size_t len = 0;

    if (asr == NULL || prefix == NULL || suffix == NULL || out == NULL || out_len == 0) {
        return false;
    }

    start = strstr(asr, prefix);
    if (start == NULL) {
        return false;
    }
    start += strlen(prefix);

    end = strstr(start, suffix);
    if (end == NULL || end <= start) {
        return false;
    }

    len = (size_t)(end - start);
    if (len >= out_len) {
        len = out_len - 1;
    }

    memcpy(out, start, len);
    out[len] = '\0';
    __scroll_trim_ascii(out);
    return (out[0] != '\0');
}

/**
 * @brief Extract substring after a UTF-8 prefix
 * @param[in] asr source utterance
 * @param[in] prefix leading keyword
 * @param[out] out output buffer
 * @param[in] out_len output size
 * @return true if extracted
 */
static bool __scroll_extract_after(const char *asr, const char *prefix, char *out, size_t out_len)
{
    const char *start = NULL;

    if (asr == NULL || prefix == NULL || out == NULL || out_len == 0) {
        return false;
    }

    start = strstr(asr, prefix);
    if (start == NULL) {
        return false;
    }
    start += strlen(prefix);

    snprintf(out, out_len, "%s", start);
    __scroll_trim_ascii(out);
    return (out[0] != '\0');
}

/**
 * @brief Case-insensitive English pattern: "show/display ... on (the) screen"
 * @param[in] asr source utterance
 * @param[in] verb "show" or "display"
 * @param[out] out output buffer
 * @param[in] out_len output size
 * @return true if extracted
 */
static bool __scroll_extract_english(const char *asr, const char *verb, char *out, size_t out_len)
{
    char lower[APP_PIXEL_SCROLL_TEXT_MAX_LEN + 1];
    const char *on_screen = NULL;
    const char *on_the_screen = NULL;
    const char *end = NULL;
    const char *verb_pos = NULL;
    size_t verb_len = 0;
    size_t content_len = 0;

    if (asr == NULL || verb == NULL || out == NULL || out_len == 0) {
        return false;
    }

    snprintf(lower, sizeof(lower), "%s", asr);
    for (size_t i = 0; lower[i] != '\0'; i++) {
        lower[i] = (char)tolower((unsigned char)lower[i]);
    }

    verb_len = strlen(verb);
    verb_pos = strstr(lower, verb);
    if (verb_pos == NULL) {
        return false;
    }
    verb_pos += verb_len;
    while (*verb_pos == ' ') {
        verb_pos++;
    }

    on_the_screen = strstr(verb_pos, "on the screen");
    on_screen = strstr(verb_pos, "on screen");
    if (on_the_screen != NULL) {
        end = on_the_screen;
    } else if (on_screen != NULL) {
        end = on_screen;
    } else {
        return false;
    }

    while (end > verb_pos && isspace((unsigned char)*(end - 1))) {
        end--;
    }

    if (end <= verb_pos) {
        return false;
    }

    content_len = (size_t)(end - verb_pos);
    if (content_len >= out_len) {
        content_len = out_len - 1;
    }

    memcpy(out, asr + (verb_pos - lower), content_len);
    out[content_len] = '\0';
    __scroll_trim_ascii(out);
    return (out[0] != '\0');
}

/**
 * @brief Show scrolling text on the pixel matrix (mode 0)
 * @param[in] text UTF-8 text; printable ASCII and built-in Chinese glyphs
 * @return OPRT_OK on success, OPRT_INVALID_PARM if empty after sanitization
 */
OPERATE_RET app_pixel_scroll_text_show(const char *text)
{
    char sanitized[APP_PIXEL_SCROLL_TEXT_MAX_LEN + 1];

    if (text == NULL) {
        return OPRT_INVALID_PARM;
    }

    __scroll_sanitize_display(text, sanitized, sizeof(sanitized));
    if (sanitized[0] == '\0') {
        PR_NOTICE("scroll text: no LED glyphs in '%s'", text);
        return OPRT_INVALID_PARM;
    }

    if (s_text_mutex == NULL) {
        tal_mutex_create_init(&s_text_mutex);
    }

    tal_mutex_lock(s_text_mutex);
    snprintf(s_display_text, sizeof(s_display_text), "%s", sanitized);
    s_message_gen++;
    tal_mutex_unlock(s_text_mutex);

    app_pixel_anim_set_mode(0);
    PR_NOTICE("scroll text show: %s", sanitized);
    return OPRT_OK;
}

/**
 * @brief Extract raw display payload from an ASR utterance (before filtering)
 * @param[in] asr_utf8 ASR result string
 * @param[out] out display text buffer
 * @param[in] out_len output buffer size
 * @return true if utterance matches a display-on-screen command
 */
static bool __scroll_try_extract_raw(const char *asr_utf8, char *out, size_t out_len)
{
    if (asr_utf8 == NULL || out == NULL || out_len == 0) {
        return false;
    }

    out[0] = '\0';

    if (__scroll_extract_between(asr_utf8, "\xe6\x8a\x8a", "\xe6\x98\xbe\xe7\xa4\xba\xe5\x88\xb0\xe5\xb1\x8f\xe5\xb9\x95\xe4\xb8\x8a",
                                 out, out_len)) {
        return true;
    }
    if (__scroll_extract_between(asr_utf8, "\xe6\x8a\x8a", "\xe6\x98\xbe\xe7\xa4\xba\xe5\x9c\xa8\xe5\xb1\x8f\xe5\xb9\x95\xe4\xb8\x8a",
                                 out, out_len)) {
        return true;
    }
    if (__scroll_extract_after(asr_utf8, "\xe5\x9c\xa8\xe5\xb1\x8f\xe5\xb9\x95\xe4\xb8\x8a\xe6\x98\xbe\xe7\xa4\xba", out, out_len)) {
        return true;
    }
    if (__scroll_extract_after(asr_utf8, "\xe5\xb1\x8f\xe5\xb9\x95\xe4\xb8\x8a\xe6\x98\xbe\xe7\xa4\xba", out, out_len)) {
        return true;
    }
    if (__scroll_extract_after(asr_utf8, "\xe5\xb1\x8f\xe5\xb9\x95\xe6\x98\xbe\xe7\xa4\xba", out, out_len)) {
        return true;
    }
    if (__scroll_extract_after(asr_utf8, "\xe4\xb8\x8a\xe6\x98\xbe\xe7\xa4\xba", out, out_len)) {
        return true;
    }
    if (__scroll_extract_english(asr_utf8, "display", out, out_len)) {
        return true;
    }
    if (__scroll_extract_english(asr_utf8, "show", out, out_len)) {
        return true;
    }

    return false;
}

/**
 * @brief Try to parse a voice/ASR utterance into display text
 * @param[in] asr_utf8 ASR result string
 * @param[out] out display text buffer
 * @param[in] out_len output buffer size
 * @return true if utterance matches a display-on-screen command
 */
bool app_pixel_scroll_text_parse_asr_command(const char *asr_utf8, char *out, size_t out_len)
{
    if (!__scroll_try_extract_raw(asr_utf8, out, out_len)) {
        return false;
    }

    __scroll_finalize_display_text(out, out_len);
    return (out[0] != '\0');
}

/**
 * @brief Parse ASR display intent and show scrolling text immediately
 * @param[in] asr_utf8 ASR result string
 * @return OPRT_OK if displayed, OPRT_COM_ERROR if not a display command
 */
OPERATE_RET app_pixel_scroll_text_handle_asr(const char *asr_utf8)
{
    char raw_text[APP_PIXEL_SCROLL_TEXT_MAX_LEN + 1];
    char display_text[APP_PIXEL_SCROLL_TEXT_MAX_LEN + 1];

    if (asr_utf8 == NULL) {
        return OPRT_INVALID_PARM;
    }

    if (!__scroll_try_extract_raw(asr_utf8, raw_text, sizeof(raw_text))) {
        return OPRT_COM_ERROR;
    }

    snprintf(display_text, sizeof(display_text), "%s", raw_text);
    __scroll_finalize_display_text(display_text, sizeof(display_text));
    if (display_text[0] == '\0') {
        PR_NOTICE("display intent '%s' has no glyphs in built-in font", raw_text);
        return OPRT_COM_ERROR;
    }

    PR_NOTICE("ASR display text: %s", display_text);
    return app_pixel_scroll_text_show(display_text);
}

/**
 * @brief Try to read display text from skill JSON
 * @param[in] root skill JSON root
 * @param[out] out output buffer
 * @param[in] out_len output size
 * @return true if text field found
 */
static bool __scroll_skill_pick_text(cJSON *root, char *out, size_t out_len)
{
    const cJSON *node = NULL;
    const char *text = NULL;

    if (root == NULL || out == NULL || out_len == 0) {
        return false;
    }

    node = cJSON_GetObjectItem(root, "content");
    text = __scroll_json_get_string(node);
    if (text != NULL && text[0] != '\0') {
        snprintf(out, out_len, "%s", text);
        return true;
    }

    node = cJSON_GetObjectItem(root, "text");
    text = __scroll_json_get_string(node);
    if (text != NULL && text[0] != '\0') {
        snprintf(out, out_len, "%s", text);
        return true;
    }

    node = cJSON_GetObjectItem(root, "skillContent");
    if (cJSON_IsObject(node)) {
        const cJSON *sub = cJSON_GetObjectItem(node, "text");
        text = __scroll_json_get_string(sub);
        if (text != NULL && text[0] != '\0') {
            snprintf(out, out_len, "%s", text);
            return true;
        }
        sub = cJSON_GetObjectItem(node, "content");
        text = __scroll_json_get_string(sub);
        if (text != NULL && text[0] != '\0') {
            snprintf(out, out_len, "%s", text);
            return true;
        }
        sub = cJSON_GetObjectItem(node, "displayText");
        text = __scroll_json_get_string(sub);
        if (text != NULL && text[0] != '\0') {
            snprintf(out, out_len, "%s", text);
            return true;
        }
    }

    return false;
}

/**
 * @brief Try to handle an AI skill JSON payload for screen text display
 * @param[in] root skill JSON root object
 * @return OPRT_OK if handled, OPRT_COM_ERROR if not a display skill
 */
OPERATE_RET app_pixel_scroll_text_try_skill(cJSON *root)
{
    const char *code = NULL;
    char text[APP_PIXEL_SCROLL_TEXT_MAX_LEN + 1];

    if (root == NULL) {
        return OPRT_INVALID_PARM;
    }

    code = __scroll_json_get_string(cJSON_GetObjectItem(root, "code"));
    if (code == NULL) {
        return OPRT_COM_ERROR;
    }

    if (strcmp(code, "display_text") != 0 && strcmp(code, "pixel_text") != 0 &&
        strcmp(code, "pixel_display") != 0 && strcmp(code, "screen_text") != 0) {
        return OPRT_COM_ERROR;
    }

    if (!__scroll_skill_pick_text(root, text, sizeof(text))) {
        PR_ERR("display skill missing text field");
        return OPRT_INVALID_PARM;
    }

    return app_pixel_scroll_text_show(text);
}

/**
 * @brief Render one frame of the scrolling text effect
 * @return none
 */
void app_pixel_scroll_text_render(void)
{
    char message[APP_PIXEL_SCROLL_TEXT_MAX_LEN + 1];
    int32_t char_x = 0;
    const char *p = NULL;

    message[0] = '\0';
    if (s_text_mutex != NULL) {
        tal_mutex_lock(s_text_mutex);
    }

    if (s_display_text[0] != '\0') {
        snprintf(message, sizeof(message), "%s", s_display_text);
    } else {
        snprintf(message, sizeof(message), "%s", SCROLL_DEFAULT_MESSAGE);
    }

    if (s_render_gen != s_message_gen) {
        __scroll_reset_anim_state();
        s_text_width = __scroll_calc_text_width(message);
        s_render_gen = s_message_gen;
    }

    if (s_text_mutex != NULL) {
        tal_mutex_unlock(s_text_mutex);
    }

    app_pixel_gravity_fb_clear();

    s_scroll_pos--;
    if (s_scroll_pos < -(int32_t)s_text_width) {
        s_scroll_pos = SCROLL_MATRIX_SIZE;
    }

    char_x = s_scroll_pos;
    p = message;
    while (*p != '\0') {
        uint32_t cp = 0;
        int n = __scroll_utf8_next(p, &cp);
        int32_t advance = 0;

        if (n < 0) {
            p++;
            continue;
        }

        if (cp < 0x80u) {
            char ch = (char)cp;
            char upper = (ch >= 'a' && ch <= 'z') ? (char)(ch - 'a' + 'A') : ch;
            const LED_FONT_CHAR_T *fc = get_font_char(upper);

            advance = (int32_t)fc->width;
            if (char_x + advance >= 0 && char_x < SCROLL_MATRIX_SIZE) {
                __scroll_render_ascii_char(char_x, SCROLL_TEXT_Y_ASCII, ch, s_base_hue);
            }
        } else if (cp <= 0xFFFFu) {
            const LED_CN_GLYPH_T *g = led_cn_get_glyph((uint16_t)cp);

            advance = SCROLL_CN_ADVANCE;
            if (g != NULL && char_x + advance >= 0 && char_x < SCROLL_MATRIX_SIZE) {
                __scroll_render_cn_glyph(char_x, SCROLL_TEXT_Y_CN, g->data, s_base_hue);
            }
        } else {
            advance = SCROLL_CN_ADVANCE;
        }

        char_x += advance;
        p += n;
    }

    app_pixel_frame_present();

    s_base_hue += 3.0f;
    if (s_base_hue > 360.0f) {
        s_base_hue -= 360.0f;
    }

    tal_system_sleep(SCROLL_FRAME_DELAY_MS);
}

/**
 * @brief Load the default boot welcome message into the scroll buffer
 * @return OPRT_OK on success
 */
OPERATE_RET app_pixel_scroll_text_show_default(void)
{
    return app_pixel_scroll_text_show(SCROLL_DEFAULT_MESSAGE);
}
