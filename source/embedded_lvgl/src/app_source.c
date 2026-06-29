/**
 * @file app_source.c
 * @brief 图片来源层：把"当前配置选中的那张图"整张读进内存。
 *
 * 三种来源由 app_demo.h 里的 DEMO_SRC 选择，编译时只编进你选的那一种：
 *   DEMO_SRC_SDCARD     —— SD 卡(FATFS)，读 /sdcard/<DEMO_FILE>
 *   DEMO_SRC_LFS        —— 内部 Flash 的 LittleFS(0x6cb000)，读 /photo/<DEMO_FILE>
 *   DEMO_SRC_FLASH_RAW  —— 内部 Flash 裸读 PHTO 镜像，取第 DEMO_RAW_INDEX 张
 *
 * 想看哪种就跳到对应的 #if 段落即可，三段都各自实现 app_source_init() /
 * app_source_load() 这一对函数。
 *
 * @version 2.0
 * @date 2026-06-29
 * @copyright Copyright (c) Tuya Inc.
 */

/* ---------------------------------------------------------------------------
 * Includes
 * --------------------------------------------------------------------------- */
#include "app_demo.h"
#include "tal_api.h"
#include "tal_memory.h"
#include <string.h>

/* ---------------------------------------------------------------------------
 * Macros (公共)
 * --------------------------------------------------------------------------- */
#define DEMO_RETRY_MS          2000

#define DEMO_FLASH_BASE_ADDR   0x6cb000u        /* "fs" 分区起始地址 */
#define DEMO_FLASH_REGION_SIZE (1024u * 1024u)  /* 1 MB              */

/* =========================================================================
 *  来源 A：SD 卡 / LittleFS —— 都是"按文件名从文件系统读"，逻辑完全一样，
 *          只是挂载点和挂载方式不同，这里合并实现。
 * ========================================================================= */
#if (DEMO_SRC == DEMO_SRC_SDCARD) || (DEMO_SRC == DEMO_SRC_LFS)

#include "tkl_fs.h"

#if (DEMO_SRC == DEMO_SRC_SDCARD)
#define DEMO_MOUNT_PATH    "/sdcard"
#else
#define DEMO_MOUNT_PATH    "/photo"
#endif

/* 完整文件路径 = 挂载点 + "/" + 文件名（编译期字符串拼接） */
#define DEMO_FULL_PATH     DEMO_MOUNT_PATH "/" DEMO_FILE

#if (DEMO_SRC == DEMO_SRC_LFS)
/*
 * LittleFS 模式：把 0x6cb000 这 1 MB 区用自定义分区描述符挂到 /photo，
 * 不改分区表、不改 SDK。bk_lfs_mount 是平台 VFS 组件提供的全局符号；
 * 它的分区结构体头文件不在 app 包含路径上，这里按需镜像声明。
 */
#define DEMO_LFS_FLASH_TYPE   2      /* enum LFS_PARTITION_TYPE 里的 LFS_FLASH */
#define DEMO_LFS_PAGE_SIZE    256
#define DEMO_LFS_BLOCK_SIZE   4096

struct bk_little_fs_partition {
    int part_type;
    const char *mount_path;
    union {
        struct { const char *file_path; } part_file;
        struct { uint32_t start_addr; uint32_t size; } part_mem;
        struct {
            uint32_t start_addr;
            uint32_t size;
            uint32_t page_size;
            uint32_t block_size;
        } part_flash;
    };
};

extern int bk_lfs_mount(struct bk_little_fs_partition *parts, int count);
#endif /* DEMO_SRC_LFS */

/**
 * @brief 把一个文件整张读进新分配的缓冲。
 * @param[in]  path     文件绝对路径
 * @param[out] out_buf  接收分配好的缓冲（调用方用 DEMO_FREE 释放）
 * @param[out] out_size 接收读出的字节数
 * @return OPRT_OK 成功，其它为错误码
 */
static OPERATE_RET __read_whole_file(const char *path, uint8_t **out_buf, uint32_t *out_size)
{
    int fsize = tkl_fgetsize(path);
    if (fsize <= 0 || (uint32_t)fsize > DEMO_FILE_SIZE_MAX) {
        PR_ERR("invalid file size %d: %s", fsize, path);
        return OPRT_INVALID_PARM;
    }

    uint8_t *buf = (uint8_t *)DEMO_MALLOC((size_t)fsize);
    if (buf == NULL) {
        PR_ERR("alloc %d failed", fsize);
        return OPRT_MALLOC_FAILED;
    }

    TUYA_FILE f = tkl_fopen(path, "rb");
    if (f == NULL) {
        PR_ERR("open %s failed", path);
        DEMO_FREE(buf);
        return OPRT_COM_ERROR;
    }

    int total = 0;
    while (total < fsize) {
        int rd = tkl_fread(buf + total, fsize - total, f);
        if (rd <= 0) {
            break;
        }
        total += rd;
    }
    tkl_fclose(f);

    if (total != fsize) {
        PR_ERR("read %s short: %d/%d", path, total, fsize);
        DEMO_FREE(buf);
        return OPRT_COM_ERROR;
    }

    *out_buf = buf;
    *out_size = (uint32_t)fsize;
    return OPRT_OK;
}

