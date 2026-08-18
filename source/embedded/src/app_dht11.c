/**
 * @file app_dht11.c
 * @brief DHT11 single-wire driver on GPIO2 (HW timer for bit timing)
 * @version 1.3
 * @date 2026-08-13
 * @copyright Copyright (c) Tuya Inc.
 */
#include "app_dht11.h"
#include "app_periph_config.h"

#include "tal_api.h"
#include "tkl_gpio.h"
#include "tkl_timer.h"

/* ---------------------------------------------------------------------------
 * Macros
 * --------------------------------------------------------------------------- */
#define DHT11_PIN              TUYA_GPIO_NUM_2
#define DHT11_TIMER            TUYA_TIMER_NUM_0
#define DHT11_START_LOW_MS     25U
#define DHT11_RELEASE_US       30U
#define DHT11_TIMEOUT_US       200U
#define DHT11_BIT_SAMPLE_US    40U
#define DHT11_DATA_BYTES       5U

/* ---------------------------------------------------------------------------
 * File scope variables
 * --------------------------------------------------------------------------- */
static uint8_t s_dht11_ready = 0;

/* ---------------------------------------------------------------------------
 * Function implementations
 * --------------------------------------------------------------------------- */
/**
 * @brief Read free-running hardware timer in microseconds
 * @return current timer value in us
 */
static uint32_t __dht11_now_us(void)
{
    uint32_t us = 0;
    (void)tkl_timer_get(DHT11_TIMER, &us);
    return us;
}

/**
 * @brief Busy-wait using hardware timer
 * @param[in] us delay in microseconds
 * @return none
 */
static void __dht11_delay_us(uint32_t us)
{
    uint32_t start = __dht11_now_us();
    while ((uint32_t)(__dht11_now_us() - start) < us) {
    }
}

/**
 * @brief Configure DHT11 pin as push-pull output
 * @param[in] level initial output level
 * @return OPRT_OK on success
 */
static OPERATE_RET __dht11_set_output(TUYA_GPIO_LEVEL_E level)
{
    TUYA_GPIO_BASE_CFG_T cfg = {
        .mode = TUYA_GPIO_PUSH_PULL,
        .direct = TUYA_GPIO_OUTPUT,
        .level = level,
    };
    return tkl_gpio_init(DHT11_PIN, &cfg);
}

/**
 * @brief Configure DHT11 pin as input with pull-up (bus release)
 * @return OPRT_OK on success
 */
static OPERATE_RET __dht11_set_input(void)
{
    TUYA_GPIO_BASE_CFG_T cfg = {
        .mode = TUYA_GPIO_PULLUP,
        .direct = TUYA_GPIO_INPUT,
        .level = TUYA_GPIO_LEVEL_HIGH,
    };
    return tkl_gpio_init(DHT11_PIN, &cfg);
}

/**
 * @brief Wait until pin reaches expected level or timeout
 * @param[in] expect expected level
 * @param[in] timeout_us timeout in microseconds
 * @return OPRT_OK if level seen, OPRT_COM_ERROR on timeout
 */
static OPERATE_RET __dht11_wait_level(TUYA_GPIO_LEVEL_E expect, uint32_t timeout_us)
{
    TUYA_GPIO_LEVEL_E level = TUYA_GPIO_LEVEL_LOW;
    uint32_t start = __dht11_now_us();

    while ((uint32_t)(__dht11_now_us() - start) < timeout_us) {
        if (tkl_gpio_read(DHT11_PIN, &level) != OPRT_OK) {
            return OPRT_COM_ERROR;
        }
        if (level == expect) {
            return OPRT_OK;
        }
    }
    return OPRT_COM_ERROR;
}

/**
 * @brief Initialize DHT11 data pin and free-running timer
 * @return OPRT_OK on success
 */
OPERATE_RET app_dht11_init(void)
{
    OPERATE_RET rt = OPRT_OK;
    TUYA_TIMER_BASE_CFG_T tcfg = {
        .mode = TUYA_TIMER_MODE_PERIOD,
        .cb = NULL,
        .args = NULL,
    };

    if (s_dht11_ready) {
        return OPRT_OK;
    }

    rt = tkl_timer_init(DHT11_TIMER, &tcfg);
    if (rt != OPRT_OK) {
        PR_ERR("dht11: timer init failed %d", rt);
        return rt;
    }
    rt = tkl_timer_start(DHT11_TIMER, 0xFFFFFFFFUL);
    if (rt != OPRT_OK) {
        PR_ERR("dht11: timer start failed %d", rt);
        (void)tkl_timer_deinit(DHT11_TIMER);
        return rt;
    }

    rt = __dht11_set_input();
    if (rt != OPRT_OK) {
        PR_ERR("dht11: gpio init failed %d", rt);
        (void)tkl_timer_stop(DHT11_TIMER);
        (void)tkl_timer_deinit(DHT11_TIMER);
        return rt;
    }

    s_dht11_ready = 1;
    PR_NOTICE("dht11: ready on GPIO%d (timer%d)", (int)DHT11_PIN, (int)DHT11_TIMER);
    return OPRT_OK;
}

/**
 * @brief Deinitialize DHT11 and release GPIO + timer
 * @return OPRT_OK on success
 */
OPERATE_RET app_dht11_deinit(void)
{
    if (!s_dht11_ready) {
        return OPRT_OK;
    }

    (void)tkl_timer_stop(DHT11_TIMER);
    (void)tkl_timer_deinit(DHT11_TIMER);
    (void)tkl_gpio_deinit(DHT11_PIN);
    s_dht11_ready = 0;
    PR_NOTICE("dht11: deinit, GPIO%d + timer%d released", (int)DHT11_PIN, (int)DHT11_TIMER);
    return OPRT_OK;
}

