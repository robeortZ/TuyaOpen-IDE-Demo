/**
 * @file app_pixel_slide_effect.c
 * @brief Per-image and checkerboard transition effects for AI slideshow
 * @copyright Copyright (c) Tuya Inc.
 */
#include "app_pixel_slide_effect.h"
#include "app_pixel_gravity.h"
#include "board_pixel_api.h"
#include <math.h>

#define SLIDE_BLOCK_COLS  16u
#define SLIDE_BLOCK_ROWS  16u
#define SLIDE_BLOCK_COUNT (SLIDE_BLOCK_COLS * SLIDE_BLOCK_ROWS)
#define SLIDE_MATRIX_CENTER 15.5f
#define SLIDE_IMG_BASE_MUL      0.50f
#define SLIDE_IMG_TROUGH_BOOST  0.25f
#define SLIDE_COLOR_MIX_PEAK    0.72f
#define SLIDE_RAIN_TRAIL_LEN    7u

static uint8_t s_block_rank_out[SLIDE_BLOCK_COUNT];
static uint8_t s_block_rank_in[SLIDE_BLOCK_COUNT];
static bool s_block_tables_ready = false;

/**
 * @brief Build center-out and outside-in block reveal rank tables
 * @return none
 */
static void __slide_build_block_tables(void)
{
    float dist_list[SLIDE_BLOCK_COUNT];
    uint16_t order[SLIDE_BLOCK_COUNT];
    uint32_t bx = 0;
    uint32_t by = 0;
    uint32_t i = 0;

    if (s_block_tables_ready) {
        return;
    }

    i = 0;
    for (by = 0; by < SLIDE_BLOCK_ROWS; by++) {
        for (bx = 0; bx < SLIDE_BLOCK_COLS; bx++) {
            float cx = (float)bx * 2.0f + 1.0f;
            float cy = (float)by * 2.0f + 1.0f;
            float dx = cx - SLIDE_MATRIX_CENTER;
            float dy = cy - SLIDE_MATRIX_CENTER;

            dist_list[i] = sqrtf(dx * dx + dy * dy);
            order[i] = (uint16_t)i;
            i++;
        }
    }

    for (i = 0; i < SLIDE_BLOCK_COUNT; i++) {
        uint32_t best = i;
        uint32_t j = 0;

        for (j = i + 1; j < SLIDE_BLOCK_COUNT; j++) {
            if (dist_list[j] < dist_list[best]) {
                best = j;
            }
        }
        if (best != i) {
            float td = dist_list[i];
            uint16_t to = order[i];

            dist_list[i] = dist_list[best];
            order[i] = order[best];
            dist_list[best] = td;
            order[best] = to;
        }
        s_block_rank_out[order[i]] = (uint8_t)i;
    }

    for (i = 0; i < SLIDE_BLOCK_COUNT; i++) {
        uint32_t best = i;
        uint32_t j = 0;

        for (j = i + 1; j < SLIDE_BLOCK_COUNT; j++) {
            if (dist_list[j] > dist_list[best]) {
                best = j;
            }
        }
        if (best != i) {
            float td = dist_list[i];
            uint16_t to = order[i];

            dist_list[i] = dist_list[best];
            order[i] = order[best];
            dist_list[best] = td;
            order[best] = to;
        }
        s_block_rank_in[order[i]] = (uint8_t)i;
    }

    s_block_tables_ready = true;
}

/**
 * @brief Clamp float to 0..1
 * @param[in] v input
 * @return clamped value
 */
static float __slide_clamp01(float v)
{
    if (v < 0.0f) {
        return 0.0f;
    }
    if (v > 1.0f) {
        return 1.0f;
    }
    return v;
}

/**
 * @brief Clamp uint32 to 0..255
 * @param[in] v input
 * @return clamped byte
 */
static uint8_t __slide_clamp_u8(uint32_t v)
{
    if (v > 255u) {
        return 255u;
    }
    return (uint8_t)v;
}

