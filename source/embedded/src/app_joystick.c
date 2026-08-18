/**
 * @file app_joystick.c
 * @brief Analog XY joystick on ADC CH2/CH1 + GPIO6 SW
 * @version 1.1
 * @date 2026-08-13
 * @copyright Copyright (c) Tuya Inc.
 *
 * @note VRx=P24/CH2, VRy=P25/CH1, SW=P6. Module VCC must be 3.3V.
 *       T5 ADC raw mid-scale is ~6300 (not 12-bit 0..4095) — calibrate at init.
 */
#include "app_joystick.h"

#include "tal_api.h"
#include "tkl_adc.h"
#include "tkl_gpio.h"

/* ---------------------------------------------------------------------------
 * Macros
 * --------------------------------------------------------------------------- */
#define JS_ADC_PORT            TUYA_ADC_NUM_0
#define JS_ADC_CH_X            2U   /* GPIO24 */
#define JS_ADC_CH_Y            1U   /* GPIO25 */
#define JS_PIN_SW              TUYA_GPIO_NUM_6
#define JS_SW_DEBOUNCE_MS      40U
#define JS_PRINT_INTERVAL_MS   200U
#define JS_PRINT_DELTA         200  /* reprint sooner if axis moves */
#define JS_ADC_WIDTH           12U
#define JS_CALIB_SAMPLES       16U
#define JS_DEADZONE            500  /* around calibrated center = "center" */

/* ---------------------------------------------------------------------------
 * File scope variables
 * --------------------------------------------------------------------------- */
static uint8_t s_ready = 0;
static uint8_t s_sw_last = 1;
static uint32_t s_sw_change_ms = 0;
static uint32_t s_last_print_ms = 0;
static int32_t s_last_x = 0;
static int32_t s_last_y = 0;
static int32_t s_center_x = 0;
static int32_t s_center_y = 0;

/* ---------------------------------------------------------------------------
 * Function implementations
 * --------------------------------------------------------------------------- */
/**
 * @brief Read both axes once
 * @param[out] x VRx raw
 * @param[out] y VRy raw
 * @return OPRT_OK on success
 */
static OPERATE_RET __js_read_xy(int32_t *x, int32_t *y)
{
    if ((x == NULL) || (y == NULL)) {
        return OPRT_INVALID_PARM;
    }
    if (tkl_adc_read_single_channel(JS_ADC_PORT, JS_ADC_CH_X, x) != OPRT_OK) {
        return OPRT_COM_ERROR;
    }
    if (tkl_adc_read_single_channel(JS_ADC_PORT, JS_ADC_CH_Y, y) != OPRT_OK) {
        return OPRT_COM_ERROR;
    }
    return OPRT_OK;
}

/**
 * @brief Average idle position as center (stick must be released)
 * @return OPRT_OK on success
 */
static OPERATE_RET __js_calibrate_center(void)
{
    uint32_t i = 0;
    int64_t sum_x = 0;
    int64_t sum_y = 0;
    int32_t x = 0;
    int32_t y = 0;

    for (i = 0; i < JS_CALIB_SAMPLES; i++) {
        if (__js_read_xy(&x, &y) != OPRT_OK) {
            return OPRT_COM_ERROR;
        }
        sum_x += x;
        sum_y += y;
        tal_system_sleep(5);
    }

    s_center_x = (int32_t)(sum_x / (int64_t)JS_CALIB_SAMPLES);
    s_center_y = (int32_t)(sum_y / (int64_t)JS_CALIB_SAMPLES);
    PR_NOTICE("joystick: calibrated center X=%d Y=%d (deadzone=%d)",
              (int)s_center_x, (int)s_center_y, (int)JS_DEADZONE);
    return OPRT_OK;
}

/**
 * @brief Direction vs calibrated center + deadzone
 * @param[in] x VRx raw
 * @param[in] y VRy raw
 * @return static string
 */
static const char *__js_dir_label(int32_t x, int32_t y)
{
    int32_t dx = x - s_center_x;
    int32_t dy = y - s_center_y;
    uint8_t left = 0;
    uint8_t right = 0;
    uint8_t up = 0;
    uint8_t down = 0;

    if (dx <= -JS_DEADZONE) {
        left = 1;
    } else if (dx >= JS_DEADZONE) {
        right = 1;
    }
    if (dy <= -JS_DEADZONE) {
        up = 1;
    } else if (dy >= JS_DEADZONE) {
        down = 1;
    }

    if (up && left) {
        return "up-left";
    }
    if (up && right) {
        return "up-right";
    }
    if (down && left) {
        return "down-left";
    }
    if (down && right) {
        return "down-right";
    }
    if (up) {
        return "up";
    }
    if (down) {
        return "down";
    }
    if (left) {
        return "left";
    }
    if (right) {
        return "right";
    }
    return "center";
}

/**
 * @brief Initialize joystick ADC + SW GPIO
 * @return OPRT_OK on success
 */
