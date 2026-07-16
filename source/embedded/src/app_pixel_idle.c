/**
 * @file app_pixel_idle.c
 * @brief Idle screensaver time overlay with Pac-Man eat animation
 * @copyright Copyright (c) Tuya Inc.
 */
#include "app_pixel_idle.h"
#include "app_pixel_gravity.h"
#include "tal_api.h"
#include "tal_time_service.h"
#include <stdio.h>
#include <string.h>
#include <math.h>

#define IDLE_CLOCK_BRIGHTNESS     0.14f
#define IDLE_MINI_DIGIT_W         3
#define IDLE_MINI_DIGIT_H         5
#define IDLE_MINI_CHAR_GAP        1
#define IDLE_MINI_COLON_W         2
#define IDLE_TIME_Y               0
#define IDLE_PACMAN_W             7
#define IDLE_PACMAN_H             7
#define IDLE_PACMAN_STEP_MS       90u
#define IDLE_PACMAN_MOUTH_MS      180u
#define IDLE_COLON_BLINK_MS       1000u
#define IDLE_SAND_PHYSICS_MODE    0xFFFFu

typedef enum {
    IDLE_OVERLAY_SHOW_TIME = 0,
    IDLE_OVERLAY_PACMAN_EAT,
} IDLE_OVERLAY_STATE_E;

static const uint8_t MINI_DIGIT_GLYPH[10][IDLE_MINI_DIGIT_H] = {
    {0x07, 0x05, 0x05, 0x05, 0x07},
    {0x02, 0x06, 0x02, 0x02, 0x07},
    {0x07, 0x01, 0x07, 0x04, 0x07},
    {0x07, 0x01, 0x07, 0x01, 0x07},
    {0x05, 0x05, 0x07, 0x01, 0x01},
    {0x07, 0x04, 0x07, 0x01, 0x07},
    {0x07, 0x04, 0x07, 0x05, 0x07},
    {0x07, 0x01, 0x02, 0x02, 0x02},
    {0x07, 0x05, 0x07, 0x05, 0x07},
    {0x07, 0x05, 0x07, 0x01, 0x07},
};

static const uint8_t MINI_COLON_GLYPH[IDLE_MINI_DIGIT_H] = {0x00, 0x03, 0x00, 0x03, 0x00};

static const uint8_t PACMAN_OPEN[7] = {0x0E, 0x1F, 0x3F, 0x3C, 0x3F, 0x1F, 0x0E};
static const uint8_t PACMAN_CLOSED[7] = {0x0E, 0x1F, 0x3F, 0x3F, 0x3F, 0x1F, 0x0E};

static uint32_t s_last_activity_ms = 0;
static bool s_idle_active = false;
static float s_clock_hue = 0.0f;
static int s_last_clock_minute = -1;
static IDLE_OVERLAY_STATE_E s_overlay_state = IDLE_OVERLAY_SHOW_TIME;
static int16_t s_pacman_x = -8;
static bool s_mouth_open = true;
static uint32_t s_pacman_last_step_ms = 0;
static uint32_t s_mouth_last_toggle_ms = 0;
static char s_time_buf[6] = {0};
static int16_t s_time_draw_x = 0;
static int16_t s_time_draw_w = 0;

/**
 * @brief Pick a pseudo-random hue for clock color
 * @return hue 0-360
 */
static float __pick_random_hue(void)
{
    uint32_t tick = (uint32_t)tal_system_get_millisecond();
    return (float)((tick * 1103515245u + 12345u) % 360u);
}

/**
 * @brief Convert HSV to RGB888
 * @param[in] h hue 0-360
 * @param[out] r red
 * @param[out] g green
 * @param[out] b blue
 * @return none
 */
