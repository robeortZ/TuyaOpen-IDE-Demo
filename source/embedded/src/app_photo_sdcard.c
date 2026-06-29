/**
 * @file app_photo_sdcard.c
 * @brief SD-card storage backend for the photo viewer.
 *
 * Mounts the SD card via FATFS (DEV_SDCARD) and feeds its root directory to the
 * shared photo engine as an endless slideshow. Selected at build time with
 * PHOTO_SOURCE == PHOTO_SOURCE_SDCARD (see app_photo_viewer.h).
 *
 * @version 1.0
 * @date 2026-06-24
 * @copyright Copyright (c) Tuya Inc.
 */

/* ---------------------------------------------------------------------------
 * Includes
 * --------------------------------------------------------------------------- */
#include "app_photo_engine.h"
#include "tal_api.h"
#include "tkl_fs.h"

/* ---------------------------------------------------------------------------
 * Macros
 * --------------------------------------------------------------------------- */
#define PHOTO_SDCARD_MOUNT_PATH   "/sdcard"
#define PHOTO_MOUNT_RETRY_MS      3000

/* ---------------------------------------------------------------------------
 * Function implementations
 * --------------------------------------------------------------------------- */
/**
 * @brief SD-card slideshow loop (never returns).
 *
 * Mounts the SD card (retrying until it succeeds), then repeatedly scans the
 * card root and displays every JPEG found.
 *
 * @return none
 * @note Display must already be initialised. Not for interrupt context.
 */
void app_photo_sdcard_loop(void)
{
    while (tkl_fs_mount(PHOTO_SDCARD_MOUNT_PATH, DEV_SDCARD) != 0) {
        PR_ERR("mount SD card failed, retry in %d ms", PHOTO_MOUNT_RETRY_MS);
        tal_system_sleep(PHOTO_MOUNT_RETRY_MS);
    }
    PR_NOTICE("SD card mounted on %s", PHOTO_SDCARD_MOUNT_PATH);

    while (1) {
        uint32_t shown = app_photo_engine_scan_dir(PHOTO_SDCARD_MOUNT_PATH);
        if (shown == 0) {
            PR_WARN("no JPEG found on %s, retry in %d ms",
                    PHOTO_SDCARD_MOUNT_PATH, PHOTO_SLIDE_INTERVAL_MS);
            tal_system_sleep(PHOTO_SLIDE_INTERVAL_MS);
        }
    }
}
