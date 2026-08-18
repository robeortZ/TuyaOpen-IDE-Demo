/**
 * @file reset_netcfg.c
 * @brief Power-cycle 3 times (each boot within 5s) to reset bind / netcfg
 * @version 1.0
 * @date 2026-08-13
 * @copyright Copyright (c) Tuya Inc.
 *
 * @note Ported from apps/tuya_cloud/switch_demo/src/reset_netcfg.c
 */
#include "reset_netcfg.h"

#include "tal_api.h"
#include "tuya_iot.h"

/* ---------------------------------------------------------------------------
 * Macros
 * --------------------------------------------------------------------------- */
#define RESET_NETCNT_NAME "rst_cnt"
#define RESET_NETCNT_MAX  3
#define RESET_NETCNT_CLEAR_MS 5000

/* ---------------------------------------------------------------------------
 * Function implementations
 * --------------------------------------------------------------------------- */
/**
 * @brief Read power-cycle counter from KV
 * @param[out] count counter value
 * @return OPRT_OK on success
 */
static int reset_count_read(uint8_t *count)
{
    uint8_t *read_buf = NULL;
    size_t read_len = 0;
    OPERATE_RET rt = OPRT_OK;

    if (count == NULL) {
        return OPRT_INVALID_PARM;
    }

    rt = tal_kv_get(RESET_NETCNT_NAME, &read_buf, &read_len);
    if (rt != OPRT_OK) {
        *count = 0;
        return rt;
    }
    *count = (read_len > 0) ? read_buf[0] : 0;
    PR_DEBUG("reset count is %d", *count);
    if (read_buf != NULL) {
        tal_kv_free(read_buf);
    }
    return OPRT_OK;
}

/**
 * @brief Write power-cycle counter to KV
 * @param[in] count counter value
 * @return OPRT_OK on success
 */
static int reset_count_write(uint8_t count)
{
    PR_DEBUG("reset count write %d", count);
    return tal_kv_set(RESET_NETCNT_NAME, &count, 1);
}

/**
 * @brief Clear counter after stable boot window
 * @param[in] timer_id unused
 * @param[in] arg unused
 * @return none
 */
static void reset_netconfig_timer(TIMER_ID timer_id, void *arg)
{
    (void)timer_id;
    (void)arg;
    (void)reset_count_write(0);
    PR_DEBUG("reset cnt clear!");
}

/**
 * @brief Clear counter when IoT reset event fires
 * @param[in] data unused
 * @return OPRT_OK
 */
static OPERATE_RET __reset_netconfig_clear(void *data)
{
    (void)data;
    (void)reset_count_write(0);
    PR_DEBUG("reset cnt clear by reset event!");
    return OPRT_OK;
}

/**
 * @brief If counter >= 3, factory-reset IoT bind / netcfg
 * @return OPRT_OK on success
 */
int reset_netconfig_check(void)
{
    uint8_t rst_cnt = 0;

    (void)reset_count_read(&rst_cnt);
    if (rst_cnt < RESET_NETCNT_MAX) {
        return OPRT_OK;
    }

    (void)tal_event_subscribe(EVENT_RESET, "reset_netconfig", __reset_netconfig_clear, SUBSCRIBE_TYPE_NORMAL);

    PR_NOTICE("========================================");
    PR_NOTICE("iot: power-cycle x%d — factory reset bind/netcfg", RESET_NETCNT_MAX);
    PR_NOTICE("========================================");
    /* Clear stale STA credentials so device re-enters BLE/AP netcfg */
    (void)tal_kv_del("netinfo");
    (void)tuya_iot_reset(tuya_iot_client_get());

    return OPRT_OK;
}

/**
 * @brief Increment boot reset counter; arm 5s timer to clear it
 * @return OPRT_OK on success
 */
int reset_netconfig_start(void)
{
    uint8_t rst_cnt = 0;
    TIMER_ID rst_config_timer = NULL;

    (void)reset_count_read(&rst_cnt);
    rst_cnt++;
    (void)reset_count_write(rst_cnt);
    PR_NOTICE("iot: power-cycle count=%d/%d (reboot again within %ds to accumulate)",
              rst_cnt, RESET_NETCNT_MAX, RESET_NETCNT_CLEAR_MS / 1000);

    PR_DEBUG("start reset cnt clear timer!!!!!");
    if (tal_sw_timer_create(reset_netconfig_timer, NULL, &rst_config_timer) == OPRT_OK) {
        (void)tal_sw_timer_start(rst_config_timer, RESET_NETCNT_CLEAR_MS, TAL_TIMER_ONCE);
    }

    return OPRT_OK;
}
