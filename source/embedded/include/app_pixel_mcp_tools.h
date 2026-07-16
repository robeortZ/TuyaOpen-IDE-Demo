/**
 * @file app_pixel_mcp_tools.h
 * @brief MCP tools for T5 pixel matrix display
 * @copyright Copyright (c) Tuya Inc.
 */
#ifndef __APP_PIXEL_MCP_TOOLS_H__
#define __APP_PIXEL_MCP_TOOLS_H__

#include "tuya_cloud_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Subscribe deferred MCP tool registration on MQTT connect
 * @return OPRT_OK on success
 */
OPERATE_RET app_pixel_mcp_tools_init(void);

/**
 * @brief Register pixel_display_text MCP tool (requires ai_mcp server ready)
 * @return OPRT_OK on success, OPRT_RESOURCE_NOT_READY if server not initialized yet
 */
OPERATE_RET app_pixel_mcp_tools_register(void);

#ifdef __cplusplus
}
#endif

#endif /* __APP_PIXEL_MCP_TOOLS_H__ */
