/**
 * @file app_settings.c
 * @brief Persistent device settings manager (KV backed) + hardware apply helpers.
 */

#include "app_settings.h"

#include <string.h>

#include "tal_api.h"
#include "tal_kv.h"
#include "ai_chat_main.h"
#include "app_bt_speaker.h"

#if defined(ENABLE_DISPLAY) && (ENABLE_DISPLAY == 1)
#include "tdl_display_manage.h"
#endif

#define APP_SETTINGS_KV_KEY   "app_ui_cfg_v1"
#define APP_SETTINGS_MAGIC    0x55494331u /* "UIC1" */

static APP_SETTINGS_T sg_cfg = {
    .magic           = APP_SETTINGS_MAGIC,
    .brightness      = 100,
    .volume          = 70,
    .rotation        = 0,
    .lang            = APP_LANG_ZH,
    .reserved        = 0,
    .screensaver_sec = 60,
};

static void __save_cfg(void)
{
    sg_cfg.magic = APP_SETTINGS_MAGIC;
    tal_kv_set(APP_SETTINGS_KV_KEY, (const uint8_t *)&sg_cfg, sizeof(sg_cfg));
}

static void __apply_brightness_hw(uint8_t brightness)
{
#if defined(ENABLE_DISPLAY) && (ENABLE_DISPLAY == 1)
    TDL_DISP_HANDLE_T hdl = tdl_disp_find_dev(DISPLAY_NAME);
    if (hdl != NULL) {
        tdl_disp_set_brightness(hdl, brightness);
    }
#else
    (void)brightness;
#endif
}

OPERATE_RET app_settings_init(void)
{
    uint8_t *val = NULL;
    size_t len = 0;

    if (tal_kv_get(APP_SETTINGS_KV_KEY, &val, &len) == OPRT_OK && val != NULL) {
        if (len == sizeof(APP_SETTINGS_T)) {
            APP_SETTINGS_T tmp;
            memcpy(&tmp, val, sizeof(tmp));
            if (tmp.magic == APP_SETTINGS_MAGIC) {
                sg_cfg = tmp;
            }
        }
        tal_kv_free(val);
    }

    if (sg_cfg.brightness < 15 || sg_cfg.brightness > 100) {
        sg_cfg.brightness = 100;
    }
    if (sg_cfg.volume > 100) {
        sg_cfg.volume = 70;
    }
    if (sg_cfg.rotation != 0 && sg_cfg.rotation != 90 && sg_cfg.rotation != 180) {
        sg_cfg.rotation = 0;
    }
    if (sg_cfg.lang > APP_LANG_EN) {
        sg_cfg.lang = APP_LANG_ZH;
    }

    __apply_brightness_hw(sg_cfg.brightness);
    ai_chat_set_volume(sg_cfg.volume);
    app_bt_speaker_set_volume(sg_cfg.volume);

    PR_NOTICE("[settings] loaded: bright=%u vol=%u rot=%u lang=%u ss=%us",
              sg_cfg.brightness, sg_cfg.volume, sg_cfg.rotation, sg_cfg.lang, sg_cfg.screensaver_sec);
    return OPRT_OK;
}

void app_settings_get(APP_SETTINGS_T *out)
{
    if (out != NULL) {
        *out = sg_cfg;
    }
}

void app_settings_set_brightness(uint8_t brightness)
{
    if (brightness < 15) {
        brightness = 15;
    }
    if (brightness > 100) {
        brightness = 100;
    }
    sg_cfg.brightness = brightness;
    __apply_brightness_hw(brightness);
    __save_cfg();
}

void app_settings_set_volume(uint8_t volume)
{
    if (volume > 100) {
        volume = 100;
    }
    sg_cfg.volume = volume;
    ai_chat_set_volume(volume);
    app_bt_speaker_set_volume(volume);
    __save_cfg();
}

void app_settings_set_rotation(uint16_t rotation)
{
    if (rotation != 0 && rotation != 90 && rotation != 180) {
        rotation = 0;
    }
    sg_cfg.rotation = rotation;
    __save_cfg();
}

void app_settings_set_lang(APP_LANG_E lang)
{
    sg_cfg.lang = (lang == APP_LANG_EN) ? APP_LANG_EN : APP_LANG_ZH;
    __save_cfg();
}

void app_settings_set_screensaver_sec(uint16_t sec)
{
    sg_cfg.screensaver_sec = sec;
    __save_cfg();
}

APP_LANG_E app_settings_get_lang(void)
{
    return (APP_LANG_E)sg_cfg.lang;
}

uint16_t app_settings_get_screensaver_sec(void)
{
    return sg_cfg.screensaver_sec;
}

uint16_t app_settings_get_rotation(void)
{
    return sg_cfg.rotation;
}

uint8_t app_settings_get_brightness(void)
{
    return sg_cfg.brightness;
}

uint8_t app_settings_get_volume(void)
{
    return sg_cfg.volume;
}
