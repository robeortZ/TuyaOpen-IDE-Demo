/**
 * @file app_desktop_ui.h
 * @brief LVGL 9 desktop UI overlay (Home, App Launcher Grid, Chat FAB, To-Do,
 *        Pomodoro, Weather, Settings, About, Fullscreen Screensaver Clock).
 *        Mounted cleanly on lv_scr_act() / lv_layer_top() without modifying TuyaOpenSDK.
 */

#ifndef __APP_DESKTOP_UI_H__
#define __APP_DESKTOP_UI_H__

#include "tuya_cloud_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Initialize desktop UI overlays. Must be called after ai_chat_init().
 */
OPERATE_RET app_desktop_ui_init(void);

/**
 * @brief Thread-safe request to open the Pomodoro page (and optionally start it).
 *        Called from on-device MCP tool callbacks.
 */
void app_desktop_ui_open_pomodoro(bool auto_start);

/**
 * @brief Thread-safe request to switch to the AI Chat page (e.g., when a To-Do is due).
 */
void app_desktop_ui_open_chat(void);

/**
 * @brief Thread-safe update of the live AI emotion & state shown on the
 *        landscape-only right-hand companion panel in AI Chat page.
 *        Pass NULL for any parameter you want to leave unchanged.
 */
void app_desktop_ui_set_emotion(const char *emo_name, const char *state_zh, const char *state_en);

#ifdef __cplusplus
}
#endif

#endif /* __APP_DESKTOP_UI_H__ */
