/**
 * @file app_gpio_write.c
 * @brief GPIO output demo — default P19, CLI gpio_w to change pin / level
 * @version 1.0
 * @date 2026-08-13
 * @copyright Copyright (c) Tuya Inc.
 */
#include "app_gpio_write.h"

#include "app_periph_config.h"
#include "tal_api.h"
#include "tal_cli.h"
#include "tkl_gpio.h"

#include <stdlib.h>
#include <string.h>

#ifndef APP_GPIO_WRITE_TOGGLE_MS
#define APP_GPIO_WRITE_TOGGLE_MS 500U
#endif

#define APP_GPIO_PIN_MAX 55U

/* ---------------------------------------------------------------------------
 * File scope variables
 * --------------------------------------------------------------------------- */
static uint32_t s_pin = APP_GPIO_WRITE_DEFAULT_PIN;
static uint8_t s_level = 0;
static uint8_t s_inited = 0;
static uint8_t s_cli_reg = 0;
static uint32_t s_last_toggle_ms = 0;

/* ---------------------------------------------------------------------------
 * Function implementations
 * --------------------------------------------------------------------------- */
/**
 * @brief Validate GPIO pin number range
 * @param[in] pin pin number
 * @return OPRT_OK if valid
 */
static OPERATE_RET __gpio_pin_ok(uint32_t pin)
{
    if (pin > APP_GPIO_PIN_MAX) {
        PR_ERR("gpio_w: pin %u out of range 0..%u", (unsigned)pin, (unsigned)APP_GPIO_PIN_MAX);
        return OPRT_INVALID_PARM;
    }
    return OPRT_OK;
}

/**
 * @brief Configure current pin as push-pull output
 * @return OPRT_OK on success
 */
static OPERATE_RET __gpio_write_hw_init(void)
{
    OPERATE_RET rt = OPRT_OK;
    TUYA_GPIO_BASE_CFG_T cfg = {
        .mode = TUYA_GPIO_PUSH_PULL,
        .direct = TUYA_GPIO_OUTPUT,
        .level = TUYA_GPIO_LEVEL_LOW,
    };

    rt = tkl_gpio_init((TUYA_GPIO_NUM_E)s_pin, &cfg);
    if (rt != OPRT_OK) {
        PR_ERR("gpio_w: tkl_gpio_init(P%u) failed %d", (unsigned)s_pin, rt);
        return rt;
    }
    s_level = 0;
    (void)tkl_gpio_write((TUYA_GPIO_NUM_E)s_pin, TUYA_GPIO_LEVEL_LOW);
    PR_NOTICE("gpio_w: output on P%u (push-pull)", (unsigned)s_pin);
    return OPRT_OK;
}

/**
 * @brief Drive current pin to a level
 * @param[in] high 1=high, 0=low
 * @return OPRT_OK on success
 */
static OPERATE_RET __gpio_write_level(uint8_t high)
{
    OPERATE_RET rt = OPRT_OK;

    if (!s_inited) {
        PR_ERR("gpio_w: demo not running (example_gpio_write first)");
        return OPRT_COM_ERROR;
    }
    s_level = high ? 1U : 0U;
    rt = tkl_gpio_write((TUYA_GPIO_NUM_E)s_pin, s_level ? TUYA_GPIO_LEVEL_HIGH : TUYA_GPIO_LEVEL_LOW);
    PR_NOTICE("gpio_w: P%u = %s", (unsigned)s_pin, s_level ? "HIGH" : "LOW");
    return rt;
}

/**
 * @brief Set GPIO number used by write demo (re-inits if demo is running)
 * @param[in] pin GPIO number (silk P#)
 * @return OPRT_OK on success
 */
OPERATE_RET app_gpio_write_set_pin(uint32_t pin)
{
    OPERATE_RET rt = OPRT_OK;

    if (__gpio_pin_ok(pin) != OPRT_OK) {
        return OPRT_INVALID_PARM;
    }
    if (s_inited && (pin != s_pin)) {
        (void)tkl_gpio_deinit((TUYA_GPIO_NUM_E)s_pin);
        s_pin = pin;
        rt = __gpio_write_hw_init();
        return rt;
    }
    s_pin = pin;
    PR_NOTICE("gpio_w: pin set to P%u (applies on example_gpio_write)", (unsigned)s_pin);
    return OPRT_OK;
}

