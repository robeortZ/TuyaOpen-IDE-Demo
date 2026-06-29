/**
 * @file app_photo_engine.c
 * @brief Shared photo display engine for the T5AI 3.5" LCD (ILI9488, 480x320, RGB565).
 *
 * Source-agnostic core shared by the SD-card and internal-flash backends:
 * decodes a JPEG file to RGB565 with the tjpgd backend (tal_image), centers it
 * on a display-sized frame buffer and flushes it to the screen.
 *
 * @version 1.0
 * @date 2026-06-24
 * @copyright Copyright (c) Tuya Inc.
 */

/* ---------------------------------------------------------------------------
 * Includes
 * --------------------------------------------------------------------------- */
#include "app_photo_engine.h"
#include "app_gif.h"
#include "app_png.h"
#include "tal_api.h"
#include "tal_memory.h"
#include "tkl_fs.h"
#include "tal_image.h"
#include "tdl_display_manage.h"
#include "board_com_api.h"
#include <string.h>

/* ---------------------------------------------------------------------------
 * Macros
 * --------------------------------------------------------------------------- */
#define PHOTO_PATH_MAX            128
#define PHOTO_FILE_SIZE_MAX       (4 * 1024 * 1024)   /* skip files larger than 4 MB */
#define PHOTO_DECODE_SIZE_MAX     (8 * 1024 * 1024)   /* skip images needing >8 MB RGB565 */
#define PHOTO_FB_NUM              2

#define PHOTO_GIF_MIN_DELAY_MS    60     /* clamp per-frame delay (GIF delay may be 0) */
#define PHOTO_GIF_PLAY_MS         4000   /* stop GIF playback after this much wall time */
#define PHOTO_GIF_MAX_FRAMES      1200   /* hard cap on frames per GIF (infinite loops) */

/* PSRAM-aware allocation wrapper (T5AI ships external RAM). */
#if defined(ENABLE_EXT_RAM) && (ENABLE_EXT_RAM == 1)
#define PHOTO_MALLOC(s)           tal_psram_malloc(s)
#define PHOTO_FREE(p)             tal_psram_free(p)
#else
#define PHOTO_MALLOC(s)           tal_malloc(s)
#define PHOTO_FREE(p)             tal_free(p)
#endif

/* ---------------------------------------------------------------------------
 * File scope variables
 * --------------------------------------------------------------------------- */
static TDL_DISP_HANDLE_T      s_disp_hdl = NULL;
static TDL_DISP_DEV_INFO_T    s_disp_info = {0};
static TDL_FB_MANAGE_HANDLE_T s_fb_mgr = NULL;

/* ---------------------------------------------------------------------------
 * Function implementations
 * --------------------------------------------------------------------------- */
/**
 * @brief Case-insensitive test for a .jpg / .jpeg filename suffix.
 * @param[in] name file name to test
 * @return TRUE if name ends with .jpg or .jpeg, FALSE otherwise
 */
static BOOL_T __photo_is_jpeg(const char *name)
{
    if (name == NULL) {
        return FALSE;
    }
    size_t len = strlen(name);
    if (len >= 4 && (strcasecmp(name + len - 4, ".jpg") == 0)) {
        return TRUE;
    }
    if (len >= 5 && (strcasecmp(name + len - 5, ".jpeg") == 0)) {
        return TRUE;
    }
    return FALSE;
}

/**
 * @brief Case-insensitive test for a .gif filename suffix.
 * @param[in] name file name to test
 * @return TRUE if name ends with .gif, FALSE otherwise
 */
static BOOL_T __photo_is_gif(const char *name)
{
    if (name == NULL) {
        return FALSE;
    }
    size_t len = strlen(name);
    if (len >= 4 && (strcasecmp(name + len - 4, ".gif") == 0)) {
        return TRUE;
    }
    return FALSE;
}

/**
 * @brief Case-insensitive test for a .png filename suffix.
 * @param[in] name file name to test
 * @return TRUE if name ends with .png, FALSE otherwise
 */
static BOOL_T __photo_is_png(const char *name)
{
    if (name == NULL) {
        return FALSE;
    }
    size_t len = strlen(name);
    if (len >= 4 && (strcasecmp(name + len - 4, ".png") == 0)) {
        return TRUE;
    }
    return FALSE;
}

