/**
 * @file app_buzzer.h
 * @brief Passive buzzer (tkl_pwm PWM6 / GPIO8 / P8) driver + self-test
 * @version 1.6
 * @date 2026-08-13
 * @copyright Copyright (c) Tuya Inc.
 */
#ifndef __APP_BUZZER_H__
#define __APP_BUZZER_H__

#ifdef __cplusplus
extern "C" {
#endif

#include "tuya_cloud_types.h"

/* ---------------------------------------------------------------------------
 * Function declarations
 * --------------------------------------------------------------------------- */
/**
 * @brief Initialize buzzer PWM once (silent until beep)
 * @return OPRT_OK on success
 */
OPERATE_RET app_buzzer_init(void);

/**
 * @brief Deinitialize buzzer PWM and release the channel
 * @return OPRT_OK on success
 */
OPERATE_RET app_buzzer_deinit(void);

/**
 * @brief Play a PWM tone for a duration then stop
 * @param[in] freq_hz tone frequency in Hz; 0 = rest
 * @param[in] duration_ms duration in milliseconds
 * @return OPRT_OK on success
 */
OPERATE_RET app_buzzer_beep(uint32_t freq_hz, uint32_t duration_ms);

/**
 * @brief Play test tone + short melody via PWM
 * @return OPRT_OK on success
 */
OPERATE_RET app_buzzer_play_melody(void);

/**
 * @brief Stop PWM output immediately (channel still held)
 * @return OPRT_OK on success
 */
OPERATE_RET app_buzzer_stop(void);

/**
 * @brief Self-test init + play melody once
 * @return OPRT_OK on success
 */
OPERATE_RET app_buzzer_test_init(void);

/**
 * @brief Self-test tick in main loop (short beep)
 * @return OPRT_OK on success
 */
OPERATE_RET app_buzzer_test_once(void);

/**
 * @brief Self-test teardown: stop + release PWM
 * @return none
 */
void app_buzzer_test_deinit(void);

#ifdef __cplusplus
}
#endif

#endif /* __APP_BUZZER_H__ */
