/**
 * @file app_pid_cli.h
 * @brief Serial CLI support for viewing/modifying Product ID (PID) with KV persistence
 *        and automatic device reset for re-provisioning.
 */

#ifndef __APP_PID_CLI_H__
#define __APP_PID_CLI_H__

#include <stddef.h>
#include "tuya_cloud_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Load active PID (custom PID from KV if present, otherwise compiled TUYA_PRODUCT_ID).
 *        Must be called after tal_kv_init() and before tuya_iot_init().
 *
 * @param[out] out_pid  Output buffer (recommended >= 32 bytes)
 * @param[in]  out_size Size of output buffer
 * @return Pointer to static active PID string
 */
const char *app_pid_get_active(char *out_pid, size_t out_size);

/**
 * @brief Register the "pid" CLI command (pid get / pid set <new_pid> / pid reset).
 *        Must be called after tal_cli_init().
 */
OPERATE_RET app_pid_cli_init(void);

#ifdef __cplusplus
}
#endif

#endif /* __APP_PID_CLI_H__ */