/**
 * @brief Blend image pixel with a rainbow overlay at wave strength
 * @param[in] x column
 * @param[in] y row
 * @param[in] rgb source image RGB888
 * @param[in] wave_strength effect strength 0..1
 * @param[in] hue rainbow hue in degrees
 * @return none
 */
static void __slide_fb_pixel_colorful(uint16_t x, uint16_t y, const uint8_t *rgb,
                                      float wave_strength, float hue)
{
    uint32_t idx = ((uint32_t)y * APP_PIXEL_PICTURE_WIDTH + (uint32_t)x) * 3u;
    uint32_t cr = 0;
    uint32_t cg = 0;
    uint32_t cb = 0;
    float img_mul = 0.0f;
    float color_mix = 0.0f;
    uint8_t out_r = 0;
    uint8_t out_g = 0;
    uint8_t out_b = 0;

    wave_strength = __slide_clamp01(wave_strength);
    while (hue >= 360.0f) {
        hue -= 360.0f;
    }
    while (hue < 0.0f) {
        hue += 360.0f;
    }

    board_pixel_hsv_to_rgb(hue, 1.0f, wave_strength, &cr, &cg, &cb);

    img_mul = SLIDE_IMG_BASE_MUL + SLIDE_IMG_TROUGH_BOOST * (1.0f - wave_strength);
    color_mix = wave_strength * SLIDE_COLOR_MIX_PEAK;

    out_r = __slide_clamp_u8((uint32_t)((float)rgb[idx] * img_mul + (float)cr * color_mix));
    out_g = __slide_clamp_u8((uint32_t)((float)rgb[idx + 1u] * img_mul + (float)cg * color_mix));
    out_b = __slide_clamp_u8((uint32_t)((float)rgb[idx + 2u] * img_mul + (float)cb * color_mix));

    app_pixel_gravity_fb_set_rgb((int16_t)x, (int16_t)y, out_r, out_g, out_b);
}

/**
 * @brief Write one visible pixel to the gravity framebuffer
 * @param[in] x column
 * @param[in] y row
 * @param[in] rgb RGB triple
 * @param[in] mul brightness multiplier
 * @return none
 */
static void __slide_fb_pixel(uint16_t x, uint16_t y, const uint8_t *rgb, float mul)
{
    uint32_t idx = ((uint32_t)y * APP_PIXEL_PICTURE_WIDTH + (uint32_t)x) * 3u;

    app_pixel_gravity_fb_set_rgb((int16_t)x, (int16_t)y,
                                 (uint8_t)((float)rgb[idx] * mul),
                                 (uint8_t)((float)rgb[idx + 1u] * mul),
                                 (uint8_t)((float)rgb[idx + 2u] * mul));
}

/**
 * @brief Draw pixel-rain reveal for one animation step
 * @param[in] rgb current image RGB888
 * @param[in] visible visibility mask
 * @param[in] step animation step index
 * @return none
 */
