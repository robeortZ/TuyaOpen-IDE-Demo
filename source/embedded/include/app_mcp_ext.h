/**
 * @file app_mcp_ext.h
 * @brief On-device MCP tools for voice control of Pomodoro timer and To-Do CRUD.
 */

#ifndef __APP_MCP_EXT_H__
#define __APP_MCP_EXT_H__

#include "tuya_cloud_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Subscribe to MQTT connected event (after ai_mcp_init) to register
 *        custom Pomodoro and To-Do MCP tools on the on-device MCP server.
 */
OPERATE_RET app_mcp_ext_init(void);

#ifdef __cplusplus
}
#endif

#endif /* __APP_MCP_EXT_H__ */
