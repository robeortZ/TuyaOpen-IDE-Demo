/**
 * @file app_demo.h
 * @brief 新手友好的 LVGL 图片显示示例 —— 从「文件系统 / SD 卡 / Flash 裸读」读出一张
 *        图片，再用 LVGL 控件显示到 T5AI 3.5" 屏(ILI9488, 480x320, RGB565)。
 *
 * 整个流程只有三步，三个格式各自一个示例文件，方便你照着改成自己的图片：
 *   1) app_source.c  ：把"当前选中的那张图"整张读进内存（SD / LittleFS / Flash 裸读）
 *   2) example_*.c   ：GIF / JPG / PNG 各一个文件，演示「LVGL 控件 + 解码 + 显示」
 *   3) app_demo.c    ：起 LVGL，调 1) 读图，再按图片类型分派到 2) 的某个示例
 *
 * @version 2.0
 * @date 2026-06-29
 * @copyright Copyright (c) Tuya Inc.
 */
#ifndef __APP_DEMO_H__
#define __APP_DEMO_H__

#ifdef __cplusplus
extern "C" {
#endif

#include "tuya_cloud_types.h"
#include "lvgl.h"

/* =====================================================================
 *  >>>>>  新手只需改这一块，就能换显示的图片  <<<<<
 * =====================================================================*/

/* 1) 图片从哪来：把 DEMO_SRC 设成下面三者之一 */
#define DEMO_SRC_SDCARD      0   /* SD 卡(FATFS)，把图片放到 SD 卡根目录            */
#define DEMO_SRC_LFS         1   /* 内部 Flash 上的 LittleFS 文件系统(0x6cb000)     */
#define DEMO_SRC_FLASH_RAW   2   /* 内部 Flash 裸读(PHTO 镜像，不带文件系统)         */

#ifndef DEMO_SRC
#define DEMO_SRC             DEMO_SRC_LFS
#endif

/* 2) 显示哪张图
 *    - SD / LFS 模式：填文件名（在 SD 卡根目录 / LittleFS 镜像里）
 *      可换成 "tuya.jpg"(JPG) / "dinoso.png"(PNG) / "cool.gif"(GIF) 等
 *    - FLASH_RAW 模式：忽略文件名，按镜像里的序号 DEMO_RAW_INDEX 取第几张 */
#ifndef DEMO_FILE
#define DEMO_FILE            "cool.gif"
#endif
#ifndef DEMO_RAW_INDEX
#define DEMO_RAW_INDEX       0
#endif

/* =====================================================================
 *  下面是给示例代码用的通用工具 / 接口声明，一般不用改
 * =====================================================================*/

/* 大缓冲优先放 PSRAM（T5AI 带外部 RAM）。示例里申请图片/像素缓冲都用它。 */
#if defined(ENABLE_EXT_RAM) && (ENABLE_EXT_RAM == 1)
#define DEMO_MALLOC(s)       tal_psram_malloc(s)
#define DEMO_FREE(p)         tal_psram_free(p)
#else
#define DEMO_MALLOC(s)       tal_malloc(s)
#define DEMO_FREE(p)         tal_free(p)
#endif

/* 单张图片字节数上限（防止异常文件把内存撑爆） */
#define DEMO_FILE_SIZE_MAX   (4u * 1024u * 1024u)
/* 解码后 RGB565 像素缓冲上限 */
#define DEMO_RGB_SIZE_MAX    (8u * 1024u * 1024u)

/* ---------------------------------------------------------------------------
 * 启动入口（在 tuya_app_main 里调用一次）
 * --------------------------------------------------------------------------- */
/**
 * @brief 启动示例：起 LVGL → 读一张图 → 按格式显示到屏幕。
 * @return OPRT_OK 成功，其它为错误码
 * @note 须在 board_register_hardware() 之后调用；不可在中断里调用。
 */
OPERATE_RET app_demo_start(void);

/* ---------------------------------------------------------------------------
 * 三个"一种格式一个文件"的示例入口（被 app_demo.c 按图片类型调用）
 *
 * 约定：data/size 指向已读入内存的整张图片，调用后这块内存会一直保留
 *       （本示例只显示一张图、常驻不释放，所以不用关心内存生命周期）。
 * --------------------------------------------------------------------------- */
/**
 * @brief GIF 示例：把内存里的 GIF 字节交给 LVGL 原生 lv_gif 控件播放动画。
 * @param[in] parent 显示到哪个父对象（一般是当前屏幕）
 * @param[in] data   内存里的 GIF 原始字节
 * @param[in] size   GIF 字节数
 * @return OPRT_OK 成功，其它为错误码
 */
OPERATE_RET example_gif_show(lv_obj_t *parent, const uint8_t *data, uint32_t size);

/**
 * @brief JPG 示例：用 tal_image 把 JPEG 解码成 RGB565，再用 lv_image 显示。
 * @param[in] parent 显示到哪个父对象
 * @param[in] data   内存里的 JPEG 原始字节
 * @param[in] size   JPEG 字节数
 * @return OPRT_OK 成功，其它为错误码
 */
OPERATE_RET example_jpg_show(lv_obj_t *parent, const uint8_t *data, uint32_t size);

/**
 * @brief PNG 示例：用 lodepng 把 PNG 解码成 RGB565（透明按黑底合成），再用 lv_image 显示。
 * @param[in] parent 显示到哪个父对象
 * @param[in] data   内存里的 PNG 原始字节
 * @param[in] size   PNG 字节数
 * @return OPRT_OK 成功，其它为错误码
 */
OPERATE_RET example_png_show(lv_obj_t *parent, const uint8_t *data, uint32_t size);

/* ---------------------------------------------------------------------------
 * 来源层（app_source.c）：把"当前配置选中的那张图"整张读进内存
 * --------------------------------------------------------------------------- */
/**
 * @brief 初始化图片来源：SD/LFS 模式下挂载文件系统；FLASH_RAW 模式无需挂载。
 * @return OPRT_OK 成功，其它为错误码
 */
OPERATE_RET app_source_init(void);

/**
 * @brief 按当前配置(DEMO_SRC / DEMO_FILE / DEMO_RAW_INDEX)读出一张图片到内存。
 * @param[out] data 接收分配好的缓冲（本示例常驻不释放）
 * @param[out] size 接收读出的字节数
 * @return OPRT_OK 成功，其它为错误码
 */
OPERATE_RET app_source_load(uint8_t **data, uint32_t *size);

#ifdef __cplusplus
}
#endif

#endif /* __APP_DEMO_H__ */
