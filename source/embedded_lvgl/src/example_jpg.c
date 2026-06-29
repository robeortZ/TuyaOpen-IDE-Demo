/**
 * @file example_jpg.c
 * @brief 【示例 2 / JPG】把 JPEG 解码成 RGB565，再用 LVGL lv_image 控件显示。
 *
 * 静态图（JPG/PNG）LVGL 不直接吃压缩格式，要先解成像素。这里用 SDK 自带的
 * tal_image（底层 tjpgd）把 JPEG 解成小端 RGB565，再喂给 lv_image。
 *
 * 四步：
 *   1) tal_image_jpeg_get_info()      先读出图片宽高
 *   2) DEMO_MALLOC()                  申请 w*h*2 的 RGB565 缓冲(常驻)
 *   3) tal_image_jpeg_decode_rgb565() 解码 JPEG -> RGB565
 *   4) lv_image_create()/set_src()    用 lv_image 显示这块像素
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
#include "tal_image.h"
#include "lvgl.h"
#include "lv_vendor.h"
#include <string.h>

/* ---------------------------------------------------------------------------
 * File scope variables
 * --------------------------------------------------------------------------- */
/* lv_image 显示期间会一直引用这个描述符（及其 data 指向的像素），必须常驻。 */
static lv_image_dsc_t s_jpg_dsc;

/* ---------------------------------------------------------------------------
 * Function implementations
 * --------------------------------------------------------------------------- */
OPERATE_RET example_jpg_show(lv_obj_t *parent, const uint8_t *data, uint32_t size)
{
    if (parent == NULL || data == NULL || size == 0) {
        return OPRT_INVALID_PARM;
    }

    /* 1. 先拿到图片宽高 */
    TAL_IMAGE_JPEG_INFO_T info = {0};
    OPERATE_RET rt = tal_image_jpeg_get_info((uint8_t *)data, size, &info);
    if (rt != OPRT_OK || info.width == 0 || info.height == 0) {
        PR_ERR("jpeg get_info failed (%d)", rt);
        return OPRT_COM_ERROR;
    }

    /* 2. 申请 RGB565 输出缓冲（w*h*2 字节，常驻不释放：lv_image 一直要用它） */
    uint32_t rgb_size = (uint32_t)info.width * info.height * 2u;
    if (rgb_size > DEMO_RGB_SIZE_MAX) {
        PR_ERR("jpeg too large %ux%u", info.width, info.height);
        return OPRT_COM_ERROR;
    }
    uint8_t *rgb = (uint8_t *)DEMO_MALLOC(rgb_size);
    if (rgb == NULL) {
        PR_ERR("alloc rgb %u failed", rgb_size);
        return OPRT_MALLOC_FAILED;
    }

    /* 3. 解码 JPEG -> RGB565 */
    TAL_IMAGE_JPEG_OUTPUT_T out = {
        .out_buf      = rgb,
        .out_buf_size = rgb_size,
        .out_width    = info.width,
        .out_height   = info.height,
    };
    rt = tal_image_jpeg_decode_rgb565((uint8_t *)data, size, &out);
    if (rt != OPRT_OK) {
        PR_ERR("jpeg decode failed (%d)", rt);
        DEMO_FREE(rgb);
        return rt;
    }

    /* 4. 用 lv_image 显示这块 RGB565 像素（持 lv_vendor 锁） */
    lv_vendor_disp_lock();

    memset(&s_jpg_dsc, 0, sizeof(s_jpg_dsc));
    s_jpg_dsc.header.cf = LV_COLOR_FORMAT_RGB565;   /* 像素格式：RGB565 */
    s_jpg_dsc.header.w  = info.width;
    s_jpg_dsc.header.h  = info.height;
    s_jpg_dsc.data      = rgb;
    s_jpg_dsc.data_size = rgb_size;

    lv_obj_t *img = lv_image_create(parent);
    if (img == NULL) {
        lv_vendor_disp_unlock();
        DEMO_FREE(rgb);
        PR_ERR("lv_image_create failed");
        return OPRT_MALLOC_FAILED;
    }
    lv_image_set_src(img, &s_jpg_dsc);
    lv_obj_align(img, LV_ALIGN_CENTER, 0, 0);       /* 居中显示 */

    lv_vendor_disp_unlock();

    PR_NOTICE("JPG shown (%ux%u)", info.width, info.height);
    return OPRT_OK;
}