/**
 * @brief Get current write demo GPIO number
 * @return pin number
 */
uint32_t app_gpio_write_get_pin(void)
{
    return s_pin;
}

/**
 * @brief CLI: gpio_w [pin N|high|low|toggle|status]
 * @param[in] argc argc
 * @param[in] argv argv
 * @return none
 */
static void __cli_gpio_w(int argc, char *argv[])
{
    if (argc < 2) {
        PR_NOTICE("gpio_w: pin=P%u level=%s running=%u", (unsigned)s_pin, s_level ? "HIGH" : "LOW",
                  (unsigned)s_inited);
        PR_INFO("usage: gpio_w pin <n> | high | low | toggle | status");
        return;
    }
    if (strcmp(argv[1], "status") == 0) {
        PR_NOTICE("gpio_w: pin=P%u level=%s running=%u", (unsigned)s_pin, s_level ? "HIGH" : "LOW",
                  (unsigned)s_inited);
    } else if ((strcmp(argv[1], "pin") == 0) && (argc >= 3)) {
        (void)app_gpio_write_set_pin((uint32_t)atoi(argv[2]));
    } else if (strcmp(argv[1], "high") == 0) {
        (void)__gpio_write_level(1);
    } else if (strcmp(argv[1], "low") == 0) {
        (void)__gpio_write_level(0);
    } else if (strcmp(argv[1], "toggle") == 0) {
        (void)__gpio_write_level(s_level ? 0U : 1U);
    } else {
        /* gpio_w <n> shorthand */
        (void)app_gpio_write_set_pin((uint32_t)atoi(argv[1]));
    }
}

static cli_cmd_t s_gpio_w_cmds[] = {
    {.name = "gpio_w", .help = "gpio_w pin <n>|high|low|toggle|status — GPIO写(默认P19)", .func = __cli_gpio_w},
};

/**
 * @brief Register gpio_w CLI (safe to call early; no hardware init)
 * @return none
 */
void app_gpio_write_cli_register(void)
{
    if (s_cli_reg) {
        return;
    }
    (void)tal_cli_cmd_register(s_gpio_w_cmds, (uint8_t)(sizeof(s_gpio_w_cmds) / sizeof(s_gpio_w_cmds[0])));
    s_cli_reg = 1;
}

/**
 * @brief Self-test init
 * @return OPRT_OK on success
 */
OPERATE_RET app_gpio_write_test_init(void)
{
    OPERATE_RET rt = OPRT_OK;

    app_gpio_write_cli_register();
    if (s_inited) {
        return OPRT_OK;
    }
    rt = __gpio_write_hw_init();
    if (rt != OPRT_OK) {
        return rt;
    }
    s_last_toggle_ms = 0;
    s_inited = 1;
    PR_NOTICE("gpio_w: toggle every %ums; CLI: gpio_w pin <n>|high|low|toggle",
              (unsigned)APP_GPIO_WRITE_TOGGLE_MS);
    return OPRT_OK;
}

/**
 * @brief Self-test tick: toggle output level
 * @return OPRT_OK on success
 */
OPERATE_RET app_gpio_write_test_once(void)
{
    uint32_t now = 0;

    if (!s_inited) {
        return OPRT_OK;
    }
    now = (uint32_t)tal_system_get_millisecond();
    if ((s_last_toggle_ms != 0U) && ((now - s_last_toggle_ms) < APP_GPIO_WRITE_TOGGLE_MS)) {
        return OPRT_OK;
    }
    s_last_toggle_ms = now;
    return __gpio_write_level(s_level ? 0U : 1U);
}

/**
 * @brief Self-test teardown
 * @return none
 */
void app_gpio_write_test_deinit(void)
{
    if (!s_inited) {
        return;
    }
    (void)tkl_gpio_write((TUYA_GPIO_NUM_E)s_pin, TUYA_GPIO_LEVEL_LOW);
    (void)tkl_gpio_deinit((TUYA_GPIO_NUM_E)s_pin);
    s_inited = 0;
    PR_NOTICE("gpio_w: deinit P%u", (unsigned)s_pin);
}