/**
 * @brief Read one DHT11 sample
 * @param[out] data humidity and temperature
 * @return OPRT_OK on success, OPRT_COM_ERROR on timeout/checksum failure
 * @note Interval between calls should be >= 2 seconds
 */
OPERATE_RET app_dht11_read(APP_DHT11_DATA_T *data)
{
    uint8_t bytes[DHT11_DATA_BYTES] = {0};
    uint8_t i = 0;
    TUYA_GPIO_LEVEL_E level = TUYA_GPIO_LEVEL_LOW;
    OPERATE_RET rt = OPRT_OK;

    if (data == NULL) {
        return OPRT_INVALID_PARM;
    }
    if (!s_dht11_ready) {
        return OPRT_COM_ERROR;
    }

    rt = __dht11_set_output(TUYA_GPIO_LEVEL_LOW);
    if (rt != OPRT_OK) {
        return rt;
    }
    tal_system_sleep(DHT11_START_LOW_MS);
    rt = __dht11_set_input();
    if (rt != OPRT_OK) {
        return rt;
    }
    __dht11_delay_us(DHT11_RELEASE_US);

    TAL_ENTER_CRITICAL();

    if (__dht11_wait_level(TUYA_GPIO_LEVEL_LOW, DHT11_TIMEOUT_US) != OPRT_OK) {
        TAL_EXIT_CRITICAL();
        PR_ERR("dht11: no response (low)");
        return OPRT_COM_ERROR;
    }
    if (__dht11_wait_level(TUYA_GPIO_LEVEL_HIGH, DHT11_TIMEOUT_US) != OPRT_OK) {
        TAL_EXIT_CRITICAL();
        PR_ERR("dht11: no response (high)");
        return OPRT_COM_ERROR;
    }
    if (__dht11_wait_level(TUYA_GPIO_LEVEL_LOW, DHT11_TIMEOUT_US) != OPRT_OK) {
        TAL_EXIT_CRITICAL();
        PR_ERR("dht11: response end timeout");
        return OPRT_COM_ERROR;
    }

    for (i = 0; i < 40; i++) {
        if (__dht11_wait_level(TUYA_GPIO_LEVEL_HIGH, DHT11_TIMEOUT_US) != OPRT_OK) {
            TAL_EXIT_CRITICAL();
            PR_ERR("dht11: bit %u rise timeout", (unsigned)i);
            return OPRT_COM_ERROR;
        }
        __dht11_delay_us(DHT11_BIT_SAMPLE_US);
        if (tkl_gpio_read(DHT11_PIN, &level) != OPRT_OK) {
            TAL_EXIT_CRITICAL();
            return OPRT_COM_ERROR;
        }
        bytes[i / 8U] <<= 1;
        if (level == TUYA_GPIO_LEVEL_HIGH) {
            bytes[i / 8U] |= 1U;
            if (__dht11_wait_level(TUYA_GPIO_LEVEL_LOW, DHT11_TIMEOUT_US) != OPRT_OK) {
                TAL_EXIT_CRITICAL();
                PR_ERR("dht11: bit %u fall timeout", (unsigned)i);
                return OPRT_COM_ERROR;
            }
        }
    }

    TAL_EXIT_CRITICAL();

    PR_DEBUG("dht11 raw: %02X %02X %02X %02X %02X",
             bytes[0], bytes[1], bytes[2], bytes[3], bytes[4]);

    if ((bytes[0] | bytes[1] | bytes[2] | bytes[3] | bytes[4]) == 0) {
        PR_ERR("dht11: all-zero frame (timing/wiring)");
        return OPRT_COM_ERROR;
    }
    if (((bytes[0] + bytes[1] + bytes[2] + bytes[3]) & 0xFFU) != bytes[4]) {
        PR_ERR("dht11: checksum error");
        return OPRT_COM_ERROR;
    }
    if (bytes[0] > 90U || bytes[2] > 60U) {
        PR_ERR("dht11: out of range H=%u T=%u", (unsigned)bytes[0], (unsigned)bytes[2]);
        return OPRT_COM_ERROR;
    }

    data->humidity = bytes[0];
    data->temperature = bytes[2];
    return OPRT_OK;
}

/**
 * @brief Self-test init
 * @return OPRT_OK on success
 */
OPERATE_RET app_dht11_test_init(void)
{
    OPERATE_RET rt = app_dht11_init();
    if (rt != OPRT_OK) {
        PR_ERR("dht11 test: init failed %d", rt);
        return rt;
    }
    tal_system_sleep(1500);
    PR_NOTICE("dht11 test: init ok, sample every %u ms",
              (unsigned)APP_TEST_SLOW_INTERVAL_MS);
    return OPRT_OK;
}

/**
 * @brief Self-test one sample: read + print logs
 * @return OPRT_OK on success
 */
OPERATE_RET app_dht11_test_once(void)
{
    static uint32_t s_last_ms = 0;
    uint32_t now = tal_system_get_millisecond();
    APP_DHT11_DATA_T sample = {0};
    OPERATE_RET rt = OPRT_OK;

    if ((s_last_ms != 0U) && ((uint32_t)(now - s_last_ms) < APP_TEST_SLOW_INTERVAL_MS)) {
        return OPRT_OK;
    }
    s_last_ms = now;

    rt = app_dht11_read(&sample);
    if (rt == OPRT_OK) {
        PR_NOTICE("DHT11: humidity=%u RH, temperature=%u C",
                  (unsigned)sample.humidity, (unsigned)sample.temperature);
    } else {
        PR_ERR("DHT11 read failed: %d", rt);
    }
    return rt;
}

/**
 * @brief Self-test teardown: release resources
 * @return none
 */
void app_dht11_test_deinit(void)
{
    (void)app_dht11_deinit();
}
