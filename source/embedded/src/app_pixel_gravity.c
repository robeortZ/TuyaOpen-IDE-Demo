/**
 * @file app_pixel_gravity.c
 * @brief Gravity-aligned display rotation using BMI220 accelerometer
 * @copyright Copyright (c) Tuya Inc.
 */
#include "app_pixel_gravity.h"
#include "tal_api.h"
#include "tdl_pixel_dev_manage.h"
#include <math.h>
#include <string.h>

#define GRAVITY_COLOR_RESOLUTION 1000u
#define GRAVITY_ROT_ANIM_FRAMES    10
#define GRAVITY_STABLE_FRAMES      4
#define GRAVITY_QUADRANT_HYST_DEG  12.0f
#define GRAVITY_ANGLE_OFFSET_DEG   180.0f

static bmi220_dev_t *s_bmi220_dev = NULL;
static float s_display_angle_deg = 0.0f;
static float s_target_angle_deg = 0.0f;
static int s_stable_quadrant = -1;
static int s_stable_count = 0;
static int s_anim_frames_left = 0;
static bool s_has_orientation = false;
static uint8_t s_frame_buf[APP_PIXEL_MATRIX_SIZE * APP_PIXEL_MATRIX_SIZE * 3];

/**
 * @brief Normalize angle to [0, 360)
 * @param[in] deg input angle
 * @return normalized angle
 */
static float __normalize_deg(float deg)
{
    while (deg < 0.0f) {
        deg += 360.0f;
    }
    while (deg >= 360.0f) {
        deg -= 360.0f;
    }
    return deg;
}

/**
 * @brief Shortest signed delta from current to target angle
 * @param[in] from current angle
 * @param[in] to target angle
 * @return signed delta in degrees
 */
static float __shortest_delta_deg(float from, float to)
{
    float delta = to - from;

    while (delta > 180.0f) {
        delta -= 360.0f;
    }
    while (delta < -180.0f) {
        delta += 360.0f;
    }
    return delta;
}

/**
 * @brief Map accelerometer vector to upright display angle (degrees)
 * @param[in] acc_x accelerometer x
 * @param[in] acc_y accelerometer y
 * @return target angle in degrees (0/90/180/270)
 */
static float __accel_to_target_angle(float acc_x, float acc_y)
{
    float down_angle = atan2f(acc_y, acc_x) * 180.0f / (float)M_PI;
    float up_angle = down_angle + 180.0f;

    up_angle = __normalize_deg(up_angle);
    return floorf((up_angle + 45.0f) / 90.0f) * 90.0f;
}

/**
 * @brief Check if quadrant is within hysteresis band of angle
 * @param[in] angle_deg current angle
 * @param[in] quadrant_deg quadrant center angle
 * @return true if inside band
 */
static bool __angle_near_quadrant(float angle_deg, float quadrant_deg)
{
    float delta = fabsf(__shortest_delta_deg(angle_deg, quadrant_deg));
    return delta < GRAVITY_QUADRANT_HYST_DEG;
}

/**
 * @brief Initialize gravity orientation module
 * @param[in] dev BMI220 device handle, may be NULL
 * @return none
 */
void app_pixel_gravity_init(bmi220_dev_t *dev)
{
    s_bmi220_dev = dev;
    s_display_angle_deg = 0.0f;
    s_target_angle_deg = 0.0f;
    s_stable_quadrant = -1;
    s_stable_count = 0;
    s_anim_frames_left = 0;
    s_has_orientation = false;
}

/**
 * @brief Update orientation from accelerometer (call once per frame)
 * @return none
 */
void app_pixel_gravity_update(void)
{
    bmi220_sensor_data_t sensor = {0};
    int quadrant_idx = 0;
    float magnitude = 0.0f;
    float candidate_angle = 0.0f;

    if (s_bmi220_dev == NULL || !board_bmi220_is_ready(s_bmi220_dev)) {
        return;
    }

    if (board_bmi220_read_data(s_bmi220_dev, &sensor) != OPRT_OK) {
        return;
    }

    magnitude = sqrtf(sensor.acc_x * sensor.acc_x + sensor.acc_y * sensor.acc_y);
    if (magnitude < 0.25f) {
        return;
    }

    candidate_angle = __accel_to_target_angle(sensor.acc_x, sensor.acc_y);
    quadrant_idx = (int)(candidate_angle / 90.0f) % 4;

    if (!s_has_orientation) {
        s_display_angle_deg = candidate_angle;
        s_target_angle_deg = candidate_angle;
        s_has_orientation = true;
        s_stable_quadrant = quadrant_idx;
        return;
    }

    if (quadrant_idx == s_stable_quadrant) {
        s_stable_count++;
    } else {
        s_stable_quadrant = quadrant_idx;
        s_stable_count = 1;
    }

    if (s_stable_count >= GRAVITY_STABLE_FRAMES &&
        !__angle_near_quadrant(s_target_angle_deg, candidate_angle)) {
        s_target_angle_deg = candidate_angle;
        s_anim_frames_left = GRAVITY_ROT_ANIM_FRAMES;
        s_stable_count = 0;
    }

    if (s_anim_frames_left > 0) {
        float step = __shortest_delta_deg(s_display_angle_deg, s_target_angle_deg) /
                     (float)GRAVITY_ROT_ANIM_FRAMES;
        s_display_angle_deg = __normalize_deg(s_display_angle_deg + step);
        s_anim_frames_left--;

        if (s_anim_frames_left == 0) {
            s_display_angle_deg = s_target_angle_deg;
        }
    } else {
        s_display_angle_deg = s_target_angle_deg;
    }
}

