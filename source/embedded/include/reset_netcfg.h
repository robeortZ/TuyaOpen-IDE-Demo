/**
 * @file reset_netcfg.h
 * @brief Power-cycle 3 times within window to factory-reset netcfg/bind
 * @version 1.0
 * @date 2026-08-13
 * @copyright Copyright (c) Tuya Inc.
 *
 * @note Same logic as apps/tuya_cloud/switch_demo reset_netcfg.
 *       Call reset_netconfig_start() after tal_kv_init;
 *       call reset_netconfig_check() after tuya_iot_start.
 */
#ifndef __RESET_NETCFG_H__
#define __RESET_NETCFG_H__

#ifdef __cplusplus
extern "C" {
#endif

#include "tuya_cloud_types.h"

/**
 * @brief Increment boot reset counter; arm 5s timer to clear it
 * @return OPRT_OK on success
 */
int reset_netconfig_start(void);

/**
 * @brief If counter >= 3, call tuya_iot_reset to unbind / re-enter netcfg
 * @return OPRT_OK on success
 */
int reset_netconfig_check(void);

#ifdef __cplusplus
}
#endif

#endif /* __RESET_NETCFG_H__ */