static void __slide_render_pixel_rain(const uint8_t *rgb, const uint8_t *visible, uint32_t step)
{
    uint16_t x = 0;
    uint16_t y = 0;
    float span = (float)APP_PIXEL_PICTURE_HEIGHT + (float)SLIDE_RAIN_TRAIL_LEN + 4.0f;

    for (x = 0; x < APP_PIXEL_PICTURE_WIDTH; x++) {
        float head = ((float)step * span) / (float)APP_PIXEL_SLIDE_EFFECT_ON_IMAGE_STEPS +
                     (float)((x * 3u) % 7u);

        for (y = 0; y < APP_PIXEL_PICTURE_HEIGHT; y++) {
            uint32_t px = (uint32_t)y * APP_PIXEL_PICTURE_WIDTH + (uint32_t)x;
            float dy = (float)y;
            float trail_pos = 0.0f;
            uint32_t cr = 0;
            uint32_t cg = 0;
            uint32_t cb = 0;
            float hue = 0.0f;

            if (visible[px] == 0) {
                continue;
            }

            if (dy > head) {
                __slide_fb_pixel(x, y, rgb, 1.0f);
                continue;
            }

            trail_pos = head - dy;
            if (trail_pos <= 0.0f || trail_pos > (float)SLIDE_RAIN_TRAIL_LEN) {
                continue;
            }

            hue = 95.0f + (float)x * 4.5f + trail_pos * 10.0f;
            board_pixel_hsv_to_rgb(hue, 1.0f, trail_pos / (float)SLIDE_RAIN_TRAIL_LEN, &cr, &cg, &cb);
            app_pixel_gravity_fb_set_rgb((int16_t)x, (int16_t)y,
                                         __slide_clamp_u8(cr),
                                         __slide_clamp_u8(cg),
                                         __slide_clamp_u8(cb));
        }
    }
}

/**
 * @brief Initialize checkerboard block reveal order tables
 * @return none
 */
void app_pixel_slide_effect_init(void)
{
    __slide_build_block_tables();
}

/**
 * @brief Advance to the next effect in the rotation
 * @param[in] current current effect
 * @return next effect
 */
APP_PIXEL_SLIDE_EFFECT_E app_pixel_slide_effect_next(APP_PIXEL_SLIDE_EFFECT_E current)
{
    uint32_t next = (uint32_t)current + 1u;

    if (next >= APP_PIXEL_SLIDE_EFFECT_COUNT) {
        next = 0;
    }
    return (APP_PIXEL_SLIDE_EFFECT_E)next;
}

/**
 * @brief Get short English label for logging
 * @param[in] effect effect id
 * @return static string
 */
const char *app_pixel_slide_effect_name(APP_PIXEL_SLIDE_EFFECT_E effect)
{
    switch (effect) {
    case APP_PIXEL_SLIDE_EFFECT_PIXEL_RAIN:
        return "pixel_rain";
    case APP_PIXEL_SLIDE_EFFECT_RIPPLE:
        return "ripple";
    case APP_PIXEL_SLIDE_EFFECT_CHECKER_OUT:
        return "checker_out";
    case APP_PIXEL_SLIDE_EFFECT_CHECKER_IN:
        return "checker_in";
    default:
        return "unknown";
    }
}

/**
 * @brief Return true if effect plays on-image before advancing
 * @param[in] effect effect id
 * @return true for on-image effects
 */
bool app_pixel_slide_effect_is_on_image(APP_PIXEL_SLIDE_EFFECT_E effect)
{
    return (effect == APP_PIXEL_SLIDE_EFFECT_PIXEL_RAIN ||
            effect == APP_PIXEL_SLIDE_EFFECT_RIPPLE);
}

/**
 * @brief Draw one animation step for on-image effects
 * @param[in] rgb current image RGB888
 * @param[in] visible visibility mask
 * @param[in] effect effect type
 * @param[in] step animation step index
 * @return none
 */
void app_pixel_slide_effect_render_on_image(const uint8_t *rgb, const uint8_t *visible,
                                            APP_PIXEL_SLIDE_EFFECT_E effect, uint32_t step)
{
    uint16_t x = 0;
    uint16_t y = 0;
    float phase = (float)step;

    if (rgb == NULL || visible == NULL) {
        return;
    }

    app_pixel_gravity_fb_clear();

    if (effect == APP_PIXEL_SLIDE_EFFECT_PIXEL_RAIN) {
        __slide_render_pixel_rain(rgb, visible, step);
        return;
    }

    for (y = 0; y < APP_PIXEL_PICTURE_HEIGHT; y++) {
        for (x = 0; x < APP_PIXEL_PICTURE_WIDTH; x++) {
            uint32_t px = (uint32_t)y * APP_PIXEL_PICTURE_WIDTH + (uint32_t)x;
            float wave_strength = 0.0f;
            float hue = 0.0f;

            if (visible[px] == 0) {
                continue;
            }

            if (effect == APP_PIXEL_SLIDE_EFFECT_RIPPLE) {
                float dx = (float)x - SLIDE_MATRIX_CENTER;
                float dy = (float)y - SLIDE_MATRIX_CENTER;
                float dist = sqrtf(dx * dx + dy * dy);

                wave_strength = 0.5f + 0.5f * sinf(dist * 0.85f - phase * 0.22f);
                hue = dist * 22.0f + phase * 16.0f + atan2f(dy, dx) * 28.0f;
            } else {
                __slide_fb_pixel(x, y, rgb, 1.0f);
                continue;
            }

            __slide_fb_pixel_colorful(x, y, rgb, wave_strength, hue);
        }
    }
}

