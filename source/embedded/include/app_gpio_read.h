/**
 * @file app_gpio_read.h
 * @brief GPIO input demo — poll level on a pin
 * @version 1.0
 * @date 2026-08-13
 * @copyright Copyright (c) Tuya Inc.
 *
 * @note Default pin P20 (pull-up). Change via CLI: gpio_r pin <n> or example_gpio_read <n>
 */
#ifndef __APP_GPIO_READ_H__
#define __APP_GPIO_READ_H__

#ifdef __cplusplus
extern "C" {
#endif

#include "tuya_cloud_types.h"

#ifndef APP_GPIO_READ_DEFAULT_PIN
#define APP_GPIO_READ_DEFAULT_PIN 20U
#endif

/**
 * @brief Set GPIO number used by read demo (re-inits if demo is running)
 * @param[in] pin GPIO number (silk P#)
 * @return OPRT_OK on success
 */
OPERATE_RET app_gpio_read_set_pin(uint32_t pin);

/**
 * @brief Get current read demo GPIO number
 * @return pin number
 */
uint32_t app_gpio_read_get_pin(void);

/**
 * @brief Register gpio_r CLI (safe to call early; no hardware init)
 * @return none
 */
void app_gpio_read_cli_register(void);

/**
 * @brief Self-test init
 * @return OPRT_OK on success
 */
OPERATE_RET app_gpio_read_test_init(void);

/**
 * @brief Self-test tick: read and log level (on change + periodic)
 * @return OPRT_OK on success
 */
OPERATE_RET app_gpio_read_test_once(void);

/**
 * @brief Self-test teardown
 * @return none
 */
void app_gpio_read_test_deinit(void);

#ifdef __cplusplus
}
#endif

#endif /* __APP_GPIO_READ_H__ */
