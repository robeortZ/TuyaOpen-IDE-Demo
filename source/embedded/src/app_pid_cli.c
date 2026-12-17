/**
 * @file app_pid_cli.c
 * @brief Serial CLI command to get/set/reset Product ID (PID) in KV.
 *        Modifying PID triggers tuya_iot_reset() so the device re-provisions cleanly.
 */

#include "app_pid_cli.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "tal_api.h"
#include "tal_cli.h"
#include "tal_kv.h"
#include "tuya_config.h"
#include "tuya_iot.h"

#define APP_PID_KV_KEY      "app_custom_pid"
#define APP_PID_MIN_LEN     8
#define APP_PID_MAX_LEN     31

static char sg_active_pid[APP_PID_MAX_LEN + 1] = {0};
static bool sg_pid_loaded = false;

static bool __is_valid_pid(const char *pid)
{
    if (pid == NULL) {
        return false;
    }
    size_t len = strlen(pid);
    if (len < APP_PID_MIN_LEN || len > APP_PID_MAX_LEN) {
        return false;
    }
    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char)pid[i];
        if (!isalnum(c) && c != '_' && c != '-') {
            return false;
        }
    }
    return true;
}

const char *app_pid_get_active(char *out_pid, size_t out_size)
{
    if (!sg_pid_loaded) {
        uint8_t *val = NULL;
        size_t len = 0;
        memset(sg_active_pid, 0, sizeof(sg_active_pid));

        if (tal_kv_get(APP_PID_KV_KEY, &val, &len) == OPRT_OK && val != NULL && len > 0) {
            size_t copy_len = (len < APP_PID_MAX_LEN) ? len : APP_PID_MAX_LEN;
            memcpy(sg_active_pid, val, copy_len);
            sg_active_pid[copy_len] = '\0';
            tal_kv_free(val);
            if (!__is_valid_pid(sg_active_pid)) {
                sg_active_pid[0] = '\0';
            }
        }

        if (sg_active_pid[0] == '\0') {
            snprintf(sg_active_pid, sizeof(sg_active_pid), "%s", TUYA_PRODUCT_ID);
        }
        sg_pid_loaded = true;
        PR_NOTICE("[pid_cli] Active PID: %s (default: %s)", sg_active_pid, TUYA_PRODUCT_ID);
    }

    if (out_pid != NULL && out_size > 0) {
        snprintf(out_pid, out_size, "%s", sg_active_pid);
    }
    return sg_active_pid;
}

static void __trigger_reset_reprovision(void)
{
    tuya_iot_client_t *client = tuya_iot_client_get();
    if (client != NULL) {
        PR_NOTICE("[pid_cli] PID updated, resetting device for re-provisioning...");
        tuya_iot_reset(client);
    } else {
        tal_system_reset();
    }
}

static void __cli_pid_cb(int argc, char *argv[])
{
    char buf[128] = {0};

    if (argc < 2 || strcmp(argv[1], "get") == 0) {
        const char *pid = app_pid_get_active(NULL, 0);
        snprintf(buf, sizeof(buf), "Current PID: %s (default: %s)\r\n", pid, TUYA_PRODUCT_ID);
        tal_cli_echo(buf);
        return;
    }

    if (strcmp(argv[1], "set") == 0) {
        if (argc < 3 || !__is_valid_pid(argv[2])) {
            tal_cli_echo("Usage: pid set <new_pid> (8-31 alphanumeric/_/- chars)\r\n");
            return;
        }

        const char *new_pid = argv[2];
        OPERATE_RET rt = tal_kv_set(APP_PID_KV_KEY, (const uint8_t *)new_pid, strlen(new_pid));
        if (rt != OPRT_OK) {
            snprintf(buf, sizeof(buf), "Failed to save PID to KV, err=%d\r\n", rt);
            tal_cli_echo(buf);
            return;
        }

        snprintf(sg_active_pid, sizeof(sg_active_pid), "%s", new_pid);
        sg_pid_loaded = true;

        snprintf(buf, sizeof(buf), "PID updated to %s. Resetting device to re-pair...\r\n", new_pid);
        tal_cli_echo(buf);
        __trigger_reset_reprovision();
        return;
    }

    if (strcmp(argv[1], "reset") == 0) {
        tal_kv_del(APP_PID_KV_KEY);
        snprintf(sg_active_pid, sizeof(sg_active_pid), "%s", TUYA_PRODUCT_ID);
        sg_pid_loaded = true;
        snprintf(buf, sizeof(buf), "PID restored to default (%s). Resetting device to re-pair...\r\n", TUYA_PRODUCT_ID);
        tal_cli_echo(buf);
        __trigger_reset_reprovision();
        return;
    }

    tal_cli_echo("Usage:\r\n  pid get\r\n  pid set <new_pid>\r\n  pid reset\r\n");
}

static const cli_cmd_t sg_pid_cli_cmds[] = {
    {
        .name = "pid",
        .help = "Get/Set/Reset Product ID (pid get | pid set <new_pid> | pid reset)",
        .func = __cli_pid_cb,
    },
};

OPERATE_RET app_pid_cli_init(void)
{
    app_pid_get_active(NULL, 0);
    return tal_cli_cmd_register(sg_pid_cli_cmds, sizeof(sg_pid_cli_cmds) / sizeof(sg_pid_cli_cmds[0]));
}
