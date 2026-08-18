/**
 * @file app_ui.c
 * @brief Home clock + toolbox UI prototype (voltage / continuity / servo)
 * @version 0.1
 * @date 2026-08-14
 * @copyright Copyright (c) Tuya Inc.
 */
#include "app_ui.h"
#include "app_ui_font.h"
#include "tal_api.h"
#include "lvgl.h"
#include "lv_vendor.h"
#include <stdio.h>
#include <string.h>

/* ---------------------------------------------------------------------------
 * Macros
 * --------------------------------------------------------------------------- */
#define UI_BG            0xF3F5F8
#define UI_CARD          0xFFFFFF
#define UI_INK           0x1B2430
#define UI_MUTED         0x6E7B8C
#define UI_LINE          0xE4E8EE
#define UI_ACCENT        0x1F6FEB
#define UI_TEAL          0x0F9D8A
#define UI_AMBER         0xD97706
#define UI_RED           0xDC5A4E
#define UI_PILL_OFF      0xFFF4E0
#define UI_PILL_ON       0xE6F7F2
#define UI_SEG_BG        0xE8EDF3
#define UI_CONT_OFF      0x94A3B8

#define UI_SCR_W         480
#define UI_SCR_H         320
#define UI_TAB_VOLT      0
#define UI_TAB_CONT      1
#define UI_TAB_SERVO     2
#define UI_SERVO_MAX     180
#define UI_VOLT_MAX_MV   3300

#define COLOR(hex)       lv_color_hex(hex)
#define FONT_CJK         (&app_ui_font_18)

/* ---------------------------------------------------------------------------
 * Type definitions
 * --------------------------------------------------------------------------- */
typedef struct {
    lv_obj_t *home;
    lv_obj_t *toolbox;
    lv_obj_t *lbl_time;
    lv_obj_t *lbl_sec;
    lv_obj_t *lbl_date;
    lv_obj_t *lbl_brand;
    lv_obj_t *lbl_cta;
    lv_obj_t *lbl_hint;
    lv_obj_t *net_pill;
    lv_obj_t *lbl_net;
    lv_obj_t *lang_home;
    lv_obj_t *lbl_lang_home;
    lv_obj_t *lang_tb;
    lv_obj_t *lbl_lang_tb;
    lv_obj_t *lbl_tb_title;
    lv_obj_t *seg_btn[3];
    lv_obj_t *page[3];
    lv_obj_t *lbl_volt_title;
    lv_obj_t *lbl_volt_badge;
    lv_obj_t *lbl_volt;
    lv_obj_t *bar_volt;
    lv_obj_t *lbl_volt_hint;
    lv_obj_t *lbl_cont_title;
    lv_obj_t *cont_dot;
    lv_obj_t *lbl_cont;
    lv_obj_t *lbl_cont_sub;
    lv_obj_t *lbl_cont_tip;
    lv_obj_t *lbl_cont_foot;
    lv_obj_t *lbl_beep;
    lv_obj_t *sw_beep;
    lv_obj_t *lbl_servo_title;
    lv_obj_t *lbl_servo;
    lv_obj_t *slider_servo;
    lv_obj_t *lbl_sweep;
    lv_obj_t *sw_sweep;
    lv_obj_t *period_btn[4];
} APP_UI_T;

typedef enum {
    UI_LANG_ZH = 0,
    UI_LANG_EN = 1,
} UI_LANG_E;

typedef struct {
    const char *brand;
    const char *net_idle;
    const char *net_prov;
    const char *net_on;
    const char *net_cloud;
    const char *tools;
    const char *hint;
    const char *tb_title;
    const char *seg[3];
    const char *volt_title;
    const char *volt_badge;
    const char *volt_hint;
    const char *cont_title;
    const char *cont_on;
    const char *cont_off;
    const char *cont_closed;
    const char *cont_open;
    const char *cont_tip;
    const char *cont_foot;
    const char *beep;
    const char *servo_title;
    const char *sweep;
    const char *lang_btn;
} UI_I18N_T;

/* ---------------------------------------------------------------------------
 * File scope variables
 * --------------------------------------------------------------------------- */
