/**
 * @file app_buzzer.c
 * @brief Passive buzzer via tkl_pwm — follows TuyaOpen PIXEL board_buzzer pattern
 * @version 1.6
 * @date 2026-08-13
 * @copyright Copyright (c) Tuya Inc.
 *
 * @note T5AI fixed map: PWM6 ↔ GPIO8 (silk P8). Wire signal to P8.
 *       3-pin module: VCC→3.3V, I/O→P8, GND→GND.
 */
#include "app_buzzer.h"
#include "app_periph_config.h"

#include "tal_api.h"
#include "tkl_pwm.h"
#include "tkl_pinmux.h"

/* ---------------------------------------------------------------------------
 * Macros
 * --------------------------------------------------------------------------- */
#define BUZZER_PWM_PIN     TUYA_IO_PIN_8
#define BUZZER_DUTY_SILENT 0U
#define BUZZER_DUTY_ON     5000U /* tkl_pwm duty scale is 0–10000 (= 0%–100%) */
#define BUZZER_DEFAULT_HZ  2700U

#define NOTE_C7   2093U
#define NOTE_D7   2349U
#define NOTE_E7   2637U
#define NOTE_F7   2794U
#define NOTE_G7   3136U
#define NOTE_A7   3520U
#define NOTE_REST 0U

/* ---------------------------------------------------------------------------
 * Type definitions
 * --------------------------------------------------------------------------- */
typedef struct {
    uint16_t freq_hz;
    uint16_t duration_ms;
} BUZZER_NOTE_T;

/* ---------------------------------------------------------------------------
 * File scope variables
 * --------------------------------------------------------------------------- */
static TUYA_PWM_NUM_E s_buzzer_pwm = TUYA_PWM_NUM_0;
static uint8_t s_buzzer_ready = 0;

/* ---------------------------------------------------------------------------
 * Function implementations
 * --------------------------------------------------------------------------- */
/**
 * @brief Initialize PWM once (silent). Do not deinit between notes.
 * @return OPRT_OK on success
 */
OPERATE_RET app_buzzer_init(void)
{
    OPERATE_RET rt = OPRT_OK;
    int32_t pwm_id = 0;
    TUYA_PWM_BASE_CFG_T cfg = {
        .duty = BUZZER_DUTY_SILENT,
        .frequency = BUZZER_DEFAULT_HZ,
        .polarity = TUYA_PWM_NEGATIVE,
    };

    if (s_buzzer_ready) {
        return OPRT_OK;
    }

    pwm_id = tkl_io_pin_to_func(BUZZER_PWM_PIN, TUYA_IO_TYPE_PWM);
    if (pwm_id < 0) {
        PR_ERR("buzzer: GPIO%d has no PWM", (int)BUZZER_PWM_PIN);
        return OPRT_NOT_SUPPORTED;
    }
    s_buzzer_pwm = (TUYA_PWM_NUM_E)(pwm_id & 0xFF);

    (void)tkl_io_pinmux_config(BUZZER_PWM_PIN, (TUYA_PIN_FUNC_E)pwm_id);

    rt = tkl_pwm_init(s_buzzer_pwm, &cfg);
    if (rt != OPRT_OK) {
        PR_ERR("buzzer: tkl_pwm_init(%d) failed %d", (int)s_buzzer_pwm, rt);
        return rt;
    }

    s_buzzer_ready = 1;
    PR_NOTICE("buzzer: tkl_pwm ready — PWM%d on GPIO%d (silk P%d)",
              (int)s_buzzer_pwm, (int)BUZZER_PWM_PIN, (int)BUZZER_PWM_PIN);
    return OPRT_OK;
}

/**
 * @brief Deinitialize buzzer PWM and release the channel
 * @return OPRT_OK on success
 */
OPERATE_RET app_buzzer_deinit(void)
{
    if (!s_buzzer_ready) {
        return OPRT_OK;
    }

    (void)tkl_pwm_duty_set(s_buzzer_pwm, BUZZER_DUTY_SILENT);
    (void)tkl_pwm_stop(s_buzzer_pwm);
    (void)tkl_pwm_deinit(s_buzzer_pwm);
    s_buzzer_ready = 0;
    PR_NOTICE("buzzer: deinit, PWM%d / P%d released", (int)s_buzzer_pwm, (int)BUZZER_PWM_PIN);
    return OPRT_OK;
}

/**
 * @brief Start PWM tone (frequency_set + duty_set + start)
 * @param[in] freq_hz frequency in Hz
 * @return OPRT_OK on success
 */
