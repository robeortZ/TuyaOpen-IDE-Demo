/**
 * @file app_pixel_slideshow.h
 * @brief Cycle through AI picture album frames with per-image effects
 * @copyright Copyright (c) Tuya Inc.
 */
#ifndef __APP_PIXEL_SLIDESHOW_H__
#define __APP_PIXEL_SLIDESHOW_H__

#include "tuya_cloud_types.h"
#include "board_pixel_api.h"
#include "app_pixel_slide_effect.h"

#ifdef __cplusplus
extern "C" {
#endif

#define APP_PIXEL_SLIDESHOW_DEFAULT_INTERVAL_MS  800
#define APP_PIXEL_SLIDESHOW_MIN_INTERVAL_MS       200
#define APP_PIXEL_SLIDESHOW_MAX_INTERVAL_MS     5000

typedef enum {
    APP_PIXEL_SLIDESHOW_PHASE_ON_IMAGE = 0,
    APP_PIXEL_SLIDESHOW_PHASE_CHECKER_HOLD,
    APP_PIXEL_SLIDESHOW_PHASE_CHECKER_TRANSITION,
} APP_PIXEL_SLIDESHOW_PHASE_E;

/**
 * @brief Build slideshow frames from the AI picture album and start playback
 * @param[in] interval_ms legacy hold hint (clamped); effect timing is step-based
 * @return OPRT_OK on success
 */
OPERATE_RET app_pixel_slideshow_start(uint32_t interval_ms);

/**
 * @brief Stop slideshow and release cached frames
 * @return none
 */
void app_pixel_slideshow_stop(void);

/**
 * @brief Cycle to the next slideshow effect style (voice: 换一种效果)
 * @return OPRT_OK if slideshow active, OPRT_COM_ERROR if not playing
 */
OPERATE_RET app_pixel_slideshow_cycle_effect(void);

/**
 * @brief Get current slideshow effect id
 * @return effect enum
 */
APP_PIXEL_SLIDE_EFFECT_E app_pixel_slideshow_get_effect(void);

/**
 * @brief Render current slideshow frame (call from animation task)
 * @param[in] pixels_handle pixel device handle
 * @return none
 */
void app_pixel_slideshow_render(PIXEL_HANDLE_T pixels_handle);

/**
 * @brief Check whether slideshow playback is active
 * @return true if playing
 */
bool app_pixel_slideshow_is_active(void);

#ifdef __cplusplus
}
#endif

#endif /* __APP_PIXEL_SLIDESHOW_H__ */
