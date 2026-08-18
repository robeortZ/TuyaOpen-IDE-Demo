/**
 * @file app_gpio_read.c
 * @brief GPIO input demo — default P20 pull-up, CLI gpio_r to change pin
 * @version 1.0
 * @date 2026-08-13
 * @copyright Copyright (c) Tuya Inc.
 */
#include "app_gpio_read.h"

#include "app_periph_config.h"
#include "tal_api.h"
#include "tal_cli.h"
#include "tkl_gpio.h"

#include <stdlib.h>
#include <string.h>

#ifndef APP_GPIO_READ_LOG_MS
#define APP_GPIO_READ_LOG_MS 1000U
#endif

#define APP_GPIO_PIN_MAX 55U

/* ---------------------------------------------------------------------------
 * File scope variables
 * --------------------------------------------------------------------------- */
static uint32_t s_pin = APP_GPIO_READ_DEFAULT_PIN;
static uint8_t s_last_level = 0xFF;
static uint8_t s_inited = 0;
static uint8_t s_cli_reg = 0;
static uint32_t s_last_log_ms = 0;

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
        PR_ERR("gpio_r: pin %u out of range 0..%u", (unsigned)pin, (unsigned)APP_GPIO_PIN_MAX);
        return OPRT_INVALID_PARM;
    }
    return OPRT_OK;
}

/**
 * @brief Configure current pin as pull-up input
 * @return OPRT_OK on success
 */
static OPERATE_RET __gpio_read_hw_init(void)
{
    OPERATE_RET rt = OPRT_OK;
    TUYA_GPIO_BASE_CFG_T cfg = {
        .mode = TUYA_GPIO_PULLUP,
        .direct = TUYA_GPIO_INPUT,
        .level = TUYA_GPIO_LEVEL_HIGH,
    };

    rt = tkl_gpio_init((TUYA_GPIO_NUM_E)s_pin, &cfg);
    if (rt != OPRT_OK) {
        PR_ERR("gpio_r: tkl_gpio_init(P%u) failed %d", (unsigned)s_pin, rt);
        return rt;
    }
    s_last_level = 0xFF;
    PR_NOTICE("gpio_r: input on P%u (pull-up; short to GND for LOW)", (unsigned)s_pin);
    return OPRT_OK;
}

/**
 * @brief Set GPIO number used by read demo (re-inits if demo is running)
 * @param[in] pin GPIO number (silk P#)
 * @return OPRT_OK on success
 */
OPERATE_RET app_gpio_read_set_pin(uint32_t pin)
{
    OPERATE_RET rt = OPRT_OK;

    if (__gpio_pin_ok(pin) != OPRT_OK) {
        return OPRT_INVALID_PARM;
    }
    if (s_inited && (pin != s_pin)) {
        (void)tkl_gpio_deinit((TUYA_GPIO_NUM_E)s_pin);
        s_pin = pin;
        rt = __gpio_read_hw_init();
        return rt;
    }
    s_pin = pin;
    PR_NOTICE("gpio_r: pin set to P%u (applies on example_gpio_read)", (unsigned)s_pin);
    return OPRT_OK;
}

/**
 * @brief Get current read demo GPIO number
 * @return pin number
 */
uint32_t app_gpio_read_get_pin(void)
{
    return s_pin;
}

/**
 * @brief CLI: gpio_r [pin N|status]
 * @param[in] argc argc
 * @param[in] argv argv
 * @return none
 */
static void __cli_gpio_r(int argc, char *argv[])
{
    TUYA_GPIO_LEVEL_E lvl = TUYA_GPIO_LEVEL_LOW;

    if (argc < 2) {
        PR_NOTICE("gpio_r: pin=P%u running=%u", (unsigned)s_pin, (unsigned)s_inited);
        PR_INFO("usage: gpio_r pin <n> | status");
        return;
    }
    if (strcmp(argv[1], "status") == 0) {
        if (s_inited && (tkl_gpio_read((TUYA_GPIO_NUM_E)s_pin, &lvl) == OPRT_OK)) {
            PR_NOTICE("gpio_r: P%u = %s", (unsigned)s_pin, (lvl == TUYA_GPIO_LEVEL_HIGH) ? "HIGH" : "LOW");
        } else {
            PR_NOTICE("gpio_r: pin=P%u running=%u", (unsigned)s_pin, (unsigned)s_inited);
        }
    } else if ((strcmp(argv[1], "pin") == 0) && (argc >= 3)) {
        (void)app_gpio_read_set_pin((uint32_t)atoi(argv[2]));
    } else {
        (void)app_gpio_read_set_pin((uint32_t)atoi(argv[1]));
    }
}

static cli_cmd_t s_gpio_r_cmds[] = {
    {.name = "gpio_r", .help = "gpio_r pin <n>|status — GPIO读(默认P20上拉)", .func = __cli_gpio_r},
};

/**
 * @brief Register gpio_r CLI (safe to call early; no hardware init)
 * @return none
 */
void app_gpio_read_cli_register(void)
{
    if (s_cli_reg) {
        return;
    }
    (void)tal_cli_cmd_register(s_gpio_r_cmds, (uint8_t)(sizeof(s_gpio_r_cmds) / sizeof(s_gpio_r_cmds[0])));
    s_cli_reg = 1;
}

/**
 * @brief Self-test init
 * @return OPRT_OK on success
 */
OPERATE_RET app_gpio_read_test_init(void)
{
    OPERATE_RET rt = OPRT_OK;

    app_gpio_read_cli_register();
    if (s_inited) {
        return OPRT_OK;
    }
    rt = __gpio_read_hw_init();
    if (rt != OPRT_OK) {
        return rt;
    }
    s_last_log_ms = 0;
    s_inited = 1;
    PR_NOTICE("gpio_r: log on change + every %ums; CLI: gpio_r pin <n>", (unsigned)APP_GPIO_READ_LOG_MS);
    return OPRT_OK;
}

/**
 * @brief Self-test tick: read and log level (on change + periodic)
 * @return OPRT_OK on success
 */
OPERATE_RET app_gpio_read_test_once(void)
{
    OPERATE_RET rt = OPRT_OK;
    TUYA_GPIO_LEVEL_E lvl = TUYA_GPIO_LEVEL_LOW;
    uint8_t cur = 0;
    uint32_t now = 0;
    uint8_t changed = 0;

    if (!s_inited) {
        return OPRT_OK;
    }
    rt = tkl_gpio_read((TUYA_GPIO_NUM_E)s_pin, &lvl);
    if (rt != OPRT_OK) {
        return rt;
    }
    cur = (lvl == TUYA_GPIO_LEVEL_HIGH) ? 1U : 0U;
    changed = (s_last_level == 0xFF) || (cur != s_last_level);
    now = (uint32_t)tal_system_get_millisecond();
    if (changed || (s_last_log_ms == 0U) || ((now - s_last_log_ms) >= APP_GPIO_READ_LOG_MS)) {
        PR_NOTICE("gpio_r: P%u = %s%s", (unsigned)s_pin, cur ? "HIGH" : "LOW",
                  changed ? " (changed)" : "");
        s_last_log_ms = now;
        s_last_level = cur;
    }
    return OPRT_OK;
}

/**
 * @brief Self-test teardown
 * @return none
 */
void app_gpio_read_test_deinit(void)
{
    if (!s_inited) {
        return;
    }
    (void)tkl_gpio_deinit((TUYA_GPIO_NUM_E)s_pin);
    s_inited = 0;
    s_last_level = 0xFF;
    PR_NOTICE("gpio_r: deinit P%u", (unsigned)s_pin);
}
