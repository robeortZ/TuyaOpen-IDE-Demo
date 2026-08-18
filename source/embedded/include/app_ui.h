/**
 * @file app_ui.h
 * @brief LVGL UI prototype for the T5 multi-tool desktop
 * @version 0.1
 * @date 2026-08-14
 * @copyright Copyright (c) Tuya Inc.
 */
#ifndef __APP_UI_H__
#define __APP_UI_H__

#ifdef __cplusplus
extern "C" {
#endif

#include "tuya_cloud_types.h"
#include <stdbool.h>

/* ---------------------------------------------------------------------------
 * Type definitions
 * --------------------------------------------------------------------------- */
typedef enum {
    APP_NET_IDLE = 0,
    APP_NET_PROVISIONING,
    APP_NET_CONNECTED,
    APP_NET_CLOUD_OFF,
} APP_NET_STATE_E;

typedef enum {
    APP_UI_TAB_VOLT = 0,
    APP_UI_TAB_CONT = 1,
    APP_UI_TAB_SERVO = 2,
} APP_UI_TAB_E;

typedef void (*APP_UI_TAB_CB)(APP_UI_TAB_E tab);
typedef void (*APP_UI_SERVO_CB)(uint32_t degree);
typedef void (*APP_UI_SWEEP_CB)(bool on, uint32_t period_ms);
typedef void (*APP_UI_VISIBLE_CB)(bool toolbox_visible);
typedef void (*APP_UI_BEEP_CB)(bool enabled);

/* ---------------------------------------------------------------------------
 * Function declarations
 * --------------------------------------------------------------------------- */
/**
 * @brief Create home and toolbox screens
 * @return OPRT_OK on success
 * @note Call after lv_vendor_init() and while holding lv_vendor_disp_lock()
 */
OPERATE_RET app_ui_init(void);

/**
 * @brief Update the network status pill on the home screen
 * @param[in] state current network / cloud state
 * @return none
 */
void app_ui_set_net_state(APP_NET_STATE_E state);

/**
 * @brief Push a voltage reading into the toolbox page
 * @param[in] millivolt DC millivolts, 0~3300
 * @return none
 */
void app_ui_set_voltage_mv(uint32_t millivolt);

/**
 * @brief Push a continuity result into the toolbox page
 * @param[in] closed true if the loop is closed
 * @return none
 */
void app_ui_set_continuity(bool closed);

/**
 * @brief Push a servo angle into the toolbox page
 * @param[in] degree 0~180
 * @return none
 */
void app_ui_set_servo_deg(uint32_t degree);

/**
 * @brief Register hardware callbacks for toolbox actions
 * @param[in] tab_cb active tool page changed
 * @param[in] servo_cb slider angle changed
 * @param[in] sweep_cb sweep switch or period changed
 * @param[in] visible_cb toolbox shown or hidden
 * @param[in] beep_cb continuity speaker enable changed
 * @return none
 */
void app_ui_set_tool_cbs(APP_UI_TAB_CB tab_cb, APP_UI_SERVO_CB servo_cb,
                         APP_UI_SWEEP_CB sweep_cb, APP_UI_VISIBLE_CB visible_cb,
                         APP_UI_BEEP_CB beep_cb);

#ifdef __cplusplus
}
#endif

#endif /* __APP_UI_H__ */