/**
 * @brief Read a whole file from the filesystem into a freshly allocated buffer.
 * @param[in]  path     absolute file path
 * @param[out] out_buf  receives the allocated buffer (caller frees with PHOTO_FREE)
 * @param[out] out_size receives the byte count read
 * @return OPRT_OK on success, error code otherwise
 */
static OPERATE_RET __photo_read_file(const char *path, uint8_t **out_buf, uint32_t *out_size)
{
    int fsize = tkl_fgetsize(path);
    if (fsize <= 0 || fsize > PHOTO_FILE_SIZE_MAX) {
        PR_ERR("invalid file size %d: %s", fsize, path);
        return OPRT_INVALID_PARM;
    }

    uint8_t *buf = (uint8_t *)PHOTO_MALLOC((size_t)fsize);
    if (buf == NULL) {
        PR_ERR("alloc %d failed", fsize);
        return OPRT_MALLOC_FAILED;
    }

    TUYA_FILE f = tkl_fopen(path, "rb");
    if (f == NULL) {
        PR_ERR("open %s failed", path);
        PHOTO_FREE(buf);
        return OPRT_COM_ERROR;
    }

    int total = 0;
    while (total < fsize) {
        int rd = tkl_fread(buf + total, fsize - total, f);
        if (rd <= 0) {
            break;
        }
        total += rd;
    }
    tkl_fclose(f);

    if (total != fsize) {
        PR_ERR("read %s short: %d/%d", path, total, fsize);
        PHOTO_FREE(buf);
        return OPRT_COM_ERROR;
    }

    *out_buf = buf;
    *out_size = (uint32_t)fsize;
    return OPRT_OK;
}

/**
 * @brief Center-copy a decoded RGB565 image into a display frame buffer.
 *
 * Larger images are center-cropped; smaller ones are centered on a black field.
 *
 * @param[out] fb     destination display frame buffer (display sized)
 * @param[in]  img    source RGB565 pixels
 * @param[in]  img_w  source width in pixels
 * @param[in]  img_h  source height in pixels
 * @return none
 */
static void __photo_blit_center(TDL_DISP_FRAME_BUFF_T *fb, const uint8_t *img,
                                uint16_t img_w, uint16_t img_h)
{
    uint16_t disp_w = fb->width;
    uint16_t disp_h = fb->height;

    memset(fb->frame, 0, fb->len);

    uint16_t copy_w = (img_w < disp_w) ? img_w : disp_w;
    uint16_t copy_h = (img_h < disp_h) ? img_h : disp_h;

    uint16_t dst_x0 = (uint16_t)((disp_w - copy_w) / 2);
    uint16_t dst_y0 = (uint16_t)((disp_h - copy_h) / 2);
    uint16_t src_x0 = (uint16_t)((img_w - copy_w) / 2);
    uint16_t src_y0 = (uint16_t)((img_h - copy_h) / 2);

    for (uint16_t row = 0; row < copy_h; row++) {
        const uint8_t *src = img + (((uint32_t)(src_y0 + row) * img_w + src_x0) * 2u);
        uint8_t *dst = fb->frame + (((uint32_t)(dst_y0 + row) * disp_w + dst_x0) * 2u);
        memcpy(dst, src, (size_t)copy_w * 2u);
    }

    if (s_disp_info.is_swap) {
        tdl_disp_dev_rgb565_swap((uint16_t *)fb->frame, (uint32_t)disp_w * disp_h);
    }
}

/**
 * @brief Decode an in-memory JPEG buffer and flush it to the display.
 * @param[in] jpeg_buf  pointer to the JPEG byte stream
 * @param[in] jpeg_size length of the JPEG byte stream in bytes
 * @param[in] tag       short label for logging (may be NULL)
 * @return OPRT_OK on success, error code otherwise
 */
