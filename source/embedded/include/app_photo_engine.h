/**
 * @file app_photo_engine.h
 * @brief Shared photo display engine for the T5AI 3.5" LCD (ILI9488, 480x320, RGB565).
 *
 * Source-agnostic core: opens the display, decodes a JPEG file (by path) to
 * RGB565 with the tjpgd backend, centers it on a display-sized frame buffer and
 * flushes it to the screen. The actual storage backend (SD card or internal
 * flash) only needs to mount its filesystem and hand directory paths to
 * app_photo_engine_scan_dir().
 *
 * @version 1.0
 * @date 2026-06-24
 * @copyright Copyright (c) Tuya Inc.
 */
#ifndef __APP_PHOTO_ENGINE_H__
#define __APP_PHOTO_ENGINE_H__

#ifdef __cplusplus
extern "C" {
#endif

#include "tuya_cloud_types.h"

/* ---------------------------------------------------------------------------
 * Macros
 * --------------------------------------------------------------------------- */
#define PHOTO_SLIDE_INTERVAL_MS   3000   /* dwell time per image in milliseconds */

/* ---------------------------------------------------------------------------
 * Function declarations
 * --------------------------------------------------------------------------- */
/**
 * @brief Find, open and configure the display plus its frame-buffer pool.
 *
 * Must be called once (from the worker thread) before any scan / show call.
 *
 * @return OPRT_OK on success, error code otherwise.
 * @note Call after board_register_hardware(). Not for interrupt context.
 */
OPERATE_RET app_photo_engine_display_init(void);

/**
 * @brief Scan one directory and display every *.jpg / *.jpeg / *.gif file found.
 *
 * Sub-directories are skipped (non-recursive). Still images dwell
 * PHOTO_SLIDE_INTERVAL_MS; animated GIFs play for their own animation duration
 * before the next file.
 *
 * @param[in] dir absolute directory path on a mounted filesystem
 * @return number of images successfully displayed in this pass
 */
uint32_t app_photo_engine_scan_dir(const char *dir);

/**
 * @brief Decode an in-memory JPEG buffer and flush it to the display.
 *
 * Used by storage backends that already hold the JPEG bytes in RAM (e.g. the
 * internal-flash backend that reads raw bytes via tkl_flash_read).
 *
 * @param[in] jpeg_buf  pointer to the JPEG byte stream
 * @param[in] jpeg_size length of the JPEG byte stream in bytes
 * @param[in] tag       short label for logging (may be NULL)
 * @return OPRT_OK on success, error code otherwise
 */
OPERATE_RET app_photo_engine_show_jpeg_mem(const uint8_t *jpeg_buf, uint32_t jpeg_size,
                                           const char *tag);

/**
 * @brief Decode an in-memory GIF buffer and animate it on the display.
 *
 * Plays one full pass, bounded by an internal time / frame cap to guard against
 * GIFs that loop forever. Used by storage backends that already hold the GIF
 * bytes in RAM (e.g. the internal-flash raw-read backend).
 *
 * @param[in] gif_buf  pointer to the GIF byte stream
 * @param[in] gif_size length of the GIF byte stream in bytes
 * @param[in] tag      short label for logging (may be NULL)
 * @return OPRT_OK if at least one frame was shown, error code otherwise
 */
OPERATE_RET app_photo_engine_show_gif_mem(const uint8_t *gif_buf, uint32_t gif_size,
                                          const char *tag);

/**
 * @brief Decode an in-memory PNG buffer and flush it to the display.
 *
 * Alpha is composited over black. Used by storage backends that already hold
 * the PNG bytes in RAM.
 *
 * @param[in] png_buf  pointer to the PNG byte stream
 * @param[in] png_size length of the PNG byte stream in bytes
 * @param[in] tag      short label for logging (may be NULL)
 * @return OPRT_OK on success, error code otherwise
 */
OPERATE_RET app_photo_engine_show_png_mem(const uint8_t *png_buf, uint32_t png_size,
                                          const char *tag);

#ifdef __cplusplus
}
#endif

#endif /* __APP_PHOTO_ENGINE_H__ */
