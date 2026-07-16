/**
 * @file app_pixel_picture.h
 * @brief Display AI-generated pictures on the 32x32 pixel matrix
 * @copyright Copyright (c) Tuya Inc.
 */
#ifndef __APP_PIXEL_PICTURE_H__
#define __APP_PIXEL_PICTURE_H__

#include "tuya_cloud_types.h"
#include "board_pixel_api.h"

#ifdef __cplusplus
extern "C" {
#endif

#define APP_PIXEL_PICTURE_WIDTH   32
#define APP_PIXEL_PICTURE_HEIGHT  32
#define APP_PIXEL_PICTURE_PIXELS  (APP_PIXEL_PICTURE_WIDTH * APP_PIXEL_PICTURE_HEIGHT)

/** RGB components above this threshold are treated as background (LED off). */
#define APP_PIXEL_PICTURE_WHITE_THRESHOLD  240

/**
 * @brief Load a JPEG from the AI picture album and scale it to 32x32
 * @param[in] filename album entry name from AI_USER_EVT_GENERATE_PICTURE
 * @return OPRT_OK on success
 */
OPERATE_RET app_pixel_picture_load_from_album(const char *filename);

/**
 * @brief Decode a JPEG buffer to 32x32 RGB888 and build white-background mask
 * @param[in] jpeg_data JPEG file bytes
 * @param[in] jpeg_size JPEG size in bytes
 * @param[out] out_rgb RGB888 buffer (APP_PIXEL_PICTURE_PIXELS * 3 bytes)
 * @param[in] out_rgb_len out_rgb capacity
 * @param[out] out_visible per-pixel visibility (1=draw, 0=skip white background)
 * @param[in] out_visible_len out_visible capacity
 * @return OPRT_OK on success
 */
OPERATE_RET app_pixel_picture_decode_jpeg(const uint8_t *jpeg_data, size_t jpeg_size,
                                          uint8_t *out_rgb, uint32_t out_rgb_len,
                                          uint8_t *out_visible, uint32_t out_visible_len);

/**
 * @brief Render one RGB frame with visibility mask to the pixel matrix
 * @param[in] rgb RGB888 buffer
 * @param[in] visible per-pixel visibility mask
 * @param[in] pixels_handle pixel device handle
 * @param[in] overlay_mode animation mode for idle overlay logic
 * @return none
 */
void app_pixel_picture_render_frame(const uint8_t *rgb, const uint8_t *visible,
                                    PIXEL_HANDLE_T pixels_handle, uint32_t overlay_mode);

/**
 * @brief Present gravity framebuffer with idle overlay (after custom drawing)
 * @param[in] pixels_handle pixel device handle
 * @param[in] overlay_mode animation mode for idle overlay logic
 * @return none
 */
void app_pixel_picture_present(PIXEL_HANDLE_T pixels_handle, uint32_t overlay_mode);

/**
 * @brief Render the loaded AI picture to the pixel matrix
 * @param[in] pixels_handle pixel device handle
 * @return none
 */
void app_pixel_picture_render(PIXEL_HANDLE_T pixels_handle);

/**
 * @brief Check whether an AI picture is ready to display
 * @return true if a picture is loaded
 */
bool app_pixel_picture_is_ready(void);

#ifdef __cplusplus
}
#endif

#endif /* __APP_PIXEL_PICTURE_H__ */
