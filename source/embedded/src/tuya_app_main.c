/**
 * @file tuya_app_main.c
 * @brief Application entry: board, LVGL and UI prototype
 * @version 0.1
 * @date 2026-08-14
 * @copyright Copyright (c) Tuya Inc.
 */
#include "tal_api.h"
#include "tkl_output.h"
#include "board_com_api.h"
#include "lv_vendor.h"
#include "app_ui.h"
#include "app_tools.h"
#include <string.h>

/**
 * @brief Initialize log, display, UI and real tools
 * @return none
 */
static void user_main(void)
{
    tal_log_init(TAL_LOG_LEVEL_DEBUG, 4096, (TAL_LOG_OUTPUT_CB)tkl_log_output);
    PR_NOTICE("Application information:");
    PR_NOTICE("Project name:        %s", PROJECT_NAME);
    PR_NOTICE("App version:         %s", PROJECT_VERSION);
    PR_NOTICE("Compile time:        %s", __DATE__);
    tal_sw_timer_init();
    tal_workq_init();
    board_register_hardware();
    lv_vendor_init(DISPLAY_NAME);
    lv_vendor_disp_lock();
    app_ui_init();
    lv_vendor_disp_unlock();
    app_tools_init();
    lv_vendor_start(5, 1024 * 8);
}

#if OPERATING_SYSTEM == SYSTEM_LINUX
void main(int argc, char *argv[])
{
    (void)argc;
    (void)argv;
    user_main();
    while (1) {
        tal_system_sleep(500);
    }
}
#else
static THREAD_HANDLE ty_app_thread = NULL;

/**
 * @brief Application thread wrapper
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
 * @brief TuyaOpen firmware entry
 * @return none
 */
void tuya_app_main(void)
{
    THREAD_CFG_T thrd_param;
    memset(&thrd_param, 0, sizeof(THREAD_CFG_T));
    thrd_param.stackDepth = 1024 * 8;
    thrd_param.priority = THREAD_PRIO_1;
    thrd_param.thrdname = "tuya_app_main";
    tal_thread_create_and_start(&ty_app_thread, NULL, NULL, tuya_app_thread, NULL, &thrd_param);
}
#endif
