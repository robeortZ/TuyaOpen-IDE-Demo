/**
 * @file app_photo_flash.c
 * @brief Internal-flash storage backend for the photo viewer.
 *
 * Two interchangeable access modes for the fixed 1 MB flash region at 0x6cb000,
 * selected at build time with PHOTO_FLASH_MODE (see app_photo_viewer.h):
 *
 *   PHOTO_FLASH_MODE_RAW  - read a custom "PHTO" index image directly with
 *                           tkl_flash_read() (no filesystem). Pack with
 *                           tools/mkflashimg/mkflashimg.
 *   PHOTO_FLASH_MODE_LFS  - mount a LittleFS image at 0x6cb000 via bk_lfs_mount()
 *                           with a custom partition descriptor (does NOT touch
 *                           the partition table), then read *.jpg by name. Pack
 *                           with tools/mklfs/mklfs_host (1 MB, block 4096, page 256).
 *
 * Selected at build time with PHOTO_SOURCE == PHOTO_SOURCE_FLASH.
 *
 * @version 3.0
 * @date 2026-06-25
 * @copyright Copyright (c) Tuya Inc.
 */

/* ---------------------------------------------------------------------------
 * Includes
 * --------------------------------------------------------------------------- */
#include "app_photo_viewer.h"
#include "app_photo_engine.h"
#include "tal_api.h"
#include "tal_memory.h"
#include "tkl_flash.h"
#include "tkl_fs.h"
#include <string.h>

/* ---------------------------------------------------------------------------
 * Macros
 * --------------------------------------------------------------------------- */
#define PHOTO_FLASH_BASE_ADDR     0x6cb000u            /* "fs" region start         */
#define PHOTO_FLASH_REGION_SIZE   (1024u * 1024u)      /* 1 MB                       */
#define PHOTO_RETRY_MS            3000

/* ---------------------------------------------------------------------------
 * PHOTO_FLASH_MODE_RAW : raw tkl_flash_read of a custom "PHTO" index image
 * --------------------------------------------------------------------------- */
#if (PHOTO_FLASH_MODE == PHOTO_FLASH_MODE_RAW)

#define PHOTO_FLASH_MAGIC         0x4F544850u          /* "PHTO" (bytes 50 48 54 4F) */
#define PHOTO_FLASH_VERSION       1u
#define PHOTO_FLASH_MAX_IMAGES    64u
#define PHOTO_FLASH_FILE_SIZE_MAX (4u * 1024u * 1024u) /* per-image sanity cap       */

/* PSRAM-aware allocation wrapper (T5AI ships external RAM). */
#if defined(ENABLE_EXT_RAM) && (ENABLE_EXT_RAM == 1)
#define PHOTO_MALLOC(s)           tal_psram_malloc(s)
#define PHOTO_FREE(p)             tal_psram_free(p)
#else
#define PHOTO_MALLOC(s)           tal_malloc(s)
#define PHOTO_FREE(p)             tal_free(p)
#endif

typedef struct {
    uint32_t magic;
    uint32_t version;
    uint32_t count;
    uint32_t reserved;
} PHOTO_FLASH_HDR_T;

typedef struct {
    uint32_t offset;   /* relative to PHOTO_FLASH_BASE_ADDR */
    uint32_t size;     /* JPEG byte size                    */
} PHOTO_FLASH_ENTRY_T;

/**
 * @brief Read the index header from flash and validate it.
 * @param[out] hdr receives the header
 * @return OPRT_OK if a valid image set is present, error code otherwise
 */
static OPERATE_RET __photo_flash_read_header(PHOTO_FLASH_HDR_T *hdr)
{
    OPERATE_RET rt = tkl_flash_read(PHOTO_FLASH_BASE_ADDR, (uint8_t *)hdr, sizeof(*hdr));
    if (rt != OPRT_OK) {
        PR_ERR("flash read header failed (%d)", rt);
        return rt;
    }
    if (hdr->magic != PHOTO_FLASH_MAGIC) {
        PR_ERR("bad magic 0x%08x at 0x%x (expect 0x%08x)",
               hdr->magic, PHOTO_FLASH_BASE_ADDR, PHOTO_FLASH_MAGIC);
        return OPRT_COM_ERROR;
    }
    if (hdr->count == 0 || hdr->count > PHOTO_FLASH_MAX_IMAGES) {
        PR_ERR("bad image count %u", hdr->count);
        return OPRT_COM_ERROR;
    }
    return OPRT_OK;
}

/**
 * @brief Read one image's JPEG bytes from flash and display it.
 * @param[in] index image index (for logging)
 * @param[in] entry image offset/size descriptor
 * @return OPRT_OK on success, error code otherwise
 */
