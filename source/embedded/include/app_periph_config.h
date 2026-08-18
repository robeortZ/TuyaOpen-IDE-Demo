/**
 * @file app_periph_config.h
 * @brief Shared config for peripheral self-test demos
 * @version 1.3
 * @date 2026-08-13
 * @copyright Copyright (c) Tuya Inc.
 *
 * @note All demos are always linked. Select at runtime via CLI (`ls` / `example_*`).
 *       Default boot demo: example_button
 */
#ifndef __APP_PERIPH_CONFIG_H__
#define __APP_PERIPH_CONFIG_H__

/* ---------------------------------------------------------------------------
 * Shared test loop
 * --------------------------------------------------------------------------- */
/* Fast poll for encoder / joystick / ldr / responsive demos */
#ifndef APP_TEST_LOOP_INTERVAL_MS
#define APP_TEST_LOOP_INTERVAL_MS 50U
#endif

/* Slow demos (DHT11 / DS18B20 / buzzer chirp) throttle inside their test_once */
#ifndef APP_TEST_SLOW_INTERVAL_MS
#define APP_TEST_SLOW_INTERVAL_MS 2500U
#endif

/* Boot-time default demo CLI name (empty string = idle until CLI) */
#ifndef APP_DEMO_DEFAULT_NAME
// #define APP_DEMO_DEFAULT_NAME "example_button"
#endif

#endif /* __APP_PERIPH_CONFIG_H__ */