OPERATE_RET app_photo_engine_show_jpeg_mem(const uint8_t *jpeg_buf, uint32_t jpeg_size,
                                           const char *tag)
{
    OPERATE_RET rt = OPRT_OK;
    uint8_t *rgb_buf = NULL;
    const char *label = (tag != NULL) ? tag : "<mem>";

    if (jpeg_buf == NULL || jpeg_size == 0) {
        return OPRT_INVALID_PARM;
    }

    TAL_IMAGE_JPEG_INFO_T jinfo = {0};
    rt = tal_image_jpeg_get_info((uint8_t *)jpeg_buf, jpeg_size, &jinfo);
    if (rt != OPRT_OK || jinfo.width == 0 || jinfo.height == 0) {
        PR_ERR("jpeg info failed (%d): %s", rt, label);
        return OPRT_COM_ERROR;
    }

    uint32_t rgb_size = (uint32_t)jinfo.width * jinfo.height * 2u;
    if (rgb_size > PHOTO_DECODE_SIZE_MAX) {
        PR_ERR("image too large %ux%u: %s", jinfo.width, jinfo.height, label);
        return OPRT_COM_ERROR;
    }

    rgb_buf = (uint8_t *)PHOTO_MALLOC(rgb_size);
    if (rgb_buf == NULL) {
        PR_ERR("alloc rgb %u failed", rgb_size);
        return OPRT_MALLOC_FAILED;
    }

    TAL_IMAGE_JPEG_OUTPUT_T out = {
        .out_buf      = rgb_buf,
        .out_buf_size = rgb_size,
        .out_width    = jinfo.width,
        .out_height   = jinfo.height,
    };
    rt = tal_image_jpeg_decode_rgb565((uint8_t *)jpeg_buf, jpeg_size, &out);
    if (rt != OPRT_OK) {
        PR_ERR("jpeg decode failed (%d): %s", rt, label);
        PHOTO_FREE(rgb_buf);
        return rt;
    }

    TDL_DISP_FRAME_BUFF_T *fb = tdl_disp_get_free_fb(s_fb_mgr);
    if (fb == NULL) {
        PR_ERR("no free frame buffer");
        PHOTO_FREE(rgb_buf);
        return OPRT_COM_ERROR;
    }

    fb->x_start = 0;
    fb->y_start = 0;
    __photo_blit_center(fb, rgb_buf, jinfo.width, jinfo.height);
    PHOTO_FREE(rgb_buf);

    rt = tdl_disp_dev_flush(s_disp_hdl, fb);
    if (rt != OPRT_OK) {
        PR_ERR("flush failed (%d): %s", rt, label);
        return rt;
    }

    PR_NOTICE("show %s (%ux%u)", label, jinfo.width, jinfo.height);
    return OPRT_OK;
}

/**
 * @brief Read a JPEG file from a mounted filesystem and flush it to the display.
 * @param[in] path absolute path of the JPEG file
 * @return OPRT_OK on success, error code otherwise
 */
static OPERATE_RET __photo_show_jpeg(const char *path)
{
    OPERATE_RET rt = OPRT_OK;
    uint8_t *jpeg_buf = NULL;
    uint32_t jpeg_size = 0;

    TUYA_CALL_ERR_RETURN(__photo_read_file(path, &jpeg_buf, &jpeg_size));

    rt = app_photo_engine_show_jpeg_mem(jpeg_buf, jpeg_size, path);
    PHOTO_FREE(jpeg_buf);
    return rt;
}

/**
 * @brief Decode an in-memory GIF buffer and animate it on the display.
 *
 * Frames are composited onto the decoder's RGB565 canvas, blitted centered and
 * flushed one by one with the GIF's per-frame delay. Playback stops after one
 * full pass, or sooner once PHOTO_GIF_PLAY_MS / PHOTO_GIF_MAX_FRAMES is reached
 * (guards against GIFs that loop forever).
 *
 * @param[in] gif_buf  pointer to the GIF byte stream
 * @param[in] gif_size length of the GIF byte stream in bytes
 * @param[in] tag      short label for logging (may be NULL)
 * @return OPRT_OK if at least one frame was shown, error code otherwise
 */
