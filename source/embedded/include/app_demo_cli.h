/**
 * @file app_demo_cli.h
 * @brief Serial CLI to select / run peripheral demos
 * @version 1.2
 * @date 2026-08-13
 * @copyright Copyright (c) Tuya Inc.
 *
 * @note Commands (tuya> prompt, 115200):
 *       ls | example_ds18b20 | example_ldr | example_joystick | …
 *       Boot default: example_ds18b20 (APP_DEMO_DEFAULT_NAME)
 */
#ifndef __APP_DEMO_CLI_H__
#define __APP_DEMO_CLI_H__

#ifdef __cplusplus
extern "C" {
#endif

#include "tuya_cloud_types.h"

/**
 * @brief Register demo CLI commands and start default demo
 * @return OPRT_OK on success
 * @note Call after tal_cli_init()
 */
OPERATE_RET app_demo_cli_init(void);

/**
 * @brief Run one tick of the currently selected demo (from main loop)
 * @return none
 */
void app_demo_cli_poll(void);

#ifdef __cplusplus
}
#endif

#endif /* __APP_DEMO_CLI_H__ */
