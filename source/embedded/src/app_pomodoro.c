/**
 * @file app_pomodoro.c
 * @brief Pomodoro timer logic + 16kHz 16-bit mono WAV "di-di-di" tone synthesis.
 */

#include "app_pomodoro.h"

#include <math.h>
#include <string.h>

#include "tal_api.h"
#include "ai_audio_player.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static APP_POMO_STATE_T sg_pomo = {
    .mode       = APP_POMO_MODE_FOCUS,
    .minutes    = 25,
    .total_sec  = 25 * 60,
    .remain_sec = 25 * 60,
    .running    = false,
    .done_count = 0,
};

static TIMER_ID         sg_pomo_tm = NULL;
static APP_POMO_TICK_CB sg_tick_cb = NULL;

static void __write_le16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v & 0xFF);
    p[1] = (uint8_t)((v >> 8) & 0xFF);
}

static void __write_le32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xFF);
    p[1] = (uint8_t)((v >> 8) & 0xFF);
    p[2] = (uint8_t)((v >> 16) & 0xFF);
    p[3] = (uint8_t)((v >> 24) & 0xFF);
}

static void __beep_work_cb(void *data)
{
    (void)data;

    /* 0.75s @ 16kHz 16-bit mono = 12000 samples = 24000 bytes + 44-byte WAV header */
    const uint32_t sample_rate = 16000;
    const uint32_t total_samples = 12000;
    const uint32_t data_bytes = total_samples * 2;
    const uint32_t wav_size = 44 + data_bytes;

#if defined(ENABLE_EXT_RAM) && (ENABLE_EXT_RAM == 1)
    uint8_t *wav = (uint8_t *)tal_psram_malloc(wav_size);
#else
    uint8_t *wav = (uint8_t *)tal_malloc(wav_size);
#endif
    if (wav == NULL) {
        return;
    }

    /* RIFF WAV header */
    memcpy(wav + 0, "RIFF", 4);
    __write_le32(wav + 4, 36 + data_bytes);
    memcpy(wav + 8, "WAVEfmt ", 8);
    __write_le32(wav + 16, 16);
    __write_le16(wav + 20, 1); /* PCM */
    __write_le16(wav + 22, 1); /* Mono */
    __write_le32(wav + 24, sample_rate);
    __write_le32(wav + 28, sample_rate * 2);
    __write_le16(wav + 32, 2);
    __write_le16(wav + 34, 16);
    memcpy(wav + 36, "data", 4);
    __write_le32(wav + 40, data_bytes);

    int16_t *pcm = (int16_t *)(wav + 44);
    for (uint32_t i = 0; i < total_samples; i++) {
        float t = (float)i / (float)sample_rate;
        float freq = 0.0f;
        /* Three crisp beeps: 0.00-0.14s (880Hz), 0.22-0.36s (880Hz), 0.44-0.70s (1175Hz) */
        if (t < 0.14f) {
            freq = 880.0f;
        } else if (t >= 0.22f && t < 0.36f) {
            freq = 880.0f;
        } else if (t >= 0.44f && t < 0.70f) {
            freq = 1175.0f;
        }

        if (freq > 0.0f) {
            float s = sinf(2.0f * (float)M_PI * freq * t);
            pcm[i] = (int16_t)(s * 14000.0f);
        } else {
            pcm[i] = 0;
        }
    }

    ai_audio_play_data(AI_AUDIO_CODEC_WAV, wav, wav_size);

    /* Brief wait so player copies/consumes buffer safely, then free */
    tal_system_sleep(900);
#if defined(ENABLE_EXT_RAM) && (ENABLE_EXT_RAM == 1)
    tal_psram_free(wav);
#else
    tal_free(wav);
#endif
}

void app_pomodoro_play_beep(void)
{
    tal_workq_schedule(WORKQ_SYSTEM, __beep_work_cb, NULL);
}

static void __pomo_timer_cb(TIMER_ID timer_id, void *arg)
{
    (void)timer_id;
    (void)arg;

    if (!sg_pomo.running) {
        return;
    }

    bool finished = false;
    if (sg_pomo.remain_sec > 0) {
        sg_pomo.remain_sec--;
    }
    if (sg_pomo.remain_sec == 0) {
        sg_pomo.running = false;
        if (sg_pomo.mode == APP_POMO_MODE_FOCUS) {
            sg_pomo.done_count++;
        }
        finished = true;
        app_pomodoro_play_beep();
    }

    if (sg_tick_cb != NULL) {
        sg_tick_cb(&sg_pomo, finished);
    }
}

OPERATE_RET app_pomodoro_init(void)
{
    OPERATE_RET rt = OPRT_OK;
    if (sg_pomo_tm == NULL) {
        TUYA_CALL_ERR_RETURN(tal_sw_timer_create(__pomo_timer_cb, NULL, &sg_pomo_tm));
        TUYA_CALL_ERR_RETURN(tal_sw_timer_start(sg_pomo_tm, 1000, TAL_TIMER_CYCLE));
    }
    return OPRT_OK;
}

void app_pomodoro_register_cb(APP_POMO_TICK_CB cb)
{
    sg_tick_cb = cb;
}

void app_pomodoro_set_mode(APP_POMO_MODE_E mode)
{
    sg_pomo.running    = false;
    sg_pomo.mode       = mode;
    sg_pomo.minutes    = (mode == APP_POMO_MODE_BREAK) ? 5 : 25;
    sg_pomo.total_sec  = (uint32_t)sg_pomo.minutes * 60u;
    sg_pomo.remain_sec = sg_pomo.total_sec;
    if (sg_tick_cb != NULL) {
        sg_tick_cb(&sg_pomo, false);
    }
}

void app_pomodoro_set_minutes(uint8_t minutes)
{
    if (minutes < 1) {
        minutes = 1;
    }
    if (minutes > 60) {
        minutes = 60;
    }
    sg_pomo.running    = false;
    sg_pomo.minutes    = minutes;
    sg_pomo.total_sec  = (uint32_t)minutes * 60u;
    sg_pomo.remain_sec = sg_pomo.total_sec;
    if (sg_tick_cb != NULL) {
        sg_tick_cb(&sg_pomo, false);
    }
}

uint8_t app_pomodoro_get_minutes(void)
{
    return sg_pomo.minutes;
}

void app_pomodoro_start(void)
{
    if (sg_pomo.remain_sec == 0) {
        sg_pomo.remain_sec = sg_pomo.total_sec;
    }
    sg_pomo.running = true;
    if (sg_tick_cb != NULL) {
        sg_tick_cb(&sg_pomo, false);
    }
}

void app_pomodoro_pause(void)
{
    sg_pomo.running = false;
    if (sg_tick_cb != NULL) {
        sg_tick_cb(&sg_pomo, false);
    }
}

void app_pomodoro_toggle(void)
{
    if (sg_pomo.running) {
        app_pomodoro_pause();
    } else {
        app_pomodoro_start();
    }
}

void app_pomodoro_reset(void)
{
    sg_pomo.running    = false;
    sg_pomo.remain_sec = sg_pomo.total_sec;
    if (sg_tick_cb != NULL) {
        sg_tick_cb(&sg_pomo, false);
    }
}

void app_pomodoro_get_state(APP_POMO_STATE_T *out)
{
    if (out != NULL) {
        *out = sg_pomo;
    }
}
