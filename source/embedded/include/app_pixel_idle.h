/**
 * @file app_pixel_idle.h
 * @brief Idle screensaver time overlay on pixel matrix
 * @copyright Copyright (c) Tuya Inc.
 */
#ifndef __APP_PIXEL_IDLE_H__
#define __APP_PIXEL_IDLE_H__

#include "tuya_cloud_types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define APP_PIXEL_IDLE_TIMEOUT_MS 30000u

/**
 * @brief Initialize idle screensaver module
 * @return none
 */
void app_pixel_idle_init(void);

/**
 * @brief Notify physical button activity (resets idle timer and overlay)
 * @return none
 */
void app_pixel_idle_notify_activity(void);

/**
 * @brief Poll idle state; does not change animation mode
 * @param[in] current_mode current animation mode
 * @return current_mode unchanged
 */
uint32_t app_pixel_idle_poll(uint32_t current_mode);

/**
 * @brief Check if screensaver time overlay is active
 * @return true when overlay should be shown
 */
bool app_pixel_idle_is_active(void);

/**
 * @brief Check whether time overlay should draw on current mode
 * @param[in] current_mode current animation mode
 * @return true when overlay applies
 */
bool app_pixel_idle_should_overlay(uint32_t current_mode);

/**
 * @brief Draw screensaver time (and Pac-Man animation) onto gravity framebuffer
 * @param[in] current_mode current animation mode
 * @return none
 */
void app_pixel_idle_overlay_framebuffer(uint32_t current_mode);

#ifdef __cplusplus
}
#endif

#endif /* __APP_PIXEL_IDLE_H__ */
