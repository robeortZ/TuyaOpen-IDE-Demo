/**
 * @file ki_ui.h
 * @brief ki-board LVGL user interface: splash, home, task detail, dock,
 *        settings, chat and snake, driven by the six keys and the EC11.
 */

#ifndef __KI_UI_H__
#define __KI_UI_H__

#include <stdbool.h>
#include <stdint.h>

#include "ki_board.h"
#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

#define KI_SCREEN_W 320
#define KI_SCREEN_H 240
#define KI_STATUS_H 22

typedef enum {
    KI_VIEW_SPLASH = 0,
    KI_VIEW_HOME,
    KI_VIEW_TASK,
    KI_VIEW_DOCK,
    KI_VIEW_SETTINGS,
    KI_VIEW_CHAT,
    KI_VIEW_SNAKE,
    KI_VIEW_2048,
    KI_VIEW_CALENDAR,
    KI_VIEW_WEATHER,
    KI_VIEW_POOL,
    KI_VIEW_TODO,
    KI_VIEW_COUNT,
} KI_VIEW_E;

/** Message posted to the chat screen from the AI callback (other thread). */
#define KI_CHAT_USER 0
#define KI_CHAT_AI   1
#define KI_CHAT_DONE 2 /**< Tuya agent finished its streamed answer */

typedef struct {
    lv_obj_t *scr;
    const char *title;
    void (*on_event)(const KI_EVENT_T *evt);
    void (*on_enter)(void);
    void (*on_tick)(uint32_t now_ms);
} KI_VIEW_DESC_T;

/* ---- framework (ki_ui.c) ---- */
void     ki_ui_init(void);
void     ki_ui_show(KI_VIEW_E view);
KI_VIEW_E ki_ui_current(void);
void     ki_ui_register(KI_VIEW_E view, const KI_VIEW_DESC_T *desc);
void     ki_ui_set_title(const char *title);

/* Shared pieces for the screen modules. */
lv_obj_t *ki_ui_screen_create(void);
lv_obj_t *ki_ui_status_bar(lv_obj_t *parent, KI_VIEW_E view);
void      ki_ui_status_refresh(void);
/** Re-tint status bars / active screen after a light↔dark switch. */
void      ki_ui_apply_theme(void);
lv_obj_t *ki_ui_hint(lv_obj_t *parent, const char *text, int y);
lv_obj_t *ki_ui_card(lv_obj_t *parent, int x, int y, int w, int h, uint32_t bg, uint32_t border);

/* Posting chat text from the AI event callback; the LVGL thread picks it up. */
void ki_ui_chat_post(uint8_t who, const char *text, uint16_t len, bool new_bubble);

/* Implemented by ki_chat.c, called from the input pump in the LVGL thread. */
void ki_chat_receive(uint8_t who, const char *text, uint16_t len, bool new_bubble);

/* ---- 千问办公 voice capture ---------------------------------------------
 * While the task screen has a voice capture open, the ASR result of that hold
 * belongs to 千问办公 (BFF question) and NOT to the chat screen or the Tuya
 * agent. The AI event callback runs on another thread, so it only reads the
 * flag and posts the text; the LVGL thread drains the queue. */
void ki_ui_office_listen(bool on);
bool ki_ui_office_active(void);
void ki_ui_office_post(const char *text, uint16_t len);

/** Ensure AI chat mode is HOLD before sending K5 push-to-talk key events. */
void ki_ui_ensure_hold_mode(void);

/* Implemented by ki_taskview.c, called from the input pump. */
void ki_taskview_voice_text(const char *text);
void ki_taskview_voice_answer(const char *text, bool ok);

/* Screen modules. */
void ki_home_init(void);
void ki_home_refresh_tasks(void);
/** Feedback shown on the dog bubble when ASR text is sent from the home screen. */
void ki_home_office_sent(const char *text);
void ki_home_office_answer(const char *text, bool ok);
void ki_taskview_init(void);
void ki_taskview_open(int index);
/** The task screen has a voice capture open (K5 held, or waiting for ASR). */
bool ki_taskview_voice_busy(void);
void ki_dock_init(void);
void ki_chat_init(void);
void ki_snake_init(void);
void ki_game2048_init(void);
void ki_calendar_init(void);
void ki_weather_init(void);
void ki_pool_init(void);
void ki_todo_view_init(void);
/** True while a pool sound is inside ai_audio_play_data(). The office mute path must not stop the player from that callback: the stop waits on the player thread, which is the thread running the callback. */
int ki_pool_sfx_guarded(void);

/** Cloud MQTT online (set from tuya_main via app_chat_bot_set_online). */
bool ki_ui_cloud_online(void);
void ki_ui_set_cloud_online(bool online);

/** Status-bar marquee while a song is playing (safe from AI callback thread). */
void ki_ui_set_now_playing(const char *title);
void ki_ui_clear_now_playing(void);

/** Copy current Wi-Fi SSID (empty if unknown / disconnected). */
void ki_ui_wifi_ssid(char *out, size_t n);

#ifdef __cplusplus
}
#endif

#endif /* __KI_UI_H__ */
