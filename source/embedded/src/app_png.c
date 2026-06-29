/**
 * @file app_png.c
 * @brief In-memory PNG decoder (RGB565 output) for the photo viewer.
 *
 * Wraps the vendored standalone lodepng. Provides PSRAM-backed allocators for
 * lodepng (it is built with LODEPNG_NO_COMPILE_ALLOCATORS) and a convenience
 * decode-to-RGB565 entry point that composites alpha over black.
 *
 * @version 1.0
 * @date 2026-06-26
 * @copyright Copyright (c) Tuya Inc.
 */

/* ---------------------------------------------------------------------------
 * Includes
 * --------------------------------------------------------------------------- */
#include "app_png.h"
#include "lodepng.h"
#include "tal_api.h"
#include "tal_memory.h"
#include "tal_system.h"
#include <string.h>

/* ---------------------------------------------------------------------------
 * Macros
 * --------------------------------------------------------------------------- */
#if defined(ENABLE_EXT_RAM) && (ENABLE_EXT_RAM == 1)
#define PNG_MALLOC(s)         tal_psram_malloc(s)
#define PNG_REALLOC(p, s)     tal_psram_realloc(p, s)
#define PNG_FREE(p)           tal_psram_free(p)
#else
#define PNG_MALLOC(s)         tal_malloc(s)
#define PNG_REALLOC(p, s)     tal_realloc(p, s)
#define PNG_FREE(p)           tal_free(p)
#endif

#define PNG_RGB565_LO(r, g, b)  (uint8_t)((((g) & 0x1c) << 3) | ((b) >> 3))
#define PNG_RGB565_HI(r, g, b)  (uint8_t)(((r) & 0xf8) | ((g) >> 5))

/* ---------------------------------------------------------------------------
 * lodepng custom allocators (PSRAM-backed)
 * --------------------------------------------------------------------------- */
/**
 * @brief lodepng allocation hook.
 * @param[in] size byte count
 * @return allocated block, or NULL
 */
void *lodepng_malloc(size_t size)
{
    return PNG_MALLOC(size);
}

/**
 * @brief lodepng reallocation hook.
 * @param[in] ptr      existing block (may be NULL)
 * @param[in] new_size new byte count
 * @return reallocated block, or NULL
 */
void *lodepng_realloc(void *ptr, size_t new_size)
{
    return PNG_REALLOC(ptr, new_size);
}

/**
 * @brief lodepng free hook.
 * @param[in] ptr block to free (may be NULL)
 * @return none
 */
void lodepng_free(void *ptr)
{
    PNG_FREE(ptr);
}

/* ---------------------------------------------------------------------------
 * Public API
 * --------------------------------------------------------------------------- */
/**
 * @brief Decode an in-memory PNG to a newly allocated little-endian RGB565 buffer.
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
                                  uint8_t **out_rgb565, uint16_t *out_w, uint16_t *out_h)
{
    if (in == NULL || insize == 0 || out_rgb565 == NULL || out_w == NULL || out_h == NULL) {
        return OPRT_INVALID_PARM;
    }
    *out_rgb565 = NULL;
    *out_w = 0;
    *out_h = 0;

    /* Inspect the header first to reject decompression-bomb dimensions before
     * the full (potentially huge) RGBA allocation happens. */
    LodePNGState state;
    lodepng_state_init(&state);
    unsigned w = 0, h = 0;
    unsigned err = lodepng_inspect(&w, &h, &state, in, insize);
    lodepng_state_cleanup(&state);
    if (err != 0) {
        PR_ERR("png inspect err %u: %s", err, lodepng_error_text(err));
        return OPRT_COM_ERROR;
    }
    if (w == 0 || h == 0 || (uint64_t)w * h * 2u > (uint64_t)max_rgb565_size) {
        PR_ERR("png bad/oversized %ux%u", w, h);
        return OPRT_COM_ERROR;
    }

    /* Decode to 32-bit RGBA. */
    unsigned char *rgba = NULL;
    w = 0;
    h = 0;
    err = lodepng_decode32(&rgba, &w, &h, in, insize);
    if (err != 0 || rgba == NULL) {
        PR_ERR("png decode err %u: %s", err, lodepng_error_text(err));
        return OPRT_COM_ERROR;
    }

    uint32_t px = (uint32_t)w * h;
    uint8_t *rgb565 = (uint8_t *)PNG_MALLOC((size_t)px * 2u);
    if (rgb565 == NULL) {
        PR_ERR("png alloc rgb565 %u failed", (unsigned)(px * 2u));
        lodepng_free(rgba);
        return OPRT_MALLOC_FAILED;
    }

    /* Composite RGBA over black and pack to little-endian RGB565. */
    for (uint32_t i = 0; i < px; i++) {
        uint32_t a = rgba[i * 4 + 3];
        uint8_t r = (uint8_t)((rgba[i * 4 + 0] * a) / 255u);
        uint8_t g = (uint8_t)((rgba[i * 4 + 1] * a) / 255u);
        uint8_t b = (uint8_t)((rgba[i * 4 + 2] * a) / 255u);
        rgb565[i * 2 + 0] = PNG_RGB565_LO(r, g, b);
        rgb565[i * 2 + 1] = PNG_RGB565_HI(r, g, b);
    }

    lodepng_free(rgba);

    *out_rgb565 = rgb565;
    *out_w = (uint16_t)w;
    *out_h = (uint16_t)h;
    return OPRT_OK;
}

/**
 * @brief Release a buffer returned by app_png_decode_rgb565().
 * @param[in] buf buffer to free (may be NULL)
 * @return none
 */
void app_png_free(uint8_t *buf)
{
    if (buf != NULL) {
        PNG_FREE(buf);
    }
}
