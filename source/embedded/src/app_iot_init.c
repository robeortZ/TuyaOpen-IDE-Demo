/**
 * @file app_iot_init.c
 * @brief Tuya IoT + BLE/AP provisioning; DP1 controls board LED (lamp)
 * @version 1.0
 * @date 2026-08-13
 * @copyright Copyright (c) Tuya Inc.
 *
 * @note Parallel with peripheral demos: yield runs in its own thread.
 *       Switch DP id=1 (bool) drives TDL LED "led" (GPIO9 on tuya-t5ai-core).
 */
#include "app_iot_init.h"

#include "cJSON.h"
#include "netmgr.h"
#include "reset_netcfg.h"
#include "tal_api.h"
#include "tal_cli.h"
#include "tuya_authorize.h"
#include "tuya_config.h"
#include "tuya_iot.h"
#include "tuya_iot_dp.h"
#include "tdl_led_manage.h"

#include <ctype.h>
#include <string.h>

#if defined(ENABLE_WIFI) && (ENABLE_WIFI == 1)
#include "netconn_wifi.h"
#endif

#ifndef PROJECT_VERSION
#define PROJECT_VERSION "1.0.0"
#endif

#if defined(LED_NAME)
#define APP_IOT_LED_DEV_NAME LED_NAME
#else
#define APP_IOT_LED_DEV_NAME "led"
#endif

/* KV key for CLI-configurable product ID (overrides tuya_config.h after set) */
#define APP_IOT_KV_PID "app_product_id"
#define APP_IOT_PID_MIN_LEN 8
#define APP_IOT_PID_MAX_LEN MAX_LENGTH_PRODUCT_ID

/* ---------------------------------------------------------------------------
 * File scope variables
 * --------------------------------------------------------------------------- */
static tuya_iot_client_t s_client;
static tuya_iot_license_t s_license;
static THREAD_HANDLE s_iot_thread = NULL;
static TDL_LED_HANDLE_T s_led = NULL;
static uint8_t s_switch_on = 0;
static uint8_t s_iot_ready = 0;
static char s_pid_buf[APP_IOT_PID_MAX_LEN + 1];

/* ---------------------------------------------------------------------------
 * Function implementations
 * --------------------------------------------------------------------------- */
/**
 * @brief Apply LED on/off via TDL
 * @param[in] on 1=on, 0=off
 * @return OPRT_OK on success
 */
static OPERATE_RET __iot_led_apply(uint8_t on)
{
    if (s_led == NULL) {
        return OPRT_COM_ERROR;
    }
    return tdl_led_set_status(s_led, on ? TDL_LED_ON : TDL_LED_OFF);
}

/**
 * @brief Open board LED device for switch control
 * @return OPRT_OK on success
 */
static OPERATE_RET __iot_led_open(void)
{
    OPERATE_RET rt = OPRT_OK;

    s_led = tdl_led_find_dev(APP_IOT_LED_DEV_NAME);
    if (s_led == NULL) {
        PR_ERR("iot: LED '%s' not found (board_register_hardware?)", APP_IOT_LED_DEV_NAME);
        return OPRT_COM_ERROR;
    }
    rt = tdl_led_open(s_led);
    if (rt != OPRT_OK) {
        PR_ERR("iot: tdl_led_open failed %d", rt);
        s_led = NULL;
        return rt;
    }
    (void)__iot_led_apply(0);
    PR_NOTICE("iot: switch lamp on LED '%s' (board GPIO LED / 接灯到板载指示灯脚)",
              APP_IOT_LED_DEV_NAME);
    return OPRT_OK;
}

/**
 * @brief Set local switch / lamp state and optionally report to cloud
 * @param[in] on 1=on, 0=off
 * @param[in] report_cloud whether to report DP to cloud
 * @return OPRT_OK on success
 */
OPERATE_RET app_iot_switch_set(uint8_t on, uint8_t report_cloud)
{
    char json[32];
    OPERATE_RET rt = OPRT_OK;

    s_switch_on = on ? 1U : 0U;
    rt = __iot_led_apply(s_switch_on);
    PR_NOTICE("iot: switch %s", s_switch_on ? "ON" : "OFF");

    if (report_cloud && s_iot_ready) {
        snprintf(json, sizeof(json), "{\"%d\": %s}",
                 APP_IOT_DPID_SWITCH, s_switch_on ? "true" : "false");
        (void)tuya_iot_dp_report_json(tuya_iot_client_get(), json);
    }
    return rt;
}

/**
 * @brief Get current switch state
 * @return 1=on, 0=off
 */
uint8_t app_iot_switch_get(void)
{
    return s_switch_on;
}

