/**
 * @file app_photo_viewer.h
 * @brief JPEG photo viewer for the T5AI 3.5" LCD, switchable between SD card and
 *        internal flash as the image source.
 * @version 2.0
 * @date 2026-06-24
 * @copyright Copyright (c) Tuya Inc.
 */
#ifndef __APP_PHOTO_VIEWER_H__
#define __APP_PHOTO_VIEWER_H__

#ifdef __cplusplus
extern "C" {
#endif

#include "tuya_cloud_types.h"

/* ---------------------------------------------------------------------------
 * Macros
 * --------------------------------------------------------------------------- */
/* Image source selection. */
#define PHOTO_SOURCE_SDCARD   0   /* read *.jpg from the SD card (FATFS)            */
#define PHOTO_SOURCE_FLASH    1   /* read *.jpg from internal flash (LittleFS @0x6cb000) */

/* Switch the active image source here (or override via compiler -D). */
#ifndef PHOTO_SOURCE
#define PHOTO_SOURCE          PHOTO_SOURCE_FLASH
#endif

/* Internal-flash access mode (only used when PHOTO_SOURCE == PHOTO_SOURCE_FLASH). */
#define PHOTO_FLASH_MODE_RAW  0   /* raw tkl_flash_read of a custom "PHTO" index image */
#define PHOTO_FLASH_MODE_LFS  1   /* mount LittleFS at 0x6cb000 via bk_lfs_mount, read files */

/*
 * Default is RAW: the SDK ships two conflicting littlefs copies whose duplicate
 * symbols collide at link time, so the runtime bk_lfs_mount() cannot reliably
 * read a host-packed image (it reports "Corrupted dir pair" even though the
 * flash bytes are verified byte-perfect). RAW reads via tkl_flash_read() have no
 * such dependency and are proven to work. Set to PHOTO_FLASH_MODE_LFS only if a
 * future SDK resolves the dual-littlefs collision.
 */
#ifndef PHOTO_FLASH_MODE
#define PHOTO_FLASH_MODE      PHOTO_FLASH_MODE_LFS
#endif

/* ---------------------------------------------------------------------------
 * Function declarations
 * --------------------------------------------------------------------------- */
/**
 * @brief Start the JPEG photo viewer.
 *
 * Spawns a worker thread that opens the 3.5" display and cycles through every
 * *.jpg / *.jpeg file found on the active source (SD card or internal flash,
 * chosen by PHOTO_SOURCE), decoding each to RGB565 and flushing it to the screen.
 *
 * @return OPRT_OK on success, error code otherwise.
 * @note Call after board_register_hardware(). Not for interrupt context.
 */
OPERATE_RET app_photo_viewer_init(void);

#ifdef __cplusplus
}
#endif

#endif /* __APP_PHOTO_VIEWER_H__ */