static void __hsv_to_rgb(float h, uint8_t *r, uint8_t *g, uint8_t *b)
{
    float hue = h;
    float sector = 0.0f;
    float frac = 0.0f;
    float q = 0.0f;
    float t = 0.0f;

    while (hue < 0.0f) {
        hue += 360.0f;
    }
    while (hue >= 360.0f) {
        hue -= 360.0f;
    }

    sector = hue / 60.0f;
    frac = sector - floorf(sector);
    q = 1.0f - frac;
    t = frac;

    switch ((int)sector % 6) {
    case 0:
        *r = 255;
        *g = (uint8_t)(t * 255.0f);
        *b = 0;
        break;
    case 1:
        *r = (uint8_t)(q * 255.0f);
        *g = 255;
        *b = 0;
        break;
    case 2:
        *r = 0;
        *g = 255;
        *b = (uint8_t)(t * 255.0f);
        break;
    case 3:
        *r = 0;
        *g = (uint8_t)(q * 255.0f);
        *b = 255;
        break;
    case 4:
        *r = (uint8_t)(t * 255.0f);
        *g = 0;
        *b = 255;
        break;
    default:
        *r = 255;
        *g = 0;
        *b = (uint8_t)(q * 255.0f);
        break;
    }
}

/**
 * @brief Get mini glyph width for one character
 * @param[in] ch character
 * @return width in pixels
 */
static int16_t __mini_char_width(char ch)
{
    if (ch == ':') {
        return IDLE_MINI_COLON_W;
    }
    return IDLE_MINI_DIGIT_W;
}

/**
 * @brief Get mini glyph row data for one character
 * @param[in] ch character
 * @param[in] row row index 0-4
 * @return 3-bit row pattern
 */
static uint8_t __mini_glyph_row(char ch, int row)
{
    if (ch == ':') {
        if (row < 0 || row >= IDLE_MINI_DIGIT_H) {
            return 0;
        }
        return MINI_COLON_GLYPH[row];
    }

    if (ch >= '0' && ch <= '9') {
        if (row < 0 || row >= IDLE_MINI_DIGIT_H) {
            return 0;
        }
        return MINI_DIGIT_GLYPH[ch - '0'][row];
    }

    return 0;
}

/**
 * @brief Calculate total width of mini time string
 * @param[in] text time text
 * @return width in pixels
 */
static int16_t __mini_text_width(const char *text)
{
    int16_t width = 0;
    bool first = true;

    for (const char *p = text; *p != '\0'; p++) {
        if (!first) {
            width += IDLE_MINI_CHAR_GAP;
        }
        width += __mini_char_width(*p);
        first = false;
    }

    return width;
}

/**
 * @brief Check if colon should be visible (1 Hz blink)
 * @return true when colon is on
 */
static bool __colon_visible(void)
{
    uint32_t now = (uint32_t)tal_system_get_millisecond();
    return ((now / IDLE_COLON_BLINK_MS) % 2u) == 0u;
}

/**
 * @brief Draw mini glyph onto gravity framebuffer
 * @param[in] x left x
 * @param[in] y top y
 * @param[in] ch character
 * @param[in] r red
 * @param[in] g green
 * @param[in] b blue
 * @param[in] clip_left eat clip x (skip pixels left of this)
 * @return none
 */
static void __draw_mini_char(int16_t x, int16_t y, char ch, uint8_t r, uint8_t g, uint8_t b, int16_t clip_left)
{
    int16_t glyph_w = __mini_char_width(ch);
    int row = 0;
    int col = 0;
    int16_t px = 0;
    int16_t py = 0;
    uint8_t row_bits = 0;
    uint8_t mask = 0;

    if (ch == ':' && !__colon_visible()) {
        return;
    }

    for (row = 0; row < IDLE_MINI_DIGIT_H; row++) {
        row_bits = __mini_glyph_row(ch, row);
        if (ch == ':') {
            mask = (uint8_t)(1u << (IDLE_MINI_COLON_W - 1u));
            for (col = 0; col < glyph_w; col++) {
                if ((row_bits & mask) != 0) {
                    px = (int16_t)(x + col);
                    py = (int16_t)(y + row);
                    if (px >= clip_left) {
                        app_pixel_gravity_fb_set_rgb(px, py, r, g, b);
                    }
                }
                mask >>= 1;
            }
        } else {
            mask = (uint8_t)(1u << (IDLE_MINI_DIGIT_W - 1u));
            for (col = 0; col < glyph_w; col++) {
                if ((row_bits & mask) != 0) {
                    px = (int16_t)(x + col);
                    py = (int16_t)(y + row);
                    if (px >= clip_left) {
                        app_pixel_gravity_fb_set_rgb(px, py, r, g, b);
                    }
                }
                mask >>= 1;
            }
        }
    }
}