/**
 * @brief Network link check for IoT keepalive
 * @return true if link up
 */
static bool __iot_network_check(void)
{
    netmgr_status_e status = NETMGR_LINK_DOWN;
    netmgr_conn_get(NETCONN_AUTO, NETCONN_CMD_STATUS, &status);
    return (status == NETMGR_LINK_DOWN) ? false : true;
}

/**
 * @brief Handle cloud DP / bind / reset events
 * @param[in] client iot client
 * @param[in] event event message
 * @return none
 */
static void __iot_event_handler(tuya_iot_client_t *client, tuya_event_msg_t *event)
{
    uint32_t index = 0;

    if ((client == NULL) || (event == NULL)) {
        return;
    }

    PR_DEBUG("iot event: %d(%s) heap=%d", event->id, EVENT_ID2STR(event->id),
             (int)tal_system_get_free_heap_size());

    switch (event->id) {
    case TUYA_EVENT_BIND_START:
        PR_NOTICE("iot: bind/netcfg start — use Tuya App to provision");
        break;

    case TUYA_EVENT_MQTT_CONNECTED:
        PR_NOTICE("iot: MQTT connected");
        /* Sync switch state to app after online */
        (void)app_iot_switch_set(s_switch_on, 1);
        break;

    case TUYA_EVENT_RESET:
        PR_NOTICE("iot: reset type=%d", (int)event->value.asInteger);
        break;

    case TUYA_EVENT_RESET_COMPLETE:
        PR_NOTICE("iot: reset complete, reboot");
        tal_system_reset();
        break;

    case TUYA_EVENT_DP_RECEIVE_OBJ: {
        dp_obj_recv_t *dpobj = event->value.dpobj;
        if (dpobj == NULL) {
            break;
        }
        for (index = 0; index < dpobj->dpscnt; index++) {
            dp_obj_t *dp = dpobj->dps + index;
            if ((dp->id == APP_IOT_DPID_SWITCH) && (dp->type == PROP_BOOL)) {
                (void)app_iot_switch_set(dp->value.dp_bool ? 1U : 0U, 0);
            } else {
                PR_DEBUG("iot: ignore dpid=%d type=%d", dp->id, dp->type);
            }
        }
        (void)tuya_iot_dp_obj_report(client, dpobj->devid, dpobj->dps, dpobj->dpscnt, 0);
    } break;

    default:
        break;
    }
}

/**
 * @brief IoT yield thread (keepalive + DP)
 * @param[in] arg unused
 * @return none
 */
static void __iot_yield_thread(void *arg)
{
    (void)arg;
    PR_NOTICE("iot: yield thread running (parallel with peripheral demos)");
    for (;;) {
        tuya_iot_yield(&s_client);
    }
}

/**
 * @brief Validate PID string (8..16 alnum)
 * @param[in] pid product id
 * @return OPRT_OK if valid
 */
static OPERATE_RET __iot_pid_validate(const char *pid)
{
    size_t len = 0;
    size_t i = 0;

    if (pid == NULL) {
        return OPRT_INVALID_PARM;
    }
    len = strlen(pid);
    if ((len < APP_IOT_PID_MIN_LEN) || (len > APP_IOT_PID_MAX_LEN)) {
        return OPRT_INVALID_PARM;
    }
    for (i = 0; i < len; i++) {
        if (!isalnum((unsigned char)pid[i])) {
            return OPRT_INVALID_PARM;
        }
    }
    return OPRT_OK;
}

/**
 * @brief Load PID from KV into s_pid_buf; fallback to TUYA_PRODUCT_ID
 * @return none
 */
static void __iot_pid_load(void)
{
    uint8_t *val = NULL;
    size_t len = 0;
    size_t copy_len = 0;

    memset(s_pid_buf, 0, sizeof(s_pid_buf));
    if ((tal_kv_get(APP_IOT_KV_PID, &val, &len) == OPRT_OK) && (val != NULL) && (len > 0)) {
        copy_len = (len > APP_IOT_PID_MAX_LEN) ? APP_IOT_PID_MAX_LEN : len;
        memcpy(s_pid_buf, val, copy_len);
        s_pid_buf[copy_len] = '\0';
        /* trim trailing non-printables from KV blob */
        while ((copy_len > 0) &&
               ((s_pid_buf[copy_len - 1] == '\0') || isspace((unsigned char)s_pid_buf[copy_len - 1]))) {
            s_pid_buf[--copy_len] = '\0';
        }
        tal_kv_free(val);
        if (__iot_pid_validate(s_pid_buf) == OPRT_OK) {
            PR_NOTICE("iot: PID from KV (CLI): %s", s_pid_buf);
            return;
        }
        PR_WARN("iot: invalid PID in KV, fallback to tuya_config.h");
        (void)tal_kv_del(APP_IOT_KV_PID);
    }

    snprintf(s_pid_buf, sizeof(s_pid_buf), "%s", TUYA_PRODUCT_ID);
    PR_NOTICE("iot: PID from tuya_config.h: %s (set via: pid <product_id>)", s_pid_buf);
}

