/**
 * @file app_gpio_write.h
 * @brief GPIO output demo — toggle / force level on a pin
 * @version 1.0
 * @date 2026-08-13
 * @copyright Copyright (c) Tuya Inc.
 *
 * @note Default pin P19. Change via CLI: gpio_w pin <n> or example_gpio_write <n>
 */
#ifndef __APP_GPIO_WRITE_H__
#define __APP_GPIO_WRITE_H__

#ifdef __cplusplus
extern "C" {
#endif

#include "tuya_cloud_types.h"

#ifndef APP_GPIO_WRITE_DEFAULT_PIN
#define APP_GPIO_WRITE_DEFAULT_PIN 19U
#endif

/**
 * @brief Set GPIO number used by write demo (re-inits if demo is running)
 * @param[in] pin GPIO number (silk P#)
 * @return OPRT_OK on success
 */
OPERATE_RET app_gpio_write_set_pin(uint32_t pin);

/**
 * @brief Get current write demo GPIO number
 * @return pin number
 */
uint32_t app_gpio_write_get_pin(void);

/**
 * @brief Register gpio_w CLI (safe to call early; no hardware init)
 * @return none
 */
void app_gpio_write_cli_register(void);

/**
 * @brief Self-test init
 * @return OPRT_OK on success
 */
OPERATE_RET app_gpio_write_test_init(void);

/**
 * @brief Self-test tick: toggle output level
 * @return OPRT_OK on success
 */
OPERATE_RET app_gpio_write_test_once(void);

/**
 * @brief Self-test teardown
 * @return none
 */
void app_gpio_write_test_deinit(void);

#ifdef __cplusplus
}
#endif

#endif /* __APP_GPIO_WRITE_H__ */