/**
 * @brief Draw static current image
 * @param[in] rgb current image RGB888
 * @param[in] visible visibility mask
 * @return none
 */
void app_pixel_slide_effect_render_static(const uint8_t *rgb, const uint8_t *visible)
{
    uint16_t x = 0;
    uint16_t y = 0;

    if (rgb == NULL || visible == NULL) {
        return;
    }

    app_pixel_gravity_fb_clear();

    for (y = 0; y < APP_PIXEL_PICTURE_HEIGHT; y++) {
        for (x = 0; x < APP_PIXEL_PICTURE_WIDTH; x++) {
            uint32_t px = (uint32_t)y * APP_PIXEL_PICTURE_WIDTH + (uint32_t)x;

            if (visible[px] == 0) {
                continue;
            }
            __slide_fb_pixel(x, y, rgb, 1.0f);
        }
    }
}

/**
 * @brief Draw checkerboard transition from current to next image
 * @param[in] from_rgb source image RGB888
 * @param[in] from_visible source visibility mask
 * @param[in] to_rgb destination image RGB888
 * @param[in] to_visible destination visibility mask
 * @param[in] outward true=center-out, false=outside-in
 * @param[in] step transition step
 * @return none
 */
void app_pixel_slide_effect_render_checker(const uint8_t *from_rgb, const uint8_t *from_visible,
                                           const uint8_t *to_rgb, const uint8_t *to_visible,
                                           bool outward, uint32_t step)
{
    const uint8_t *rank_tbl = outward ? s_block_rank_out : s_block_rank_in;
    uint32_t reveal_count = 0;
    uint16_t x = 0;
    uint16_t y = 0;

    if (from_rgb == NULL || from_visible == NULL || to_rgb == NULL || to_visible == NULL) {
        return;
    }

    __slide_build_block_tables();

    reveal_count = ((step + 1u) * SLIDE_BLOCK_COUNT) / APP_PIXEL_SLIDE_EFFECT_CHECKER_STEPS;
    if (reveal_count > SLIDE_BLOCK_COUNT) {
        reveal_count = SLIDE_BLOCK_COUNT;
    }

    app_pixel_gravity_fb_clear();

    for (y = 0; y < APP_PIXEL_PICTURE_HEIGHT; y++) {
        for (x = 0; x < APP_PIXEL_PICTURE_WIDTH; x++) {
            uint32_t bx = (uint32_t)x / 2u;
            uint32_t by = (uint32_t)y / 2u;
            uint32_t bidx = by * SLIDE_BLOCK_COLS + bx;
            uint32_t px = (uint32_t)y * APP_PIXEL_PICTURE_WIDTH + (uint32_t)x;
            bool use_next = (rank_tbl[bidx] < reveal_count);
            const uint8_t *src_rgb = use_next ? to_rgb : from_rgb;
            const uint8_t *src_vis = use_next ? to_visible : from_visible;

            if (src_vis[px] == 0) {
                continue;
            }
            __slide_fb_pixel(x, y, src_rgb, 1.0f);
        }
    }
}