OPERATE_RET app_source_init(void)
{
#if (DEMO_SRC == DEMO_SRC_SDCARD)
    /* SD 卡：FATFS 挂到 /sdcard */
    while (tkl_fs_mount(DEMO_MOUNT_PATH, DEV_SDCARD) != 0) {
        PR_ERR("mount SD card failed, retry in %d ms", DEMO_RETRY_MS);
        tal_system_sleep(DEMO_RETRY_MS);
    }
    PR_NOTICE("SD card mounted on %s", DEMO_MOUNT_PATH);
#else
    /* LittleFS：把 0x6cb000 / 1MB 区挂到 /photo（自定义描述符，不动分区表） */
    struct bk_little_fs_partition part;
    memset(&part, 0, sizeof(part));
    part.part_type = DEMO_LFS_FLASH_TYPE;
    part.mount_path = DEMO_MOUNT_PATH;
    part.part_flash.start_addr = DEMO_FLASH_BASE_ADDR;
    part.part_flash.size       = DEMO_FLASH_REGION_SIZE;
    part.part_flash.page_size  = DEMO_LFS_PAGE_SIZE;
    part.part_flash.block_size = DEMO_LFS_BLOCK_SIZE;

    while (bk_lfs_mount(&part, 1) != 0) {
        PR_ERR("mount LittleFS @0x%x (1MB) failed, retry in %d ms",
               DEMO_FLASH_BASE_ADDR, DEMO_RETRY_MS);
        tal_system_sleep(DEMO_RETRY_MS);
    }
    PR_NOTICE("LittleFS mounted on %s (0x%x, 1MB)", DEMO_MOUNT_PATH, DEMO_FLASH_BASE_ADDR);
#endif
    return OPRT_OK;
}

OPERATE_RET app_source_load(uint8_t **data, uint32_t *size)
{
    if (data == NULL || size == NULL) {
        return OPRT_INVALID_PARM;
    }
    PR_NOTICE("loading %s", DEMO_FULL_PATH);
    return __read_whole_file(DEMO_FULL_PATH, data, size);
}

/* =========================================================================
 *  来源 B：内部 Flash 裸读 —— 不经过文件系统，直接 tkl_flash_read 一个
 *          自定义 PHTO 索引镜像，取第 DEMO_RAW_INDEX 张图。
 * ========================================================================= */
#else /* DEMO_SRC == DEMO_SRC_FLASH_RAW */

#include "tkl_flash.h"

#define DEMO_PHTO_MAGIC     0x4F544850u   /* "PHTO" (字节 50 48 54 4F) */
#define DEMO_PHTO_MAX        64u

/* 镜像头：magic / version / count / reserved，各 4 字节，共 16 字节 */
typedef struct {
    uint32_t magic;
    uint32_t version;
    uint32_t count;
    uint32_t reserved;
} DEMO_PHTO_HDR_T;

/* 索引表项：每张图的 offset(相对 0x6cb000) 和 size */
typedef struct {
    uint32_t offset;
    uint32_t size;
} DEMO_PHTO_ENTRY_T;

OPERATE_RET app_source_init(void)
{
    /* 裸读模式不需要挂载任何文件系统。 */
    PR_NOTICE("flash raw mode: no mount needed");
    return OPRT_OK;
}

OPERATE_RET app_source_load(uint8_t **data, uint32_t *size)
{
    if (data == NULL || size == NULL) {
        return OPRT_INVALID_PARM;
    }

    /* 1. 读镜像头并校验 */
    DEMO_PHTO_HDR_T hdr = {0};
    OPERATE_RET rt = tkl_flash_read(DEMO_FLASH_BASE_ADDR, (uint8_t *)&hdr, sizeof(hdr));
    if (rt != OPRT_OK) {
        PR_ERR("flash read header failed (%d)", rt);
        return rt;
    }
    if (hdr.magic != DEMO_PHTO_MAGIC || hdr.count == 0 || hdr.count > DEMO_PHTO_MAX) {
        PR_ERR("bad PHTO header: magic=0x%08x count=%u (是否烧了 photo.bin?)",
               hdr.magic, hdr.count);
        return OPRT_COM_ERROR;
    }
    if (DEMO_RAW_INDEX >= hdr.count) {
        PR_ERR("DEMO_RAW_INDEX %d >= image count %u", DEMO_RAW_INDEX, hdr.count);
        return OPRT_INVALID_PARM;
    }

    /* 2. 读第 DEMO_RAW_INDEX 张图的索引项(offset/size) */
    DEMO_PHTO_ENTRY_T entry = {0};
    uint32_t entry_addr = DEMO_FLASH_BASE_ADDR + sizeof(DEMO_PHTO_HDR_T)
                          + (uint32_t)DEMO_RAW_INDEX * sizeof(DEMO_PHTO_ENTRY_T);
    rt = tkl_flash_read(entry_addr, (uint8_t *)&entry, sizeof(entry));
    if (rt != OPRT_OK) {
        PR_ERR("flash read index[%d] failed (%d)", DEMO_RAW_INDEX, rt);
        return rt;
    }
    if (entry.size == 0 || entry.size > DEMO_FILE_SIZE_MAX ||
        entry.offset + entry.size > DEMO_FLASH_REGION_SIZE) {
        PR_ERR("bad entry[%d]: off=%u size=%u", DEMO_RAW_INDEX, entry.offset, entry.size);
        return OPRT_INVALID_PARM;
    }

    /* 3. 把图片数据整张读进内存 */
    uint8_t *buf = (uint8_t *)DEMO_MALLOC(entry.size);
    if (buf == NULL) {
        PR_ERR("alloc %u failed", entry.size);
        return OPRT_MALLOC_FAILED;
    }
    rt = tkl_flash_read(DEMO_FLASH_BASE_ADDR + entry.offset, buf, entry.size);
    if (rt != OPRT_OK) {
        PR_ERR("flash read image[%d] failed (%d)", DEMO_RAW_INDEX, rt);
        DEMO_FREE(buf);
        return rt;
    }

    PR_NOTICE("flash raw image[%d] loaded (%u bytes)", DEMO_RAW_INDEX, entry.size);
    *data = buf;
    *size = entry.size;
    return OPRT_OK;
}

#endif /* DEMO_SRC */
