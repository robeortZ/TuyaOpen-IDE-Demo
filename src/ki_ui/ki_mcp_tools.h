/**
 * @file ki_mcp_tools.h
 * @brief End-side MCP tools for ki-board (theme light/dark via voice).
 */

#ifndef __KI_MCP_TOOLS_H__
#define __KI_MCP_TOOLS_H__

#include "tuya_cloud_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Subscribe so tools register after MQTT connect / ai_mcp server is ready.
 * Safe to call when ENABLE_COMP_AI_MCP is off (returns OPRT_OK no-op).
 */
OPERATE_RET ki_mcp_tools_init(void);

#ifdef __cplusplus
}
#endif

#endif /* __KI_MCP_TOOLS_H__ */
