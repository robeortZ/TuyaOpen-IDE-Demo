/**
 * @file app_pomodoro.h
 * @brief Pomodoro focus/break timer with adjustable duration (1-60 min)
 *        and synthesized WAV "di-di-di" completion beep.
 */

#ifndef __APP_POMODORO_H__
#define __APP_POMODORO_H__

#include <stdint.h>
#include "tuya_cloud_types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    APP_POMO_MODE_FOCUS = 0,
    APP_POMO_MODE_BREAK = 1,
} APP_POMO_MODE_E;

typedef struct {
    APP_POMO_MODE_E mode;
    uint8_t         minutes;
    uint32_t        total_sec;
    uint32_t        remain_sec;
    bool            running;
    uint16_t        done_count;
} APP_POMO_STATE_T;

typedef void (*APP_POMO_TICK_CB)(const APP_POMO_STATE_T *st, bool finished);

OPERATE_RET app_pomodoro_init(void);
void app_pomodoro_register_cb(APP_POMO_TICK_CB cb);

void app_pomodoro_set_mode(APP_POMO_MODE_E mode);
void app_pomodoro_set_minutes(uint8_t minutes);
uint8_t app_pomodoro_get_minutes(void);
void app_pomodoro_start(void);
void app_pomodoro_pause(void);
void app_pomodoro_toggle(void);
void app_pomodoro_reset(void);
void app_pomodoro_get_state(APP_POMO_STATE_T *out);

/**
 * @brief Synthesize and play a crisp "di-di-di" completion tone via ai_audio_play_data.
 */
void app_pomodoro_play_beep(void);

#ifdef __cplusplus
}
#endif

#endif /* __APP_POMODORO_H__ */