static OPERATE_RET __photo_flash_show_one(uint32_t index, const PHOTO_FLASH_ENTRY_T *entry)
{
    if (entry->size == 0 || entry->size > PHOTO_FLASH_FILE_SIZE_MAX) {
        PR_ERR("image[%u] bad size %u", index, entry->size);
        return OPRT_INVALID_PARM;
    }
    if (entry->offset + entry->size > PHOTO_FLASH_REGION_SIZE) {
        PR_ERR("image[%u] out of region: off=%u size=%u", index, entry->offset, entry->size);
        return OPRT_INVALID_PARM;
    }

    uint8_t *buf = (uint8_t *)PHOTO_MALLOC(entry->size);
    if (buf == NULL) {
        PR_ERR("image[%u] alloc %u failed", index, entry->size);
        return OPRT_MALLOC_FAILED;
    }

    OPERATE_RET rt = tkl_flash_read(PHOTO_FLASH_BASE_ADDR + entry->offset, buf, entry->size);
    if (rt != OPRT_OK) {
        PR_ERR("image[%u] flash read failed (%d)", index, rt);
        PHOTO_FREE(buf);
        return rt;
    }

    char tag[24];
    snprintf(tag, sizeof(tag), "flash#%u", index);

    /* The PHTO index stores raw blobs without names, so sniff the magic bytes
     * to pick the decoder: JPEG (FF D8), PNG (89 50 4E 47), GIF (47 49 46). */
    if (entry->size >= 4 && buf[0] == 0x89 && buf[1] == 0x50 && buf[2] == 0x4E && buf[3] == 0x47) {
        rt = app_photo_engine_show_png_mem(buf, entry->size, tag);
    } else if (entry->size >= 3 && buf[0] == 0x47 && buf[1] == 0x49 && buf[2] == 0x46) {
        rt = app_photo_engine_show_gif_mem(buf, entry->size, tag);
    } else {
        rt = app_photo_engine_show_jpeg_mem(buf, entry->size, tag);
    }
    PHOTO_FREE(buf);
    return rt;
}

/**
 * @brief Read the index table once and display every image it lists.
 * @param[in] count number of images (validated header count)
 * @return number of images successfully displayed in this pass
 */
static uint32_t __photo_flash_show_all(uint32_t count)
{
    uint32_t table_bytes = count * (uint32_t)sizeof(PHOTO_FLASH_ENTRY_T);
    PHOTO_FLASH_ENTRY_T *table = (PHOTO_FLASH_ENTRY_T *)PHOTO_MALLOC(table_bytes);
    if (table == NULL) {
        PR_ERR("alloc index table %u failed", table_bytes);
        return 0;
    }

    OPERATE_RET rt = tkl_flash_read(PHOTO_FLASH_BASE_ADDR + sizeof(PHOTO_FLASH_HDR_T),
                                    (uint8_t *)table, table_bytes);
    if (rt != OPRT_OK) {
        PR_ERR("flash read index table failed (%d)", rt);
        PHOTO_FREE(table);
        return 0;
    }

    uint32_t shown = 0;
    for (uint32_t i = 0; i < count; i++) {
        if (__photo_flash_show_one(i, &table[i]) == OPRT_OK) {
            shown++;
            tal_system_sleep(PHOTO_SLIDE_INTERVAL_MS);
        }
    }

    PHOTO_FREE(table);
    return shown;
}

/**
 * @brief Internal-flash slideshow loop (raw mode, never returns).
 * @return none
 */
void app_photo_flash_loop(void)
{
    while (1) {
        PHOTO_FLASH_HDR_T hdr = {0};
        if (__photo_flash_read_header(&hdr) != OPRT_OK) {
            PR_WARN("no valid image set at 0x%x, retry in %d ms",
                    PHOTO_FLASH_BASE_ADDR, PHOTO_RETRY_MS);
            tal_system_sleep(PHOTO_RETRY_MS);
            continue;
        }

        PR_NOTICE("flash image set: %u image(s) at 0x%x", hdr.count, PHOTO_FLASH_BASE_ADDR);
        uint32_t shown = __photo_flash_show_all(hdr.count);
        if (shown == 0) {
            PR_WARN("no image displayed, retry in %d ms", PHOTO_RETRY_MS);
            tal_system_sleep(PHOTO_RETRY_MS);
        }
    }
}

/* ---------------------------------------------------------------------------
 * PHOTO_FLASH_MODE_LFS : mount LittleFS at 0x6cb000 with a custom descriptor
 *                        (bypasses the partition table -- no SDK/partition edit)
 * --------------------------------------------------------------------------- */
