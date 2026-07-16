/**
 * @file reset_netcfg.h
 * @brief Network configuration reset helpers
 * @copyright Copyright (c) Tuya Inc.
 */
#ifndef __RESET_NETCFG_H__
#define __RESET_NETCFG_H__

#include "tuya_cloud_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Start reset counter monitoring
 * @return 0 on success
 */
int reset_netconfig_start(void);

/**
 * @brief Check and clear reset counter after boot
 * @return 0 on success
 */
int reset_netconfig_check(void);

#ifdef __cplusplus
}
#endif

#endif /* __RESET_NETCFG_H__ */
