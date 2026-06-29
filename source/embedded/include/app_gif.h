/**
 * @file app_gif.h
 * @brief Minimal in-memory GIF decoder (RGB565 output) for the photo viewer.
 *
 * Ported from the LVGL gifdec (Marcel Rodrigues' gifdec) and trimmed for a
 * non-LVGL, raw-framebuffer use: decodes a GIF byte stream held entirely in
 * memory, composites each frame onto an internal RGB565 canvas, and exposes the
 * canvas plus the per-frame delay so the caller can blit and pace playback.
 *
 * @version 1.0
 * @date 2026-06-26
 * @copyright Copyright (c) Tuya Inc.
 */
#ifndef __APP_GIF_H__
#define __APP_GIF_H__

#ifdef __cplusplus
extern "C" {
#endif

#include "tuya_cloud_types.h"

/* ---------------------------------------------------------------------------
 * Type definitions
 * --------------------------------------------------------------------------- */
typedef struct {
    int size;
    uint8_t colors[0x100 * 3];
} GD_PALETTE_T;

typedef struct {
    uint16_t delay;       /* frame delay in 1/100 s */
    uint8_t tindex;       /* transparent color index */
    uint8_t disposal;     /* disposal method */
    int input;
    int transparency;
} GD_GCE_T;

typedef struct gd_GIF {
    const uint8_t *data;  /* whole GIF stream (caller-owned) */
    uint32_t size;        /* stream length in bytes */
    uint32_t rw_p;        /* current read cursor */
    uint32_t anim_start;  /* offset of the first frame */
    uint16_t width;
    uint16_t height;
    uint16_t depth;
    int32_t loop_count;
    GD_GCE_T gce;
    GD_PALETTE_T *palette;
    GD_PALETTE_T lct;
    GD_PALETTE_T gct;
    uint16_t fx, fy, fw, fh;
    uint8_t bgindex;
    uint8_t *canvas;      /* w*h RGB565 (little-endian), persistent across frames */
    uint8_t *frame;       /* w*h palette indices for the current sub-image */
} GD_GIF_T;

/* ---------------------------------------------------------------------------
 * Function declarations
 * --------------------------------------------------------------------------- */
/**
 * @brief Open a GIF held entirely in memory.
 * @param[in] data pointer to the GIF byte stream (must stay valid until close)
 * @param[in] size length of the byte stream in bytes
 * @return decoder handle, or NULL on error (invalid GIF / out of memory)
 */
GD_GIF_T *gd_open_gif_data(const void *data, uint32_t size);

/**
 * @brief Advance to and decode the next frame.
 * @param[in] gif decoder handle
 * @return 1 if a frame was decoded, 0 on GIF trailer (end), -1 on error
 */
int gd_get_frame(GD_GIF_T *gif);

/**
 * @brief Composite the current frame onto the canvas (RGB565).
 * @param[in]  gif    decoder handle
 * @param[out] canvas destination RGB565 buffer (w*h*2 bytes); pass gif->canvas
 * @return none
 */
void gd_render_frame(GD_GIF_T *gif, uint8_t *canvas);

/**
 * @brief Rewind playback to the first frame.
 * @param[in] gif decoder handle
 * @return none
 */
void gd_rewind(GD_GIF_T *gif);

/**
 * @brief Release the decoder handle.
 * @param[in] gif decoder handle (may be NULL)
 * @return none
 */
void gd_close_gif(GD_GIF_T *gif);

#ifdef __cplusplus
}
#endif
#endif /* __APP_GIF_H__ */