static OPERATE_RET __buzzer_start(uint32_t freq_hz)
{
    OPERATE_RET rt = OPRT_OK;

    if (!s_buzzer_ready) {
        return OPRT_INVALID_PARM;
    }

    rt = tkl_pwm_frequency_set(s_buzzer_pwm, freq_hz);
    if (rt != OPRT_OK) {
        PR_ERR("buzzer: frequency_set %u failed %d", (unsigned)freq_hz, rt);
        return rt;
    }

    rt = tkl_pwm_duty_set(s_buzzer_pwm, BUZZER_DUTY_ON);
    if (rt != OPRT_OK) {
        PR_ERR("buzzer: duty_set failed %d", rt);
        return rt;
    }

    rt = tkl_pwm_start(s_buzzer_pwm);
    if (rt != OPRT_OK) {
        PR_ERR("buzzer: tkl_pwm_start failed %d", rt);
        return rt;
    }
    return OPRT_OK;
}

/**
 * @brief Stop PWM output (duty 0 + stop)
 * @return OPRT_OK on success
 */
OPERATE_RET app_buzzer_stop(void)
{
    if (!s_buzzer_ready) {
        return OPRT_OK;
    }
    (void)tkl_pwm_duty_set(s_buzzer_pwm, BUZZER_DUTY_SILENT);
    return tkl_pwm_stop(s_buzzer_pwm);
}

/**
 * @brief Play a PWM tone for a duration then stop
 * @param[in] freq_hz tone frequency in Hz; 0 = rest
 * @param[in] duration_ms duration in milliseconds
 * @return OPRT_OK on success
 */
OPERATE_RET app_buzzer_beep(uint32_t freq_hz, uint32_t duration_ms)
{
    OPERATE_RET rt = OPRT_OK;

    if (duration_ms == 0 || !s_buzzer_ready) {
        return OPRT_INVALID_PARM;
    }

    if (freq_hz == 0) {
        (void)app_buzzer_stop();
        tal_system_sleep(duration_ms);
        return OPRT_OK;
    }

    if (freq_hz < 200U) {
        freq_hz = 200U;
    }
    if (freq_hz > 10000U) {
        freq_hz = 10000U;
    }

    (void)app_buzzer_stop();
    tal_system_sleep(10);

    rt = __buzzer_start(freq_hz);
    if (rt != OPRT_OK) {
        return rt;
    }

    tal_system_sleep(duration_ms);
    (void)app_buzzer_stop();
    return OPRT_OK;
}

/**
 * @brief Play test tone + Twinkle Twinkle via PWM
 * @return OPRT_OK on success
 */
OPERATE_RET app_buzzer_play_melody(void)
{
    static const BUZZER_NOTE_T melody[] = {
        {NOTE_C7, 280}, {NOTE_C7, 280}, {NOTE_G7, 280}, {NOTE_G7, 280},
        {NOTE_A7, 280}, {NOTE_A7, 280}, {NOTE_G7, 560},
        {NOTE_F7, 280}, {NOTE_F7, 280}, {NOTE_E7, 280}, {NOTE_E7, 280},
        {NOTE_D7, 280}, {NOTE_D7, 280}, {NOTE_C7, 560},
        {NOTE_REST, 150},
    };
    uint32_t i = 0;

    PR_NOTICE("buzzer: PWM%d test tone %u Hz for 2s on P%d",
              (int)s_buzzer_pwm, (unsigned)BUZZER_DEFAULT_HZ, (int)BUZZER_PWM_PIN);
    (void)app_buzzer_beep(BUZZER_DEFAULT_HZ, 2000);
    tal_system_sleep(200);

    PR_NOTICE("buzzer: play melody via tkl_pwm (PWM%d)", (int)s_buzzer_pwm);
    for (i = 0; i < (sizeof(melody) / sizeof(melody[0])); i++) {
        (void)app_buzzer_beep(melody[i].freq_hz, melody[i].duration_ms);
    }
    return OPRT_OK;
}

/**
 * @brief Self-test init + play melody once
 * @return OPRT_OK on success
 */
OPERATE_RET app_buzzer_test_init(void)
{
    OPERATE_RET rt = app_buzzer_init();
    if (rt != OPRT_OK) {
        PR_ERR("buzzer test: init failed %d", rt);
        return rt;
    }
    PR_NOTICE("buzzer test: init ok, playing startup melody");
    return app_buzzer_play_melody();
}

/**
 * @brief Self-test tick in main loop (short beep)
 * @return OPRT_OK on success
 */
OPERATE_RET app_buzzer_test_once(void)
{
    static uint32_t s_last_ms = 0;
    uint32_t now = tal_system_get_millisecond();

    if ((s_last_ms != 0U) && ((uint32_t)(now - s_last_ms) < APP_TEST_SLOW_INTERVAL_MS)) {
        return OPRT_OK;
    }
    s_last_ms = now;
    return app_buzzer_beep(BUZZER_DEFAULT_HZ, 80);
}

/**
 * @brief Self-test teardown: stop + release PWM
 * @return none
 */
void app_buzzer_test_deinit(void)
{
    (void)app_buzzer_deinit();
}