/**
 * @brief Draw mini time string centered at top
 * @param[in] text time text
 * @param[in] y top y
 * @param[in] r red
 * @param[in] g green
 * @param[in] b blue
 * @param[in] clip_left eat clip x
 * @return none
 */
static void __draw_mini_text_centered(const char *text, int16_t y, uint8_t r, uint8_t g, uint8_t b, int16_t clip_left)
{
    int16_t width = __mini_text_width(text);
    int16_t x = (int16_t)((APP_PIXEL_MATRIX_SIZE - width) / 2);
    bool first = true;

    s_time_draw_x = x;
    s_time_draw_w = width;

    for (const char *p = text; *p != '\0'; p++) {
        if (!first) {
            x += IDLE_MINI_CHAR_GAP;
        }
        __draw_mini_char(x, y, *p, r, g, b, clip_left);
        x += __mini_char_width(*p);
        first = false;
    }
}

/**
 * @brief Draw yellow Pac-Man sprite facing right
 * @param[in] x left x
 * @param[in] y top y
 * @param[in] open_mouth true for open mouth frame
 * @return none
 */
static void __draw_pacman(int16_t x, int16_t y, bool open_mouth)
{
    const uint8_t *sprite = open_mouth ? PACMAN_OPEN : PACMAN_CLOSED;
    int row = 0;
    int col = 0;
    int16_t px = 0;
    int16_t py = 0;
    uint8_t row_bits = 0;
    uint8_t mask = 0;

    for (row = 0; row < IDLE_PACMAN_H; row++) {
        row_bits = sprite[row];
        mask = (uint8_t)(1u << (IDLE_PACMAN_W - 1u));
        for (col = 0; col < IDLE_PACMAN_W; col++) {
            if ((row_bits & mask) != 0) {
                px = (int16_t)(x + col);
                py = (int16_t)(y + row);
                app_pixel_gravity_fb_set_rgb(px, py, 255, 220, 0);
            }
            mask >>= 1;
        }
    }
}

/**
 * @brief Refresh cached time string and minute-change Pac-Man trigger
 * @return none
 */
static void __update_time_string(void)
{
    POSIX_TM_S tm = {0};
    TIME_T now_posix = tal_time_get_posix();

    if (tal_time_get_local_time_custom(now_posix, &tm) != OPRT_OK) {
        snprintf(s_time_buf, sizeof(s_time_buf), "--:--");
        return;
    }

    snprintf(s_time_buf, sizeof(s_time_buf), "%02d:%02d", tm.tm_hour, tm.tm_min);

    if (s_idle_active && s_last_clock_minute >= 0 && tm.tm_min != s_last_clock_minute) {
        s_overlay_state = IDLE_OVERLAY_PACMAN_EAT;
        s_pacman_x = -8;
        s_mouth_open = true;
        s_pacman_last_step_ms = (uint32_t)tal_system_get_millisecond();
        s_mouth_last_toggle_ms = s_pacman_last_step_ms;
        s_clock_hue = __pick_random_hue();
        PR_NOTICE("Screensaver Pac-Man eat minute %02d:%02d", tm.tm_hour, tm.tm_min);
    }

    if (s_last_clock_minute < 0) {
        s_clock_hue = __pick_random_hue();
    }
    s_last_clock_minute = tm.tm_min;
}

/**
 * @brief Advance Pac-Man animation state
 * @return none
 */
