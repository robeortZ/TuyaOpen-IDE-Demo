/**
 * @file usr_board.h
 * @brief Project-local hardware registration for external peripherals
 * @version 1.0
 * @date 2026-08-13
 * @copyright Copyright (c) Tuya Inc.
 *
 * @note Call usr_register_hardware() after board_register_hardware().
 */
#ifndef __USR_BOARD_H__
#define __USR_BOARD_H__

#ifdef __cplusplus
extern "C" {
#endif

#include "tuya_cloud_types.h"

/* External GPIO button device name (TDL) — not the onboard BUTTON_NAME */
#ifndef USR_EXT_BUTTON_NAME
#define USR_EXT_BUTTON_NAME "ext_btn"
#endif

/**
 * @brief Register all project-custom hardware peripherals (TDD layer)
 * @return OPRT_OK on success
 */
OPERATE_RET usr_register_hardware(void);

#ifdef __cplusplus
}
#endif

#endif /* __USR_BOARD_H__ */