/**
 * @brief Persist PID to KV
 * @param[in] pid product id
 * @return OPRT_OK on success
 */
static OPERATE_RET __iot_pid_save(const char *pid)
{
    size_t len = 0;

    if (__iot_pid_validate(pid) != OPRT_OK) {
        PR_ERR("pid: invalid, need %d..%d alphanumeric chars", APP_IOT_PID_MIN_LEN, APP_IOT_PID_MAX_LEN);
        return OPRT_INVALID_PARM;
    }
    len = strlen(pid);
    if (tal_kv_set(APP_IOT_KV_PID, (const uint8_t *)pid, len) != OPRT_OK) {
        PR_ERR("pid: tal_kv_set failed");
        return OPRT_COM_ERROR;
    }
    snprintf(s_pid_buf, sizeof(s_pid_buf), "%s", pid);
    return OPRT_OK;
}

/**
 * @brief CLI: switch on/off (local + report)
 * @param[in] argc argc
 * @param[in] argv argv
 * @return none
 */
static void __cli_switch(int argc, char *argv[])
{
    if (argc < 2) {
        PR_INFO("usage: switch <on|off|status>");
        return;
    }
    if (strcmp(argv[1], "on") == 0) {
        (void)app_iot_switch_set(1, 1);
    } else if (strcmp(argv[1], "off") == 0) {
        (void)app_iot_switch_set(0, 1);
    } else if (strcmp(argv[1], "status") == 0) {
        PR_NOTICE("switch is %s", app_iot_switch_get() ? "ON" : "OFF");
    } else {
        PR_INFO("usage: switch <on|off|status>");
    }
}

/**
 * @brief CLI: show / set / clear product ID (KV, reboot to apply)
 * @param[in] argc argc
 * @param[in] argv argv
 * @return none
 */
static void __cli_pid(int argc, char *argv[])
{
    if (argc < 2) {
        PR_NOTICE("PID=%s", s_pid_buf[0] != '\0' ? s_pid_buf : TUYA_PRODUCT_ID);
        PR_INFO("usage: pid                 — show current product id");
        PR_INFO("       pid <product_id>    — save to KV and reboot");
        PR_INFO("       pid clear           — delete KV, use tuya_config.h next boot");
        return;
    }

    if (strcmp(argv[1], "clear") == 0) {
        (void)tal_kv_del(APP_IOT_KV_PID);
        PR_NOTICE("pid: KV cleared, reboot to use tuya_config.h default");
        tal_system_sleep(300);
        tal_system_reset();
        return;
    }

    if (__iot_pid_save(argv[1]) != OPRT_OK) {
        return;
    }
    PR_NOTICE("pid: saved '%s'. Changing product usually needs iot_reset after reboot.", s_pid_buf);
    PR_NOTICE("pid: rebooting...");
    tal_system_sleep(500);
    tal_system_reset();
}

/**
 * @brief CLI: reset cloud / unbind and clear stale WiFi so App can rediscover
 * @param[in] argc unused
 * @param[in] argv unused
 * @return none
 */
static void __cli_iot_reset(int argc, char *argv[])
{
    (void)argc;
    (void)argv;
    if (!s_iot_ready) {
        PR_ERR("iot not ready");
        return;
    }
    /* Drop old STA credentials (e.g. SSID UED) so we re-enter netcfg after reboot */
    (void)tal_kv_del("netinfo");
    PR_NOTICE("iot_reset: clearing bind + WiFi, App can rediscover after reboot");
    (void)tuya_iot_reset(tuya_iot_client_get());
}

static cli_cmd_t s_iot_cmds[] = {
    {.name = "switch", .help = "switch on|off|status — App灯/板载LED", .func = __cli_switch},
    {.name = "pid", .help = "pid [|<id>|clear] — 查看/设置产品PID(KV)", .func = __cli_pid},
    {.name = "iot_reset", .help = "解除绑定并重置配网", .func = __cli_iot_reset},
};

/**
 * @brief Initialize cloud, netcfg, switch LED, and start IoT yield thread
 * @return OPRT_OK on success
 */
