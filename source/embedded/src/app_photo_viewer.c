/**
 * @file app_photo_viewer.c
 * @brief JPEG photo viewer entry point for the T5AI 3.5" LCD.
 *
 * Spawns the worker thread, initialises the shared display engine, then runs the
 * slideshow loop of the image source selected by PHOTO_SOURCE (SD card or
 * internal flash). The two storage backends live in app_photo_sdcard.c and
 * app_photo_flash.c; this file only dispatches to the chosen one.
 *
 * @version 2.0
 * @date 2026-06-24
 * @copyright Copyright (c) Tuya Inc.
 */

/* ---------------------------------------------------------------------------
 * Includes
 * --------------------------------------------------------------------------- */
#include "app_photo_viewer.h"
#include "app_photo_engine.h"
#include "tal_api.h"

/* ---------------------------------------------------------------------------
 * Macros
 * --------------------------------------------------------------------------- */
#define PHOTO_TASK_STACK_SIZE     (8 * 1024)
#define PHOTO_TASK_PRIORITY       THREAD_PRIO_2

/* ---------------------------------------------------------------------------
 * File scope variables
 * --------------------------------------------------------------------------- */
static THREAD_HANDLE s_photo_thrd = NULL;

/* ---------------------------------------------------------------------------
 * Forward declarations (storage backends, defined in their own source files)
 * --------------------------------------------------------------------------- */
extern void app_photo_sdcard_loop(void);
extern void app_photo_flash_loop(void);

/* ---------------------------------------------------------------------------
 * Function implementations
 * --------------------------------------------------------------------------- */
/**
 * @brief Photo viewer worker thread: init display, then run the selected source loop.
 * @param[in] arg unused
 * @return none
 */
static void __photo_task(void *arg)
{
    (void)arg;

    if (app_photo_engine_display_init() != OPRT_OK) {
        PR_ERR("display init failed, photo viewer aborted");
        s_photo_thrd = NULL;
        return;
    }

#if (PHOTO_SOURCE == PHOTO_SOURCE_FLASH)
    PR_NOTICE("photo source: INTERNAL FLASH (LittleFS @0x6cb000)");
    app_photo_flash_loop();
#else
    PR_NOTICE("photo source: SD CARD");
    app_photo_sdcard_loop();
#endif

    /* The source loops never return; this is only reached on a fatal exit. */
    s_photo_thrd = NULL;
}

/**
 * @brief Start the JPEG photo viewer.
 * @return OPRT_OK on success, error code otherwise
 */
OPERATE_RET app_photo_viewer_init(void)
{
    THREAD_CFG_T thrd_param = {0};
    thrd_param.stackDepth = PHOTO_TASK_STACK_SIZE;
    thrd_param.priority = PHOTO_TASK_PRIORITY;
    thrd_param.thrdname = "photo_viewer";

    return tal_thread_create_and_start(&s_photo_thrd, NULL, NULL,
                                       __photo_task, NULL, &thrd_param);
}