OPERATE_RET app_photo_engine_show_gif_mem(const uint8_t *gif_buf, uint32_t gif_size,
                                          const char *tag)
{
    const char *label = (tag != NULL) ? tag : "<mem>";
    OPERATE_RET rt = OPRT_OK;
    int ret;
    uint32_t frames = 0;
    uint32_t elapsed = 0;

    if (gif_buf == NULL || gif_size == 0) {
        return OPRT_INVALID_PARM;
    }

    GD_GIF_T *gif = gd_open_gif_data(gif_buf, gif_size);
    if (gif == NULL) {
        PR_ERR("gif open failed: %s", label);
        return OPRT_COM_ERROR;
    }

    if ((uint32_t)gif->width * gif->height * 2u > PHOTO_DECODE_SIZE_MAX) {
        PR_ERR("gif too large %ux%u: %s", gif->width, gif->height, label);
        gd_close_gif(gif);
        return OPRT_COM_ERROR;
    }

    while ((ret = gd_get_frame(gif)) > 0) {
        gd_render_frame(gif, gif->canvas);

        TDL_DISP_FRAME_BUFF_T *fb = tdl_disp_get_free_fb(s_fb_mgr);
        if (fb == NULL) {
            PR_ERR("no free frame buffer");
            rt = OPRT_COM_ERROR;
            break;
        }
        fb->x_start = 0;
        fb->y_start = 0;
        __photo_blit_center(fb, gif->canvas, gif->width, gif->height);

        rt = tdl_disp_dev_flush(s_disp_hdl, fb);
        if (rt != OPRT_OK) {
            PR_ERR("flush failed (%d): %s", rt, label);
            break;
        }

        uint32_t delay = (uint32_t)gif->gce.delay * 10u; /* GIF delay is in 1/100 s */
        if (delay < PHOTO_GIF_MIN_DELAY_MS) {
            delay = PHOTO_GIF_MIN_DELAY_MS;
        }
        tal_system_sleep(delay);

        frames++;
        elapsed += delay;
        if (elapsed >= PHOTO_GIF_PLAY_MS || frames >= PHOTO_GIF_MAX_FRAMES) {
            break;
        }
    }
    if (ret < 0) {
        PR_WARN("gif decode error: %s", label);
    }

    PR_NOTICE("show gif %s (%ux%u, %u frames)", label, gif->width, gif->height, frames);
    gd_close_gif(gif);
    return (frames > 0) ? OPRT_OK : OPRT_COM_ERROR;
}

/**
 * @brief Read a GIF file from a mounted filesystem and animate it on the display.
 * @param[in] path absolute path of the GIF file
 * @return OPRT_OK on success, error code otherwise
 */
static OPERATE_RET __photo_show_gif(const char *path)
{
    OPERATE_RET rt = OPRT_OK;
    uint8_t *gif_buf = NULL;
    uint32_t gif_size = 0;

    TUYA_CALL_ERR_RETURN(__photo_read_file(path, &gif_buf, &gif_size));

    rt = app_photo_engine_show_gif_mem(gif_buf, gif_size, path);
    PHOTO_FREE(gif_buf);
    return rt;
}

/**
 * @brief Decode an in-memory PNG buffer and flush it to the display.
 * @param[in] png_buf  pointer to the PNG byte stream
 * @param[in] png_size length of the PNG byte stream in bytes
 * @param[in] tag      short label for logging (may be NULL)
 * @return OPRT_OK on success, error code otherwise
 */
OPERATE_RET app_photo_engine_show_png_mem(const uint8_t *png_buf, uint32_t png_size,
                                          const char *tag)
{
    OPERATE_RET rt = OPRT_OK;
    uint8_t *rgb_buf = NULL;
    uint16_t img_w = 0, img_h = 0;
    const char *label = (tag != NULL) ? tag : "<mem>";

    if (png_buf == NULL || png_size == 0) {
        return OPRT_INVALID_PARM;
    }

    rt = app_png_decode_rgb565(png_buf, png_size, PHOTO_DECODE_SIZE_MAX,
                               &rgb_buf, &img_w, &img_h);
    if (rt != OPRT_OK || rgb_buf == NULL) {
        PR_ERR("png decode failed (%d): %s", rt, label);
        return (rt != OPRT_OK) ? rt : OPRT_COM_ERROR;
    }

    TDL_DISP_FRAME_BUFF_T *fb = tdl_disp_get_free_fb(s_fb_mgr);
    if (fb == NULL) {
        PR_ERR("no free frame buffer");
        app_png_free(rgb_buf);
        return OPRT_COM_ERROR;
    }

    fb->x_start = 0;
    fb->y_start = 0;
    __photo_blit_center(fb, rgb_buf, img_w, img_h);
    app_png_free(rgb_buf);

    rt = tdl_disp_dev_flush(s_disp_hdl, fb);
    if (rt != OPRT_OK) {
        PR_ERR("flush failed (%d): %s", rt, label);
        return rt;
    }

    PR_NOTICE("show png %s (%ux%u)", label, img_w, img_h);
    return OPRT_OK;
}

/**
 * @brief Read a PNG file from a mounted filesystem and flush it to the display.
 * @param[in] path absolute path of the PNG file
 * @return OPRT_OK on success, error code otherwise
 */
static OPERATE_RET __photo_show_png(const char *path)
{
    OPERATE_RET rt = OPRT_OK;
    uint8_t *png_buf = NULL;
    uint32_t png_size = 0;

    TUYA_CALL_ERR_RETURN(__photo_read_file(path, &png_buf, &png_size));

    rt = app_photo_engine_show_png_mem(png_buf, png_size, path);
    PHOTO_FREE(png_buf);
    return rt;
}