/**
 * @brief Get current display rotation angle in degrees (0-359, animating)
 * @return rotation angle in degrees
 */
float app_pixel_gravity_get_angle_deg(void)
{
    return __normalize_deg(s_display_angle_deg + GRAVITY_ANGLE_OFFSET_DEG);
}

/**
 * @brief Check whether rotation transition animation is running
 * @return true if animating
 */
bool app_pixel_gravity_is_animating(void)
{
    return s_anim_frames_left > 0;
}

/**
 * @brief Sample RGB from a source buffer at display coordinates with gravity rotation
 * @param[in] src_rgb source RGB888 buffer (row-major)
 * @param[in] src_w source width
 * @param[in] src_h source height
 * @param[in] disp_x display x
 * @param[in] disp_y display y
 * @param[out] r red 0-255
 * @param[out] g green 0-255
 * @param[out] b blue 0-255
 * @return true if sample is inside source image
 */
bool app_pixel_gravity_sample_rgb(const uint8_t *src_rgb, uint16_t src_w, uint16_t src_h,
                                  int16_t disp_x, int16_t disp_y, uint8_t *r, uint8_t *g, uint8_t *b)
{
    float rad = 0.0f;
    float cx = 0.0f;
    float cy = 0.0f;
    float rel_x = 0.0f;
    float rel_y = 0.0f;
    float src_xf = 0.0f;
    float src_yf = 0.0f;
    int src_x = 0;
    int src_y = 0;
    uint32_t idx = 0;

    if (src_rgb == NULL || r == NULL || g == NULL || b == NULL) {
        return false;
    }

    rad = __normalize_deg(s_display_angle_deg + GRAVITY_ANGLE_OFFSET_DEG) * (float)M_PI / 180.0f;
    cx = ((float)src_w - 1.0f) * 0.5f;
    cy = ((float)src_h - 1.0f) * 0.5f;
    rel_x = (float)disp_x - cx;
    rel_y = (float)disp_y - cy;

    src_xf = cx + rel_x * cosf(rad) + rel_y * sinf(rad);
    src_yf = cy - rel_x * sinf(rad) + rel_y * cosf(rad);

    src_x = (int)(src_xf + 0.5f);
    src_y = (int)(src_yf + 0.5f);

    if (src_x < 0 || src_y < 0 || src_x >= (int)src_w || src_y >= (int)src_h) {
        return false;
    }

    idx = ((uint32_t)src_y * (uint32_t)src_w + (uint32_t)src_x) * 3u;
    *r = src_rgb[idx];
    *g = src_rgb[idx + 1];
    *b = src_rgb[idx + 2];
    return true;
}

/**
 * @brief Blit an RGB buffer to the pixel matrix with gravity rotation applied
 * @param[in] pixels_handle pixel device handle
 * @param[in] src_rgb source RGB888 buffer
 * @param[in] src_w source width
 * @param[in] src_h source height
 * @param[in] brightness scale 0.0-1.0
 * @return none
 */
void app_pixel_gravity_blit_rgb(PIXEL_HANDLE_T pixels_handle, const uint8_t *src_rgb,
                                uint16_t src_w, uint16_t src_h, float brightness)
{
    PIXEL_COLOR_T off_color = {0};
    uint8_t r = 0;
    uint8_t g = 0;
    uint8_t b = 0;
    PIXEL_COLOR_T color = {0};
    uint32_t led_idx = 0;

    if (pixels_handle == NULL || src_rgb == NULL) {
        return;
    }

    tdl_pixel_set_single_color(pixels_handle, 0, 1027, &off_color);

    for (int16_t y = 0; y < APP_PIXEL_MATRIX_SIZE; y++) {
        for (int16_t x = 0; x < APP_PIXEL_MATRIX_SIZE; x++) {
            if (!app_pixel_gravity_sample_rgb(src_rgb, src_w, src_h, x, y, &r, &g, &b)) {
                continue;
            }

            color.red = (uint32_t)((g * GRAVITY_COLOR_RESOLUTION * brightness) / 255);
            color.green = (uint32_t)((r * GRAVITY_COLOR_RESOLUTION * brightness) / 255);
            color.blue = (uint32_t)((b * GRAVITY_COLOR_RESOLUTION * brightness) / 255);

            led_idx = board_pixel_matrix_coord_to_led_index((uint32_t)x, (uint32_t)y);
            if (led_idx < 1027) {
                tdl_pixel_set_single_color(pixels_handle, led_idx, 1, &color);
            }
        }
    }

    tdl_pixel_dev_refresh(pixels_handle);
}

