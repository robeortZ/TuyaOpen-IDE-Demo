/**
 * @file app_pixel_slideshow.c
 * @brief AI picture album slideshow with per-image effects and checker transitions
 * @copyright Copyright (c) Tuya Inc.
 */
#include "app_pixel_slideshow.h"
#include "app_pixel_picture.h"
#include "app_pixel_anim.h"
#include "ai_picture.h"
#include "image_album.h"
#include "tal_api.h"
#include <string.h>

typedef struct {
    uint8_t rgb[APP_PIXEL_PICTURE_PIXELS * 3];
    uint8_t visible[APP_PIXEL_PICTURE_PIXELS];
} APP_PIXEL_SLIDESHOW_FRAME_T;

typedef struct {
    APP_PIXEL_SLIDESHOW_FRAME_T *frames;
    uint32_t frame_count;
    uint32_t frame_index;
    uint32_t interval_ms;
    APP_PIXEL_SLIDE_EFFECT_E effect;
    APP_PIXEL_SLIDESHOW_PHASE_E phase;
    uint32_t anim_step;
    bool active;
} APP_PIXEL_SLIDESHOW_CTX_T;

static APP_PIXEL_SLIDESHOW_CTX_T s_slideshow = {0};
static MUTEX_HANDLE s_slideshow_mutex = NULL;

/**
 * @brief Allocate slideshow memory (prefer PSRAM)
 * @param[in] size bytes to allocate
 * @return pointer or NULL
 */
static void *__slideshow_malloc(size_t size)
{
#if defined(ENABLE_EXT_RAM) && (ENABLE_EXT_RAM == 1)
    return tal_psram_malloc(size);
#else
    return tal_malloc(size);
#endif
}

/**
 * @brief Free slideshow memory
 * @param[in] ptr pointer to free
 * @return none
 */
static void __slideshow_free(void *ptr)
{
    if (ptr == NULL) {
        return;
    }
#if defined(ENABLE_EXT_RAM) && (ENABLE_EXT_RAM == 1)
    tal_psram_free(ptr);
#else
    tal_free(ptr);
#endif
}

/**
 * @brief Ensure slideshow mutex exists
 * @return OPRT_OK on success
 */
static OPERATE_RET __slideshow_mutex_ensure(void)
{
    if (s_slideshow_mutex != NULL) {
        return OPRT_OK;
    }
    return tal_mutex_create_init(&s_slideshow_mutex);
}

/**
 * @brief Release cached slideshow frames
 * @return none
 */
static void __slideshow_free_frames(void)
{
    if (s_slideshow.frames != NULL) {
        __slideshow_free(s_slideshow.frames);
        s_slideshow.frames = NULL;
    }
    s_slideshow.frame_count = 0;
    s_slideshow.frame_index = 0;
    s_slideshow.anim_step = 0;
    s_slideshow.phase = APP_PIXEL_SLIDESHOW_PHASE_ON_IMAGE;
}

/**
 * @brief Reset playback phase for the active effect type
 * @return none
 */
static void __slideshow_reset_phase(void)
{
    s_slideshow.anim_step = 0;
    if (app_pixel_slide_effect_is_on_image(s_slideshow.effect)) {
        s_slideshow.phase = APP_PIXEL_SLIDESHOW_PHASE_ON_IMAGE;
    } else {
        s_slideshow.phase = APP_PIXEL_SLIDESHOW_PHASE_CHECKER_HOLD;
    }
}

/**
 * @brief Advance to the next album frame and reset phase
 * @return none
 */
static void __slideshow_advance_frame(void)
{
    if (s_slideshow.frame_count == 0) {
        return;
    }
    s_slideshow.frame_index = (s_slideshow.frame_index + 1u) % s_slideshow.frame_count;
    __slideshow_reset_phase();
}

/**
 * @brief Clamp slideshow interval to supported range
 * @param[in] interval_ms requested interval
 * @return clamped interval
 */
static uint32_t __slideshow_clamp_interval(uint32_t interval_ms)
{
    if (interval_ms < APP_PIXEL_SLIDESHOW_MIN_INTERVAL_MS) {
        return APP_PIXEL_SLIDESHOW_MIN_INTERVAL_MS;
    }
    if (interval_ms > APP_PIXEL_SLIDESHOW_MAX_INTERVAL_MS) {
        return APP_PIXEL_SLIDESHOW_MAX_INTERVAL_MS;
    }
    return interval_ms;
}

/**
 * @brief Build slideshow frames from the AI picture album and start playback
 * @param[in] interval_ms legacy parameter (stored for compatibility)
 * @return OPRT_OK on success
 */