OPERATE_RET app_joystick_init(void)
{
    OPERATE_RET rt = OPRT_OK;
    TUYA_ADC_BASE_CFG_T adc_cfg = {0};
    TUYA_GPIO_BASE_CFG_T in_cfg = {
        .mode = TUYA_GPIO_PULLUP,
        .direct = TUYA_GPIO_INPUT,
        .level = TUYA_GPIO_LEVEL_HIGH,
    };

    if (s_ready) {
        return OPRT_OK;
    }

    adc_cfg.ch_list.data = (1U << JS_ADC_CH_X) | (1U << JS_ADC_CH_Y);
    adc_cfg.ch_nums = 2;
    adc_cfg.width = JS_ADC_WIDTH;
    adc_cfg.mode = TUYA_ADC_CONTINUOUS;
    adc_cfg.type = TUYA_ADC_INNER_SAMPLE_VOL;
    adc_cfg.conv_cnt = 1;

    rt = tkl_adc_init(JS_ADC_PORT, &adc_cfg);
    if (rt != OPRT_OK) {
        PR_ERR("joystick: adc init failed %d", rt);
        return rt;
    }

    rt = tkl_gpio_init(JS_PIN_SW, &in_cfg);
    if (rt != OPRT_OK) {
        PR_ERR("joystick: SW gpio init failed %d", rt);
        (void)tkl_adc_deinit(JS_ADC_PORT);
        return rt;
    }

    /* Keep stick released during calibration */
    tal_system_sleep(50);
    rt = __js_calibrate_center();
    if (rt != OPRT_OK) {
        PR_ERR("joystick: calibrate failed %d", rt);
        (void)tkl_gpio_deinit(JS_PIN_SW);
        (void)tkl_adc_deinit(JS_ADC_PORT);
        return rt;
    }

    s_sw_last = 1;
    s_sw_change_ms = 0;
    s_last_print_ms = 0;
    s_last_x = s_center_x;
    s_last_y = s_center_y;
    s_ready = 1;

    PR_NOTICE("joystick: ready VRx=P24/CH%u VRy=P25/CH%u SW=P%d (VCC=3.3V)",
              (unsigned)JS_ADC_CH_X, (unsigned)JS_ADC_CH_Y, (int)JS_PIN_SW);
    return OPRT_OK;
}

/**
 * @brief Deinitialize joystick and release ADC + GPIO
 * @return OPRT_OK on success
 */
OPERATE_RET app_joystick_deinit(void)
{
    if (!s_ready) {
        return OPRT_OK;
    }

    (void)tkl_adc_deinit(JS_ADC_PORT);
    (void)tkl_gpio_deinit(JS_PIN_SW);
    s_ready = 0;
    PR_NOTICE("joystick: deinit, ADC0 + GPIO%d released", (int)JS_PIN_SW);
    return OPRT_OK;
}

/**
 * @brief Self-test init
 * @return OPRT_OK on success
 */
OPERATE_RET app_joystick_test_init(void)
{
    OPERATE_RET rt = app_joystick_init();
    if (rt != OPRT_OK) {
        PR_ERR("joystick test: init failed %d", rt);
        return rt;
    }
    PR_NOTICE("joystick test: leave stick centered at boot, then move / press SW");
    return OPRT_OK;
}

/**
 * @brief Self-test tick: print X/Y and SW events
 * @return OPRT_OK on success
 */
OPERATE_RET app_joystick_test_once(void)
{
    int32_t x = 0;
    int32_t y = 0;
    TUYA_GPIO_LEVEL_E sw = TUYA_GPIO_LEVEL_HIGH;
    uint32_t now = 0;
    uint8_t pressed = 0;
    int32_t dx = 0;
    int32_t dy = 0;
    uint8_t need_print = 0;

    if (!s_ready) {
        return OPRT_COM_ERROR;
    }

    if (__js_read_xy(&x, &y) != OPRT_OK) {
        PR_ERR("joystick: read XY failed");
        return OPRT_COM_ERROR;
    }

    now = tal_system_get_millisecond();
    dx = (x > s_last_x) ? (x - s_last_x) : (s_last_x - x);
    dy = (y > s_last_y) ? (y - s_last_y) : (s_last_y - y);
    if ((s_last_print_ms == 0U) ||
        ((uint32_t)(now - s_last_print_ms) >= JS_PRINT_INTERVAL_MS) ||
        (dx >= JS_PRINT_DELTA) || (dy >= JS_PRINT_DELTA)) {
        need_print = 1;
    }
    if (need_print) {
        s_last_print_ms = now;
        s_last_x = x;
        s_last_y = y;
        PR_NOTICE("joystick: X=%d Y=%d dir=%s", (int)x, (int)y, __js_dir_label(x, y));
    }

    if (tkl_gpio_read(JS_PIN_SW, &sw) != OPRT_OK) {
        return OPRT_COM_ERROR;
    }
    pressed = (sw == TUYA_GPIO_LEVEL_LOW) ? 1U : 0U;
    if (pressed != s_sw_last) {
        if ((uint32_t)(now - s_sw_change_ms) >= JS_SW_DEBOUNCE_MS) {
            s_sw_change_ms = now;
            s_sw_last = pressed;
            if (pressed) {
                PR_NOTICE("joystick: SW pressed (X=%d Y=%d)", (int)x, (int)y);
            } else {
                PR_NOTICE("joystick: SW released");
            }
        }
    }

    return OPRT_OK;
}

/**
 * @brief Self-test teardown: release resources
 * @return none
 */
void app_joystick_test_deinit(void)
{
    (void)app_joystick_deinit();
}
