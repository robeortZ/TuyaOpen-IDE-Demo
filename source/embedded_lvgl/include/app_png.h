/**
 * @file app_png.h
 * @brief In-memory PNG decoder (RGB565 output) for the photo viewer.
 *
 * Thin wrapper over the vendored standalone lodepng (decoder only). Decodes a
 * PNG byte stream held entirely in memory to a freshly allocated RGB565 buffer,
 * compositing any alpha channel over a black background.
 *
 * @version 1.0
 * @date 2026-06-26
 * @copyright Copyright (c) Tuya Inc.
 */
#ifndef __APP_PNG_H__
#define __APP_PNG_H__

#ifdef __cplusplus
extern "C" {
#endif

#include "tuya_cloud_types.h"

/* ---------------------------------------------------------------------------
 * Function declarations
 * --------------------------------------------------------------------------- */
/**
 * @brief Decode an in-memory PNG to a newly allocated little-endian RGB565 buffer.
 *
 * Any alpha channel is composited over black. The output buffer is owned by the
 * caller and must be released with app_png_free().
 *
 * @param[in]  in              pointer to the PNG byte stream
 * @param[in]  insize          length of the PNG byte stream in bytes
 * @param[in]  max_rgb565_size reject images whose RGB565 size would exceed this
 * @param[out] out_rgb565      receives the allocated RGB565 buffer
 * @param[out] out_w           receives the image width in pixels
 * @param[out] out_h           receives the image height in pixels
 * @return OPRT_OK on success, error code otherwise
 */
OPERATE_RET app_png_decode_rgb565(const uint8_t *in, uint32_t insize,
                                  uint32_t max_rgb565_size,
                                  uint8_t **out_rgb565, uint16_t *out_w, uint16_t *out_h);

/**
 * @brief Release a buffer returned by app_png_decode_rgb565().
 * @param[in] buf buffer to free (may be NULL)
 * @return none
 */
void app_png_free(uint8_t *buf);

#ifdef __cplusplus
}
#endif
#endif /* __APP_PNG_H__ */
