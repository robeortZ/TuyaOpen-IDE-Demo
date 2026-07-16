/**
 * @file app_pixel_picture.c
 * @brief Display AI-generated pictures on the 32x32 pixel matrix
 * @copyright Copyright (c) Tuya Inc.
 */
#include "app_pixel_picture.h"
#include "app_pixel_gravity.h"
#include "app_pixel_idle.h"
#include "app_pixel_anim.h"
#include "tal_api.h"
#include "tal_image_scale.h"
#include "tdl_pixel_dev_manage.h"
#include "image_album.h"
#include "ai_picture.h"

#define PIXEL_COLOR_RESOLUTION 1000u
#define PIXEL_BRIGHTNESS       0.05f

static uint8_t s_ai_pixels[APP_PIXEL_PICTURE_PIXELS * 3];
static uint8_t s_ai_visible[APP_PIXEL_PICTURE_PIXELS];
static bool s_ai_picture_ready = false;
static MUTEX_HANDLE s_ai_picture_mutex = NULL;

/**
 * @brief Ensure picture mutex is created
 * @return OPRT_OK on success
 */
static OPERATE_RET __picture_mutex_ensure(void)
{
    if (s_ai_picture_mutex != NULL) {
        return OPRT_OK;
    }
    return tal_mutex_create_init(&s_ai_picture_mutex);
}

/**
 * @brief Mark near-white pixels as invisible to keep LEDs off
 * @param[in,out] rgb RGB888 buffer
 * @param[out] visible per-pixel visibility (1=draw, 0=skip)
 * @param[in] pixel_count number of pixels
 * @return none
 */
static void __picture_apply_white_mask(uint8_t *rgb, uint8_t *visible, uint32_t pixel_count)
{
    uint32_t i = 0;

    if (rgb == NULL || visible == NULL) {
        return;
    }

    for (i = 0; i < pixel_count; i++) {
        uint32_t idx = i * 3u;
        uint8_t r = rgb[idx];
        uint8_t g = rgb[idx + 1u];
        uint8_t b = rgb[idx + 2u];

        if (r >= APP_PIXEL_PICTURE_WHITE_THRESHOLD &&
            g >= APP_PIXEL_PICTURE_WHITE_THRESHOLD &&
            b >= APP_PIXEL_PICTURE_WHITE_THRESHOLD) {
            visible[i] = 0;
            rgb[idx] = 0;
            rgb[idx + 1u] = 0;
            rgb[idx + 2u] = 0;
        } else {
            visible[i] = 1;
        }
    }
}

/**
 * @brief Convert TJpgDec BGR888 buffer to RGB888 (decoder outputs B-G-R bytes)
 * @param[in,out] rgb pixel buffer, 3 bytes per pixel
 * @param[in] pixel_count number of pixels
 * @return none
 */
static void __picture_bgr888_to_rgb888(uint8_t *rgb, uint32_t pixel_count)
{
    uint32_t i = 0;

    if (rgb == NULL) {
        return;
    }

    for (i = 0; i < pixel_count; i++) {
        uint32_t idx = i * 3u;
        uint8_t tmp = rgb[idx];

        rgb[idx] = rgb[idx + 2u];
        rgb[idx + 2u] = tmp;
    }
}

/**
 * @brief Decode a JPEG buffer to 32x32 RGB888 and build white-background mask
 * @param[in] jpeg_data JPEG file bytes
 * @param[in] jpeg_size JPEG size in bytes
 * @param[out] out_rgb RGB888 buffer
 * @param[in] out_rgb_len out_rgb capacity
 * @param[out] out_visible per-pixel visibility mask
 * @param[in] out_visible_len out_visible capacity
 * @return OPRT_OK on success
 */
OPERATE_RET app_pixel_picture_decode_jpeg(const uint8_t *jpeg_data, size_t jpeg_size,
                                          uint8_t *out_rgb, uint32_t out_rgb_len,
                                          uint8_t *out_visible, uint32_t out_visible_len)
{
    OPERATE_RET rt = OPRT_OK;
    TAL_IMAGE_JPEG_SCALE_IN_T scale_in = {0};
    TAL_IMAGE_SCALE_OUT_T scale_out = {0};
    uint32_t rgb_need = APP_PIXEL_PICTURE_PIXELS * 3u;

    if (jpeg_data == NULL || jpeg_size == 0 || out_rgb == NULL || out_visible == NULL) {
        return OPRT_INVALID_PARM;
    }
    if (out_rgb_len < rgb_need || out_visible_len < APP_PIXEL_PICTURE_PIXELS) {
        return OPRT_INVALID_PARM;
    }
    if (jpeg_size < 3 || jpeg_data[0] != 0xFF || jpeg_data[1] != 0xD8) {
        return OPRT_NOT_SUPPORTED;
    }

    memset(out_rgb, 0, rgb_need);
    memset(out_visible, 0, APP_PIXEL_PICTURE_PIXELS);

    scale_in.method = TAL_IMAGE_SCALE_MTH_BILINEAR;
    scale_in.mode = TAL_IMAGE_SCALE_MODE_SIZE;
    scale_in.data = (uint8_t *)jpeg_data;
    scale_in.size = (uint32_t)jpeg_size;
    scale_in.out_width = APP_PIXEL_PICTURE_WIDTH;
    scale_in.out_height = APP_PIXEL_PICTURE_HEIGHT;

    TUYA_CALL_ERR_RETURN(tal_image_jpeg_scale_rgb888(&scale_in, &scale_out));
    if (scale_out.buf == NULL || scale_out.size == 0) {
        tal_image_scale_buf_free(&scale_out);
        return OPRT_COM_ERROR;
    }

    if (scale_out.size < rgb_need) {
        memcpy(out_rgb, scale_out.buf, scale_out.size);
    } else {
        memcpy(out_rgb, scale_out.buf, rgb_need);
    }

    __picture_bgr888_to_rgb888(out_rgb, APP_PIXEL_PICTURE_PIXELS);
    __picture_apply_white_mask(out_rgb, out_visible, APP_PIXEL_PICTURE_PIXELS);
    tal_image_scale_buf_free(&scale_out);
    return rt;
}

