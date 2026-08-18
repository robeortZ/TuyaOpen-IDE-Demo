/**
 * @file app_button.c
 * @brief External button on P18 — single click toggles board LED (and cloud DP)
 * @version 1.0
 * @date 2026-08-13
 * @copyright Copyright (c) Tuya Inc.
 */
#include "app_button.h"

#include "app_iot_init.h"
#include "tal_api.h"
#include "tdl_button_manage.h"
#include "tdl_led_manage.h"
#include "usr_board.h"

#if defined(LED_NAME)
#define APP_BUTTON_LED_NAME LED_NAME
#else
#define APP_BUTTON_LED_NAME "led"
#endif

/* ---------------------------------------------------------------------------
 * File scope variables
 * --------------------------------------------------------------------------- */
static TDL_BUTTON_HANDLE s_btn = NULL;
static TDL_LED_HANDLE_T s_led = NULL;
static uint8_t s_led_on = 0;
static uint8_t s_inited = 0;

/* ---------------------------------------------------------------------------
 * Function implementations
 * --------------------------------------------------------------------------- */
/**
 * @brief Toggle board LED; prefer IoT switch API so App DP stays in sync
 * @return none
 */
static void __button_toggle_led(void)
{
    uint8_t next = 0;

    /* Prefer cloud-aware path when iot_init owns the LED */
    next = app_iot_switch_get() ? 0U : 1U;
    if (app_iot_switch_set(next, 1) == OPRT_OK) {
        s_led_on = next;
        return;
    }

    if (s_led == NULL) {
        s_led = tdl_led_find_dev(APP_BUTTON_LED_NAME);
        if (s_led != NULL) {
            (void)tdl_led_open(s_led);
        }
    }
    if (s_led == NULL) {
        PR_ERR("button: LED '%s' not found", APP_BUTTON_LED_NAME);
        return;
    }
    s_led_on = s_led_on ? 0U : 1U;
    (void)tdl_led_set_status(s_led, s_led_on ? TDL_LED_ON : TDL_LED_OFF);
    PR_NOTICE("button: LED %s (local)", s_led_on ? "ON" : "OFF");
}

/**
 * @brief Convert button event to log string
 * @param[in] event touch event
 * @return event name
 */
static const char *__button_event_str(TDL_BUTTON_TOUCH_EVENT_E event)
{
    switch (event) {
    case TDL_BUTTON_PRESS_DOWN:
        return "PRESS_DOWN";
    case TDL_BUTTON_PRESS_UP:
        return "PRESS_UP";
    case TDL_BUTTON_PRESS_SINGLE_CLICK:
        return "SINGLE_CLICK";
    case TDL_BUTTON_PRESS_DOUBLE_CLICK:
        return "DOUBLE_CLICK";
    case TDL_BUTTON_PRESS_REPEAT:
        return "REPEAT";
    case TDL_BUTTON_LONG_PRESS_START:
        return "LONG_PRESS_START";
    case TDL_BUTTON_LONG_PRESS_HOLD:
        return "LONG_PRESS_HOLD";
    case TDL_BUTTON_RECOVER_PRESS_UP:
        return "RECOVER_PRESS_UP";
    default:
        return "UNKNOWN";
    }
}

/**
 * @brief Button event callback — single click toggles LED; others log only
 * @param[in] name device name
 * @param[in] event touch event
 * @param[in] argc repeat count / long-press time (driver-defined)
 * @return none
 */
static void __button_event_cb(char *name, TDL_BUTTON_TOUCH_EVENT_E event, void *argc)
{
    const char *btn = (name != NULL) ? name : USR_EXT_BUTTON_NAME;
    uintptr_t arg_u = (uintptr_t)argc;

    switch (event) {
    case TDL_BUTTON_PRESS_SINGLE_CLICK:
        PR_NOTICE("button: %s %s → toggle LED", btn, __button_event_str(event));
        __button_toggle_led();
        break;
    case TDL_BUTTON_PRESS_REPEAT:
    case TDL_BUTTON_LONG_PRESS_HOLD:
    case TDL_BUTTON_LONG_PRESS_START:
        PR_NOTICE("button: %s %s arg=%lu", btn, __button_event_str(event), (unsigned long)arg_u);
        break;
    case TDL_BUTTON_PRESS_DOWN:
    case TDL_BUTTON_PRESS_UP:
    case TDL_BUTTON_PRESS_DOUBLE_CLICK:
    case TDL_BUTTON_RECOVER_PRESS_UP:
        PR_NOTICE("button: %s %s", btn, __button_event_str(event));
        break;
    default:
        PR_NOTICE("button: %s event=%d", btn, (int)event);
        break;
    }
}

/**
 * @brief Self-test init: create ext_btn and register all button events
 * @return OPRT_OK on success
 */
OPERATE_RET app_button_test_init(void)
{
    OPERATE_RET rt = OPRT_OK;
    TDL_BUTTON_CFG_T button_cfg = {
        .long_start_valid_time = 3000,
        .long_keep_timer = 1000,
        .button_debounce_time = 50,
        .button_repeat_valid_count = 2,
        .button_repeat_valid_time = 500,
    };

    if (s_inited) {
        return OPRT_OK;
    }

    s_btn = NULL;
    rt = tdl_button_create(USR_EXT_BUTTON_NAME, &button_cfg, &s_btn);
    if (rt != OPRT_OK) {
        PR_ERR("button: tdl_button_create(%s) failed %d", USR_EXT_BUTTON_NAME, rt);
        return rt;
    }

    tdl_button_event_register(s_btn, TDL_BUTTON_PRESS_DOWN, __button_event_cb);
    tdl_button_event_register(s_btn, TDL_BUTTON_PRESS_UP, __button_event_cb);
    tdl_button_event_register(s_btn, TDL_BUTTON_PRESS_SINGLE_CLICK, __button_event_cb);
    tdl_button_event_register(s_btn, TDL_BUTTON_PRESS_DOUBLE_CLICK, __button_event_cb);
    tdl_button_event_register(s_btn, TDL_BUTTON_PRESS_REPEAT, __button_event_cb);
    tdl_button_event_register(s_btn, TDL_BUTTON_LONG_PRESS_START, __button_event_cb);
    tdl_button_event_register(s_btn, TDL_BUTTON_LONG_PRESS_HOLD, __button_event_cb);
    tdl_button_event_register(s_btn, TDL_BUTTON_RECOVER_PRESS_UP, __button_event_cb);

    s_led_on = app_iot_switch_get();
    s_inited = 1;
    PR_NOTICE("button: ready — SINGLE_CLICK toggles LED; other events log only");
    return OPRT_OK;
}

/**
 * @brief Self-test tick (events are callback-driven; no-op)
 * @return OPRT_OK
 */
OPERATE_RET app_button_test_once(void)
{
    return OPRT_OK;
}

/**
 * @brief Self-test teardown: delete button handle
 * @return none
 */
void app_button_test_deinit(void)
{
    if (s_btn != NULL) {
        (void)tdl_button_delete(s_btn);
        s_btn = NULL;
    }
    /* Do not close board LED — owned by app_iot_init */
    s_led = NULL;
    s_inited = 0;
    PR_NOTICE("button: deinit");
}