static APP_UI_T s_ui;
static APP_NET_STATE_E s_net = APP_NET_IDLE;
static uint32_t s_clock_sec = 8 * 3600 + 30 * 60;
static uint32_t s_volt_mv = 1650;
static bool s_cont_closed = false;
static uint32_t s_servo_deg = 90;
static bool s_sweep_on = false;
static uint32_t s_sweep_period_ms = 1000;
static uint32_t s_active_tab = UI_TAB_VOLT;
static APP_UI_TAB_CB s_tab_cb;
static APP_UI_SERVO_CB s_servo_cb;
static APP_UI_SWEEP_CB s_sweep_cb;
static APP_UI_VISIBLE_CB s_visible_cb;
static APP_UI_BEEP_CB s_beep_cb;
static UI_LANG_E s_lang = UI_LANG_ZH;
static const uint32_t s_period_ms[4] = {500, 1000, 2000, 3000};
static const char *s_period_txt[4] = {"0.5s", "1s", "2s", "3s"};
static const char *s_weekday_zh[7] = {"日", "一", "二", "三", "四", "五", "六"};
static const char *s_weekday_en[7] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
static const UI_I18N_T s_i18n[2] = {
    {
        .brand = "T5 万用表",
        .net_idle = "未联网",
        .net_prov = "配网中",
        .net_on = "已联网",
        .net_cloud = "云端断开",
        .tools = "工具箱",
        .hint = "连续 3 次复位可清配网",
        .tb_title = "工具箱",
        .seg = {"电压", "通断", "舵机"},
        .volt_title = "直流电压",
        .volt_badge = "采样",
        .volt_hint = "量程 0 ~ 3.3 V   ·   P22 ↔ GND",
        .cont_title = "蜂鸣档",
        .cont_on = "通",
        .cont_off = "断",
        .cont_closed = "回路导通",
        .cont_open = "回路开路",
        .cont_tip = "探针 P6 · P7",
        .cont_foot = "P6 激励 · P7 采样   双向检测",
        .beep = "蜂鸣",
        .servo_title = "舵机测试",
        .sweep = "循环扫角",
        .lang_btn = "EN",
    },
    {
        .brand = "T5 Meter",
        .net_idle = "Offline",
        .net_prov = "Pairing",
        .net_on = "Online",
        .net_cloud = "Cloud off",
        .tools = "Tools",
        .hint = "Reset 3 times to unpair",
        .tb_title = "Tools",
        .seg = {"Volt", "Cont", "Servo"},
        .volt_title = "DC Voltage",
        .volt_badge = "Live",
        .volt_hint = "Range 0 ~ 3.3 V   ·   P22 ↔ GND",
        .cont_title = "Continuity",
        .cont_on = "ON",
        .cont_off = "OFF",
        .cont_closed = "Closed",
        .cont_open = "Open",
        .cont_tip = "Probes P6 · P7",
        .cont_foot = "P6 drive · P7 sense   both ways",
        .beep = "Beep",
        .servo_title = "Servo test",
        .sweep = "Sweep",
        .lang_btn = "中",
    },
};

/* ---------------------------------------------------------------------------
 * Forward declarations
 * --------------------------------------------------------------------------- */
static lv_obj_t *__make_label(lv_obj_t *parent, const char *txt, const lv_font_t *font,
                              uint32_t color);
static void __style_card(lv_obj_t *obj);
static void __apply_seg(uint32_t idx);
static void __show_tab(uint32_t idx);
static void __refresh_net(void);
static void __refresh_clock(void);
static void __refresh_volt(void);
static void __refresh_cont(void);
static void __refresh_servo(void);
static void __refresh_period(void);
static void __on_open_toolbox(lv_event_t *e);
static void __on_back_home(lv_event_t *e);
static void __on_seg(lv_event_t *e);
static void __on_servo_slider(lv_event_t *e);
static void __on_sweep_sw(lv_event_t *e);
static void __on_period(lv_event_t *e);
static void __on_lang(lv_event_t *e);
static void __on_beep_sw(lv_event_t *e);
static void __on_tick(lv_timer_t *timer);
static void __apply_landscape(void);
static void __refresh_i18n(void);
static lv_obj_t *__make_lang_btn(lv_obj_t *parent, lv_obj_t **lbl_out);
static void __create_home(void);
static void __create_toolbox(void);
static void __create_volt_page(lv_obj_t *card);
static void __create_cont_page(lv_obj_t *card);
static void __create_servo_page(lv_obj_t *card);

/* ---------------------------------------------------------------------------
 * Function implementations
 * --------------------------------------------------------------------------- */
/**
 * @brief Create a styled label
 * @param[in] parent parent object
 * @param[in] txt initial text
 * @param[in] font text font
 * @param[in] color RGB hex color
 * @return created label
 */
static lv_obj_t *__make_label(lv_obj_t *parent, const char *txt, const lv_font_t *font,
                              uint32_t color)
{
    lv_obj_t *lbl = lv_label_create(parent);
    lv_label_set_text(lbl, txt);
    lv_obj_set_style_text_font(lbl, font, 0);
    lv_obj_set_style_text_color(lbl, COLOR(color), 0);
    lv_obj_set_style_pad_top(lbl, 2, 0);
    lv_obj_set_style_pad_bottom(lbl, 2, 0);
    return lbl;
}

/**
 * @brief Apply the shared white card look
 * @param[in] obj target object
 * @return none
 */
static void __style_card(lv_obj_t *obj)
{
    lv_obj_set_style_bg_color(obj, COLOR(UI_CARD), 0);
    lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(obj, 18, 0);
    lv_obj_set_style_border_width(obj, 1, 0);
    lv_obj_set_style_border_color(obj, COLOR(UI_LINE), 0);
    lv_obj_set_style_shadow_width(obj, 16, 0);
    lv_obj_set_style_shadow_opa(obj, LV_OPA_10, 0);
    lv_obj_set_style_shadow_color(obj, COLOR(UI_INK), 0);
    lv_obj_set_style_shadow_ofs_y(obj, 4, 0);
}

/**
 * @brief Current language strings
 * @return pointer to the active i18n table
 */
static const UI_I18N_T *__tr(void)
{
    return &s_i18n[s_lang];
}

/**
 * @brief Create a compact language toggle pill
 * @param[in] parent parent object
 * @param[out] lbl_out label inside the pill
 * @return the clickable pill
 */