#else /* PHOTO_FLASH_MODE == PHOTO_FLASH_MODE_LFS */

#define PHOTO_FS_MOUNT_PATH       "/photo"
#define PHOTO_LFS_FLASH           2          /* LFS_FLASH in enum LFS_PARTITION_TYPE */
#define PHOTO_LFS_PAGE_SIZE       256
#define PHOTO_LFS_BLOCK_SIZE      4096

/*
 * Mirror of the platform descriptor (platform/.../bk_vfs/bk_partition.h). That
 * header is not on the app include path, so we declare the bits we need here;
 * bk_lfs_mount() is a global symbol provided by the platform VFS component.
 */
struct bk_little_fs_partition {
    int part_type;
    const char *mount_path;
    union {
        struct {
            const char *file_path;
        } part_file;
        struct {
            uint32_t start_addr;
            uint32_t size;
        } part_mem;
        struct {
            uint32_t start_addr;
            uint32_t size;
            uint32_t page_size;
            uint32_t block_size;
        } part_flash;
    };
};

extern int bk_lfs_mount(struct bk_little_fs_partition *parts, int count);

/**
 * @brief Fill a partition descriptor for the 0x6cb000 / 1 MB LittleFS region.
 * @param[out] part descriptor to populate
 * @return none
 */
static void __photo_flash_lfs_fill(struct bk_little_fs_partition *part)
{
    memset(part, 0, sizeof(*part));
    part->part_type = PHOTO_LFS_FLASH;
    part->mount_path = PHOTO_FS_MOUNT_PATH;
    part->part_flash.start_addr = PHOTO_FLASH_BASE_ADDR;
    part->part_flash.size = PHOTO_FLASH_REGION_SIZE;
    part->part_flash.page_size = PHOTO_LFS_PAGE_SIZE;
    part->part_flash.block_size = PHOTO_LFS_BLOCK_SIZE;
}

/**
 * @brief List every file in the mounted lfs and fully read each one.
 *
 * Read-only verification used to check whether an externally packed image
 * (e.g. your_robot_dog's fs.bin made with the SDK mklittlefs) mounts and its
 * files are intact. Logs name, byte count read, and the first 4 bytes (a GIF
 * starts with "GIF8", a JPEG with FF D8 FF).
 *
 * @return number of files successfully read
 */
static uint32_t __photo_flash_lfs_verify(void)
{
    TUYA_DIR dir_hdl = NULL;
    TUYA_FILEINFO info = NULL;
    const char *name = NULL;
    uint32_t ok = 0;

    if (tkl_dir_open(PHOTO_FS_MOUNT_PATH, &dir_hdl) != 0 || dir_hdl == NULL) {
        PR_ERR("open dir %s failed", PHOTO_FS_MOUNT_PATH);
        return 0;
    }

    PR_NOTICE("==== listing %s ====", PHOTO_FS_MOUNT_PATH);
    while (tkl_dir_read(dir_hdl, &info) == 0) {
        if (tkl_dir_name(info, &name) != 0 || name == NULL || name[0] == '\0') {
            break;
        }
        if (strcmp(name, ".") == 0 || strcmp(name, "..") == 0) {
            continue;
        }
        BOOL_T is_dir = FALSE;
        (void)tkl_dir_is_directory(info, &is_dir);
        if (is_dir == TRUE) {
            PR_NOTICE("  <dir>  %s", name);
            continue;
        }

        char fp[128] = {0};
        snprintf(fp, sizeof(fp), "%s/%s", PHOTO_FS_MOUNT_PATH, name);

        TUYA_FILE f = tkl_fopen(fp, "r");
        if (f == NULL) {
            PR_ERR("  open %s failed", fp);
            continue;
        }
        uint8_t first[4] = {0};
        uint32_t total = 0;
        int32_t n;
        uint8_t chunk[512];
        BOOL_T got_first = FALSE;
        while ((n = tkl_fread(chunk, sizeof(chunk), f)) > 0) {
            if (got_first == FALSE) {
                memcpy(first, chunk, (n >= 4) ? 4 : (size_t)n);
                got_first = TRUE;
            }
            total += (uint32_t)n;
        }
        tkl_fclose(f);

        PR_NOTICE("  file  %-16s %u bytes, head: %02x %02x %02x %02x (%c%c%c%c)",
                  name, total, first[0], first[1], first[2], first[3],
                  (first[0] >= 0x20 && first[0] < 0x7f) ? first[0] : '.',
                  (first[1] >= 0x20 && first[1] < 0x7f) ? first[1] : '.',
                  (first[2] >= 0x20 && first[2] < 0x7f) ? first[2] : '.',
                  (first[3] >= 0x20 && first[3] < 0x7f) ? first[3] : '.');
        ok++;
    }
    tkl_dir_close(dir_hdl);
    PR_NOTICE("==== %u file(s) read OK ====", ok);
    return ok;
}

