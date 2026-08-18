/**
 * @file app_tools.h
 * @brief Real voltage / continuity / servo tools
 * @version 0.1
 * @date 2026-08-14
 * @copyright Copyright (c) Tuya Inc.
 */
#ifndef __APP_TOOLS_H__
#define __APP_TOOLS_H__

#ifdef __cplusplus
extern "C" {
#endif

#include "tuya_cloud_types.h"

/**
 * @brief Open ADC / GPIO / PWM / speaker and start the tools thread
 * @return OPRT_OK on success
 * @note Call after board_register_hardware() and app_ui_init()
 */
OPERATE_RET app_tools_init(void);

#ifdef __cplusplus
}
#endif

#endif /* __APP_TOOLS_H__ */
