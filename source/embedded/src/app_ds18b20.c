/**
 * @file app_ds18b20.c
 * @brief DS18B20 1-Wire temperature on GPIO7 (timer0 for us timing)
 * @version 1.0
 * @date 2026-08-13
 * @copyright Copyright (c) Tuya Inc.
 *
 * @note 3-wire: VCC->3.3V, GND->GND, DQ->P7. Prefer 4.7k pull-up on DQ.
 */
#include "app_ds18b20.h"
#include "app_periph_config.h"

#include "tal_api.h"
#include "tkl_gpio.h"
#include "tkl_timer.h"

/* ---------------------------------------------------------------------------
 * Macros
 * --------------------------------------------------------------------------- */
#define DS_PIN                 TUYA_GPIO_NUM_7
#define DS_TIMER               TUYA_TIMER_NUM_0
#define DS_CMD_SKIP_ROM        0xCCU
#define DS_CMD_CONVERT_T       0x44U
#define DS_CMD_READ_SCRATCH    0xBEU
#define DS_CONVERT_WAIT_MS     800U

/* ---------------------------------------------------------------------------
 * File scope variables
 * --------------------------------------------------------------------------- */
static uint8_t s_ready = 0;

/* ---------------------------------------------------------------------------
 * Function implementations
 * --------------------------------------------------------------------------- */
/**
 * @brief Read free-running timer in microseconds
 * @return us
 */
static uint32_t __ds_now_us(void)
{
    uint32_t us = 0;
    (void)tkl_timer_get(DS_TIMER, &us);
    return us;
}

/**
 * @brief Busy-wait microseconds
 * @param[in] us delay
 * @return none
 */
static void __ds_delay_us(uint32_t us)
{
    uint32_t start = __ds_now_us();
    while ((uint32_t)(__ds_now_us() - start) < us) {
    }
}

/**
 * @brief Drive DQ low (push-pull output)
 * @return OPRT_OK on success
 */
static OPERATE_RET __ds_drive_low(void)
{
    TUYA_GPIO_BASE_CFG_T cfg = {
        .mode = TUYA_GPIO_PUSH_PULL,
        .direct = TUYA_GPIO_OUTPUT,
        .level = TUYA_GPIO_LEVEL_LOW,
    };
    return tkl_gpio_init(DS_PIN, &cfg);
}

/**
 * @brief Release DQ (input pull-up)
 * @return OPRT_OK on success
 */
static OPERATE_RET __ds_release(void)
{
    TUYA_GPIO_BASE_CFG_T cfg = {
        .mode = TUYA_GPIO_PULLUP,
        .direct = TUYA_GPIO_INPUT,
        .level = TUYA_GPIO_LEVEL_HIGH,
    };
    return tkl_gpio_init(DS_PIN, &cfg);
}

/**
 * @brief Read DQ level
 * @return 1 = high, 0 = low
 */
static uint8_t __ds_read_level(void)
{
    TUYA_GPIO_LEVEL_E level = TUYA_GPIO_LEVEL_HIGH;
    (void)tkl_gpio_read(DS_PIN, &level);
    return (level == TUYA_GPIO_LEVEL_HIGH) ? 1U : 0U;
}

/**
 * @brief 1-Wire reset; presence detect
 * @return OPRT_OK if presence pulse seen
 */
static OPERATE_RET __ds_reset(void)
{
    uint8_t presence = 0;

    (void)__ds_drive_low();
    __ds_delay_us(500);
    (void)__ds_release();
    __ds_delay_us(70);
    presence = (__ds_read_level() == 0U) ? 1U : 0U;
    __ds_delay_us(430);
    if (!presence) {
        return OPRT_COM_ERROR;
    }
    return OPRT_OK;
}

/**
 * @brief Write one bit
 * @param[in] bit 0 or 1
 * @return none
 */
static void __ds_write_bit(uint8_t bit)
{
    if (bit) {
        (void)__ds_drive_low();
        __ds_delay_us(6);
        (void)__ds_release();
        __ds_delay_us(64);
    } else {
        (void)__ds_drive_low();
        __ds_delay_us(60);
        (void)__ds_release();
        __ds_delay_us(10);
    }
}

/**
 * @brief Read one bit
 * @return 0 or 1
 */
static uint8_t __ds_read_bit(void)
{
    uint8_t bit = 0;

    (void)__ds_drive_low();
    __ds_delay_us(3);
    (void)__ds_release();
    __ds_delay_us(10);
    bit = __ds_read_level();
    __ds_delay_us(55);
    return bit;
}

/**
 * @brief Write one byte (LSB first)
 * @param[in] data byte
 * @return none
 */
static void __ds_write_byte(uint8_t data)
{
    uint8_t i = 0;
    for (i = 0; i < 8U; i++) {
        __ds_write_bit((uint8_t)(data & 0x01U));
        data >>= 1;
    }
}

/**
 * @brief Read one byte (LSB first)
 * @return byte
 */
static uint8_t __ds_read_byte(void)
{
    uint8_t i = 0;
    uint8_t data = 0;
    for (i = 0; i < 8U; i++) {
        data >>= 1;
        if (__ds_read_bit()) {
            data |= 0x80U;
        }
    }
    return data;
}

/**
 * @brief Initialize DS18B20 bus (GPIO7 + timer0)
 * @return OPRT_OK on success
 */