/**
 * @brief Find, open and configure the display plus its frame-buffer pool.
 * @return OPRT_OK on success, error code otherwise
 */
OPERATE_RET app_photo_engine_display_init(void)
{
    OPERATE_RET rt = OPRT_OK;

    s_disp_hdl = tdl_disp_find_dev((char *)DISPLAY_NAME);
    if (s_disp_hdl == NULL) {
        PR_ERR("display dev %s not found", DISPLAY_NAME);
        return OPRT_NOT_FOUND;
    }

    TUYA_CALL_ERR_RETURN(tdl_disp_dev_get_info(s_disp_hdl, &s_disp_info));
    if (s_disp_info.fmt != TUYA_PIXEL_FMT_RGB565) {
        PR_ERR("unsupported display fmt %d (need RGB565)", s_disp_info.fmt);
        return OPRT_NOT_SUPPORTED;
    }

    TUYA_CALL_ERR_RETURN(tdl_disp_dev_open(s_disp_hdl));
    tdl_disp_set_brightness(s_disp_hdl, 100);

    TUYA_CALL_ERR_RETURN(tdl_disp_fb_manage_init(&s_fb_mgr));
    for (uint8_t i = 0; i < PHOTO_FB_NUM; i++) {
        TUYA_CALL_ERR_RETURN(tdl_disp_fb_manage_add(s_fb_mgr, s_disp_info.fmt,
                                                    s_disp_info.width, s_disp_info.height));
    }

    PR_NOTICE("display ready: %ux%u fmt=%d swap=%d",
              s_disp_info.width, s_disp_info.height, s_disp_info.fmt, s_disp_info.is_swap);
    return OPRT_OK;
}

/**
 * @brief Scan one directory and display every *.jpg / *.jpeg file found.
 * @param[in] dir absolute directory path on a mounted filesystem
 * @return number of images successfully displayed in this pass
 */
uint32_t app_photo_engine_scan_dir(const char *dir)
{
    TUYA_DIR dir_hdl = NULL;
    TUYA_FILEINFO info = NULL;
    const char *name = NULL;
    uint32_t shown = 0;

    if (dir == NULL) {
        return 0;
    }

    if (tkl_dir_open(dir, &dir_hdl) != 0 || dir_hdl == NULL) {
        PR_ERR("open dir %s failed", dir);
        return 0;
    }

    while (tkl_dir_read(dir_hdl, &info) == 0) {
        if (tkl_dir_name(info, &name) != 0 || name == NULL || name[0] == '\0') {
            break;
        }
        if (strcmp(name, ".") == 0 || strcmp(name, "..") == 0) {
            continue;
        }

        BOOL_T is_dir = FALSE;
        (void)tkl_dir_is_directory(info, &is_dir);
        BOOL_T is_jpeg = __photo_is_jpeg(name);
        BOOL_T is_gif = __photo_is_gif(name);
        BOOL_T is_png = __photo_is_png(name);
        if (is_dir == TRUE || (is_jpeg == FALSE && is_gif == FALSE && is_png == FALSE)) {
            continue;
        }

        char fp[PHOTO_PATH_MAX] = {0};
        size_t dlen = strlen(dir);
        /* Avoid a double slash when the mount root is "/" (internal flash). */
        const char *sep = (dlen > 0 && dir[dlen - 1] == '/') ? "" : "/";
        int n = snprintf(fp, sizeof(fp), "%s%s%s", dir, sep, name);
        if (n < 0 || (uint32_t)n >= sizeof(fp)) {
            PR_ERR("path too long: %s", name);
            continue;
        }

        if (is_gif == TRUE) {
            /* GIF playback already dwells for its own animation duration. */
            if (__photo_show_gif(fp) == OPRT_OK) {
                shown++;
            }
        } else if (is_png == TRUE) {
            if (__photo_show_png(fp) == OPRT_OK) {
                shown++;
                tal_system_sleep(PHOTO_SLIDE_INTERVAL_MS);
            }
        } else {
            if (__photo_show_jpeg(fp) == OPRT_OK) {
                shown++;
                tal_system_sleep(PHOTO_SLIDE_INTERVAL_MS);
            }
        }
    }

    tkl_dir_close(dir_hdl);
    return shown;
}
