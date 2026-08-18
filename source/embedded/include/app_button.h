/**
 * @file app_button.h
 * @brief External GPIO button demo — all events logged; single click toggles LED
 * @version 1.1
 * @date 2026-08-13
 * @copyright Copyright (c) Tuya Inc.
 *
 * @note Button Signal→P18 (active-low). Uses board LED (GPIO9) via app_iot_switch.
 */
#ifndef __APP_BUTTON_H__
#define __APP_BUTTON_H__

#ifdef __cplusplus
extern "C" {
#endif

#include "tuya_cloud_types.h"

/**
 * @brief Self-test init: create ext_btn and register all button events
 * @return OPRT_OK on success
 */
OPERATE_RET app_button_test_init(void);

/**
 * @brief Self-test tick (events are callback-driven; no-op)
 * @return OPRT_OK
 */
OPERATE_RET app_button_test_once(void);

/**
 * @brief Self-test teardown: delete button handle
 * @return none
 */
void app_button_test_deinit(void);

#ifdef __cplusplus
}
#endif

#endif /* __APP_BUTTON_H__ */
