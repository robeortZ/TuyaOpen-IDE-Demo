/**
 * @file tuya_config.h
 * @brief Product ID / UUID / AuthKey for Tuya cloud
 * @version 1.0
 * @date 2026-08-13
 * @copyright Copyright (c) Tuya Inc.
 *
 * @note Prefer writing UUID/AuthKey via serial CLI: auth <uuid> <authkey>
 *       Or create include/tuya_config_secrets.h (not committed) to override.
 */
#ifndef __TUYA_CONFIG_H__
#define __TUYA_CONFIG_H__

#if defined(__has_include)
#if __has_include("tuya_config_secrets.h")
#include "tuya_config_secrets.h"
#endif
#endif

/*
 * Product ID default (compile-time). Prefer runtime CLI (KV):
 *   pid <product_id> | pid | pid clear
 */
#ifndef TUYA_PRODUCT_ID
#define TUYA_PRODUCT_ID "qhivvyqawogv04e4"
#endif

/* UUID/AuthKey: board OTP/KV preferred; else CLI auth <uuid> <authkey> */
#ifndef TUYA_OPENSDK_UUID
#define TUYA_OPENSDK_UUID "uuidxxxxxxxxxxxxxxxx"
#endif
#ifndef TUYA_OPENSDK_AUTHKEY
#define TUYA_OPENSDK_AUTHKEY "keyxxxxxxxxxxxxxxxxxxxxxxxxxxxxx"
#endif

/* Optional AP provisioning PIN from PMS */
/* #define TUYA_NETCFG_PINCODE "12345678" */

#endif /* __TUYA_CONFIG_H__ */
