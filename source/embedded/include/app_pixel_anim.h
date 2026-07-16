/**
 * @file app_pixel_anim.h
 * @brief Pixel animation mode control shared with AI modules
 * @copyright Copyright (c) Tuya Inc.
 */
#ifndef __APP_PIXEL_ANIM_H__
#define __APP_PIXEL_ANIM_H__

#include "tuya_cloud_types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define APP_PIXEL_ANIM_MODE_AI_PICTURE    0xFFFEu
#define APP_PIXEL_ANIM_MODE_AI_SLIDESHOW  0xFFFCu
#define APP_PIXEL_ANIM_MODE_IDLE_CLOCK    0xFFFDu

/**
 * @brief Switch animation task to AI picture display mode
 * @return none
 */
void app_pixel_anim_show_ai_picture(void);

/**
 * @brief Get current animation mode
 * @return animation mode id
 */
uint32_t app_pixel_anim_get_mode(void);

/**
 * @brief Set animation mode
 * @param[in] mode animation mode id
 * @return none
 */
void app_pixel_anim_set_mode(uint32_t mode);

/**
 * @brief Present gravity framebuffer with idle overlay to the pixel matrix
 * @return none
 * @note Call from animation/render code only
 */
void app_pixel_frame_present(void);

#ifdef __cplusplus
}
#endif

#endif /* __APP_PIXEL_ANIM_H__ */