/**
 * @brief Dump the first bytes at the mount base for diagnostics.
 *
 * A valid LittleFS v2 image starts with "01 00 00 00 .. .. .. .. 6C 69 74 74
 * 6C 65 66 73" (the ASCII "littlefs" magic at offset 8). All 0xFF means the
 * region was never written; "PHTO" means a stale raw image is still there.
 *
 * @return none
 */
static void __photo_flash_dump_head(void)
{
    uint8_t head[64] = {0};
    OPERATE_RET rt = tkl_flash_read(PHOTO_FLASH_BASE_ADDR, head, sizeof(head));
    if (rt != OPRT_OK) {
        PR_ERR("flash read @0x%x failed (%d)", PHOTO_FLASH_BASE_ADDR, rt);
        return;
    }
    PR_NOTICE("flash dump @0x%x (first 64 bytes):", PHOTO_FLASH_BASE_ADDR);
    for (uint32_t i = 0; i < 64; i += 16) {
        PR_NOTICE("  %02x %02x %02x %02x %02x %02x %02x %02x  %02x %02x %02x %02x %02x %02x %02x %02x",
                  head[i + 0], head[i + 1], head[i + 2], head[i + 3],
                  head[i + 4], head[i + 5], head[i + 6], head[i + 7],
                  head[i + 8], head[i + 9], head[i + 10], head[i + 11],
                  head[i + 12], head[i + 13], head[i + 14], head[i + 15]);
    }
    if (head[8] == 'l' && head[9] == 'i' && head[10] == 't' && head[11] == 't') {
        PR_NOTICE("  -> looks like a LittleFS image (good)");
    } else if (head[0] == 0x50 && head[1] == 0x48 && head[2] == 0x54 && head[3] == 0x4F) {
        PR_WARN("  -> stale 'PHTO' raw image here; reflash fs.bin (LittleFS) to 0x%x", PHOTO_FLASH_BASE_ADDR);
    } else if (head[0] == 0xFF && head[8] == 0xFF) {
        PR_WARN("  -> region is erased (0xFF); fs.bin was NOT flashed to 0x%x", PHOTO_FLASH_BASE_ADDR);
    } else {
        PR_WARN("  -> unexpected content; not a LittleFS image at 0x%x", PHOTO_FLASH_BASE_ADDR);
    }
}

/**
 * @brief Mount the 1 MB LittleFS image at 0x6cb000 (custom descriptor).
 * @return 0 on success, non-zero otherwise
 */
static int __photo_flash_lfs_mount(void)
{
    struct bk_little_fs_partition part;
    __photo_flash_lfs_fill(&part);
    return bk_lfs_mount(&part, 1);
}

/**
 * @brief Internal-flash slideshow loop (LittleFS mode, never returns).
 * @return none
 * @attention Requires a 1 MB LittleFS image (block 4096 / page 256) flashed to
 *            0x6cb000, produced by tools/mklfs/mklfs_host.
 */
void app_photo_flash_loop(void)
{
    __photo_flash_dump_head();

    /* Non-destructive mount with retry. Never format here: a transient failure
     * must not wipe the user's flashed image. */
    while (__photo_flash_lfs_mount() != 0) {
        PR_ERR("mount lfs @0x%x (1MB) failed, retry in %d ms",
               PHOTO_FLASH_BASE_ADDR, PHOTO_RETRY_MS);
        tal_system_sleep(PHOTO_RETRY_MS);
    }
    PR_NOTICE("lfs mounted at %s (0x%x, 1MB)", PHOTO_FS_MOUNT_PATH, PHOTO_FLASH_BASE_ADDR);

    /* One-time listing of the mounted image (helps confirm content on boot). */
    __photo_flash_lfs_verify();

    while (1) {
        uint32_t shown = app_photo_engine_scan_dir(PHOTO_FS_MOUNT_PATH);
        if (shown == 0) {
            PR_WARN("no JPEG on %s, idle %d ms", PHOTO_FS_MOUNT_PATH, PHOTO_RETRY_MS);
            tal_system_sleep(PHOTO_RETRY_MS);
        }
    }
}

#endif /* PHOTO_FLASH_MODE */
