/**
 * @file app_settings.h
 * @brief Persistent device UI settings: brightness, volume, rotation (0/90/180),
 *        language (ZH/EN), and screensaver timeout.
 */

#ifndef __APP_SETTINGS_H__
#define __APP_SETTINGS_H__

#include <stdint.h>
#include "tuya_cloud_types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    APP_LANG_ZH = 0,
    APP_LANG_EN = 1,
} APP_LANG_E;

typedef struct {
    uint32_t magic;
    uint8_t  brightness;       /* 15..100 */
    uint8_t  volume;           /* 0..100 */
    uint16_t rotation;         /* 0, 90, 180 */
    uint8_t  lang;             /* APP_LANG_ZH / APP_LANG_EN */
    uint8_t  reserved;
    uint16_t screensaver_sec;  /* 0=off, 30, 60 (default), 180 */
} APP_SETTINGS_T;

OPERATE_RET app_settings_init(void);
void app_settings_get(APP_SETTINGS_T *out);

void app_settings_set_brightness(uint8_t brightness);
void app_settings_set_volume(uint8_t volume);
void app_settings_set_rotation(uint16_t rotation);
void app_settings_set_lang(APP_LANG_E lang);
void app_settings_set_screensaver_sec(uint16_t sec);

APP_LANG_E app_settings_get_lang(void);
uint16_t app_settings_get_screensaver_sec(void);
uint16_t app_settings_get_rotation(void);
uint8_t app_settings_get_brightness(void);
uint8_t app_settings_get_volume(void);

#ifdef __cplusplus
}
#endif

#endif /* __APP_SETTINGS_H__ */
