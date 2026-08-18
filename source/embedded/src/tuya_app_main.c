/**
 * @file tuya_app_main.c
 * @brief Application entry — IoT netcfg + serial CLI peripheral demos
 * @version 1.4
 * @date 2026-08-13
 * @copyright Copyright (c) Tuya Inc.
 *
 * @note IoT (app_iot_init) runs in a yield thread; demos via CLI stay parallel.
 *       Runtime: `demo list` / `example_*` / `demo stop` / `switch on|off`
 */
#include "tal_api.h"
#include "tkl_output.h"
#include "tal_cli.h"
#include "board_com_api.h"
#include "usr_board.h"

#include "app_periph_config.h"
#include "app_demo_cli.h"
#include "app_iot_init.h"

/* ---------------------------------------------------------------------------
 * Function implementations
 * --------------------------------------------------------------------------- */
/**
 * @brief Application main logic
 * @return none
 */
static void user_main(void)
{
    tal_log_init(TAL_LOG_LEVEL_DEBUG, 4096, (TAL_LOG_OUTPUT_CB)tkl_log_output);
    tal_sw_timer_init();
    tal_workq_init();

    board_register_hardware();
    (void)usr_register_hardware();

#if !defined(PLATFORM_UBUNTU) || (PLATFORM_UBUNTU == 0)
    (void)tal_cli_init();
#endif
    /* Cloud + BLE/AP netcfg + DP1 switch — independent of demo start/stop */
    (void)app_iot_init();
    (void)app_demo_cli_init();

    while (1) {
        app_demo_cli_poll();
        tal_system_sleep(APP_TEST_LOOP_INTERVAL_MS);
    }
}

#if OPERATING_SYSTEM == SYSTEM_LINUX
/**
 * @brief Linux entry
 * @param[in] argc argument count
 * @param[in] argv argument vector
 * @return none
 */
void main(int argc, char *argv[])
{
    (void)argc;
    (void)argv;
    user_main();
}
#else

static THREAD_HANDLE ty_app_thread = NULL;

/**
 * @brief App thread entry
 * @param[in] arg unused
 * @return none
 */
static void tuya_app_thread(void *arg)
{
    (void)arg;
    user_main();
    tal_thread_delete(ty_app_thread);
    ty_app_thread = NULL;
}

/**
 * @brief TuyaOpen application entry
 * @return none
 */
void tuya_app_main(void)
{
    THREAD_CFG_T thrd_param = {0};

    thrd_param.stackDepth = 1024 * 8;
    thrd_param.priority = THREAD_PRIO_1;
    thrd_param.thrdname = "tuya_app_main";
    tal_thread_create_and_start(&ty_app_thread, NULL, NULL, tuya_app_thread, NULL, &thrd_param);
}
#endif