OPERATE_RET app_iot_init(void)
{
    OPERATE_RET rt = OPRT_OK;
    netmgr_type_e net_type = 0;
    THREAD_CFG_T thrd = {0};

    if (s_iot_ready) {
        return OPRT_OK;
    }

    cJSON_InitHooks(&(cJSON_Hooks){.malloc_fn = tal_malloc, .free_fn = tal_free});

    rt = tal_kv_init(&(tal_kv_cfg_t){
        .seed = "vmlkasdh93dlvlcy",
        .key = "dflfuap134ddlduq",
    });
    if (rt != OPRT_OK) {
        PR_ERR("iot: tal_kv_init failed %d", rt);
        return rt;
    }

    /* Count rapid power-cycles; 3 boots within 5s each → reset_netconfig_check */
    (void)reset_netconfig_start();

#if !defined(PLATFORM_UBUNTU) || (PLATFORM_UBUNTU == 0)
    (void)tuya_authorize_init();
#endif
    (void)tal_cli_cmd_register(s_iot_cmds, (uint8_t)(sizeof(s_iot_cmds) / sizeof(s_iot_cmds[0])));

    (void)__iot_led_open();

    if (tuya_authorize_read(&s_license) != OPRT_OK) {
        s_license.uuid = TUYA_OPENSDK_UUID;
        s_license.authkey = TUYA_OPENSDK_AUTHKEY;
        PR_WARN("iot: using tuya_config.h UUID/AuthKey — replace or CLI: auth <uuid> <authkey>");
        PR_WARN("iot: https://platform.tuya.com/purchase/index?type=6");
    }

    __iot_pid_load();
    if (__iot_pid_validate(s_pid_buf) != OPRT_OK) {
        PR_ERR("iot: invalid PID '%s' — set via CLI: pid <product_id>", s_pid_buf);
        return OPRT_INVALID_PARM;
    }

    rt = tuya_iot_init(&s_client, &(const tuya_iot_config_t){
                                      .software_ver = PROJECT_VERSION,
                                      .productkey = s_pid_buf,
                                      .uuid = s_license.uuid,
                                      .authkey = s_license.authkey,
                                      .event_handler = __iot_event_handler,
                                      .network_check = __iot_network_check,
                                  });
    if (rt != OPRT_OK) {
        PR_ERR("iot: tuya_iot_init failed %d", rt);
        return rt;
    }

#if defined(ENABLE_WIFI) && (ENABLE_WIFI == 1)
    net_type |= NETCONN_WIFI;
#endif
    rt = netmgr_init(net_type);
    if (rt != OPRT_OK) {
        PR_ERR("iot: netmgr_init failed %d", rt);
        return rt;
    }

#if defined(ENABLE_WIFI) && (ENABLE_WIFI == 1)
    (void)netmgr_conn_set(NETCONN_WIFI, NETCONN_CMD_NETCFG,
                          &(netcfg_args_t){.type = NETCFG_TUYA_BLE | NETCFG_TUYA_WIFI_AP});
#endif

    rt = tuya_iot_start(&s_client);
    if (rt != OPRT_OK) {
        PR_ERR("iot: tuya_iot_start failed %d", rt);
        return rt;
    }

    /* If power-cycled 3 times quickly → unbind + clear WiFi (same as switch_demo) */
    (void)reset_netconfig_check();

    thrd.stackDepth = 1024 * 6;
    thrd.priority = THREAD_PRIO_2;
    thrd.thrdname = "iot_yield";
    rt = tal_thread_create_and_start(&s_iot_thread, NULL, NULL, __iot_yield_thread, NULL, &thrd);
    if (rt != OPRT_OK) {
        PR_ERR("iot: yield thread failed %d", rt);
        return rt;
    }

    s_iot_ready = 1;
    PR_NOTICE("iot_init ok — BLE/AP netcfg + DP%d switch (parallel demos OK)", APP_IOT_DPID_SWITCH);
    PR_NOTICE("iot: PID=%s  (CLI: pid <id> / pid / pid clear)", s_pid_buf);

    /*
     * Activated device reconnects WiFi; it does NOT advertise as a new device.
     * App "add device" scan will fail until iot_reset.
     */
    if (tuya_iot_activated(&s_client)) {
        PR_NOTICE("========================================");
        PR_NOTICE("iot: device ALREADY BOUND (is_activated)");
        PR_NOTICE("iot: App cannot discover/add until unbind");
        PR_NOTICE("iot: >>> serial: iot_reset  OR  power-cycle x3 (within 5s) <<<");
        PR_NOTICE("========================================");
    } else {
        PR_NOTICE("iot: unbound — waiting for Tuya App BLE/AP netcfg");
    }
    return OPRT_OK;
}
