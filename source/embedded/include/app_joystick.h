/**
 * @file app_joystick.h
 * @brief Analog XY joystick (VRx/VRy/SW) driver + self-test
 * @version 1.0
 * @date 2026-08-13
 * @copyright Copyright (c) Tuya Inc.
 *
 * @note Pins: VRx=GPIO24(ADC CH2), VRy=GPIO25(ADC CH1), SW=GPIO6
 *       Power the module from 3.3V (not 5V).
 */
#ifndef __APP_JOYSTICK_H__
#define __APP_JOYSTICK_H__

#ifdef __cplusplus
extern "C" {
#endif

#include "tuya_cloud_types.h"

/**
 * @brief Initialize joystick ADC + SW GPIO
 * @return OPRT_OK on success
 */
OPERATE_RET app_joystick_init(void);

/**
 * @brief Deinitialize joystick and release ADC + GPIO
 * @return OPRT_OK on success
 */
OPERATE_RET app_joystick_deinit(void);

/**
 * @brief Self-test init
 * @return OPRT_OK on success
 */
OPERATE_RET app_joystick_test_init(void);

/**
 * @brief Self-test tick: print X/Y and SW events
 * @return OPRT_OK on success
 */
OPERATE_RET app_joystick_test_once(void);

/**
 * @brief Self-test teardown: release resources
 * @return none
 */
void app_joystick_test_deinit(void);

#ifdef __cplusplus
}
#endif

#endif /* __APP_JOYSTICK_H__ */
