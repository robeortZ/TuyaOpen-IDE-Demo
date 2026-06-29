/**
 * @file app_demo.c
 * @brief 示例编排：起 LVGL → 读一张图 → 按格式分派到对应示例显示到屏幕。
 *
 * 这是把三块拼起来的"主流程"，本身很短：
 *   1) lv_vendor 把 LVGL 在 3.5" 屏上跑起来，拿到当前屏幕做父对象
 *   2) app_source 按配置(DEMO_SRC/DEMO_FILE)读出一张图到内存
 *   3) 按图片文件头"魔数"判断是 GIF / PNG / JPG，调对应 example_*_show()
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
#include "board_com_api.h"

/* ---------------------------------------------------------------------------
 * Function implementations
 * --------------------------------------------------------------------------- */
/**
 * @brief 起 LVGL 并准备一块黑底屏幕做父对象。
 * @return 当前屏幕对象，失败返回 NULL
 */
static lv_obj_t *__demo_lvgl_screen(void)
{
    /* 在 3.5" 屏上把 LVGL 跑起来；lv_vendor_start 会另起一个 LVGL 线程，
     * 之后所有 LVGL 调用都要在 lv_vendor_disp_lock/unlock 之间。 */
    lv_vendor_init((void *)DISPLAY_NAME);
    lv_vendor_start(THREAD_PRIO_1, 1024 * 8);

    lv_vendor_disp_lock();
    lv_obj_t *screen = lv_screen_active();
    if (screen != NULL) {
        lv_obj_set_style_bg_color(screen, lv_color_black(), LV_PART_MAIN);
        lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, LV_PART_MAIN);
    }
    lv_vendor_disp_unlock();

    PR_NOTICE("LVGL ready: %dx%d", (int)LV_HOR_RES, (int)LV_VER_RES);
    return screen;
}

/**
 * @brief 按文件头魔数判断格式，分派到对应示例。
 * @param[in] parent 父对象（屏幕）
 * @param[in] data   图片内存字节
 * @param[in] size   字节数
 * @return OPRT_OK 成功，其它为错误码
 */
static OPERATE_RET __demo_dispatch(lv_obj_t *parent, const uint8_t *data, uint32_t size)
{
    /* PNG: 89 50 4E 47 / GIF: 47 49 46("GIF") / 其余按 JPEG(FF D8) 处理 */
    if (size >= 4 && data[0] == 0x89 && data[1] == 0x50 && data[2] == 0x4E && data[3] == 0x47) {
        return example_png_show(parent, data, size);
    }
    if (size >= 3 && data[0] == 0x47 && data[1] == 0x49 && data[2] == 0x46) {
        return example_gif_show(parent, data, size);
    }
    return example_jpg_show(parent, data, size);
}

OPERATE_RET app_demo_start(void)
{
    OPERATE_RET rt = OPRT_OK;

    /* 1. 起 LVGL，拿到屏幕 */
    lv_obj_t *screen = __demo_lvgl_screen();
    if (screen == NULL) {
        PR_ERR("no active screen");
        return OPRT_COM_ERROR;
    }

    /* 2. 挂载图片来源 + 读出一张图到内存（常驻，不释放） */
    TUYA_CALL_ERR_RETURN(app_source_init());
    uint8_t *data = NULL;
    uint32_t size = 0;
    TUYA_CALL_ERR_RETURN(app_source_load(&data, &size));

    /* 3. 按格式显示（GIF / JPG / PNG 各一个示例文件） */
    rt = __demo_dispatch(screen, data, size);
    if (rt != OPRT_OK) {
        PR_ERR("show image failed (%d)", rt);
    }
    return rt;
}