OPERATE_RET app_pixel_slideshow_start(uint32_t interval_ms)
{
    OPERATE_RET rt = OPRT_OK;
    IMAGE_ALBUM_HANDLE album_hdl = NULL;
    ALBUM_IMAGE_ITEM_T item = {0};
    const char *prev_name = NULL;
    uint32_t count = 0;
    uint32_t idx = 0;
    size_t mem_bytes = 0;

    TUYA_CALL_ERR_RETURN(__slideshow_mutex_ensure());
    TUYA_CALL_ERR_RETURN(tal_mutex_lock(s_slideshow_mutex));

    app_pixel_slide_effect_init();

    album_hdl = image_album_find_by_name(ai_picture_get_album_name());
    if (album_hdl == NULL) {
        PR_ERR("slideshow: AI picture album not found");
        rt = OPRT_NOT_FOUND;
        goto out_unlock;
    }

    TUYA_CALL_ERR_GOTO(image_album_get_committed_count(album_hdl, &count), out_unlock);
    if (count < 2) {
        PR_ERR("slideshow: need at least 2 AI pictures, have %u", count);
        rt = OPRT_COM_ERROR;
        goto out_unlock;
    }

    __slideshow_free_frames();
    mem_bytes = (size_t)count * sizeof(APP_PIXEL_SLIDESHOW_FRAME_T);
    s_slideshow.frames = (APP_PIXEL_SLIDESHOW_FRAME_T *)__slideshow_malloc(mem_bytes);
    if (s_slideshow.frames == NULL) {
        PR_ERR("slideshow: alloc %u bytes failed", (uint32_t)mem_bytes);
        rt = OPRT_MALLOC_FAILED;
        goto out_unlock;
    }
    memset(s_slideshow.frames, 0, mem_bytes);

    while (image_album_get_next_item(album_hdl, prev_name, AI_PICTURE_GET_STORAGE_TP, &item) == OPRT_OK) {
        uint8_t *jpeg_data = NULL;
        size_t jpeg_size = 0;
        APP_PIXEL_SLIDESHOW_FRAME_T *frame = NULL;

        if (idx >= count) {
            break;
        }

        rt = image_album_read(album_hdl, item.filename, 0, &jpeg_data, &jpeg_size);
        if (rt != OPRT_OK || jpeg_data == NULL || jpeg_size == 0) {
            PR_ERR("slideshow: read %s failed: %d", item.filename, rt);
            image_album_free_file_data(jpeg_data);
            goto out_fail;
        }

        frame = &s_slideshow.frames[idx];
        rt = app_pixel_picture_decode_jpeg(jpeg_data, jpeg_size,
                                           frame->rgb, sizeof(frame->rgb),
                                           frame->visible, sizeof(frame->visible));
        image_album_free_file_data(jpeg_data);
        if (rt != OPRT_OK) {
            PR_ERR("slideshow: decode %s failed: %d", item.filename, rt);
            goto out_fail;
        }

        prev_name = item.filename;
        idx++;
    }

    if (idx < 2) {
        PR_ERR("slideshow: decoded only %u frames", idx);
        rt = OPRT_COM_ERROR;
        goto out_fail;
    }

    s_slideshow.frame_count = idx;
    s_slideshow.frame_index = 0;
    s_slideshow.interval_ms = __slideshow_clamp_interval(interval_ms);
    s_slideshow.effect = APP_PIXEL_SLIDE_EFFECT_PIXEL_RAIN;
    s_slideshow.active = true;
    __slideshow_reset_phase();

    PR_NOTICE("slideshow: %u frames, effect %s, cache %u bytes",
              s_slideshow.frame_count,
              app_pixel_slide_effect_name(s_slideshow.effect),
              (uint32_t)mem_bytes);

    app_pixel_anim_set_mode(APP_PIXEL_ANIM_MODE_AI_SLIDESHOW);
    tal_mutex_unlock(s_slideshow_mutex);
    return OPRT_OK;

out_fail:
    __slideshow_free_frames();
    s_slideshow.active = false;
out_unlock:
    tal_mutex_unlock(s_slideshow_mutex);
    return rt;
}

/**
 * @brief Stop slideshow and release cached frames
 * @return none
 */
void app_pixel_slideshow_stop(void)
{
    if (s_slideshow_mutex != NULL) {
        tal_mutex_lock(s_slideshow_mutex);
    }

    s_slideshow.active = false;
    __slideshow_free_frames();

    if (s_slideshow_mutex != NULL) {
        tal_mutex_unlock(s_slideshow_mutex);
    }
}

/**
 * @brief Cycle to the next slideshow effect style
 * @return OPRT_OK if slideshow active
 */