/**
 * @brief Clear the gravity drawing framebuffer
 * @return none
 */
void app_pixel_gravity_fb_clear(void)
{
    memset(s_frame_buf, 0, sizeof(s_frame_buf));
}

/**
 * @brief Set one RGB pixel in the gravity drawing framebuffer
 * @param[in] x logical x
 * @param[in] y logical y
 * @param[in] r red 0-255
 * @param[in] g green 0-255
 * @param[in] b blue 0-255
 * @return none
 */
void app_pixel_gravity_fb_set_rgb(int16_t x, int16_t y, uint8_t r, uint8_t g, uint8_t b)
{
    uint32_t idx = 0;

    if (x < 0 || y < 0 || x >= APP_PIXEL_MATRIX_SIZE || y >= APP_PIXEL_MATRIX_SIZE) {
        return;
    }

    idx = ((uint32_t)y * APP_PIXEL_MATRIX_SIZE + (uint32_t)x) * 3u;
    s_frame_buf[idx] = r;
    s_frame_buf[idx + 1] = g;
    s_frame_buf[idx + 2] = b;
}

/**
 * @brief Set one pixel in framebuffer from hardware PIXEL_COLOR_T (GRB order)
 * @param[in] x logical x
 * @param[in] y logical y
 * @param[in] color pixel color in hardware GRB scaling
 * @param[in] color_res color resolution scale
 * @param[in] brightness brightness scale 0.0-1.0
 * @return none
 */
void app_pixel_gravity_fb_set_pixel_color(int16_t x, int16_t y, const PIXEL_COLOR_T *color,
                                        uint32_t color_res, float brightness)
{
    uint8_t r = 0;
    uint8_t g = 0;
    uint8_t b = 0;
    uint32_t denom = 0;

    if (color == NULL) {
        return;
    }

    if (color_res == 0 || brightness <= 0.0f) {
        return;
    }

    denom = (uint32_t)(color_res * brightness);
    if (denom == 0) {
        return;
    }

    r = (uint8_t)((color->green * 255u) / denom);
    g = (uint8_t)((color->red * 255u) / denom);
    b = (uint8_t)((color->blue * 255u) / denom);
    app_pixel_gravity_fb_set_rgb(x, y, r, g, b);
}

/**
 * @brief Present the gravity framebuffer to the pixel matrix
 * @param[in] pixels_handle pixel device handle
 * @param[in] brightness scale 0.0-1.0
 * @return none
 */
void app_pixel_gravity_fb_present(PIXEL_HANDLE_T pixels_handle, float brightness)
{
    app_pixel_gravity_blit_rgb(pixels_handle, s_frame_buf, APP_PIXEL_MATRIX_SIZE,
                               APP_PIXEL_MATRIX_SIZE, brightness);
}

/**
 * @brief Copy an RGB888 image into the gravity drawing framebuffer
 * @param[in] src_rgb source RGB888 buffer
 * @param[in] src_w source width
 * @param[in] src_h source height
 * @return none
 */
void app_pixel_gravity_fb_copy_rgb(const uint8_t *src_rgb, uint16_t src_w, uint16_t src_h)
{
    uint16_t copy_w = src_w;
    uint16_t copy_h = src_h;
    uint32_t row_bytes = 0;

    if (src_rgb == NULL) {
        return;
    }

    if (copy_w > APP_PIXEL_MATRIX_SIZE) {
        copy_w = APP_PIXEL_MATRIX_SIZE;
    }
    if (copy_h > APP_PIXEL_MATRIX_SIZE) {
        copy_h = APP_PIXEL_MATRIX_SIZE;
    }

    row_bytes = (uint32_t)copy_w * 3u;
    for (uint16_t y = 0; y < copy_h; y++) {
        memcpy(&s_frame_buf[(uint32_t)y * APP_PIXEL_MATRIX_SIZE * 3u],
               &src_rgb[(uint32_t)y * (uint32_t)src_w * 3u], row_bytes);
    }
}
