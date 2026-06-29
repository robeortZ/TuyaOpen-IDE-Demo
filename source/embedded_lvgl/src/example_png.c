/**
 * @file example_png.c
 * @brief 【示例 3 / PNG】把 PNG 解码成 RGB565，再用 LVGL lv_image 控件显示。
 *
 * 和 JPG 思路一样：LVGL 不直接吃 PNG，先解成像素再显示。PNG 用工程内置的
 * lodepng（仅解码器）解出 RGBA，再把透明像素按黑底合成为小端 RGB565
 * （这一步都封装在 app_png_decode_rgb565() 里，内部用 PSRAM 分配）。
 *
 * 两步：
 *   1) app_png_decode_rgb565()  PNG -> RGB565（拿到像素 + 宽高）
 *   2) lv_image_create()/set_src()  用 lv_image 显示
 *
 * @version 2.0
 * @date 2026-06-29
 * @copyright Copyright (c) Tuya Inc.
 */

/* ---------------------------------------------------------------------------
 * Includes
 * --------------------------------------------------------------------------- */
#include "app_demo.h"
#include "app_png.h"
#include "tal_api.h"
#include "lvgl.h"
#include "lv_vendor.h"
#include <string.h>

/* ---------------------------------------------------------------------------
 * File scope variables
 * --------------------------------------------------------------------------- */
/* lv_image 显示期间会一直引用这个描述符（及其 data 指向的像素），必须常驻。 */
static lv_image_dsc_t s_png_dsc;

/* ---------------------------------------------------------------------------
 * Function implementations
 * --------------------------------------------------------------------------- */
OPERATE_RET example_png_show(lv_obj_t *parent, const uint8_t *data, uint32_t size)
{
    if (parent == NULL || data == NULL || size == 0) {
        return OPRT_INVALID_PARM;
    }

    /* 1. PNG -> RGB565（透明像素按黑底合成）。rgb 由 app_png 用 PSRAM 分配，
     *    本示例常驻不释放（lv_image 一直要用它）。 */
    uint8_t *rgb = NULL;
    uint16_t w = 0, h = 0;
    OPERATE_RET rt = app_png_decode_rgb565(data, size, DEMO_RGB_SIZE_MAX, &rgb, &w, &h);
    if (rt != OPRT_OK || rgb == NULL) {
        PR_ERR("png decode failed (%d)", rt);
        return (rt != OPRT_OK) ? rt : OPRT_COM_ERROR;
    }

    /* 2. 用 lv_image 显示这块 RGB565 像素（持 lv_vendor 锁） */
    lv_vendor_disp_lock();

    memset(&s_png_dsc, 0, sizeof(s_png_dsc));
    s_png_dsc.header.cf = LV_COLOR_FORMAT_RGB565;
    s_png_dsc.header.w  = w;
    s_png_dsc.header.h  = h;
    s_png_dsc.data      = rgb;
    s_png_dsc.data_size = (uint32_t)w * h * 2u;

    lv_obj_t *img = lv_image_create(parent);
    if (img == NULL) {
        lv_vendor_disp_unlock();
        app_png_free(rgb);
        PR_ERR("lv_image_create failed");
        return OPRT_MALLOC_FAILED;
    }
    lv_image_set_src(img, &s_png_dsc);
    lv_obj_align(img, LV_ALIGN_CENTER, 0, 0);       /* 居中显示 */

    lv_vendor_disp_unlock();

    PR_NOTICE("PNG shown (%ux%u)", w, h);
    return OPRT_OK;
}