OPERATE_RET app_pixel_slideshow_cycle_effect(void)
{
    OPERATE_RET rt = OPRT_OK;

    TUYA_CALL_ERR_RETURN(__slideshow_mutex_ensure());
    TUYA_CALL_ERR_RETURN(tal_mutex_lock(s_slideshow_mutex));

    if (!s_slideshow.active) {
        rt = OPRT_COM_ERROR;
        goto out_unlock;
    }

    s_slideshow.effect = app_pixel_slide_effect_next(s_slideshow.effect);
    __slideshow_reset_phase();
    PR_NOTICE("slideshow: effect -> %s", app_pixel_slide_effect_name(s_slideshow.effect));

out_unlock:
    tal_mutex_unlock(s_slideshow_mutex);
    return rt;
}

/**
 * @brief Get current slideshow effect id
 * @return effect enum
 */
APP_PIXEL_SLIDE_EFFECT_E app_pixel_slideshow_get_effect(void)
{
    return s_slideshow.effect;
}

/**
 * @brief Render current slideshow frame (call from animation task)
 * @param[in] pixels_handle pixel device handle
 * @return none
 */
void app_pixel_slideshow_render(PIXEL_HANDLE_T pixels_handle)
{
    APP_PIXEL_SLIDESHOW_FRAME_T *cur = NULL;
    APP_PIXEL_SLIDESHOW_FRAME_T *next = NULL;
    uint32_t next_index = 0;

    if (pixels_handle == NULL || !s_slideshow.active || s_slideshow.frames == NULL ||
        s_slideshow.frame_count == 0) {
        return;
    }

    if (s_slideshow_mutex != NULL) {
        tal_mutex_lock(s_slideshow_mutex);
    }

    if (!s_slideshow.active || s_slideshow.frames == NULL || s_slideshow.frame_count == 0) {
        if (s_slideshow_mutex != NULL) {
            tal_mutex_unlock(s_slideshow_mutex);
        }
        return;
    }

    cur = &s_slideshow.frames[s_slideshow.frame_index];
    next_index = (s_slideshow.frame_index + 1u) % s_slideshow.frame_count;
    next = &s_slideshow.frames[next_index];

    if (app_pixel_slide_effect_is_on_image(s_slideshow.effect)) {
        if (s_slideshow.phase == APP_PIXEL_SLIDESHOW_PHASE_ON_IMAGE) {
            app_pixel_slide_effect_render_on_image(cur->rgb, cur->visible,
                                                   s_slideshow.effect, s_slideshow.anim_step);
            s_slideshow.anim_step++;
            if (s_slideshow.anim_step >= APP_PIXEL_SLIDE_EFFECT_ON_IMAGE_STEPS) {
                __slideshow_advance_frame();
            }
        }
    } else if (s_slideshow.effect == APP_PIXEL_SLIDE_EFFECT_CHECKER_OUT ||
               s_slideshow.effect == APP_PIXEL_SLIDE_EFFECT_CHECKER_IN) {
        bool outward = (s_slideshow.effect == APP_PIXEL_SLIDE_EFFECT_CHECKER_OUT);

        if (s_slideshow.phase == APP_PIXEL_SLIDESHOW_PHASE_CHECKER_HOLD) {
            app_pixel_slide_effect_render_static(cur->rgb, cur->visible);
            s_slideshow.anim_step++;
            if (s_slideshow.anim_step >= APP_PIXEL_SLIDE_EFFECT_CHECKER_HOLD_STEPS) {
                s_slideshow.phase = APP_PIXEL_SLIDESHOW_PHASE_CHECKER_TRANSITION;
                s_slideshow.anim_step = 0;
            }
        } else {
            app_pixel_slide_effect_render_checker(cur->rgb, cur->visible,
                                                  next->rgb, next->visible,
                                                  outward, s_slideshow.anim_step);
            s_slideshow.anim_step++;
            if (s_slideshow.anim_step >= APP_PIXEL_SLIDE_EFFECT_CHECKER_STEPS) {
                __slideshow_advance_frame();
            }
        }
    } else {
        app_pixel_slide_effect_render_static(cur->rgb, cur->visible);
        __slideshow_advance_frame();
    }

    app_pixel_picture_present(pixels_handle, APP_PIXEL_ANIM_MODE_AI_SLIDESHOW);
    tal_system_sleep(APP_PIXEL_SLIDE_EFFECT_FRAME_MS);

    if (s_slideshow_mutex != NULL) {
        tal_mutex_unlock(s_slideshow_mutex);
    }
}

/**
 * @brief Check whether slideshow playback is active
 * @return true if playing
 */
bool app_pixel_slideshow_is_active(void)
{
    return s_slideshow.active;
}