static lv_obj_t *__make_lang_btn(lv_obj_t *parent, lv_obj_t **lbl_out)
{
    lv_obj_t *btn = lv_obj_create(parent);
    lv_obj_remove_style_all(btn);
    lv_obj_set_size(btn, 48, 32);
    lv_obj_set_style_radius(btn, 16, 0);
    lv_obj_set_style_bg_color(btn, COLOR(UI_CARD), 0);
    lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(btn, 1, 0);
    lv_obj_set_style_border_color(btn, COLOR(UI_LINE), 0);
    lv_obj_add_flag(btn, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(btn, __on_lang, LV_EVENT_CLICKED, NULL);
    *lbl_out = __make_label(btn, __tr()->lang_btn, FONT_CJK, UI_INK);
    lv_obj_center(*lbl_out);
    return btn;
}

/**
 * @brief Apply the active language to every stored label
 * @return none
 */
static void __refresh_i18n(void)
{
    const UI_I18N_T *t = __tr();
    uint32_t i;
    lv_label_set_text(s_ui.lbl_lang_home, t->lang_btn);
    lv_label_set_text(s_ui.lbl_lang_tb, t->lang_btn);
    lv_label_set_text(s_ui.lbl_brand, t->brand);
    lv_label_set_text(s_ui.lbl_cta, t->tools);
    lv_label_set_text(s_ui.lbl_hint, t->hint);
    lv_label_set_text(s_ui.lbl_tb_title, t->tb_title);
    for (i = 0; i < 3; i++) {
        lv_label_set_text(lv_obj_get_child(s_ui.seg_btn[i], 0), t->seg[i]);
    }
    lv_label_set_text(s_ui.lbl_volt_title, t->volt_title);
    lv_label_set_text(s_ui.lbl_volt_badge, t->volt_badge);
    lv_label_set_text(s_ui.lbl_volt_hint, t->volt_hint);
    lv_label_set_text(s_ui.lbl_cont_title, t->cont_title);
    lv_label_set_text(s_ui.lbl_cont_tip, t->cont_tip);
    lv_label_set_text(s_ui.lbl_cont_foot, t->cont_foot);
    lv_label_set_text(s_ui.lbl_beep, t->beep);
    lv_label_set_text(s_ui.lbl_servo_title, t->servo_title);
    lv_label_set_text(s_ui.lbl_sweep, t->sweep);
    __refresh_net();
    __refresh_clock();
    __refresh_cont();
}

/**
 * @brief Highlight the active toolbox segment
 * @param[in] idx tab index
 * @return none
 */
static void __apply_seg(uint32_t idx)
{
    uint32_t i;
    for (i = 0; i < 3; i++) {
        bool on = (i == idx);
        lv_obj_set_style_bg_color(s_ui.seg_btn[i], COLOR(on ? UI_CARD : UI_SEG_BG), 0);
        lv_obj_set_style_text_color(lv_obj_get_child(s_ui.seg_btn[i], 0),
                                    COLOR(on ? UI_ACCENT : UI_MUTED), 0);
        lv_obj_set_style_shadow_width(s_ui.seg_btn[i], on ? 10 : 0, 0);
        lv_obj_set_style_shadow_opa(s_ui.seg_btn[i], on ? LV_OPA_20 : LV_OPA_0, 0);
    }
}

/**
 * @brief Show one toolbox page and hide the others
 * @param[in] idx tab index
 * @return none
 */
static void __show_tab(uint32_t idx)
{
    uint32_t i;
    s_active_tab = idx;
    for (i = 0; i < 3; i++) {
        if (i == idx) {
            lv_obj_remove_flag(s_ui.page[i], LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(s_ui.page[i], LV_OBJ_FLAG_HIDDEN);
        }
    }
    __apply_seg(idx);
    if (s_tab_cb != NULL) {
        s_tab_cb((APP_UI_TAB_E)idx);
    }
}

/**
 * @brief Refresh the home network pill
 * @return none
 */
static void __refresh_net(void)
{
    const UI_I18N_T *t = __tr();
    const char *txt = t->net_idle;
    uint32_t fg = UI_AMBER;
    uint32_t bg = UI_PILL_OFF;
    switch (s_net) {
    case APP_NET_PROVISIONING:
        txt = t->net_prov;
        break;
    case APP_NET_CONNECTED:
        txt = t->net_on;
        fg = UI_TEAL;
        bg = UI_PILL_ON;
        break;
    case APP_NET_CLOUD_OFF:
        txt = t->net_cloud;
        break;
    case APP_NET_IDLE:
    default:
        break;
    }
    lv_label_set_text(s_ui.lbl_net, txt);
    lv_obj_set_style_text_color(s_ui.lbl_net, COLOR(fg), 0);
    lv_obj_set_style_bg_color(s_ui.net_pill, COLOR(bg), 0);
}

/**
 * @brief Refresh the home clock labels
 * @return none
 */
static void __refresh_clock(void)
{
    char time_buf[16];
    char sec_buf[8];
    char date_buf[32];
    uint32_t hh = (s_clock_sec / 3600) % 24;
    uint32_t mm = (s_clock_sec / 60) % 60;
    uint32_t ss = s_clock_sec % 60;
    snprintf(time_buf, sizeof(time_buf), "%02u:%02u", (unsigned)hh, (unsigned)mm);
    snprintf(sec_buf, sizeof(sec_buf), "%02u", (unsigned)ss);
    if (s_lang == UI_LANG_EN) {
        snprintf(date_buf, sizeof(date_buf), "Aug 14  %s", s_weekday_en[5]);
    } else {
        snprintf(date_buf, sizeof(date_buf), "8月14日  周%s", s_weekday_zh[5]);
    }
    lv_label_set_text(s_ui.lbl_time, time_buf);
    lv_label_set_text(s_ui.lbl_sec, sec_buf);
    lv_label_set_text(s_ui.lbl_date, date_buf);
}

/**
 * @brief Refresh voltage page widgets
 * @return none
 */
static void __refresh_volt(void)
{
    char buf[16];
    uint32_t mv = s_volt_mv;
    if (mv > UI_VOLT_MAX_MV) {
        mv = UI_VOLT_MAX_MV;
    }
    snprintf(buf, sizeof(buf), "%u.%03u", (unsigned)(mv / 1000), (unsigned)(mv % 1000));
    lv_label_set_text(s_ui.lbl_volt, buf);
    lv_bar_set_value(s_ui.bar_volt, (int32_t)mv, LV_ANIM_OFF);
}

/**
 * @brief Refresh continuity page widgets
 * @return none
 */
static void __refresh_cont(void)
{
    const UI_I18N_T *t = __tr();
    if (s_cont_closed) {
        lv_obj_set_style_bg_color(s_ui.cont_dot, COLOR(UI_TEAL), 0);
        lv_label_set_text(s_ui.lbl_cont, t->cont_on);
        lv_label_set_text(s_ui.lbl_cont_sub, t->cont_closed);
    } else {
        lv_obj_set_style_bg_color(s_ui.cont_dot, COLOR(UI_CONT_OFF), 0);
        lv_label_set_text(s_ui.lbl_cont, t->cont_off);
        lv_label_set_text(s_ui.lbl_cont_sub, t->cont_open);
    }
}

/**
 * @brief Refresh servo angle label and slider
 * @return none
 */
static void __refresh_servo(void)
{
    char buf[16];
    if (s_servo_deg > UI_SERVO_MAX) {
        s_servo_deg = UI_SERVO_MAX;
    }
    snprintf(buf, sizeof(buf), "%u°", (unsigned)s_servo_deg);
    lv_label_set_text(s_ui.lbl_servo, buf);
    if (lv_slider_get_value(s_ui.slider_servo) != (int32_t)s_servo_deg) {
        lv_slider_set_value(s_ui.slider_servo, (int32_t)s_servo_deg, LV_ANIM_OFF);
    }
}

/**
 * @brief Refresh period chip highlight
 * @return none
 */
static void __refresh_period(void)
{
    uint32_t i;
    for (i = 0; i < 4; i++) {
        bool on = (s_period_ms[i] == s_sweep_period_ms);
        lv_obj_set_style_bg_color(s_ui.period_btn[i], COLOR(on ? UI_ACCENT : UI_SEG_BG), 0);
        lv_obj_set_style_text_color(lv_obj_get_child(s_ui.period_btn[i], 0),
                                    COLOR(on ? 0xFFFFFF : UI_MUTED), 0);
    }
}

/**
 * @brief Open the toolbox screen
 * @param[in] e LVGL event
 * @return none
 */
static void __on_open_toolbox(lv_event_t *e)
{
    (void)e;
    lv_screen_load_anim(s_ui.toolbox, LV_SCR_LOAD_ANIM_MOVE_LEFT, 240, 0, false);
    if (s_visible_cb != NULL) {
        s_visible_cb(true);
    }
    if (s_tab_cb != NULL) {
        s_tab_cb((APP_UI_TAB_E)s_active_tab);
    }
}

/**
 * @brief Return to the home screen
 * @param[in] e LVGL event
 * @return none
 */
static void __on_back_home(lv_event_t *e)
{
    (void)e;
    lv_screen_load_anim(s_ui.home, LV_SCR_LOAD_ANIM_MOVE_RIGHT, 240, 0, false);
    if (s_visible_cb != NULL) {
        s_visible_cb(false);
    }
}

/**
 * @brief Handle toolbox segment clicks
 * @param[in] e LVGL event
 * @return none
 */
static void __on_seg(lv_event_t *e)
{
    uint32_t idx = (uint32_t)(uintptr_t)lv_event_get_user_data(e);
    __show_tab(idx);
}

/**
 * @brief Handle servo slider changes
 * @param[in] e LVGL event
 * @return none
 */
static void __on_servo_slider(lv_event_t *e)
{
    lv_obj_t *slider = (lv_obj_t *)lv_event_get_target(e);
    s_servo_deg = (uint32_t)lv_slider_get_value(slider);
    __refresh_servo();
    if (s_servo_cb != NULL) {
        s_servo_cb(s_servo_deg);
    }
}

/**
 * @brief Handle sweep switch
 * @param[in] e LVGL event
 * @return none
 */
static void __on_sweep_sw(lv_event_t *e)
{
    lv_obj_t *sw = (lv_obj_t *)lv_event_get_target(e);
    s_sweep_on = lv_obj_has_state(sw, LV_STATE_CHECKED);
    if (s_sweep_cb != NULL) {
        s_sweep_cb(s_sweep_on, s_sweep_period_ms);
    }
}

/**
 * @brief Handle sweep period chips
 * @param[in] e LVGL event
 * @return none
 */
static void __on_period(lv_event_t *e)
{
    uint32_t idx = (uint32_t)(uintptr_t)lv_event_get_user_data(e);
    if (idx >= 4) {
        return;
    }
    s_sweep_period_ms = s_period_ms[idx];
    __refresh_period();
    if (s_sweep_cb != NULL) {
        s_sweep_cb(s_sweep_on, s_sweep_period_ms);
    }
}

/**
 * @brief Toggle Chinese / English UI strings
 * @param[in] e LVGL event
 * @return none
 */
static void __on_lang(lv_event_t *e)
{
    (void)e;
    s_lang = (s_lang == UI_LANG_ZH) ? UI_LANG_EN : UI_LANG_ZH;
    __refresh_i18n();
}

/**
 * @brief Continuity speaker enable switch
 * @param[in] e LVGL event
 * @return none
 */
static void __on_beep_sw(lv_event_t *e)
{
    lv_obj_t *sw = (lv_obj_t *)lv_event_get_target(e);
    bool on = lv_obj_has_state(sw, LV_STATE_CHECKED);
    if (s_beep_cb != NULL) {
        s_beep_cb(on);
    }
}

/**
 * @brief Periodic UI tick: home clock only
 * @param[in] timer LVGL timer
 * @return none
 */
static void __on_tick(lv_timer_t *timer)
{
    static uint32_t acc_ms;
    const uint32_t period = 80;
    (void)timer;
    acc_ms += period;
    if (acc_ms >= 1000) {
        acc_ms -= 1000;
        s_clock_sec++;
        __refresh_clock();
    }
}

/**
 * @brief Rotate the T5 panel 90 degrees so LVGL draws a 480x320 landscape UI
 * @return none
 */
static void __apply_landscape(void)
{
    lv_display_t *disp = lv_display_get_default();
    if (disp == NULL) {
        return;
    }
    PR_NOTICE("display before rotate %dx%d",
              (int)lv_display_get_horizontal_resolution(disp),
              (int)lv_display_get_vertical_resolution(disp));
    lv_display_set_rotation(disp, LV_DISPLAY_ROTATION_90);
    PR_NOTICE("display after rotate 90 %dx%d",
              (int)lv_display_get_horizontal_resolution(disp),
              (int)lv_display_get_vertical_resolution(disp));
}

/**
 * @brief Build the home / clock screen
 * @return none
 */
static void __create_home(void)
{
    lv_obj_t *scr = lv_obj_create(NULL);
    lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(scr, COLOR(UI_BG), 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    s_ui.home = scr;

    s_ui.lbl_brand = __make_label(scr, __tr()->brand, FONT_CJK, UI_INK);
    lv_obj_align(s_ui.lbl_brand, LV_ALIGN_TOP_LEFT, 24, 18);

    s_ui.lang_home = __make_lang_btn(scr, &s_ui.lbl_lang_home);
    lv_obj_align(s_ui.lang_home, LV_ALIGN_TOP_RIGHT, -16, 16);

    s_ui.net_pill = lv_obj_create(scr);
    lv_obj_remove_style_all(s_ui.net_pill);
    lv_obj_set_size(s_ui.net_pill, LV_SIZE_CONTENT, 32);
    lv_obj_set_style_radius(s_ui.net_pill, 16, 0);
    lv_obj_set_style_bg_opa(s_ui.net_pill, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_hor(s_ui.net_pill, 14, 0);
    lv_obj_set_style_pad_ver(s_ui.net_pill, 4, 0);
    lv_obj_align_to(s_ui.net_pill, s_ui.lang_home, LV_ALIGN_OUT_LEFT_MID, -8, 0);
    s_ui.lbl_net = __make_label(s_ui.net_pill, __tr()->net_idle, FONT_CJK, UI_AMBER);
    lv_obj_center(s_ui.lbl_net);

    s_ui.lbl_time = __make_label(scr, "08:30", &lv_font_montserrat_48, UI_INK);
    lv_obj_align(s_ui.lbl_time, LV_ALIGN_TOP_MID, -18, 78);
    s_ui.lbl_sec = __make_label(scr, "00", &lv_font_montserrat_24, UI_MUTED);
    lv_obj_align_to(s_ui.lbl_sec, s_ui.lbl_time, LV_ALIGN_OUT_RIGHT_BOTTOM, 8, -4);
    s_ui.lbl_date = __make_label(scr, "8月14日  周五", FONT_CJK, UI_MUTED);
    lv_obj_align(s_ui.lbl_date, LV_ALIGN_TOP_MID, 0, 148);

    lv_obj_t *btn = lv_obj_create(scr);
    lv_obj_remove_style_all(btn);
    lv_obj_set_size(btn, 220, 52);
    lv_obj_set_style_radius(btn, 26, 0);
    lv_obj_set_style_bg_color(btn, COLOR(UI_ACCENT), 0);
    lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(btn, COLOR(0x1A5FD0), LV_STATE_PRESSED);
    lv_obj_align(btn, LV_ALIGN_TOP_MID, 0, 210);
    lv_obj_add_flag(btn, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(btn, __on_open_toolbox, LV_EVENT_CLICKED, NULL);
    s_ui.lbl_cta = __make_label(btn, __tr()->tools, FONT_CJK, 0xFFFFFF);
    lv_obj_center(s_ui.lbl_cta);

    s_ui.lbl_hint = __make_label(scr, __tr()->hint, FONT_CJK, UI_MUTED);
    lv_obj_align(s_ui.lbl_hint, LV_ALIGN_BOTTOM_MID, 0, -16);
}

/**
 * @brief Build the voltage page inside the toolbox card
 * @param[in] card parent card
 * @return none
 */
static void __create_volt_page(lv_obj_t *card)
{
    lv_obj_t *page = lv_obj_create(card);
    lv_obj_remove_style_all(page);
    lv_obj_set_size(page, lv_pct(100), lv_pct(100));
    lv_obj_remove_flag(page, LV_OBJ_FLAG_SCROLLABLE);
    s_ui.page[UI_TAB_VOLT] = page;

    s_ui.lbl_volt_title = __make_label(page, __tr()->volt_title, FONT_CJK, UI_MUTED);
    lv_obj_align(s_ui.lbl_volt_title, LV_ALIGN_TOP_LEFT, 18, 10);

    lv_obj_t *badge = lv_obj_create(page);
    lv_obj_remove_style_all(badge);
    lv_obj_set_size(badge, LV_SIZE_CONTENT, 24);
    lv_obj_set_style_radius(badge, 12, 0);
    lv_obj_set_style_bg_color(badge, COLOR(0xEEF3FF), 0);
    lv_obj_set_style_bg_opa(badge, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_hor(badge, 10, 0);
    lv_obj_align(badge, LV_ALIGN_TOP_RIGHT, -16, 10);
    s_ui.lbl_volt_badge = __make_label(badge, __tr()->volt_badge, FONT_CJK, UI_ACCENT);
    lv_obj_center(s_ui.lbl_volt_badge);

    s_ui.lbl_volt = __make_label(page, "1.650", &lv_font_montserrat_48, UI_INK);
    lv_obj_align(s_ui.lbl_volt, LV_ALIGN_TOP_MID, -18, 46);
    lv_obj_t *unit = __make_label(page, "V", &lv_font_montserrat_24, UI_AMBER);
    lv_obj_align_to(unit, s_ui.lbl_volt, LV_ALIGN_OUT_RIGHT_BOTTOM, 8, -2);

    s_ui.bar_volt = lv_bar_create(page);
    lv_obj_set_size(s_ui.bar_volt, 360, 10);
    lv_bar_set_range(s_ui.bar_volt, 0, UI_VOLT_MAX_MV);
    lv_obj_set_style_bg_color(s_ui.bar_volt, COLOR(UI_SEG_BG), LV_PART_MAIN);
    lv_obj_set_style_bg_color(s_ui.bar_volt, COLOR(UI_AMBER), LV_PART_INDICATOR);
    lv_obj_set_style_radius(s_ui.bar_volt, 6, LV_PART_MAIN);
    lv_obj_set_style_radius(s_ui.bar_volt, 6, LV_PART_INDICATOR);
    lv_obj_align(s_ui.bar_volt, LV_ALIGN_TOP_MID, 0, 118);

    s_ui.lbl_volt_hint = __make_label(page, __tr()->volt_hint, FONT_CJK, UI_MUTED);
    lv_obj_align(s_ui.lbl_volt_hint, LV_ALIGN_BOTTOM_MID, 0, -12);
}

/**
 * @brief Build the continuity page inside the toolbox card
 * @param[in] card parent card
 * @return none
 */
static void __create_cont_page(lv_obj_t *card)
{
    lv_obj_t *page = lv_obj_create(card);
    lv_obj_remove_style_all(page);
    lv_obj_set_size(page, lv_pct(100), lv_pct(100));
    lv_obj_remove_flag(page, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(page, LV_OBJ_FLAG_HIDDEN);
    s_ui.page[UI_TAB_CONT] = page;

    s_ui.lbl_cont_title = __make_label(page, __tr()->cont_title, FONT_CJK, UI_MUTED);
    lv_obj_align(s_ui.lbl_cont_title, LV_ALIGN_TOP_LEFT, 18, 10);

    lv_obj_t *beep_row = lv_obj_create(page);
    lv_obj_remove_style_all(beep_row);
    lv_obj_set_size(beep_row, 150, 36);
    lv_obj_align(beep_row, LV_ALIGN_TOP_RIGHT, -10, 4);
    s_ui.lbl_beep = __make_label(beep_row, __tr()->beep, FONT_CJK, UI_INK);
    lv_obj_align(s_ui.lbl_beep, LV_ALIGN_LEFT_MID, 0, 0);
    s_ui.sw_beep = lv_switch_create(beep_row);
    lv_obj_set_size(s_ui.sw_beep, 46, 26);
    lv_obj_align(s_ui.sw_beep, LV_ALIGN_RIGHT_MID, 0, 0);
    lv_obj_set_style_bg_color(s_ui.sw_beep, COLOR(UI_ACCENT), LV_PART_INDICATOR | LV_STATE_CHECKED);
    lv_obj_add_state(s_ui.sw_beep, LV_STATE_CHECKED);
    lv_obj_add_event_cb(s_ui.sw_beep, __on_beep_sw, LV_EVENT_VALUE_CHANGED, NULL);

    s_ui.cont_dot = lv_obj_create(page);
    lv_obj_remove_style_all(s_ui.cont_dot);
    lv_obj_set_size(s_ui.cont_dot, 84, 84);
    lv_obj_set_style_radius(s_ui.cont_dot, 42, 0);
    lv_obj_set_style_bg_opa(s_ui.cont_dot, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(s_ui.cont_dot, COLOR(UI_CONT_OFF), 0);
    lv_obj_align(s_ui.cont_dot, LV_ALIGN_LEFT_MID, 32, 10);
    s_ui.lbl_cont = __make_label(s_ui.cont_dot, __tr()->cont_off, FONT_CJK, 0xFFFFFF);
    lv_obj_center(s_ui.lbl_cont);

    s_ui.lbl_cont_sub = __make_label(page, __tr()->cont_open, FONT_CJK, UI_INK);
    lv_obj_align(s_ui.lbl_cont_sub, LV_ALIGN_LEFT_MID, 136, -4);
    s_ui.lbl_cont_tip = __make_label(page, __tr()->cont_tip, FONT_CJK, UI_MUTED);
    lv_obj_align(s_ui.lbl_cont_tip, LV_ALIGN_LEFT_MID, 136, 24);

    s_ui.lbl_cont_foot = __make_label(page, __tr()->cont_foot, FONT_CJK, UI_MUTED);
    lv_obj_align(s_ui.lbl_cont_foot, LV_ALIGN_BOTTOM_MID, 0, -12);
}

/**
 * @brief Build the servo page inside the toolbox card
 * @param[in] card parent card
 * @return none
 */
static void __create_servo_page(lv_obj_t *card)
{
    uint32_t i;
    lv_obj_t *page = lv_obj_create(card);
    lv_obj_remove_style_all(page);
    lv_obj_set_size(page, lv_pct(100), lv_pct(100));
    lv_obj_remove_flag(page, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(page, LV_OBJ_FLAG_HIDDEN);
    s_ui.page[UI_TAB_SERVO] = page;

    s_ui.lbl_servo_title = __make_label(page, __tr()->servo_title, FONT_CJK, UI_MUTED);
    lv_obj_align(s_ui.lbl_servo_title, LV_ALIGN_TOP_LEFT, 18, 8);

    s_ui.lbl_servo = __make_label(page, "90°", &lv_font_montserrat_28, UI_INK);
    lv_obj_align(s_ui.lbl_servo, LV_ALIGN_TOP_RIGHT, -20, 6);

    s_ui.slider_servo = lv_slider_create(page);
    lv_obj_set_size(s_ui.slider_servo, 360, 10);
    lv_slider_set_range(s_ui.slider_servo, 0, UI_SERVO_MAX);
    lv_slider_set_value(s_ui.slider_servo, 90, LV_ANIM_OFF);
    lv_obj_set_style_bg_color(s_ui.slider_servo, COLOR(UI_SEG_BG), LV_PART_MAIN);
    lv_obj_set_style_bg_color(s_ui.slider_servo, COLOR(UI_ACCENT), LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(s_ui.slider_servo, COLOR(UI_ACCENT), LV_PART_KNOB);
    lv_obj_align(s_ui.slider_servo, LV_ALIGN_TOP_MID, 0, 52);
    lv_obj_add_event_cb(s_ui.slider_servo, __on_servo_slider, LV_EVENT_VALUE_CHANGED, NULL);

    lv_obj_t *row = lv_obj_create(page);
    lv_obj_remove_style_all(row);
    lv_obj_set_size(row, 400, 36);
    lv_obj_align(row, LV_ALIGN_TOP_MID, 0, 78);
    s_ui.lbl_sweep = __make_label(row, __tr()->sweep, FONT_CJK, UI_INK);
    lv_obj_align(s_ui.lbl_sweep, LV_ALIGN_LEFT_MID, 0, 0);
    s_ui.sw_sweep = lv_switch_create(row);
    lv_obj_set_size(s_ui.sw_sweep, 46, 26);
    lv_obj_align(s_ui.sw_sweep, LV_ALIGN_RIGHT_MID, 0, 0);
    lv_obj_set_style_bg_color(s_ui.sw_sweep, COLOR(UI_ACCENT), LV_PART_INDICATOR | LV_STATE_CHECKED);
    lv_obj_add_event_cb(s_ui.sw_sweep, __on_sweep_sw, LV_EVENT_VALUE_CHANGED, NULL);

    for (i = 0; i < 4; i++) {
        s_ui.period_btn[i] = lv_obj_create(page);
        lv_obj_remove_style_all(s_ui.period_btn[i]);
        lv_obj_set_size(s_ui.period_btn[i], 84, 32);
        lv_obj_set_style_radius(s_ui.period_btn[i], 16, 0);
        lv_obj_set_style_bg_opa(s_ui.period_btn[i], LV_OPA_COVER, 0);
        lv_obj_align(s_ui.period_btn[i], LV_ALIGN_BOTTOM_LEFT, 20 + (int32_t)i * 96, -14);
        lv_obj_add_flag(s_ui.period_btn[i], LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(s_ui.period_btn[i], __on_period, LV_EVENT_CLICKED, (void *)(uintptr_t)i);
        lv_obj_t *lbl = __make_label(s_ui.period_btn[i], s_period_txt[i], &lv_font_montserrat_16, UI_MUTED);
        lv_obj_center(lbl);
    }
}

/**
 * @brief Build the toolbox screen with three tool pages
 * @return none
 */
static void __create_toolbox(void)
{
    uint32_t i;
    lv_obj_t *scr = lv_obj_create(NULL);
    lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(scr, COLOR(UI_BG), 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    s_ui.toolbox = scr;

    lv_obj_t *back = lv_obj_create(scr);
    lv_obj_remove_style_all(back);
    lv_obj_set_size(back, 44, 44);
    lv_obj_set_style_radius(back, 22, 0);
    lv_obj_set_style_bg_color(back, COLOR(UI_CARD), 0);
    lv_obj_set_style_bg_opa(back, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(back, 1, 0);
    lv_obj_set_style_border_color(back, COLOR(UI_LINE), 0);
    lv_obj_align(back, LV_ALIGN_TOP_LEFT, 16, 10);
    lv_obj_add_flag(back, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(back, __on_back_home, LV_EVENT_CLICKED, NULL);
    lv_obj_t *back_lbl = __make_label(back, "←", FONT_CJK, UI_INK);
    lv_obj_center(back_lbl);

    s_ui.lbl_tb_title = __make_label(scr, __tr()->tb_title, FONT_CJK, UI_INK);
    lv_obj_align(s_ui.lbl_tb_title, LV_ALIGN_TOP_LEFT, 72, 20);

    s_ui.lang_tb = __make_lang_btn(scr, &s_ui.lbl_lang_tb);
    lv_obj_align(s_ui.lang_tb, LV_ALIGN_TOP_RIGHT, -16, 16);

    lv_obj_t *seg = lv_obj_create(scr);
    lv_obj_remove_style_all(seg);
    lv_obj_set_size(seg, 440, 44);
    lv_obj_set_style_radius(seg, 22, 0);
    lv_obj_set_style_bg_color(seg, COLOR(UI_SEG_BG), 0);
    lv_obj_set_style_bg_opa(seg, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_all(seg, 4, 0);
    lv_obj_align(seg, LV_ALIGN_TOP_MID, 0, 58);
    for (i = 0; i < 3; i++) {
        s_ui.seg_btn[i] = lv_obj_create(seg);
        lv_obj_remove_style_all(s_ui.seg_btn[i]);
        lv_obj_set_size(s_ui.seg_btn[i], 142, 36);
        lv_obj_set_style_radius(s_ui.seg_btn[i], 18, 0);
        lv_obj_set_style_bg_opa(s_ui.seg_btn[i], LV_OPA_COVER, 0);
        lv_obj_set_style_shadow_color(s_ui.seg_btn[i], COLOR(UI_INK), 0);
        lv_obj_set_pos(s_ui.seg_btn[i], (int32_t)(4 + i * 144), 4);
        lv_obj_add_flag(s_ui.seg_btn[i], LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(s_ui.seg_btn[i], __on_seg, LV_EVENT_CLICKED, (void *)(uintptr_t)i);
        lv_obj_t *lbl = __make_label(s_ui.seg_btn[i], __tr()->seg[i], FONT_CJK, UI_MUTED);
        lv_obj_center(lbl);
    }

    lv_obj_t *card = lv_obj_create(scr);
    lv_obj_remove_style_all(card);
    lv_obj_set_size(card, 440, 196);
    __style_card(card);
    lv_obj_align(card, LV_ALIGN_TOP_MID, 0, 112);
    lv_obj_remove_flag(card, LV_OBJ_FLAG_SCROLLABLE);

    __create_volt_page(card);
    __create_cont_page(card);
    __create_servo_page(card);
}

/**
 * @brief Create home and toolbox screens
 * @return OPRT_OK on success
 */
OPERATE_RET app_ui_init(void)
{
    memset(&s_ui, 0, sizeof(s_ui));
    __apply_landscape();
    __create_home();
    __create_toolbox();
    __refresh_net();
    __refresh_clock();
    __refresh_volt();
    __refresh_cont();
    __refresh_servo();
    __refresh_period();
    __show_tab(UI_TAB_VOLT);
    lv_screen_load(s_ui.home);
    lv_timer_create(__on_tick, 80, NULL);
    PR_NOTICE("ui ready");
    return OPRT_OK;
}

/**
 * @brief Register hardware callbacks for toolbox actions
 * @param[in] tab_cb active tool page changed
 * @param[in] servo_cb slider angle changed
 * @param[in] sweep_cb sweep switch or period changed
 * @param[in] visible_cb toolbox shown or hidden
 * @return none
 */
void app_ui_set_tool_cbs(APP_UI_TAB_CB tab_cb, APP_UI_SERVO_CB servo_cb,
                         APP_UI_SWEEP_CB sweep_cb, APP_UI_VISIBLE_CB visible_cb,
                         APP_UI_BEEP_CB beep_cb)
{
    s_tab_cb = tab_cb;
    s_servo_cb = servo_cb;
    s_sweep_cb = sweep_cb;
    s_visible_cb = visible_cb;
    s_beep_cb = beep_cb;
}

/**
 * @brief Update the network status pill on the home screen
 * @param[in] state current network / cloud state
 * @return none
 */
void app_ui_set_net_state(APP_NET_STATE_E state)
{
    s_net = state;
    if (s_ui.lbl_net != NULL) {
        lv_vendor_disp_lock();
        __refresh_net();
        lv_vendor_disp_unlock();
    }
}

/**
 * @brief Push a voltage reading into the toolbox page
 * @param[in] millivolt DC millivolts, 0~3300
 * @return none
 */
void app_ui_set_voltage_mv(uint32_t millivolt)
{
    s_volt_mv = millivolt;
    if (s_ui.lbl_volt != NULL) {
        lv_vendor_disp_lock();
        __refresh_volt();
        lv_vendor_disp_unlock();
    }
}

/**
 * @brief Push a continuity result into the toolbox page
 * @param[in] closed true if the loop is closed
 * @return none
 */
void app_ui_set_continuity(bool closed)
{
    s_cont_closed = closed;
    if (s_ui.lbl_cont != NULL) {
        lv_vendor_disp_lock();
        __refresh_cont();
        lv_vendor_disp_unlock();
    }
}

/**
 * @brief Push a servo angle into the toolbox page
 * @param[in] degree 0~180
 * @return none
 */
void app_ui_set_servo_deg(uint32_t degree)
{
    s_servo_deg = degree;
    if (s_ui.lbl_servo != NULL) {
        lv_vendor_disp_lock();
        __refresh_servo();
        lv_vendor_disp_unlock();
    }
}
