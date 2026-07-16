/**
 * @file app_pixel_gravity.h
 * @brief Gravity-aligned display rotation using BMI220 accelerometer
 * @copyright Copyright (c) Tuya Inc.
 */
#ifndef __APP_PIXEL_GRAVITY_H__
#define __APP_PIXEL_GRAVITY_H__

#include "tuya_cloud_types.h"
#include "board_pixel_api.h"
#include "board_bmi220_api.h"

#ifdef __cplusplus
extern "C" {
#endif

#define APP_PIXEL_MATRIX_SIZE 32

/**
 * @brief Initialize gravity orientation module
 * @param[in] dev BMI220 device handle, may be NULL
 * @return none
 */
void app_pixel_gravity_init(bmi220_dev_t *dev);

/**
 * @brief Update orientation from accelerometer (call once per frame)
 * @return none
 */
void app_pixel_gravity_update(void);

/**
 * @brief Get current display rotation angle in degrees (0-359, animating)
 * @return rotation angle in degrees
 */
float app_pixel_gravity_get_angle_deg(void);

/**
 * @brief Check whether rotation transition animation is running
 * @return true if animating
 */
bool app_pixel_gravity_is_animating(void);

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
                                  int16_t disp_x, int16_t disp_y, uint8_t *r, uint8_t *g, uint8_t *b);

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
                                uint16_t src_w, uint16_t src_h, float brightness);

/**
 * @brief Clear the gravity drawing framebuffer
 * @return none
 */
void app_pixel_gravity_fb_clear(void);

/**
 * @brief Set one RGB pixel in the gravity drawing framebuffer
 * @param[in] x logical x
 * @param[in] y logical y
 * @param[in] r red 0-255
 * @param[in] g green 0-255
 * @param[in] b blue 0-255
 * @return none
 */
void app_pixel_gravity_fb_set_rgb(int16_t x, int16_t y, uint8_t r, uint8_t g, uint8_t b);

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
                                        uint32_t color_res, float brightness);

/**
 * @brief Present the gravity framebuffer to the pixel matrix
 * @param[in] pixels_handle pixel device handle
 * @param[in] brightness scale 0.0-1.0
 * @return none
 */
void app_pixel_gravity_fb_present(PIXEL_HANDLE_T pixels_handle, float brightness);

/**
 * @brief Copy an RGB888 image into the gravity drawing framebuffer
 * @param[in] src_rgb source RGB888 buffer
 * @param[in] src_w source width
 * @param[in] src_h source height
 * @return none
 */
void app_pixel_gravity_fb_copy_rgb(const uint8_t *src_rgb, uint16_t src_w, uint16_t src_h);

#ifdef __cplusplus
}
#endif

#endif /* __APP_PIXEL_GRAVITY_H__ */