/**
 * @brief Render one RGB frame with visibility mask to the pixel matrix
 * @param[in] rgb RGB888 buffer
 * @param[in] visible per-pixel visibility mask
 * @param[in] pixels_handle pixel device handle
 * @return none
 */
void app_pixel_picture_render_frame(const uint8_t *rgb, const uint8_t *visible,
                                    PIXEL_HANDLE_T pixels_handle, uint32_t overlay_mode)
{
    uint16_t x = 0;
    uint16_t y = 0;

    if (pixels_handle == NULL || rgb == NULL || visible == NULL) {
        return;
    }

    app_pixel_gravity_fb_clear();
    for (y = 0; y < APP_PIXEL_PICTURE_HEIGHT; y++) {
        for (x = 0; x < APP_PIXEL_PICTURE_WIDTH; x++) {
            uint32_t px = (uint32_t)y * APP_PIXEL_PICTURE_WIDTH + (uint32_t)x;
            uint32_t idx = px * 3u;

            if (visible[px] == 0) {
                continue;
            }

            app_pixel_gravity_fb_set_rgb((int16_t)x, (int16_t)y,
                                         rgb[idx], rgb[idx + 1u], rgb[idx + 2u]);
        }
    }

    app_pixel_picture_present(pixels_handle, overlay_mode);
}

/**
 * @brief Present gravity framebuffer with idle overlay (after custom drawing)
 * @param[in] pixels_handle pixel device handle
 * @param[in] overlay_mode animation mode for idle overlay logic
 * @return none
 */
void app_pixel_picture_present(PIXEL_HANDLE_T pixels_handle, uint32_t overlay_mode)
{
    if (pixels_handle == NULL) {
        return;
    }

    app_pixel_idle_overlay_framebuffer(overlay_mode);
    app_pixel_gravity_fb_present(pixels_handle, PIXEL_BRIGHTNESS);
}

/**
 * @brief Load a JPEG from the AI picture album and scale it to 32x32
 * @param[in] filename album entry name from AI_USER_EVT_GENERATE_PICTURE
 * @return OPRT_OK on success
 */
OPERATE_RET app_pixel_picture_load_from_album(const char *filename)
{
    OPERATE_RET rt = OPRT_OK;
    IMAGE_ALBUM_HANDLE album_hdl = NULL;
    uint8_t *jpeg_data = NULL;
    size_t jpeg_size = 0;

    if (filename == NULL || filename[0] == '\0') {
        return OPRT_INVALID_PARM;
    }

    TUYA_CALL_ERR_RETURN(__picture_mutex_ensure());
    TUYA_CALL_ERR_RETURN(tal_mutex_lock(s_ai_picture_mutex));

    album_hdl = image_album_find_by_name(ai_picture_get_album_name());
    if (album_hdl == NULL) {
        PR_ERR("AI picture album not found");
        rt = OPRT_NOT_FOUND;
        goto out_unlock;
    }

    rt = image_album_read(album_hdl, filename, 0, &jpeg_data, &jpeg_size);
    if (rt != OPRT_OK || jpeg_data == NULL || jpeg_size == 0) {
        PR_ERR("image_album_read failed: %d", rt);
        goto out_unlock;
    }

    rt = app_pixel_picture_decode_jpeg(jpeg_data, jpeg_size,
                                       s_ai_pixels, sizeof(s_ai_pixels),
                                       s_ai_visible, sizeof(s_ai_visible));
    if (rt != OPRT_OK) {
        PR_ERR("picture decode failed: %d", rt);
        goto out_free;
    }

    s_ai_picture_ready = true;
    PR_NOTICE("AI picture loaded on pixel matrix: %s", filename);

out_free:
    image_album_free_file_data(jpeg_data);
out_unlock:
    tal_mutex_unlock(s_ai_picture_mutex);
    return rt;
}

/**
 * @brief Check whether an AI picture is ready to display
 * @return true if a picture is loaded
 */
bool app_pixel_picture_is_ready(void)
{
    return s_ai_picture_ready;
}

/**
 * @brief Render the loaded AI picture to the pixel matrix
 * @param[in] pixels_handle pixel device handle
 * @return none
 */
void app_pixel_picture_render(PIXEL_HANDLE_T pixels_handle)
{
    if (pixels_handle == NULL || !s_ai_picture_ready) {
        return;
    }

    if (s_ai_picture_mutex != NULL) {
        tal_mutex_lock(s_ai_picture_mutex);
    }

    app_pixel_picture_render_frame(s_ai_pixels, s_ai_visible, pixels_handle,
                                   APP_PIXEL_ANIM_MODE_AI_PICTURE);

    if (s_ai_picture_mutex != NULL) {
        tal_mutex_unlock(s_ai_picture_mutex);
    }
}
