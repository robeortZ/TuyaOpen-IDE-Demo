/**
 * @file reset_netcfg.c
 * @brief Network configuration reset helpers
 * @copyright Copyright (c) Tuya Inc.
 */
#include "reset_netcfg.h"
#include "tal_api.h"
#include "tuya_iot.h"

#define RESET_NETCNT_NAME "rst_cnt"
#define RESET_NETCNT_MAX  3

static int reset_count_read(uint8_t *count)
{
    uint8_t *read_buf = NULL;
    size_t read_len = 0;

    OPERATE_RET rt = tal_kv_get(RESET_NETCNT_NAME, &read_buf, &read_len);
    if (rt != OPRT_OK) {
        *count = 0;
        return OPRT_OK;
    }

    if (read_len > 0 && read_buf != NULL) {
        *count = read_buf[0];
    } else {
        *count = 0;
    }

    if (read_buf != NULL) {
        tal_kv_free(read_buf);
    }

    return OPRT_OK;
}

static int reset_count_write(uint8_t count)
{
  return tal_kv_set(RESET_NETCNT_NAME, &count, 1);
}

static void reset_netconfig_timer(TIMER_ID timer_id, void *arg)
{
    (void)timer_id;
    (void)arg;
    reset_count_write(0);
}

static OPERATE_RET __reset_netconfig_clear(void *data)
{
    (void)data;
    reset_count_write(0);
    return OPRT_OK;
}

int reset_netconfig_check(void)
{
    uint8_t rst_cnt = 0;

    reset_count_read(&rst_cnt);
    if (rst_cnt < RESET_NETCNT_MAX) {
        return OPRT_OK;
    }

    tal_event_subscribe(EVENT_RESET, "reset_netconfig", __reset_netconfig_clear, SUBSCRIBE_TYPE_NORMAL);
    tuya_iot_reset(tuya_iot_client_get());
    return OPRT_OK;
}

int reset_netconfig_start(void)
{
    uint8_t rst_cnt = 0;
    TIMER_ID rst_config_timer = NULL;

    reset_count_read(&rst_cnt);
    reset_count_write((uint8_t)(rst_cnt + 1));

    tal_sw_timer_create(reset_netconfig_timer, NULL, &rst_config_timer);
    if (rst_config_timer != NULL) {
        tal_sw_timer_start(rst_config_timer, 5000, TAL_TIMER_ONCE);
    }

    return OPRT_OK;
}
