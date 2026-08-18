/**
 * @file app_encoder.h
 * @brief Rotary encoder (CLK/DT/SW) driver + self-test
 * @version 1.0
 * @date 2026-08-13
 * @copyright Copyright (c) Tuya Inc.
 *
 * @note Pins: CLK=GPIO3(P3), DT=GPIO4(P4), SW=GPIO5(P5)
 */
#ifndef __APP_ENCODER_H__
#define __APP_ENCODER_H__

#ifdef __cplusplus
extern "C" {
#endif

#include "tuya_cloud_types.h"

/**
 * @brief Initialize encoder GPIOs (CLK IRQ + DT/SW input)
 * @return OPRT_OK on success
 */
OPERATE_RET app_encoder_init(void);

/**
 * @brief Deinitialize encoder and release GPIOs
 * @return OPRT_OK on success
 */
OPERATE_RET app_encoder_deinit(void);

/**
 * @brief Self-test init
 * @return OPRT_OK on success
 */
OPERATE_RET app_encoder_test_init(void);

/**
 * @brief Self-test tick: print on rotate / button press
 * @return OPRT_OK on success
 */
OPERATE_RET app_encoder_test_once(void);

/**
 * @brief Self-test teardown: release resources
 * @return none
 */
void app_encoder_test_deinit(void);

#ifdef __cplusplus
}
#endif

#endif /* __APP_ENCODER_H__ */
