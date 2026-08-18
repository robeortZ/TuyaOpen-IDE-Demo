/**
 * @file app_ldr.h
 * @brief Photoresistor (LDR) analog module driver + self-test
 * @version 1.0
 * @date 2026-08-13
 * @copyright Copyright (c) Tuya Inc.
 *
 * @note Pins: AO=GPIO23 (ADC0_CH3). Module VCC = 3.3V.
 */
#ifndef __APP_LDR_H__
#define __APP_LDR_H__

#ifdef __cplusplus
extern "C" {
#endif

#include "tuya_cloud_types.h"

/**
 * @brief Initialize LDR ADC channel
 * @return OPRT_OK on success
 */
OPERATE_RET app_ldr_init(void);

/**
 * @brief Deinitialize LDR and release ADC
 * @return OPRT_OK on success
 */
OPERATE_RET app_ldr_deinit(void);

/**
 * @brief Self-test init
 * @return OPRT_OK on success
 */
OPERATE_RET app_ldr_test_init(void);

/**
 * @brief Self-test tick: print ADC and bright/dark trend
 * @return OPRT_OK on success
 */
OPERATE_RET app_ldr_test_once(void);

/**
 * @brief Self-test teardown: release resources
 * @return none
 */
void app_ldr_test_deinit(void);

#ifdef __cplusplus
}
#endif

#endif /* __APP_LDR_H__ */