OPERATE_RET app_ds18b20_init(void)
{
    OPERATE_RET rt = OPRT_OK;
    TUYA_TIMER_BASE_CFG_T tcfg = {
        .mode = TUYA_TIMER_MODE_PERIOD,
        .cb = NULL,
        .args = NULL,
    };

    if (s_ready) {
        return OPRT_OK;
    }

    rt = tkl_timer_init(DS_TIMER, &tcfg);
    if (rt != OPRT_OK) {
        PR_ERR("ds18b20: timer init failed %d", rt);
        return rt;
    }
    rt = tkl_timer_start(DS_TIMER, 0xFFFFFFFFUL);
    if (rt != OPRT_OK) {
        PR_ERR("ds18b20: timer start failed %d", rt);
        (void)tkl_timer_deinit(DS_TIMER);
        return rt;
    }

    rt = __ds_release();
    if (rt != OPRT_OK) {
        PR_ERR("ds18b20: gpio init failed %d", rt);
        (void)tkl_timer_stop(DS_TIMER);
        (void)tkl_timer_deinit(DS_TIMER);
        return rt;
    }

    if (__ds_reset() != OPRT_OK) {
        PR_ERR("ds18b20: no presence on P%d (check wiring / pull-up)", (int)DS_PIN);
        (void)tkl_gpio_deinit(DS_PIN);
        (void)tkl_timer_stop(DS_TIMER);
        (void)tkl_timer_deinit(DS_TIMER);
        return OPRT_COM_ERROR;
    }

    s_ready = 1;
    PR_NOTICE("ds18b20: ready DQ=P%d (VCC=3.3V, 4.7k pull-up recommended)", (int)DS_PIN);
    return OPRT_OK;
}

/**
 * @brief Deinitialize DS18B20 and release GPIO + timer
 * @return OPRT_OK on success
 */
OPERATE_RET app_ds18b20_deinit(void)
{
    if (!s_ready) {
        return OPRT_OK;
    }
    (void)tkl_timer_stop(DS_TIMER);
    (void)tkl_timer_deinit(DS_TIMER);
    (void)tkl_gpio_deinit(DS_PIN);
    s_ready = 0;
    PR_NOTICE("ds18b20: deinit, GPIO%d + timer%d released", (int)DS_PIN, (int)DS_TIMER);
    return OPRT_OK;
}

/**
 * @brief Read temperature in 0.01 C
 * @param[out] temp_c_x100 temperature * 100
 * @return OPRT_OK on success
 */
OPERATE_RET app_ds18b20_read_x100(int32_t *temp_c_x100)
{
    uint8_t scratch[9] = {0};
    uint8_t i = 0;
    int16_t raw = 0;

    if (temp_c_x100 == NULL) {
        return OPRT_INVALID_PARM;
    }
    if (!s_ready) {
        return OPRT_COM_ERROR;
    }

    if (__ds_reset() != OPRT_OK) {
        PR_ERR("ds18b20: reset failed");
        return OPRT_COM_ERROR;
    }
    __ds_write_byte(DS_CMD_SKIP_ROM);
    __ds_write_byte(DS_CMD_CONVERT_T);
    /* Conversion time ~750 ms @ 12-bit */
    tal_system_sleep(DS_CONVERT_WAIT_MS);

    if (__ds_reset() != OPRT_OK) {
        PR_ERR("ds18b20: reset before read failed");
        return OPRT_COM_ERROR;
    }
    __ds_write_byte(DS_CMD_SKIP_ROM);
    __ds_write_byte(DS_CMD_READ_SCRATCH);
    for (i = 0; i < 9U; i++) {
        scratch[i] = __ds_read_byte();
    }

    raw = (int16_t)(((uint16_t)scratch[1] << 8) | scratch[0]);
    /* raw is 1/16 C; convert to 0.01 C: raw * 100 / 16 = raw * 25 / 4 */
    *temp_c_x100 = ((int32_t)raw * 25) / 4;

    PR_DEBUG("ds18b20 scratch: %02X %02X ... CRC=%02X raw=%d",
             scratch[0], scratch[1], scratch[8], (int)raw);
    return OPRT_OK;
}

/**
 * @brief Self-test init
 * @return OPRT_OK on success
 */
OPERATE_RET app_ds18b20_test_init(void)
{
    OPERATE_RET rt = app_ds18b20_init();
    if (rt != OPRT_OK) {
        PR_ERR("ds18b20 test: init failed %d", rt);
        return rt;
    }
    PR_NOTICE("ds18b20 test: sample every %u ms", (unsigned)APP_TEST_SLOW_INTERVAL_MS);
    return OPRT_OK;
}

/**
 * @brief Self-test tick: convert + print temperature
 * @return OPRT_OK on success
 */
OPERATE_RET app_ds18b20_test_once(void)
{
    static uint32_t s_last_ms = 0;
    uint32_t now = tal_system_get_millisecond();
    int32_t t_x100 = 0;
    OPERATE_RET rt = OPRT_OK;
    int32_t whole = 0;
    int32_t frac = 0;

    if ((s_last_ms != 0U) && ((uint32_t)(now - s_last_ms) < APP_TEST_SLOW_INTERVAL_MS)) {
        return OPRT_OK;
    }
    s_last_ms = now;

    rt = app_ds18b20_read_x100(&t_x100);
    if (rt != OPRT_OK) {
        PR_ERR("ds18b20: read failed %d", rt);
        return rt;
    }

    whole = t_x100 / 100;
    frac = t_x100 % 100;
    if (frac < 0) {
        frac = -frac;
    }
    PR_NOTICE("ds18b20: temperature=%d.%02d C", (int)whole, (int)frac);
    return OPRT_OK;
}

/**
 * @brief Self-test teardown
 * @return none
 */
void app_ds18b20_test_deinit(void)
{
    (void)app_ds18b20_deinit();
}
