/**
 * @file app_pixel_slide_effect.h
 * @brief Per-image and transition effects for AI picture slideshow
 * @copyright Copyright (c) Tuya Inc.
 */
#ifndef __APP_PIXEL_SLIDE_EFFECT_H__
#define __APP_PIXEL_SLIDE_EFFECT_H__

#include "tuya_cloud_types.h"
#include "app_pixel_picture.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    APP_PIXEL_SLIDE_EFFECT_PIXEL_RAIN = 0,
    APP_PIXEL_SLIDE_EFFECT_RIPPLE,
    APP_PIXEL_SLIDE_EFFECT_CHECKER_OUT,
    APP_PIXEL_SLIDE_EFFECT_CHECKER_IN,
    APP_PIXEL_SLIDE_EFFECT_COUNT
} APP_PIXEL_SLIDE_EFFECT_E;

#define APP_PIXEL_SLIDE_EFFECT_ON_IMAGE_STEPS    60u
#define APP_PIXEL_SLIDE_EFFECT_CHECKER_STEPS     24u
#define APP_PIXEL_SLIDE_EFFECT_CHECKER_HOLD_STEPS 12u
#define APP_PIXEL_SLIDE_EFFECT_FRAME_MS          40u

/**
 * @brief Initialize checkerboard block reveal order tables
 * @return none
 */
void app_pixel_slide_effect_init(void);

/**
 * @brief Advance to the next effect in the rotation
 * @param[in] current current effect
 * @return next effect
 */
APP_PIXEL_SLIDE_EFFECT_E app_pixel_slide_effect_next(APP_PIXEL_SLIDE_EFFECT_E current);

/**
 * @brief Get short English label for logging
 * @param[in] effect effect id
 * @return static string
 */
const char *app_pixel_slide_effect_name(APP_PIXEL_SLIDE_EFFECT_E effect);

/**
 * @brief Return true if effect plays on-image before advancing (rain / ripple)
 * @param[in] effect effect id
 * @return true for on-image effects
 */
bool app_pixel_slide_effect_is_on_image(APP_PIXEL_SLIDE_EFFECT_E effect);

/**
 * @brief Draw one animation step for on-image effects (pixel rain / ripple)
 * @param[in] rgb current image RGB888
 * @param[in] visible visibility mask
 * @param[in] effect effect type
 * @param[in] step animation step index
 * @return none
 */
void app_pixel_slide_effect_render_on_image(const uint8_t *rgb, const uint8_t *visible,
                                            APP_PIXEL_SLIDE_EFFECT_E effect, uint32_t step);

/**
 * @brief Draw static current image (no effect)
 * @param[in] rgb current image RGB888
 * @param[in] visible visibility mask
 * @return none
 */
void app_pixel_slide_effect_render_static(const uint8_t *rgb, const uint8_t *visible);

/**
 * @brief Draw checkerboard transition from current to next image
 * @param[in] from_rgb source image RGB888
 * @param[in] from_visible source visibility mask
 * @param[in] to_rgb destination image RGB888
 * @param[in] to_visible destination visibility mask
 * @param[in] outward true=center-out, false=outside-in
 * @param[in] step transition step (0 .. CHECKER_STEPS-1)
 * @return none
 */
void app_pixel_slide_effect_render_checker(const uint8_t *from_rgb, const uint8_t *from_visible,
                                           const uint8_t *to_rgb, const uint8_t *to_visible,
                                           bool outward, uint32_t step);

#ifdef __cplusplus
}
#endif

#endif /* __APP_PIXEL_SLIDE_EFFECT_H__ */
