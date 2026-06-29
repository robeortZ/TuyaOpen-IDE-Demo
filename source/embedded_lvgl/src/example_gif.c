/**
 * @file example_gif.c
 * @brief 【示例 1 / GIF】用 LVGL 原生 lv_gif 控件显示一张 GIF 动图。
 *
 * GIF 最省事：不用我们自己解码。只要把整段 GIF 字节交给 lv_gif，
 * LVGL 会自己逐帧解码并按帧延时循环播放。
 *
 * 三步：
 *   1) lv_gif_create()  在屏幕上建一个 GIF 容器
 *   2) lv_gif_set_src() 把数据源指向内存里的 GIF 字节
 *   3) lv_obj_align()   居中摆放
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
#include "lvgl.h"
#include "lv_vendor.h"
#include <string.h>

/* ---------------------------------------------------------------------------
 * File scope variables
 * --------------------------------------------------------------------------- */
/* lv_gif 在播放期间会持续读这个描述符和它指向的字节，所以必须常驻（static）。 */
static lv_image_dsc_t s_gif_dsc;

/* ---------------------------------------------------------------------------
 * Function implementations
 * --------------------------------------------------------------------------- */
OPERATE_RET example_gif_show(lv_obj_t *parent, const uint8_t *data, uint32_t size)
{
    if (parent == NULL || data == NULL || size == 0) {
        return OPRT_INVALID_PARM;
    }

    /* 所有 LVGL 接口都要在 lv_vendor 锁内调用：LVGL 的渲染/动画跑在它自己的
     * 线程里，持锁才能避免和它并发改控件而崩溃。 */
    lv_vendor_disp_lock();

    /* 用一个 image 描述符把"内存里的 GIF 原始字节"包起来交给 lv_gif。 */
    memset(&s_gif_dsc, 0, sizeof(s_gif_dsc));
    s_gif_dsc.data      = data;   /* 指向内存中的 GIF 字节流 */
    s_gif_dsc.data_size = size;

    lv_obj_t *gif = lv_gif_create(parent);          /* 1. 创建 GIF 容器     */
    if (gif == NULL) {
        lv_vendor_disp_unlock();
        PR_ERR("lv_gif_create failed");
        return OPRT_MALLOC_FAILED;
    }
    lv_gif_set_src(gif, &s_gif_dsc);                /* 2. 指定数据源(内存)  */
    lv_obj_align(gif, LV_ALIGN_CENTER, 0, 0);       /* 3. 居中显示          */

    lv_vendor_disp_unlock();

    PR_NOTICE("GIF shown (%u bytes), lv_gif is animating", size);
    return OPRT_OK;
}