static void __step_pacman(void)
{
    uint32_t now = (uint32_t)tal_system_get_millisecond();

    if (now - s_pacman_last_step_ms >= IDLE_PACMAN_STEP_MS) {
        s_pacman_x++;
        s_pacman_last_step_ms = now;
    }

    if (now - s_mouth_last_toggle_ms >= IDLE_PACMAN_MOUTH_MS) {
        s_mouth_open = !s_mouth_open;
        s_mouth_last_toggle_ms = now;
    }

    if (s_pacman_x > (int16_t)(s_time_draw_x + s_time_draw_w + 10)) {
        s_overlay_state = IDLE_OVERLAY_SHOW_TIME;
        s_pacman_x = -8;
    }
}

/**
 * @brief Initialize idle screensaver module
 * @return none
 */
void app_pixel_idle_init(void)
{
    s_last_activity_ms = (uint32_t)tal_system_get_millisecond();
    s_idle_active = false;
    s_clock_hue = __pick_random_hue();
    s_last_clock_minute = -1;
    s_overlay_state = IDLE_OVERLAY_SHOW_TIME;
    s_pacman_x = -8;
    s_mouth_open = true;
    s_time_buf[0] = '\0';
}

/**
 * @brief Notify physical button activity (resets idle timer and overlay)
 * @return none
 */
void app_pixel_idle_notify_activity(void)
{
    s_last_activity_ms = (uint32_t)tal_system_get_millisecond();

    if (s_idle_active) {
        s_idle_active = false;
        s_overlay_state = IDLE_OVERLAY_SHOW_TIME;
        PR_NOTICE("Screensaver overlay exit");
    }
}

/**
 * @brief Poll idle state; does not change animation mode
 * @param[in] current_mode current animation mode
 * @return current_mode unchanged
 */
uint32_t app_pixel_idle_poll(uint32_t current_mode)
{
    uint32_t now = (uint32_t)tal_system_get_millisecond();
    uint32_t elapsed = 0;

    if (!s_idle_active) {
        elapsed = now - s_last_activity_ms;
        if (elapsed >= APP_PIXEL_IDLE_TIMEOUT_MS) {
            s_idle_active = true;
            s_overlay_state = IDLE_OVERLAY_SHOW_TIME;
            s_last_clock_minute = -1;
            PR_NOTICE("Screensaver overlay on, mode %u", current_mode);
        }
    }

    return current_mode;
}

/**
 * @brief Check if screensaver time overlay is active
 * @return true when overlay should be shown
 */
bool app_pixel_idle_is_active(void)
{
    return s_idle_active;
}

/**
 * @brief Check whether time overlay should draw on current mode
 * @param[in] current_mode current animation mode
 * @return true when overlay applies
 */
bool app_pixel_idle_should_overlay(uint32_t current_mode)
{
    if (!s_idle_active) {
        return false;
    }

    if (current_mode == IDLE_SAND_PHYSICS_MODE) {
        return false;
    }

    return true;
}

/**
 * @brief Draw screensaver time overlay onto gravity framebuffer
 * @param[in] current_mode current animation mode
 * @return none
 */
void app_pixel_idle_overlay_framebuffer(uint32_t current_mode)
{
    uint8_t r = 0;
    uint8_t g = 0;
    uint8_t b = 0;
    int16_t clip_left = -1;

    if (!app_pixel_idle_should_overlay(current_mode)) {
        return;
    }

    __update_time_string();
    __hsv_to_rgb(s_clock_hue, &r, &g, &b);
    s_time_draw_w = __mini_text_width(s_time_buf);
    s_time_draw_x = (int16_t)((APP_PIXEL_MATRIX_SIZE - s_time_draw_w) / 2);

    if (s_overlay_state == IDLE_OVERLAY_PACMAN_EAT) {
        __step_pacman();
        clip_left = (int16_t)(s_pacman_x + IDLE_PACMAN_W);
        __draw_mini_text_centered(s_time_buf, IDLE_TIME_Y, r, g, b, clip_left);
        __draw_pacman(s_pacman_x, IDLE_TIME_Y, s_mouth_open);
    } else {
        __draw_mini_text_centered(s_time_buf, IDLE_TIME_Y, r, g, b, -1);
    }
}
