/**
 * @file app_iot_init.h
 * @brief Tuya cloud + provisioning init (runs in parallel with peripheral demos)
 * @version 1.0
 * @date 2026-08-13
 * @copyright Copyright (c) Tuya Inc.
 *
 * @note Call once after tal_kv / CLI / board_register_hardware.
 *       Starts a dedicated yield thread; peripheral CLI demos stay independent.
 */
#ifndef __APP_IOT_INIT_H__
#define __APP_IOT_INIT_H__

#ifdef __cplusplus
extern "C" {
#endif

#include "tuya_cloud_types.h"

/* Standard 1-gang switch bool DP id (platform product) */
#ifndef APP_IOT_DPID_SWITCH
#define APP_IOT_DPID_SWITCH 1
#endif

/**
 * @brief Initialize cloud, netcfg, switch LED, and start IoT yield thread
 * @return OPRT_OK on success
 */
OPERATE_RET app_iot_init(void);

/**
 * @brief Set local switch / lamp state and optionally report to cloud
 * @param[in] on 1=on, 0=off
 * @param[in] report_cloud whether to report DP to cloud
 * @return OPRT_OK on success
 */
OPERATE_RET app_iot_switch_set(uint8_t on, uint8_t report_cloud);

/**
 * @brief Get current switch state
 * @return 1=on, 0=off
 */
uint8_t app_iot_switch_get(void);

#ifdef __cplusplus
}
#endif

#endif /* __APP_IOT_INIT_H__ */
