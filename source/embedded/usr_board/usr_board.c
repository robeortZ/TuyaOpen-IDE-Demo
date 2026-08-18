/**
 * @file usr_board.c
 * @brief Project-local TDD registration — external GPIO button on P18
 * @version 1.0
 * @date 2026-08-13
 * @copyright Copyright (c) Tuya Inc.
 */
#include "usr_board.h"

#include "tal_api.h"
#include "tdd_button_gpio.h"

/* ---------------------------------------------------------------------------
 * Macros
 * --------------------------------------------------------------------------- */
#define USR_EXT_BUTTON_PIN   TUYA_GPIO_NUM_18
#define USR_EXT_BUTTON_LEVEL TUYA_GPIO_LEVEL_LOW

/* ---------------------------------------------------------------------------
 * Function implementations
 * --------------------------------------------------------------------------- */
/**
 * @brief Register external active-low button on GPIO18
 * @return OPRT_OK on success
 */
static OPERATE_RET __usr_register_ext_button(void)
{
    BUTTON_GPIO_CFG_T btn_cfg = {
        .pin = USR_EXT_BUTTON_PIN,
        .level = USR_EXT_BUTTON_LEVEL,
        .mode = BUTTON_IRQ_MODE,
        .pin_type.irq_edge = TUYA_GPIO_IRQ_FALL,
    };

    return tdd_gpio_button_register(USR_EXT_BUTTON_NAME, &btn_cfg);
}

/**
 * @brief Register all project-custom hardware peripherals (TDD layer)
 * @return OPRT_OK on success
 */
OPERATE_RET usr_register_hardware(void)
{
    OPERATE_RET rt = OPRT_OK;

    TUYA_CALL_ERR_LOG(__usr_register_ext_button());
    return rt;
}
