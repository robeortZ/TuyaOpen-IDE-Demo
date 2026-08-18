/**
 * @file app_ds18b20.h
 * @brief DS18B20 1-Wire temperature sensor driver + self-test
 * @version 1.0
 * @date 2026-08-13
 * @copyright Copyright (c) Tuya Inc.
 *
 * @note Pins: DQ=GPIO7(P7). Module VCC=3.3V, GND, DQ (external 4.7k pull-up recommended).
 */
#ifndef __APP_DS18B20_H__
#define __APP_DS18B20_H__

#ifdef __cplusplus
extern "C" {
#endif

#include "tuya_cloud_types.h"

/**
 * @brief Initialize DS18B20 bus (GPIO7 + timer0)
 * @return OPRT_OK on success
 */
OPERATE_RET app_ds18b20_init(void);

/**
 * @brief Deinitialize DS18B20 and release GPIO + timer
 * @return OPRT_OK on success
 */
OPERATE_RET app_ds18b20_deinit(void);

/**
 * @brief Read temperature in 0.01 C (e.g. 2550 = 25.50 C)
 * @param[out] temp_c_x100 temperature * 100
 * @return OPRT_OK on success
 */
OPERATE_RET app_ds18b20_read_x100(int32_t *temp_c_x100);

/**
 * @brief Self-test init
 * @return OPRT_OK on success
 */
OPERATE_RET app_ds18b20_test_init(void);

/**
 * @brief Self-test tick: convert + print temperature
 * @return OPRT_OK on success
 */
OPERATE_RET app_ds18b20_test_once(void);

/**
 * @brief Self-test teardown
 * @return none
 */
void app_ds18b20_test_deinit(void);

#ifdef __cplusplus
}
#endif

#endif /* __APP_DS18B20_H__ */
