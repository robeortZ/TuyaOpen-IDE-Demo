/**
 * @file app_desktop_ui.c
 * @brief LVGL 9 desktop UI overlay for TuyaOpen AI Chat Bot (320x480 / 480x320).
 *        Zero SDK modifications: mounts Home, App Launcher, To-Do, Pomodoro,
 *        Weather, Settings, About, and Fullscreen Screensaver on top of lv_scr_act().
 */

#include "app_desktop_ui.h"

#if defined(ENABLE_COMP_AI_DISPLAY) && (ENABLE_COMP_AI_DISPLAY == 1) && \
    defined(ENABLE_LIBLVGL) && (ENABLE_LIBLVGL == 1)

#include <stdio.h>
#include <string.h>

#include "lvgl.h"
#include "lv_vendor.h"
#include "tal_api.h"
#include "tal_time_service.h"
#include "tuya_iot.h"
#include "tuya_authorize.h"
#include "ai_ui_icon_font.h"
#include "font_awesome_symbols.h"
#include "tal_image.h"
#include "ai_audio_player.h"

#include "app_pid_cli.h"
#include "app_settings.h"
#include "app_todo.h"
#include "app_weather.h"
#include "app_pomodoro.h"
#include "app_ss_wallpaper.h"

LV_FONT_DECLARE(font_clock_88);

#if defined(ENABLE_BT_A2DP_SOURCE) && (ENABLE_BT_A2DP_SOURCE == 1)
extern void __wechat_bt_spk_open_cb(lv_event_t *e);
#endif

/***********************************************************
 ************************macro define***********************
 ***********************************************************/
#define FAB_SIZE              40
#define STATUS_BAR_H          40
#define HEADER_H              42

#if defined(LV_FONT_MONTSERRAT_48) && (LV_FONT_MONTSERRAT_48 == 1)
#define FONT_CLOCK_BIG        (&lv_font_montserrat_48)
#elif defined(LV_FONT_MONTSERRAT_24) && (LV_FONT_MONTSERRAT_24 == 1)
#define FONT_CLOCK_BIG        (&lv_font_montserrat_24)
#else
#define FONT_CLOCK_BIG        LV_FONT_DEFAULT
#endif

#if defined(LV_FONT_MONTSERRAT_24) && (LV_FONT_MONTSERRAT_24 == 1)
#define FONT_NUM_MED          (&lv_font_montserrat_24)
#else
#define FONT_NUM_MED          LV_FONT_DEFAULT
#endif

#if defined(LV_FONT_MONTSERRAT_16) && (LV_FONT_MONTSERRAT_16 == 1)
#define FONT_ASCII_16         (&lv_font_montserrat_16)
#else
#define FONT_ASCII_16         LV_FONT_DEFAULT
#endif

#if defined(LV_FONT_MONTSERRAT_14) && (LV_FONT_MONTSERRAT_14 == 1)
#define FONT_ASCII_14         (&lv_font_montserrat_14)
#else
#define FONT_ASCII_14         LV_FONT_DEFAULT
#endif

/***********************************************************
 ***********************typedef define**********************
 ***********************************************************/
typedef enum {
    APP_PAGE_HOME = 0,
    APP_PAGE_LAUNCHER,
    APP_PAGE_CHAT,
    APP_PAGE_TODO,
    APP_PAGE_POMODORO,
    APP_PAGE_WEATHER,
    APP_PAGE_SETTINGS,
    APP_PAGE_ABOUT,
    APP_PAGE_MAX
} APP_PAGE_E;

typedef struct {
    APP_PAGE_E cur_page;
    APP_PAGE_E prev_page;
    bool       ss_active;
    bool       show_done_todos;

    const lv_font_t *font_text;
    const lv_font_t *font_icon;

    lv_obj_t *pages[APP_PAGE_MAX];
    lv_obj_t *menu_fab;
    lv_obj_t *menu_fab_icon;
    lv_obj_t *fab_badge;
    lv_obj_t *fab_badge_lbl;

    /* Home */
    lv_obj_t *home_time_lbl;
    lv_obj_t *home_date_lbl;
    lv_obj_t *home_w_temp_lbl;
    lv_obj_t *home_w_desc_lbl;
    lv_obj_t *home_todo_stat_lbl;
    lv_obj_t *home_todo_next_lbl;
    lv_obj_t *home_todo_bar;
    lv_obj_t *home_btn_chat_lbl;
    lv_obj_t *home_btn_pomo_lbl;

    /* Launcher */
    lv_obj_t *launcher_title_lbl;
    lv_obj_t *launcher_grid;
    lv_obj_t *tile_objs[6];
    lv_obj_t *tile_labels[6];
    lv_obj_t *tile_todo_badge;
    lv_obj_t *tile_todo_badge_lbl;

    /* Landscape-only right companion panel on AI Chat page */
    lv_obj_t *chat_emo_panel;
    lv_obj_t *chat_emo_clock_lbl;
    lv_obj_t *chat_emo_halo;
    lv_obj_t *chat_emo_icon_lbl;
    lv_obj_t *chat_emo_name_lbl;
    lv_obj_t *chat_emo_state_lbl;

    /* Underlying SDK WeChat UI roots (resized on rotation without modifying SDK) */
    lv_obj_t *wechat_screen;
    lv_obj_t *wechat_picture;
    bool      wechat_subpage_was_open;

    /* To-Do */
    lv_obj_t *todo_title_lbl;
    lv_obj_t *todo_slogan_lbl;
    lv_obj_t *todo_prog_lbl;
    lv_obj_t *todo_prog_bar;
    lv_obj_t *todo_list_cont;
    lv_obj_t *todo_footer_stat_lbl;
    lv_obj_t *todo_toggle_done_lbl;
    lv_obj_t *todo_clear_done_lbl;

    /* Pomodoro */
    lv_obj_t *pomo_title_lbl;
    lv_obj_t *pomo_body;
    lv_obj_t *pomo_left_box;
    lv_obj_t *pomo_right_box;
    lv_obj_t *pomo_tab_focus;
    lv_obj_t *pomo_tab_break;
    lv_obj_t *pomo_arc;
    lv_obj_t *pomo_time_lbl;
    lv_obj_t *pomo_state_lbl;
    lv_obj_t *pomo_slider;
    lv_obj_t *pomo_slider_lbl;
    lv_obj_t *pomo_toggle_lbl;

    /* Weather */
    lv_obj_t *w_title_lbl;
    lv_obj_t *w_city_lbl;
    lv_obj_t *w_temp_lbl;
    lv_obj_t *w_desc_lbl;
    lv_obj_t *w_humi_val;
    lv_obj_t *w_wind_val;
    lv_obj_t *w_aqi_val;
    lv_obj_t *w_fc_lbl[3];

    /* Settings */
    lv_obj_t *set_title_lbl;
    lv_obj_t *set_bright_lbl;
    lv_obj_t *set_bright_val;
    lv_obj_t *set_bright_slider;
    lv_obj_t *set_vol_lbl;
    lv_obj_t *set_vol_val;
    lv_obj_t *set_vol_slider;
    lv_obj_t *set_rot_lbl;
    lv_obj_t *set_rot_btns[3];
    lv_obj_t *set_ss_lbl;
    lv_obj_t *set_ss_btns[4];
    lv_obj_t *set_lang_lbl;
    lv_obj_t *set_lang_btns[2];
    lv_obj_t *set_bt_lbl;
    lv_obj_t *set_about_lbl;
    lv_obj_t *set_reset_lbl;

    /* About */
    lv_obj_t *about_title_lbl;
    lv_obj_t *about_pid_val;
    lv_obj_t *about_uuid_val;

    /* Screensaver (fullscreen on lv_layer_top) */
    lv_obj_t *ss_overlay;
    lv_obj_t *ss_wp_img;
    lv_obj_t *ss_clock_box;
    lv_obj_t *ss_hour_lbl;
    lv_obj_t *ss_min_lbl;
    lv_obj_t *ss_bottom_pill;
    lv_obj_t *ss_bottom_lbl;

    /* Confirm/Alert Modal */
    lv_obj_t *modal_bg;

    lv_timer_t *ui_timer;
} APP_DESKTOP_UI_T;

static APP_DESKTOP_UI_T sg_ui = {0};

/* Cross-thread dirty flags (consumed inside LVGL timer) */
static volatile bool sg_dirty_todo    = false;
static volatile bool sg_dirty_pomo    = false;
static volatile bool sg_dirty_weather = false;
static volatile bool sg_dirty_emo     = false;
static volatile bool sg_pomo_finished = false;
static volatile int  sg_req_page      = -1;
static volatile bool sg_req_pomo_auto = false;
static uint32_t      sg_tick_div      = 0;

static char sg_emo_name[32]     = "NEUTRAL";
static char sg_emo_state_zh[24] = "待命";
static char sg_emo_state_en[24] = "Standby";

static uint8_t        *sg_ss_wp_buf = NULL;
static lv_image_dsc_t  sg_ss_wp_dsc = {0};
static char            sg_ss_date_cache[48] = "12-16";
static char            sg_ss_weather_cache[48] = "20°C";

/***********************************************************
 ***********************i18n helper*************************
 ***********************************************************/
static inline bool __is_en(void)
{
    return app_settings_get_lang() == APP_LANG_EN;
}

static inline const char *__tr(const char *zh, const char *en)
{
    return __is_en() ? en : zh;
}

/***********************************************************
 *******************forward declarations********************
 ***********************************************************/
static void __switch_page(APP_PAGE_E page);
static void __refresh_todo_ui(void);
static void __refresh_pomo_ui(void);
static void __refresh_weather_ui(void);
static void __refresh_emotion_ui(void);
static void __refresh_clock_ui(void);
static void __refresh_lang_ui(void);
static void __relayout_screen(void);
static void __show_pomo_done_modal(void);
static void __show_reset_confirm_modal(void);

/***********************************************************
 *******************cross-thread callbacks******************
 ***********************************************************/
static void __on_todo_changed(void)
{
    sg_dirty_todo = true;
}

static void __on_todo_due_ui(const APP_TODO_ITEM_T *item)
{
    (void)item;
    sg_req_page = (int)APP_PAGE_CHAT;
    sg_dirty_todo = true;
}

static void __on_pomo_tick(const APP_POMO_STATE_T *st, bool finished)
{
    (void)st;
    sg_dirty_pomo = true;
    if (finished) {
        sg_pomo_finished = true;
    }
}

static void __on_weather_update(const APP_WEATHER_INFO_T *info)
{
    (void)info;
    sg_dirty_weather = true;
}

void app_desktop_ui_open_pomodoro(bool auto_start)
{
    sg_req_pomo_auto = auto_start;
    sg_req_page = (int)APP_PAGE_POMODORO;
    sg_dirty_pomo = true;
}

void app_desktop_ui_open_chat(void)
{
    sg_req_page = (int)APP_PAGE_CHAT;
}

void app_desktop_ui_set_emotion(const char *emo_name, const char *state_zh, const char *state_en)
{
    if (emo_name != NULL && emo_name[0] != '\0') {
        snprintf(sg_emo_name, sizeof(sg_emo_name), "%s", emo_name);
    }
    if (state_zh != NULL && state_zh[0] != '\0') {
        snprintf(sg_emo_state_zh, sizeof(sg_emo_state_zh), "%s", state_zh);
    }
    if (state_en != NULL && state_en[0] != '\0') {
        snprintf(sg_emo_state_en, sizeof(sg_emo_state_en), "%s", state_en);
    }
    sg_dirty_emo = true;
}

/***********************************************************
 *******************LVGL style helpers**********************
 ***********************************************************/
static lv_obj_t *__create_page_base(lv_obj_t *parent, uint32_t bg_hex)
{
    lv_obj_t *p = lv_obj_create(parent);
    lv_obj_set_size(p, lv_display_get_horizontal_resolution(NULL),
                    lv_display_get_vertical_resolution(NULL));
    lv_obj_align(p, LV_ALIGN_TOP_LEFT, 0, 0);
    lv_obj_set_style_bg_color(p, lv_color_hex(bg_hex), 0);
    lv_obj_set_style_bg_opa(p, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(p, 0, 0);
    lv_obj_set_style_radius(p, 0, 0);
    lv_obj_set_style_pad_all(p, 0, 0);
    lv_obj_set_style_text_font(p, sg_ui.font_text, 0);
    lv_obj_clear_flag(p, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(p, LV_OBJ_FLAG_HIDDEN);
    return p;
}

static void __back_to_launcher_cb(lv_event_t *e)
{
    (void)e;
    __switch_page(APP_PAGE_LAUNCHER);
}

static void __back_to_settings_cb(lv_event_t *e)
{
    (void)e;
    __switch_page(APP_PAGE_SETTINGS);
}

static lv_obj_t *__create_header(lv_obj_t *parent, const char *title,
                                 lv_event_cb_t back_cb, bool dark_theme,
                                 lv_obj_t **out_title_lbl)
{
    lv_obj_t *hdr = lv_obj_create(parent);
    lv_obj_set_size(hdr, LV_PCT(100), HEADER_H);
    lv_obj_set_style_radius(hdr, 0, 0);
    lv_obj_set_style_border_width(hdr, dark_theme ? 0 : 1, 0);
    lv_obj_set_style_border_side(hdr, LV_BORDER_SIDE_BOTTOM, 0);
    lv_obj_set_style_border_color(hdr, lv_color_hex(0xE5E7EB), 0);
    lv_obj_set_style_bg_color(hdr, dark_theme ? lv_color_hex(0x1D4ED8) : lv_color_white(), 0);
    lv_obj_set_style_bg_opa(hdr, dark_theme ? LV_OPA_30 : LV_OPA_COVER, 0);
    lv_obj_set_style_pad_hor(hdr, 10, 0);
    lv_obj_set_style_pad_ver(hdr, 0, 0);
    lv_obj_set_flex_flow(hdr, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(hdr, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(hdr, 10, 0);
    lv_obj_clear_flag(hdr, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *back = lv_btn_create(hdr);
    lv_obj_set_size(back, 32, 30);
    lv_obj_set_style_radius(back, 8, 0);
    lv_obj_set_style_bg_color(back, dark_theme ? lv_color_white() : lv_color_hex(0xF1F5F9), 0);
    lv_obj_set_style_bg_opa(back, dark_theme ? LV_OPA_20 : LV_OPA_COVER, 0);
    lv_obj_set_style_shadow_width(back, 0, 0);
    lv_obj_set_style_pad_all(back, 0, 0);
    lv_obj_add_event_cb(back, back_cb, LV_EVENT_CLICKED, NULL);

    lv_obj_t *back_lbl = lv_label_create(back);
    lv_obj_set_style_text_font(back_lbl, sg_ui.font_icon, 0);
    lv_obj_set_style_text_color(back_lbl, dark_theme ? lv_color_white() : lv_color_hex(0x0F172A), 0);
    lv_label_set_text(back_lbl, FONT_AWESOME_MICARROW_LEFT);
    lv_obj_center(back_lbl);

    lv_obj_t *tlbl = lv_label_create(hdr);
    lv_obj_set_flex_grow(tlbl, 1);
    lv_obj_set_style_text_color(tlbl, dark_theme ? lv_color_white() : lv_color_hex(0x0F172A), 0);
    lv_label_set_text(tlbl, title);
    if (out_title_lbl) {
        *out_title_lbl = tlbl;
    }
    return hdr;
}

/***********************************************************
 *******************page switching & screensaver************
 ***********************************************************/
static void __hide_screensaver(void)
{
    if (sg_ui.ss_active && sg_ui.ss_overlay != NULL) {
        sg_ui.ss_active = false;
        lv_obj_add_flag(sg_ui.ss_overlay, LV_OBJ_FLAG_HIDDEN);
        lv_display_trigger_activity(NULL);
    }
}

static void __show_screensaver(void)
{
    if (!sg_ui.ss_active && sg_ui.ss_overlay != NULL) {
        sg_ui.ss_active = true;
        __refresh_clock_ui();
        lv_obj_clear_flag(sg_ui.ss_overlay, LV_OBJ_FLAG_HIDDEN);
        lv_obj_move_foreground(sg_ui.ss_overlay);
    }
}

static void __ss_click_cb(lv_event_t *e)
{
    (void)e;
    __hide_screensaver();
}

static void __switch_page(APP_PAGE_E page)
{
    if (page >= APP_PAGE_MAX) {
        return;
    }
    __hide_screensaver();

    if (page == APP_PAGE_LAUNCHER && sg_ui.cur_page != APP_PAGE_LAUNCHER) {
        sg_ui.prev_page = sg_ui.cur_page;
    }
    sg_ui.cur_page = page;

    for (int i = 0; i < APP_PAGE_MAX; i++) {
        if (sg_ui.pages[i] != NULL) {
            if (i == (int)page) {
                lv_obj_clear_flag(sg_ui.pages[i], LV_OBJ_FLAG_HIDDEN);
                lv_obj_move_foreground(sg_ui.pages[i]);
            } else {
                lv_obj_add_flag(sg_ui.pages[i], LV_OBJ_FLAG_HIDDEN);
            }
        }
    }

    /* Landscape-only right emotion companion panel on AI Chat page */
    if (sg_ui.chat_emo_panel != NULL) {
        bool is_land = lv_display_get_horizontal_resolution(NULL) >
                       lv_display_get_vertical_resolution(NULL);
        if (page == APP_PAGE_CHAT && is_land) {
            lv_obj_clear_flag(sg_ui.chat_emo_panel, LV_OBJ_FLAG_HIDDEN);
            lv_obj_move_foreground(sg_ui.chat_emo_panel);
            __refresh_emotion_ui();
        } else {
            lv_obj_add_flag(sg_ui.chat_emo_panel, LV_OBJ_FLAG_HIDDEN);
        }
    }

    /* Bottom-left FAB: Home shows Menu icon + badge; Chat shows Back arrow (no Home icon) */
    if (sg_ui.menu_fab != NULL) {
        if (page == APP_PAGE_HOME || page == APP_PAGE_CHAT) {
            lv_obj_clear_flag(sg_ui.menu_fab, LV_OBJ_FLAG_HIDDEN);
            lv_obj_move_foreground(sg_ui.menu_fab);
            if (sg_ui.menu_fab_icon != NULL) {
                lv_label_set_text(sg_ui.menu_fab_icon,
                                  (page == APP_PAGE_CHAT) ? FONT_AWESOME_MICARROW_LEFT : FONT_AWESOME_HOME);
            }
            if (sg_ui.fab_badge != NULL) {
                if (page == APP_PAGE_CHAT) {
                    lv_obj_add_flag(sg_ui.fab_badge, LV_OBJ_FLAG_HIDDEN);
                } else {
                    uint16_t active = 0;
                    app_todo_get_counts(NULL, &active, NULL);
                    if (active > 0) {
                        lv_obj_clear_flag(sg_ui.fab_badge, LV_OBJ_FLAG_HIDDEN);
                    }
                }
            }
        } else {
            lv_obj_add_flag(sg_ui.menu_fab, LV_OBJ_FLAG_HIDDEN);
        }
    }

    if (page == APP_PAGE_TODO) {
        __refresh_todo_ui();
    } else if (page == APP_PAGE_POMODORO) {
        __refresh_pomo_ui();
    } else if (page == APP_PAGE_WEATHER) {
        __refresh_weather_ui();
        app_weather_request_refresh();
    } else if (page == APP_PAGE_ABOUT && sg_ui.about_pid_val != NULL) {
        lv_label_set_text(sg_ui.about_pid_val, app_pid_get_active(NULL, 0));
    }
}

/***********************************************************
 *******************1. HOME PAGE****************************
 ***********************************************************/
static void __nav_click_cb(lv_event_t *e)
{
    APP_PAGE_E target = (APP_PAGE_E)(intptr_t)lv_event_get_user_data(e);
    __switch_page(target);
}

static void __build_home_page(lv_obj_t *scr)
{
    lv_obj_t *p = __create_page_base(scr, 0x172554);
    lv_obj_set_style_bg_grad_color(p, lv_color_hex(0x0F172A), 0);
    lv_obj_set_style_bg_grad_dir(p, LV_GRAD_DIR_VER, 0);
    lv_obj_set_flex_flow(p, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(p, 14, 0);
    lv_obj_set_style_pad_bottom(p, 64, 0);
    lv_obj_set_style_pad_row(p, 11, 0);
    lv_obj_add_flag(p, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scrollbar_mode(p, LV_SCROLLBAR_MODE_OFF);
    sg_ui.pages[APP_PAGE_HOME] = p;

    /* Clock & Date */
    sg_ui.home_time_lbl = lv_label_create(p);
    lv_obj_set_style_text_font(sg_ui.home_time_lbl, FONT_CLOCK_BIG, 0);
    lv_obj_set_style_text_color(sg_ui.home_time_lbl, lv_color_white(), 0);
    lv_label_set_text(sg_ui.home_time_lbl, "12:00");

    sg_ui.home_date_lbl = lv_label_create(p);
    lv_obj_set_style_text_color(sg_ui.home_date_lbl, lv_color_hex(0xCBD5E1), 0);
    lv_label_set_text(sg_ui.home_date_lbl, "12-15");

    /* Weather Quick Card */
    lv_obj_t *wcard = lv_obj_create(p);
    lv_obj_set_size(wcard, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_style_radius(wcard, 16, 0);
    lv_obj_set_style_bg_color(wcard, lv_color_hex(0x2563EB), 0);
    lv_obj_set_style_bg_opa(wcard, LV_OPA_40, 0);
    lv_obj_set_style_border_width(wcard, 1, 0);
    lv_obj_set_style_border_color(wcard, lv_color_hex(0x60A5FA), 0);
    lv_obj_set_style_border_opa(wcard, LV_OPA_30, 0);
    lv_obj_set_style_pad_all(wcard, 12, 0);
    lv_obj_set_flex_flow(wcard, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(wcard, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_clear_flag(wcard, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(wcard, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(wcard, __nav_click_cb, LV_EVENT_CLICKED, (void *)(intptr_t)APP_PAGE_WEATHER);

    sg_ui.home_w_temp_lbl = lv_label_create(wcard);
    lv_obj_set_style_text_font(sg_ui.home_w_temp_lbl, FONT_NUM_MED, 0);
    lv_obj_set_style_text_color(sg_ui.home_w_temp_lbl, lv_color_white(), 0);
    lv_label_set_text(sg_ui.home_w_temp_lbl, "20°C");

    sg_ui.home_w_desc_lbl = lv_label_create(wcard);
    lv_obj_set_style_text_color(sg_ui.home_w_desc_lbl, lv_color_hex(0xE0F2FE), 0);
    lv_label_set_text(sg_ui.home_w_desc_lbl, "--");

    /* Warm Pale-Yellow-Apricot To-Do Quick Card */
    lv_obj_t *tcard = lv_obj_create(p);
    lv_obj_set_size(tcard, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_style_radius(tcard, 16, 0);
    lv_obj_set_style_bg_color(tcard, lv_color_hex(0xFEF08A), 0);
    lv_obj_set_style_bg_grad_color(tcard, lv_color_hex(0xFDBA74), 0);
    lv_obj_set_style_bg_grad_dir(tcard, LV_GRAD_DIR_HOR, 0);
    lv_obj_set_style_border_width(tcard, 0, 0);
    lv_obj_set_style_pad_all(tcard, 12, 0);
    lv_obj_set_style_pad_row(tcard, 7, 0);
    lv_obj_set_flex_flow(tcard, LV_FLEX_FLOW_COLUMN);
    lv_obj_clear_flag(tcard, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(tcard, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(tcard, __nav_click_cb, LV_EVENT_CLICKED, (void *)(intptr_t)APP_PAGE_TODO);

    sg_ui.home_todo_stat_lbl = lv_label_create(tcard);
    lv_obj_set_style_text_color(sg_ui.home_todo_stat_lbl, lv_color_hex(0x7C2D12), 0);
    lv_label_set_text(sg_ui.home_todo_stat_lbl, "今日待办");

    sg_ui.home_todo_next_lbl = lv_label_create(tcard);
    lv_obj_set_width(sg_ui.home_todo_next_lbl, LV_PCT(100));
    lv_label_set_long_mode(sg_ui.home_todo_next_lbl, LV_LABEL_LONG_SCROLL_CIRCULAR);
    lv_obj_set_style_text_color(sg_ui.home_todo_next_lbl, lv_color_hex(0x9A3412), 0);
    lv_label_set_text(sg_ui.home_todo_next_lbl, "暂无待办");

    sg_ui.home_todo_bar = lv_bar_create(tcard);
    lv_obj_set_size(sg_ui.home_todo_bar, LV_PCT(100), 6);
    lv_bar_set_range(sg_ui.home_todo_bar, 0, 100);
    lv_obj_set_style_bg_color(sg_ui.home_todo_bar, lv_color_hex(0x9A3412), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(sg_ui.home_todo_bar, LV_OPA_20, LV_PART_MAIN);
    lv_obj_set_style_bg_color(sg_ui.home_todo_bar, lv_color_hex(0xEA580C), LV_PART_INDICATOR);
    lv_obj_set_style_radius(sg_ui.home_todo_bar, 3, LV_PART_MAIN);
    lv_obj_set_style_radius(sg_ui.home_todo_bar, 3, LV_PART_INDICATOR);

    /* Quick Shortcut Row: AI Chat & Pomodoro */
    lv_obj_t *qrow = lv_obj_create(p);
    lv_obj_remove_style_all(qrow);
    lv_obj_set_size(qrow, LV_PCT(100), 42);
    lv_obj_set_flex_flow(qrow, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(qrow, 10, 0);
    lv_obj_clear_flag(qrow, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *b_chat = lv_btn_create(qrow);
    lv_obj_set_flex_grow(b_chat, 1);
    lv_obj_set_height(b_chat, 40);
    lv_obj_set_style_radius(b_chat, 12, 0);
    lv_obj_set_style_bg_color(b_chat, lv_color_white(), 0);
    lv_obj_set_style_bg_opa(b_chat, LV_OPA_20, 0);
    lv_obj_set_style_shadow_width(b_chat, 0, 0);
    lv_obj_add_event_cb(b_chat, __nav_click_cb, LV_EVENT_CLICKED, (void *)(intptr_t)APP_PAGE_CHAT);
    sg_ui.home_btn_chat_lbl = lv_label_create(b_chat);
    lv_obj_set_style_text_color(sg_ui.home_btn_chat_lbl, lv_color_white(), 0);
    lv_label_set_text(sg_ui.home_btn_chat_lbl, "AI 聊天");
    lv_obj_center(sg_ui.home_btn_chat_lbl);

    lv_obj_t *b_pomo = lv_btn_create(qrow);
    lv_obj_set_flex_grow(b_pomo, 1);
    lv_obj_set_height(b_pomo, 40);
    lv_obj_set_style_radius(b_pomo, 12, 0);
    lv_obj_set_style_bg_color(b_pomo, lv_color_white(), 0);
    lv_obj_set_style_bg_opa(b_pomo, LV_OPA_20, 0);
    lv_obj_set_style_shadow_width(b_pomo, 0, 0);
    lv_obj_add_event_cb(b_pomo, __nav_click_cb, LV_EVENT_CLICKED, (void *)(intptr_t)APP_PAGE_POMODORO);
    sg_ui.home_btn_pomo_lbl = lv_label_create(b_pomo);
    lv_obj_set_style_text_color(sg_ui.home_btn_pomo_lbl, lv_color_white(), 0);
    lv_label_set_text(sg_ui.home_btn_pomo_lbl, "番茄时钟");
    lv_obj_center(sg_ui.home_btn_pomo_lbl);
}

/***********************************************************
 *******************2. APP LAUNCHER GRID********************
 ***********************************************************/
static void __launcher_close_cb(lv_event_t *e)
{
    (void)e;
    __switch_page(sg_ui.prev_page);
}

static void __build_launcher_page(lv_obj_t *scr)
{
    lv_obj_t *p = __create_page_base(scr, 0xF1F5F9);
    lv_obj_set_flex_flow(p, LV_FLEX_FLOW_COLUMN);
    sg_ui.pages[APP_PAGE_LAUNCHER] = p;

    /* Header */
    lv_obj_t *hdr = lv_obj_create(p);
    lv_obj_set_size(hdr, LV_PCT(100), HEADER_H);
    lv_obj_set_style_radius(hdr, 0, 0);
    lv_obj_set_style_bg_color(hdr, lv_color_white(), 0);
    lv_obj_set_style_border_width(hdr, 1, 0);
    lv_obj_set_style_border_side(hdr, LV_BORDER_SIDE_BOTTOM, 0);
    lv_obj_set_style_border_color(hdr, lv_color_hex(0xE2E8F0), 0);
    lv_obj_set_style_pad_hor(hdr, 14, 0);
    lv_obj_set_style_pad_ver(hdr, 0, 0);
    lv_obj_set_flex_flow(hdr, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(hdr, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_clear_flag(hdr, LV_OBJ_FLAG_SCROLLABLE);

    sg_ui.launcher_title_lbl = lv_label_create(hdr);
    lv_obj_set_style_text_color(sg_ui.launcher_title_lbl, lv_color_hex(0x0F172A), 0);
    lv_label_set_text(sg_ui.launcher_title_lbl, "应用菜单");

    lv_obj_t *close_btn = lv_btn_create(hdr);
    lv_obj_set_size(close_btn, 30, 30);
    lv_obj_set_style_radius(close_btn, 8, 0);
    lv_obj_set_style_bg_color(close_btn, lv_color_hex(0xF1F5F9), 0);
    lv_obj_set_style_shadow_width(close_btn, 0, 0);
    lv_obj_add_event_cb(close_btn, __launcher_close_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *cl = lv_label_create(close_btn);
    lv_obj_set_style_text_font(cl, sg_ui.font_icon, 0);
    lv_obj_set_style_text_color(cl, lv_color_hex(0x334155), 0);
    lv_label_set_text(cl, FONT_AWESOME_XMARK);
    lv_obj_center(cl);

    /* 3-Column Squircle App Grid */
    lv_obj_t *grid = lv_obj_create(p);
    lv_obj_set_width(grid, LV_PCT(100));
    lv_obj_set_flex_grow(grid, 1);
    lv_obj_set_style_bg_opa(grid, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(grid, 0, 0);
    lv_obj_set_style_pad_all(grid, 14, 0);
    lv_obj_set_style_pad_row(grid, 18, 0);
    lv_obj_set_style_pad_column(grid, 12, 0);
    lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_flex_align(grid, LV_FLEX_ALIGN_SPACE_AROUND, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_set_scrollbar_mode(grid, LV_SCROLLBAR_MODE_OFF);
    sg_ui.launcher_grid = grid;

    static const struct {
        APP_PAGE_E  target;
        const char *icon;
        const char *name;
        uint32_t    c1;
        uint32_t    c2;
        uint32_t    fg;
    } k_apps[6] = {
        { APP_PAGE_HOME,     FONT_AWESOME_HOME,     "主页",     0x3B82F6, 0x1D4ED8, 0xFFFFFF },
        { APP_PAGE_CHAT,     FONT_AWESOME_COMMENT,  "AI 聊天",  0x22C55E, 0x16A34A, 0xFFFFFF },
        { APP_PAGE_TODO,     FONT_AWESOME_EDIT,     "今日待办", 0xFDE68A, 0xFB923C, 0x7C2D12 },
        { APP_PAGE_POMODORO, FONT_AWESOME_BELL,     "番茄时钟", 0xFB7185, 0xE11D48, 0xFFFFFF },
        { APP_PAGE_WEATHER,  FONT_AWESOME_GLOBE,    "天气",     0x38BDF8, 0x0284C7, 0xFFFFFF },
        { APP_PAGE_SETTINGS, FONT_AWESOME_GEAR,     "系统设置", 0x94A3B8, 0x475569, 0xFFFFFF },
    };

    for (int i = 0; i < 6; i++) {
        lv_obj_t *tile = lv_obj_create(grid);
        lv_obj_remove_style_all(tile);
        lv_obj_set_size(tile, 86, 94);
        lv_obj_set_flex_flow(tile, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_flex_align(tile, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_row(tile, 6, 0);
        lv_obj_clear_flag(tile, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_add_flag(tile, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(tile, __nav_click_cb, LV_EVENT_CLICKED, (void *)(intptr_t)k_apps[i].target);

        lv_obj_t *sq = lv_obj_create(tile);
        lv_obj_set_size(sq, 62, 62);
        lv_obj_set_style_radius(sq, 16, 0);
        lv_obj_set_style_bg_color(sq, lv_color_hex(k_apps[i].c1), 0);
        lv_obj_set_style_bg_grad_color(sq, lv_color_hex(k_apps[i].c2), 0);
        lv_obj_set_style_bg_grad_dir(sq, LV_GRAD_DIR_VER, 0);
        lv_obj_set_style_border_width(sq, 0, 0);
        lv_obj_set_style_shadow_width(sq, 12, 0);
        lv_obj_set_style_shadow_opa(sq, LV_OPA_20, 0);
        lv_obj_set_style_shadow_ofs_y(sq, 4, 0);
        lv_obj_clear_flag(sq, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);

        lv_obj_t *ic = lv_label_create(sq);
        lv_obj_set_style_text_font(ic, sg_ui.font_icon, 0);
        lv_obj_set_style_text_color(ic, lv_color_hex(k_apps[i].fg), 0);
        lv_label_set_text(ic, k_apps[i].icon);
        lv_obj_center(ic);

        if (k_apps[i].target == APP_PAGE_TODO) {
            sg_ui.tile_todo_badge = lv_obj_create(tile);
            lv_obj_set_size(sg_ui.tile_todo_badge, 20, 20);
            lv_obj_set_style_radius(sg_ui.tile_todo_badge, LV_RADIUS_CIRCLE, 0);
            lv_obj_set_style_bg_color(sg_ui.tile_todo_badge, lv_color_hex(0xEF4444), 0);
            lv_obj_set_style_border_width(sg_ui.tile_todo_badge, 0, 0);
            lv_obj_set_style_pad_all(sg_ui.tile_todo_badge, 0, 0);
            lv_obj_add_flag(sg_ui.tile_todo_badge, LV_OBJ_FLAG_FLOATING | LV_OBJ_FLAG_HIDDEN);
            lv_obj_align(sg_ui.tile_todo_badge, LV_ALIGN_TOP_RIGHT, -6, 0);
            lv_obj_clear_flag(sg_ui.tile_todo_badge, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);

            sg_ui.tile_todo_badge_lbl = lv_label_create(sg_ui.tile_todo_badge);
            lv_obj_set_style_text_font(sg_ui.tile_todo_badge_lbl, FONT_ASCII_14, 0);
            lv_obj_set_style_text_color(sg_ui.tile_todo_badge_lbl, lv_color_white(), 0);
            lv_label_set_text(sg_ui.tile_todo_badge_lbl, "0");
            lv_obj_center(sg_ui.tile_todo_badge_lbl);
        }

        lv_obj_t *nl = lv_label_create(tile);
        lv_obj_set_style_text_color(nl, lv_color_hex(0x1E293B), 0);
        lv_label_set_text(nl, k_apps[i].name);
        sg_ui.tile_objs[i]   = tile;
        sg_ui.tile_labels[i] = nl;
    }
}

/***********************************************************
 *******************2b. LANDSCAPE CHAT EMOTION PANEL********
 ***********************************************************/
static void __side_camera_cb(lv_event_t *e)
{
    (void)e;
#if defined(ENABLE_COMP_AI_VIDEO) && (ENABLE_COMP_AI_VIDEO == 1)
    ai_ui_notify_action(AI_UI_ACT_OPEN_CAMERA, NULL, 0);
#endif
}

static void __side_album_cb(lv_event_t *e)
{
    (void)e;
#if defined(ENABLE_IMAGE_ALBUM) && (ENABLE_IMAGE_ALBUM == 1)
    ai_ui_notify_action(AI_UI_ACT_OPEN_ALBUM, NULL, 0);
#endif
}

static void __side_bt_cb(lv_event_t *e)
{
    (void)e;
#if defined(ENABLE_BT_A2DP_SOURCE) && (ENABLE_BT_A2DP_SOURCE == 1)
    __wechat_bt_spk_open_cb(NULL);
#endif
}

static lv_obj_t *__make_side_act_btn(lv_obj_t *parent, const char *icon, const char *txt,
                                     uint32_t ic_hex, lv_event_cb_t cb)
{
    lv_obj_t *b = lv_btn_create(parent);
    lv_obj_set_size(b, LV_PCT(100), 34);
    lv_obj_set_style_radius(b, 9, 0);
    lv_obj_set_style_bg_color(b, lv_color_white(), 0);
    lv_obj_set_style_border_width(b, 1, 0);
    lv_obj_set_style_border_color(b, lv_color_hex(0xE2E8F0), 0);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_set_style_pad_hor(b, 10, 0);
    lv_obj_set_style_pad_ver(b, 0, 0);
    lv_obj_set_style_pad_column(b, 8, 0);
    lv_obj_set_flex_flow(b, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(b, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, NULL);

    lv_obj_t *ic = lv_label_create(b);
    lv_obj_set_style_text_font(ic, sg_ui.font_icon, 0);
    lv_obj_set_style_text_color(ic, lv_color_hex(ic_hex), 0);
    lv_label_set_text(ic, icon);

    lv_obj_t *tl = lv_label_create(b);
    lv_obj_set_style_text_font(tl, sg_ui.font_text, 0);
    lv_obj_set_style_text_color(tl, lv_color_hex(0x1E293B), 0);
    lv_label_set_text(tl, txt);
    return b;
}

static void __build_chat_emo_panel(lv_obj_t *scr)
{
    lv_obj_t *panel = lv_obj_create(scr);
    lv_obj_set_size(panel, 160, 320);
    lv_obj_align(panel, LV_ALIGN_TOP_RIGHT, 0, 0);
    lv_obj_set_style_bg_color(panel, lv_color_hex(0xF8FAFC), 0);
    lv_obj_set_style_bg_opa(panel, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(panel, 0, 0);
    lv_obj_set_style_border_width(panel, 1, 0);
    lv_obj_set_style_border_side(panel, LV_BORDER_SIDE_LEFT, 0);
    lv_obj_set_style_border_color(panel, lv_color_hex(0xE2E8F0), 0);
    lv_obj_set_style_pad_all(panel, 0, 0);
    lv_obj_set_style_pad_row(panel, 0, 0);
    lv_obj_set_flex_flow(panel, LV_FLEX_FLOW_COLUMN);
    lv_obj_clear_flag(panel, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(panel, LV_OBJ_FLAG_HIDDEN);
    sg_ui.chat_emo_panel = panel;

    /* Top 40px bar aligned seamlessly with WeChat green status bar */
    lv_obj_t *top = lv_obj_create(panel);
    lv_obj_set_size(top, LV_PCT(100), STATUS_BAR_H);
    lv_obj_set_style_bg_color(top, lv_palette_main(LV_PALETTE_GREEN), 0);
    lv_obj_set_style_bg_opa(top, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(top, 0, 0);
    lv_obj_set_style_border_width(top, 0, 0);
    lv_obj_set_style_pad_all(top, 0, 0);
    lv_obj_clear_flag(top, LV_OBJ_FLAG_SCROLLABLE);

    sg_ui.chat_emo_clock_lbl = lv_label_create(top);
    lv_obj_set_style_text_font(sg_ui.chat_emo_clock_lbl, FONT_ASCII_16, 0);
    lv_obj_set_style_text_color(sg_ui.chat_emo_clock_lbl, lv_color_hex(0x0B2E13), 0);
    lv_label_set_text(sg_ui.chat_emo_clock_lbl, "12:00");
    lv_obj_center(sg_ui.chat_emo_clock_lbl);

    /* Body: compact Emotion Showcase on top + Quick '+' Actions below */
    lv_obj_t *body = lv_obj_create(panel);
    lv_obj_set_width(body, LV_PCT(100));
    lv_obj_set_flex_grow(body, 1);
    lv_obj_set_style_bg_opa(body, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(body, 0, 0);
    lv_obj_set_style_pad_all(body, 10, 0);
    lv_obj_set_style_pad_row(body, 6, 0);
    lv_obj_set_flex_flow(body, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(body, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_clear_flag(body, LV_OBJ_FLAG_SCROLLABLE);

    /* Compact Emotion Top Box */
    lv_obj_t *ebox = lv_obj_create(body);
    lv_obj_remove_style_all(ebox);
    lv_obj_set_size(ebox, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(ebox, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(ebox, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(ebox, 4, 0);
    lv_obj_clear_flag(ebox, LV_OBJ_FLAG_SCROLLABLE);

    sg_ui.chat_emo_halo = lv_obj_create(ebox);
    lv_obj_set_size(sg_ui.chat_emo_halo, 64, 64);
    lv_obj_set_style_radius(sg_ui.chat_emo_halo, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(sg_ui.chat_emo_halo, lv_color_hex(0xDCFCE7), 0);
    lv_obj_set_style_border_width(sg_ui.chat_emo_halo, 2, 0);
    lv_obj_set_style_border_color(sg_ui.chat_emo_halo, lv_color_hex(0x86EFAC), 0);
    lv_obj_clear_flag(sg_ui.chat_emo_halo, LV_OBJ_FLAG_SCROLLABLE);

    sg_ui.chat_emo_icon_lbl = lv_label_create(sg_ui.chat_emo_halo);
    const lv_font_t *emo_font = ai_ui_get_emo_font();
    lv_obj_set_style_text_font(sg_ui.chat_emo_icon_lbl, emo_font ? emo_font : sg_ui.font_icon, 0);
    lv_label_set_text(sg_ui.chat_emo_icon_lbl, "🙂");
    lv_obj_center(sg_ui.chat_emo_icon_lbl);

    lv_obj_t *erow = lv_obj_create(ebox);
    lv_obj_remove_style_all(erow);
    lv_obj_set_size(erow, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(erow, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(erow, 6, 0);

    sg_ui.chat_emo_name_lbl = lv_label_create(erow);
    lv_obj_set_style_text_font(sg_ui.chat_emo_name_lbl, sg_ui.font_text, 0);
    lv_obj_set_style_text_color(sg_ui.chat_emo_name_lbl, lv_color_hex(0x0F172A), 0);
    lv_label_set_text(sg_ui.chat_emo_name_lbl, "平静");

    sg_ui.chat_emo_state_lbl = lv_label_create(erow);
    lv_obj_set_style_text_font(sg_ui.chat_emo_state_lbl, sg_ui.font_text, 0);
    lv_obj_set_style_text_color(sg_ui.chat_emo_state_lbl, lv_color_hex(0x64748B), 0);
    lv_label_set_text(sg_ui.chat_emo_state_lbl, "待命");

    /* Quick '+' Actions Box (Camera / Album / BT Speaker — accessible in landscape!) */
    lv_obj_t *abox = lv_obj_create(body);
    lv_obj_remove_style_all(abox);
    lv_obj_set_size(abox, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(abox, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(abox, 6, 0);
    lv_obj_clear_flag(abox, LV_OBJ_FLAG_SCROLLABLE);

#if defined(ENABLE_COMP_AI_VIDEO) && (ENABLE_COMP_AI_VIDEO == 1)
    __make_side_act_btn(abox, FONT_AWESOME_IMAGE, "拍照", 0x2563EB, __side_camera_cb);
#endif
#if defined(ENABLE_IMAGE_ALBUM) && (ENABLE_IMAGE_ALBUM == 1)
    __make_side_act_btn(abox, FONT_AWESOME_SD_CARD, "相册", 0xD97706, __side_album_cb);
#endif
#if defined(ENABLE_BT_A2DP_SOURCE) && (ENABLE_BT_A2DP_SOURCE == 1)
    __make_side_act_btn(abox, FONT_AWESOME_BLUETOOTH, "蓝牙音箱", 0x07C160, __side_bt_cb);
#endif
}

static void __refresh_emotion_ui(void)
{
    if (sg_ui.chat_emo_icon_lbl == NULL) {
        return;
    }

    AI_UI_EMOJI_LIST_T *emo_list = ai_ui_get_emo_list();
    const char *icon_txt = (emo_list != NULL) ? emo_list[0].emo_icon : "🙂";
    if (emo_list != NULL) {
        for (int i = 0; i < FONT_EMO_ICON_MAX_NUM; i++) {
            if (strcmp(sg_emo_name, emo_list[i].emo_name) == 0) {
                icon_txt = emo_list[i].emo_icon;
                break;
            }
        }
    }
    lv_label_set_text(sg_ui.chat_emo_icon_lbl, icon_txt);

    uint32_t bg = 0xDCFCE7, bd = 0x86EFAC;
    const char *zh = "平静", *en = "Neutral";
    if (strcmp(sg_emo_name, "HAPPY") == 0 || strcmp(sg_emo_name, "LAUGHING") == 0 || strcmp(sg_emo_name, "FUNNY") == 0) {
        bg = 0xFEF9C3; bd = 0xFDE047; zh = "开心"; en = "Happy";
    } else if (strcmp(sg_emo_name, "THINKING") == 0) {
        bg = 0xDBEAFE; bd = 0x93C5FD; zh = "思考"; en = "Thinking";
    } else if (strcmp(sg_emo_name, "SAD") == 0) {
        bg = 0xE0E7FF; bd = 0xA5B4FC; zh = "难过"; en = "Sad";
    } else if (strcmp(sg_emo_name, "ANGRY") == 0) {
        bg = 0xFEE2E2; bd = 0xFCA5A5; zh = "生气"; en = "Angry";
    } else if (strcmp(sg_emo_name, "SURPRISE") == 0 || strcmp(sg_emo_name, "SHOCKED") == 0) {
        bg = 0xFCE7F3; bd = 0xF9A8D4; zh = "惊讶"; en = "Surprised";
    } else if (strcmp(sg_emo_name, "CONFUSED") == 0) {
        bg = 0xF3E8FF; bd = 0xD8B4FE; zh = "疑惑"; en = "Confused";
    }

    lv_obj_set_style_bg_color(sg_ui.chat_emo_halo, lv_color_hex(bg), 0);
    lv_obj_set_style_border_color(sg_ui.chat_emo_halo, lv_color_hex(bd), 0);
    lv_label_set_text(sg_ui.chat_emo_name_lbl, __is_en() ? en : zh);
    lv_label_set_text(sg_ui.chat_emo_state_lbl, __is_en() ? sg_emo_state_en : sg_emo_state_zh);
}

/***********************************************************
 *******************3. TODO PAGE (SOFT WARM YELLOW)*********
 ***********************************************************/
static void __todo_item_toggle_cb(lv_event_t *e)
{
    uint32_t id = (uint32_t)(uintptr_t)lv_event_get_user_data(e);
    APP_TODO_ITEM_T items[APP_TODO_MAX_ITEMS];
    uint16_t n = app_todo_get_all(items, APP_TODO_MAX_ITEMS);
    for (uint16_t i = 0; i < n; i++) {
        if (items[i].id == id) {
            app_todo_set_done(id, items[i].done ? false : true);
            break;
        }
    }
    __refresh_todo_ui();
}

static void __todo_toggle_done_vis_cb(lv_event_t *e)
{
    (void)e;
    sg_ui.show_done_todos = !sg_ui.show_done_todos;
    __refresh_todo_ui();
}

static void __todo_clear_done_cb(lv_event_t *e)
{
    (void)e;
    app_todo_clear_done();
    __refresh_todo_ui();
}

static void __build_todo_page(lv_obj_t *scr)
{
    lv_obj_t *p = __create_page_base(scr, 0xFFFDF4);
    lv_obj_set_style_pad_all(p, 8, 0);
    lv_obj_set_flex_flow(p, LV_FLEX_FLOW_COLUMN);
    sg_ui.pages[APP_PAGE_TODO] = p;

    lv_obj_t *shell = lv_obj_create(p);
    lv_obj_set_size(shell, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_radius(shell, 16, 0);
    lv_obj_set_style_bg_color(shell, lv_color_white(), 0);
    lv_obj_set_style_border_width(shell, 1, 0);
    lv_obj_set_style_border_color(shell, lv_color_hex(0xFDBA74), 0);
    lv_obj_set_style_border_opa(shell, LV_OPA_50, 0);
    lv_obj_set_style_pad_all(shell, 0, 0);
    lv_obj_set_flex_flow(shell, LV_FLEX_FLOW_COLUMN);
    lv_obj_clear_flag(shell, LV_OBJ_FLAG_SCROLLABLE);

    /* Soft Warm Yellow -> Apricot Header */
    lv_obj_t *hero = lv_obj_create(shell);
    lv_obj_set_size(hero, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_style_radius(hero, 0, 0);
    lv_obj_set_style_border_width(hero, 0, 0);
    lv_obj_set_style_bg_color(hero, lv_color_hex(0xFEF08A), 0);
    lv_obj_set_style_bg_grad_color(hero, lv_color_hex(0xFDBA74), 0);
    lv_obj_set_style_bg_grad_dir(hero, LV_GRAD_DIR_HOR, 0);
    lv_obj_set_style_pad_all(hero, 10, 0);
    lv_obj_set_style_pad_row(hero, 4, 0);
    lv_obj_set_flex_flow(hero, LV_FLEX_FLOW_COLUMN);
    lv_obj_clear_flag(hero, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *top_row = lv_obj_create(hero);
    lv_obj_remove_style_all(top_row);
    lv_obj_set_size(top_row, LV_PCT(100), 30);
    lv_obj_set_flex_flow(top_row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(top_row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(top_row, 8, 0);

    lv_obj_t *back = lv_btn_create(top_row);
    lv_obj_set_size(back, 28, 28);
    lv_obj_set_style_radius(back, 8, 0);
    lv_obj_set_style_bg_color(back, lv_color_white(), 0);
    lv_obj_set_style_bg_opa(back, LV_OPA_60, 0);
    lv_obj_set_style_shadow_width(back, 0, 0);
    lv_obj_add_event_cb(back, __back_to_launcher_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *bl = lv_label_create(back);
    lv_obj_set_style_text_font(bl, sg_ui.font_icon, 0);
    lv_obj_set_style_text_color(bl, lv_color_hex(0x9A3412), 0);
    lv_label_set_text(bl, FONT_AWESOME_MICARROW_LEFT);
    lv_obj_center(bl);

    sg_ui.todo_title_lbl = lv_label_create(top_row);
    lv_obj_set_style_text_color(sg_ui.todo_title_lbl, lv_color_hex(0x7C2D12), 0);
    lv_label_set_text(sg_ui.todo_title_lbl, "今日待办");

    sg_ui.todo_slogan_lbl = lv_label_create(hero);
    lv_obj_set_style_text_color(sg_ui.todo_slogan_lbl, lv_color_hex(0x9A3412), 0);
    lv_label_set_text(sg_ui.todo_slogan_lbl, "暖阳之下，把重要的事一件件完成");

    sg_ui.todo_prog_lbl = lv_label_create(hero);
    lv_obj_set_style_text_color(sg_ui.todo_prog_lbl, lv_color_hex(0x9A3412), 0);
    lv_label_set_text(sg_ui.todo_prog_lbl, "已完成 0 / 0");

    sg_ui.todo_prog_bar = lv_bar_create(hero);
    lv_obj_set_size(sg_ui.todo_prog_bar, LV_PCT(100), 6);
    lv_bar_set_range(sg_ui.todo_prog_bar, 0, 100);
    lv_obj_set_style_bg_color(sg_ui.todo_prog_bar, lv_color_hex(0x9A3412), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(sg_ui.todo_prog_bar, LV_OPA_20, LV_PART_MAIN);
    lv_obj_set_style_bg_color(sg_ui.todo_prog_bar, lv_color_hex(0xF97316), LV_PART_INDICATOR);

    /* Scrollable Task List */
    sg_ui.todo_list_cont = lv_obj_create(shell);
    lv_obj_set_width(sg_ui.todo_list_cont, LV_PCT(100));
    lv_obj_set_flex_grow(sg_ui.todo_list_cont, 1);
    lv_obj_set_style_bg_color(sg_ui.todo_list_cont, lv_color_white(), 0);
    lv_obj_set_style_border_width(sg_ui.todo_list_cont, 0, 0);
    lv_obj_set_style_pad_all(sg_ui.todo_list_cont, 0, 0);
    lv_obj_set_style_pad_row(sg_ui.todo_list_cont, 0, 0);
    lv_obj_set_flex_flow(sg_ui.todo_list_cont, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_scrollbar_mode(sg_ui.todo_list_cont, LV_SCROLLBAR_MODE_OFF);

    /* Footer */
    lv_obj_t *foot = lv_obj_create(shell);
    lv_obj_set_size(foot, LV_PCT(100), 36);
    lv_obj_set_style_radius(foot, 0, 0);
    lv_obj_set_style_bg_color(foot, lv_color_hex(0xFFFDF5), 0);
    lv_obj_set_style_border_width(foot, 1, 0);
    lv_obj_set_style_border_side(foot, LV_BORDER_SIDE_TOP, 0);
    lv_obj_set_style_border_color(foot, lv_color_hex(0xF3EFE6), 0);
    lv_obj_set_style_pad_hor(foot, 8, 0);
    lv_obj_set_style_pad_ver(foot, 0, 0);
    lv_obj_set_flex_flow(foot, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(foot, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_clear_flag(foot, LV_OBJ_FLAG_SCROLLABLE);

    sg_ui.todo_footer_stat_lbl = lv_label_create(foot);
    lv_obj_set_style_text_color(sg_ui.todo_footer_stat_lbl, lv_color_hex(0x78716C), 0);
    lv_label_set_text(sg_ui.todo_footer_stat_lbl, "0 项");

    lv_obj_t *btn_toggle = lv_btn_create(foot);
    lv_obj_set_style_bg_opa(btn_toggle, LV_OPA_TRANSP, 0);
    lv_obj_set_style_shadow_width(btn_toggle, 0, 0);
    lv_obj_set_style_pad_all(btn_toggle, 2, 0);
    lv_obj_add_event_cb(btn_toggle, __todo_toggle_done_vis_cb, LV_EVENT_CLICKED, NULL);
    sg_ui.todo_toggle_done_lbl = lv_label_create(btn_toggle);
    lv_obj_set_style_text_color(sg_ui.todo_toggle_done_lbl, lv_color_hex(0xD97706), 0);
    lv_label_set_text(sg_ui.todo_toggle_done_lbl, "已完成");

    lv_obj_t *btn_clr = lv_btn_create(foot);
    lv_obj_set_style_bg_opa(btn_clr, LV_OPA_TRANSP, 0);
    lv_obj_set_style_shadow_width(btn_clr, 0, 0);
    lv_obj_set_style_pad_all(btn_clr, 2, 0);
    lv_obj_add_event_cb(btn_clr, __todo_clear_done_cb, LV_EVENT_CLICKED, NULL);
    sg_ui.todo_clear_done_lbl = lv_label_create(btn_clr);
    lv_obj_set_style_text_color(sg_ui.todo_clear_done_lbl, lv_color_hex(0xEA580C), 0);
    lv_label_set_text(sg_ui.todo_clear_done_lbl, "清除");
}

static void __refresh_todo_ui(void)
{
    APP_TODO_ITEM_T items[APP_TODO_MAX_ITEMS];
    uint16_t count = app_todo_get_all(items, APP_TODO_MAX_ITEMS);
    uint16_t total = 0, active = 0, done = 0;
    app_todo_get_counts(&total, &active, &done);

    char buf[64];
    int pct = (total > 0) ? (int)((done * 100u) / total) : 0;

    /* Badges */
    if (sg_ui.fab_badge != NULL) {
        if (active > 0 && sg_ui.cur_page != APP_PAGE_CHAT) {
            snprintf(buf, sizeof(buf), "%u", active);
            lv_label_set_text(sg_ui.fab_badge_lbl, buf);
            lv_obj_clear_flag(sg_ui.fab_badge, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(sg_ui.fab_badge, LV_OBJ_FLAG_HIDDEN);
        }
    }
    if (sg_ui.tile_todo_badge != NULL) {
        if (active > 0) {
            snprintf(buf, sizeof(buf), "%u", active);
            lv_label_set_text(sg_ui.tile_todo_badge_lbl, buf);
            lv_obj_clear_flag(sg_ui.tile_todo_badge, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(sg_ui.tile_todo_badge, LV_OBJ_FLAG_HIDDEN);
        }
    }

    /* Home Quick Card */
    if (sg_ui.home_todo_stat_lbl != NULL) {
        snprintf(buf, sizeof(buf), __is_en() ? "To-Do (%u left)" : "今日待办 · 待完成 %u 项", active);
        lv_label_set_text(sg_ui.home_todo_stat_lbl, buf);
        lv_bar_set_value(sg_ui.home_todo_bar, pct, LV_ANIM_OFF);

        const char *next_txt = __tr("今日待办已全部完成", "All tasks completed");
        for (uint16_t i = 0; i < count; i++) {
            if (!items[i].done) {
                snprintf(buf, sizeof(buf), "%s (%s)", items[i].title, items[i].time_str);
                next_txt = buf;
                break;
            }
        }
        lv_label_set_text(sg_ui.home_todo_next_lbl, next_txt);
    }

    /* To-Do Page */
    if (sg_ui.todo_list_cont == NULL) {
        return;
    }

    snprintf(buf, sizeof(buf), __is_en() ? "Done %u / %u" : "已完成 %u / %u", done, total);
    lv_label_set_text(sg_ui.todo_prog_lbl, buf);
    lv_bar_set_value(sg_ui.todo_prog_bar, pct, LV_ANIM_OFF);

    snprintf(buf, sizeof(buf), __is_en() ? "%u left" : "待完成 %u/%u", active, total);
    lv_label_set_text(sg_ui.todo_footer_stat_lbl, buf);

    snprintf(buf, sizeof(buf), sg_ui.show_done_todos
             ? __tr("隐藏已完成", "Hide Done")
             : __tr("已完成(%u)", "Done(%u)"), done);
    lv_label_set_text(sg_ui.todo_toggle_done_lbl, buf);

    lv_obj_clean(sg_ui.todo_list_cont);

    uint16_t shown = 0;
    for (uint16_t i = 0; i < count; i++) {
        if (items[i].done && !sg_ui.show_done_todos) {
            continue;
        }
        shown++;

        lv_obj_t *row = lv_obj_create(sg_ui.todo_list_cont);
        lv_obj_set_size(row, LV_PCT(100), 44);
        lv_obj_set_style_radius(row, 0, 0);
        lv_obj_set_style_bg_color(row, lv_color_white(), 0);
        lv_obj_set_style_border_width(row, 1, 0);
        lv_obj_set_style_border_side(row, LV_BORDER_SIDE_BOTTOM, 0);
        lv_obj_set_style_border_color(row, lv_color_hex(0xF7F3EB), 0);
        lv_obj_set_style_pad_hor(row, 10, 0);
        lv_obj_set_style_pad_ver(row, 0, 0);
        lv_obj_set_style_pad_column(row, 8, 0);
        lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_add_flag(row, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(row, __todo_item_toggle_cb, LV_EVENT_CLICKED, (void *)(uintptr_t)items[i].id);

        /* Circular checkbox */
        lv_obj_t *chk = lv_obj_create(row);
        lv_obj_set_size(chk, 22, 22);
        lv_obj_set_style_radius(chk, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_border_width(chk, 2, 0);
        lv_obj_set_style_border_color(chk, lv_color_hex(items[i].done ? 0xFB923C : 0xF59E0B), 0);
        lv_obj_set_style_bg_color(chk, items[i].done ? lv_color_hex(0xFB923C) : lv_color_white(), 0);
        lv_obj_set_style_pad_all(chk, 0, 0);
        lv_obj_clear_flag(chk, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
        if (items[i].done) {
            lv_obj_t *ck = lv_label_create(chk);
            lv_obj_set_style_text_font(ck, sg_ui.font_icon, 0);
            lv_obj_set_style_text_color(ck, lv_color_white(), 0);
            lv_label_set_text(ck, FONT_AWESOME_CHECK);
            lv_obj_center(ck);
        }

        /* Task title with circular marquee scroll when long */
        lv_obj_t *tl = lv_label_create(row);
        lv_obj_set_flex_grow(tl, 1);
        lv_label_set_long_mode(tl, LV_LABEL_LONG_SCROLL_CIRCULAR);
        lv_obj_set_style_text_color(tl, lv_color_hex(items[i].done ? 0xA8A29E : 0x292524), 0);
        if (items[i].done) {
            lv_obj_set_style_text_decor(tl, LV_TEXT_DECOR_STRIKETHROUGH, 0);
        }
        lv_label_set_text(tl, items[i].title);

        /* Time pill */
        lv_obj_t *pill = lv_obj_create(row);
        lv_obj_set_size(pill, LV_SIZE_CONTENT, 24);
        lv_obj_set_style_radius(pill, 6, 0);
        lv_obj_set_style_border_width(pill, 0, 0);
        lv_obj_set_style_pad_hor(pill, 6, 0);
        lv_obj_set_style_pad_ver(pill, 2, 0);
        lv_obj_set_style_bg_color(pill, lv_color_hex(items[i].done ? 0xF1F5F9 : 0xFEF3C7), 0);
        lv_obj_clear_flag(pill, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);

        lv_obj_t *tm_lbl = lv_label_create(pill);
        lv_obj_set_style_text_font(tm_lbl, FONT_ASCII_14, 0);
        lv_obj_set_style_text_color(tm_lbl, lv_color_hex(items[i].done ? 0x94A3B8 : 0xC2410C), 0);
        lv_label_set_text(tm_lbl, items[i].time_str);
        lv_obj_center(tm_lbl);
    }

    if (shown == 0) {
        lv_obj_t *empty = lv_label_create(sg_ui.todo_list_cont);
        lv_obj_set_width(empty, LV_PCT(100));
        lv_obj_set_style_text_align(empty, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_text_color(empty, lv_color_hex(0xA8A29E), 0);
        lv_obj_set_style_pad_top(empty, 36, 0);
        lv_label_set_text(empty, __tr("暂无待办，可语音添加", "No tasks yet. Add by voice!"));
    }
}

/***********************************************************
 *******************4. POMODORO PAGE************************
 ***********************************************************/
static void __pomo_mode_cb(lv_event_t *e)
{
    APP_POMO_MODE_E m = (APP_POMO_MODE_E)(intptr_t)lv_event_get_user_data(e);
    app_pomodoro_set_mode(m);
    __refresh_pomo_ui();
}

static void __pomo_slider_cb(lv_event_t *e)
{
    lv_obj_t *sl = lv_event_get_target_obj(e);
    int val = lv_slider_get_value(sl);
    app_pomodoro_set_minutes((uint8_t)val);
    __refresh_pomo_ui();
}

static void __pomo_toggle_cb(lv_event_t *e)
{
    (void)e;
    app_pomodoro_toggle();
    __refresh_pomo_ui();
}

static void __pomo_reset_cb(lv_event_t *e)
{
    (void)e;
    app_pomodoro_reset();
    __refresh_pomo_ui();
}

static void __pomo_beep_cb(lv_event_t *e)
{
    (void)e;
    app_pomodoro_play_beep();
}

static void __build_pomodoro_page(lv_obj_t *scr)
{
    lv_obj_t *p = __create_page_base(scr, 0xFFF5F5);
    lv_obj_set_flex_flow(p, LV_FLEX_FLOW_COLUMN);
    sg_ui.pages[APP_PAGE_POMODORO] = p;

    lv_obj_t *hdr = __create_header(p, "番茄时钟", __back_to_launcher_cb, false, &sg_ui.pomo_title_lbl);

    lv_obj_t *beep_btn = lv_btn_create(hdr);
    lv_obj_set_size(beep_btn, 32, 30);
    lv_obj_set_style_radius(beep_btn, 8, 0);
    lv_obj_set_style_bg_color(beep_btn, lv_color_hex(0xFEE2E2), 0);
    lv_obj_set_style_shadow_width(beep_btn, 0, 0);
    lv_obj_add_event_cb(beep_btn, __pomo_beep_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *bl = lv_label_create(beep_btn);
    lv_obj_set_style_text_font(bl, sg_ui.font_icon, 0);
    lv_obj_set_style_text_color(bl, lv_color_hex(0xE11D48), 0);
    lv_label_set_text(bl, FONT_AWESOME_BELL);
    lv_obj_center(bl);

    lv_obj_t *body = lv_obj_create(p);
    lv_obj_set_width(body, LV_PCT(100));
    lv_obj_set_flex_grow(body, 1);
    lv_obj_set_style_bg_opa(body, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(body, 0, 0);
    lv_obj_set_style_pad_all(body, 10, 0);
    lv_obj_set_style_pad_row(body, 8, 0);
    lv_obj_set_style_pad_column(body, 10, 0);
    lv_obj_set_flex_flow(body, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(body, LV_FLEX_ALIGN_SPACE_AROUND, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollbar_mode(body, LV_SCROLLBAR_MODE_OFF);
    sg_ui.pomo_body = body;

    /* Left Box (Ring) */
    lv_obj_t *lbox = lv_obj_create(body);
    lv_obj_remove_style_all(lbox);
    lv_obj_set_size(lbox, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(lbox, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(lbox, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_clear_flag(lbox, LV_OBJ_FLAG_SCROLLABLE);
    sg_ui.pomo_left_box = lbox;

    /* Progress Ring */
    sg_ui.pomo_arc = lv_arc_create(lbox);
    lv_obj_set_size(sg_ui.pomo_arc, 164, 164);
    lv_arc_set_rotation(sg_ui.pomo_arc, 270);
    lv_arc_set_bg_angles(sg_ui.pomo_arc, 0, 360);
    lv_arc_set_range(sg_ui.pomo_arc, 0, 1000);
    lv_arc_set_value(sg_ui.pomo_arc, 1000);
    lv_obj_remove_style(sg_ui.pomo_arc, NULL, LV_PART_KNOB);
    lv_obj_clear_flag(sg_ui.pomo_arc, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_arc_width(sg_ui.pomo_arc, 10, LV_PART_MAIN);
    lv_obj_set_style_arc_width(sg_ui.pomo_arc, 10, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(sg_ui.pomo_arc, lv_color_hex(0xE2E8F0), LV_PART_MAIN);
    lv_obj_set_style_arc_color(sg_ui.pomo_arc, lv_color_hex(0xFF5A5F), LV_PART_INDICATOR);

    sg_ui.pomo_time_lbl = lv_label_create(sg_ui.pomo_arc);
    lv_obj_set_style_text_font(sg_ui.pomo_time_lbl, FONT_NUM_MED, 0);
    lv_obj_set_style_text_color(sg_ui.pomo_time_lbl, lv_color_hex(0x0F172A), 0);
    lv_label_set_text(sg_ui.pomo_time_lbl, "25:00");
    lv_obj_align(sg_ui.pomo_time_lbl, LV_ALIGN_CENTER, 0, -8);

    sg_ui.pomo_state_lbl = lv_label_create(sg_ui.pomo_arc);
    lv_obj_set_style_text_color(sg_ui.pomo_state_lbl, lv_color_hex(0x64748B), 0);
    lv_label_set_text(sg_ui.pomo_state_lbl, "专注");
    lv_obj_align(sg_ui.pomo_state_lbl, LV_ALIGN_CENTER, 0, 18);

    /* Right Box (Tabs + Slider + Controls) */
    lv_obj_t *rbox = lv_obj_create(body);
    lv_obj_remove_style_all(rbox);
    lv_obj_set_size(rbox, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(rbox, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(rbox, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(rbox, 10, 0);
    lv_obj_clear_flag(rbox, LV_OBJ_FLAG_SCROLLABLE);
    sg_ui.pomo_right_box = rbox;

    /* Mode Tabs */
    lv_obj_t *tabs = lv_obj_create(rbox);
    lv_obj_set_size(tabs, 180, 34);
    lv_obj_set_style_radius(tabs, 17, 0);
    lv_obj_set_style_bg_color(tabs, lv_color_hex(0xF1F5F9), 0);
    lv_obj_set_style_border_width(tabs, 0, 0);
    lv_obj_set_style_pad_all(tabs, 3, 0);
    lv_obj_set_flex_flow(tabs, LV_FLEX_FLOW_ROW);
    lv_obj_clear_flag(tabs, LV_OBJ_FLAG_SCROLLABLE);

    sg_ui.pomo_tab_focus = lv_btn_create(tabs);
    lv_obj_set_flex_grow(sg_ui.pomo_tab_focus, 1);
    lv_obj_set_height(sg_ui.pomo_tab_focus, LV_PCT(100));
    lv_obj_set_style_radius(sg_ui.pomo_tab_focus, 14, 0);
    lv_obj_set_style_shadow_width(sg_ui.pomo_tab_focus, 0, 0);
    lv_obj_add_event_cb(sg_ui.pomo_tab_focus, __pomo_mode_cb, LV_EVENT_CLICKED, (void *)(intptr_t)APP_POMO_MODE_FOCUS);
    lv_obj_t *fl = lv_label_create(sg_ui.pomo_tab_focus);
    lv_label_set_text(fl, "专注");
    lv_obj_center(fl);

    sg_ui.pomo_tab_break = lv_btn_create(tabs);
    lv_obj_set_flex_grow(sg_ui.pomo_tab_break, 1);
    lv_obj_set_height(sg_ui.pomo_tab_break, LV_PCT(100));
    lv_obj_set_style_radius(sg_ui.pomo_tab_break, 14, 0);
    lv_obj_set_style_shadow_width(sg_ui.pomo_tab_break, 0, 0);
    lv_obj_add_event_cb(sg_ui.pomo_tab_break, __pomo_mode_cb, LV_EVENT_CLICKED, (void *)(intptr_t)APP_POMO_MODE_BREAK);
    lv_obj_t *brl = lv_label_create(sg_ui.pomo_tab_break);
    lv_label_set_text(brl, "休息");
    lv_obj_center(brl);

    /* Slidable Duration Adjuster (1-60 min) */
    lv_obj_t *sbox = lv_obj_create(rbox);
    lv_obj_set_size(sbox, LV_PCT(92), LV_SIZE_CONTENT);
    lv_obj_set_style_radius(sbox, 12, 0);
    lv_obj_set_style_bg_color(sbox, lv_color_white(), 0);
    lv_obj_set_style_border_width(sbox, 1, 0);
    lv_obj_set_style_border_color(sbox, lv_color_hex(0xE2E8F0), 0);
    lv_obj_set_style_pad_all(sbox, 8, 0);
    lv_obj_set_style_pad_row(sbox, 6, 0);
    lv_obj_set_flex_flow(sbox, LV_FLEX_FLOW_COLUMN);
    lv_obj_clear_flag(sbox, LV_OBJ_FLAG_SCROLLABLE);

    sg_ui.pomo_slider_lbl = lv_label_create(sbox);
    lv_obj_set_style_text_color(sg_ui.pomo_slider_lbl, lv_color_hex(0x475569), 0);
    lv_label_set_text(sg_ui.pomo_slider_lbl, "时长: 25 分钟");

    sg_ui.pomo_slider = lv_slider_create(sbox);
    lv_obj_set_width(sg_ui.pomo_slider, LV_PCT(100));
    lv_slider_set_range(sg_ui.pomo_slider, 1, 60);
    lv_slider_set_value(sg_ui.pomo_slider, 25, LV_ANIM_OFF);
    lv_obj_set_style_bg_color(sg_ui.pomo_slider, lv_color_hex(0xFF5A5F), LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(sg_ui.pomo_slider, lv_color_hex(0xFF5A5F), LV_PART_KNOB);
    lv_obj_add_event_cb(sg_ui.pomo_slider, __pomo_slider_cb, LV_EVENT_VALUE_CHANGED, NULL);

    /* Controls Row */
    lv_obj_t *crow = lv_obj_create(rbox);
    lv_obj_remove_style_all(crow);
    lv_obj_set_size(crow, LV_SIZE_CONTENT, 52);
    lv_obj_set_flex_flow(crow, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(crow, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(crow, 18, 0);

    lv_obj_t *b_rst = lv_btn_create(crow);
    lv_obj_set_size(b_rst, 42, 42);
    lv_obj_set_style_radius(b_rst, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(b_rst, lv_color_white(), 0);
    lv_obj_set_style_border_width(b_rst, 1, 0);
    lv_obj_set_style_border_color(b_rst, lv_color_hex(0xCBD5E1), 0);
    lv_obj_set_style_shadow_width(b_rst, 0, 0);
    lv_obj_add_event_cb(b_rst, __pomo_reset_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *rl = lv_label_create(b_rst);
    lv_obj_set_style_text_font(rl, sg_ui.font_icon, 0);
    lv_obj_set_style_text_color(rl, lv_color_hex(0x475569), 0);
    lv_label_set_text(rl, FONT_AWESOME_STOP);
    lv_obj_center(rl);

    lv_obj_t *b_play = lv_btn_create(crow);
    lv_obj_set_size(b_play, 52, 52);
    lv_obj_set_style_radius(b_play, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(b_play, lv_color_hex(0xFF5A5F), 0);
    lv_obj_add_event_cb(b_play, __pomo_toggle_cb, LV_EVENT_CLICKED, NULL);
    sg_ui.pomo_toggle_lbl = lv_label_create(b_play);
    lv_obj_set_style_text_font(sg_ui.pomo_toggle_lbl, sg_ui.font_icon, 0);
    lv_obj_set_style_text_color(sg_ui.pomo_toggle_lbl, lv_color_white(), 0);
    lv_label_set_text(sg_ui.pomo_toggle_lbl, FONT_AWESOME_PLAY);
    lv_obj_center(sg_ui.pomo_toggle_lbl);
}

static void __refresh_pomo_ui(void)
{
    if (sg_ui.pomo_time_lbl == NULL) {
        return;
    }
    APP_POMO_STATE_T st;
    app_pomodoro_get_state(&st);

    char buf[40];
    snprintf(buf, sizeof(buf), "%02lu:%02lu",
             (unsigned long)(st.remain_sec / 60), (unsigned long)(st.remain_sec % 60));
    lv_label_set_text(sg_ui.pomo_time_lbl, buf);

    int arc_v = (st.total_sec > 0) ? (int)((st.remain_sec * 1000u) / st.total_sec) : 0;
    lv_arc_set_value(sg_ui.pomo_arc, arc_v);

    uint32_t accent = (st.mode == APP_POMO_MODE_BREAK) ? 0x10B981 : 0xFF5A5F;
    lv_obj_set_style_arc_color(sg_ui.pomo_arc, lv_color_hex(accent), LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(sg_ui.pomo_slider, lv_color_hex(accent), LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(sg_ui.pomo_slider, lv_color_hex(accent), LV_PART_KNOB);

    lv_obj_set_style_bg_color(sg_ui.pomo_tab_focus,
                              st.mode == APP_POMO_MODE_FOCUS ? lv_color_hex(accent) : lv_color_hex(0xF1F5F9), 0);
    lv_obj_set_style_text_color(sg_ui.pomo_tab_focus,
                                st.mode == APP_POMO_MODE_FOCUS ? lv_color_white() : lv_color_hex(0x475569), 0);
    lv_obj_set_style_bg_color(sg_ui.pomo_tab_break,
                              st.mode == APP_POMO_MODE_BREAK ? lv_color_hex(accent) : lv_color_hex(0xF1F5F9), 0);
    lv_obj_set_style_text_color(sg_ui.pomo_tab_break,
                                st.mode == APP_POMO_MODE_BREAK ? lv_color_white() : lv_color_hex(0x475569), 0);

    lv_slider_set_value(sg_ui.pomo_slider, st.minutes, LV_ANIM_OFF);
    snprintf(buf, sizeof(buf), __is_en() ? "Duration: %u min" : "滑动调节时长: %u 分钟", st.minutes);
    lv_label_set_text(sg_ui.pomo_slider_lbl, buf);

    lv_label_set_text(sg_ui.pomo_toggle_lbl, st.running ? FONT_AWESOME_PAUSE : FONT_AWESOME_PLAY);
    lv_label_set_text(sg_ui.pomo_state_lbl, st.running
                      ? (st.mode == APP_POMO_MODE_BREAK ? __tr("休息中", "Break") : __tr("专注中", "Focusing"))
                      : __tr("已就绪", "Ready"));
}

/***********************************************************
 *******************5. WEATHER PAGE*************************
 ***********************************************************/
static void __weather_refresh_cb(lv_event_t *e)
{
    (void)e;
    app_weather_request_refresh();
}

static void __build_weather_page(lv_obj_t *scr)
{
    lv_obj_t *p = __create_page_base(scr, 0x1D4ED8);
    lv_obj_set_style_bg_grad_color(p, lv_color_hex(0x38BDF8), 0);
    lv_obj_set_style_bg_grad_dir(p, LV_GRAD_DIR_VER, 0);
    lv_obj_set_flex_flow(p, LV_FLEX_FLOW_COLUMN);
    sg_ui.pages[APP_PAGE_WEATHER] = p;

    lv_obj_t *hdr = __create_header(p, "实时天气", __back_to_launcher_cb, true, &sg_ui.w_title_lbl);

    lv_obj_t *ref_btn = lv_btn_create(hdr);
    lv_obj_set_size(ref_btn, 32, 30);
    lv_obj_set_style_radius(ref_btn, 8, 0);
    lv_obj_set_style_bg_color(ref_btn, lv_color_white(), 0);
    lv_obj_set_style_bg_opa(ref_btn, LV_OPA_20, 0);
    lv_obj_set_style_shadow_width(ref_btn, 0, 0);
    lv_obj_add_event_cb(ref_btn, __weather_refresh_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *rl = lv_label_create(ref_btn);
    lv_obj_set_style_text_font(rl, sg_ui.font_icon, 0);
    lv_obj_set_style_text_color(rl, lv_color_white(), 0);
    lv_label_set_text(rl, FONT_AWESOME_DOWNLOAD);
    lv_obj_center(rl);

    lv_obj_t *body = lv_obj_create(p);
    lv_obj_set_width(body, LV_PCT(100));
    lv_obj_set_flex_grow(body, 1);
    lv_obj_set_style_bg_opa(body, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(body, 0, 0);
    lv_obj_set_style_pad_all(body, 14, 0);
    lv_obj_set_style_pad_row(body, 10, 0);
    lv_obj_set_flex_flow(body, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(body, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollbar_mode(body, LV_SCROLLBAR_MODE_OFF);

    sg_ui.w_city_lbl = lv_label_create(body);
    lv_obj_set_style_text_color(sg_ui.w_city_lbl, lv_color_white(), 0);
    lv_label_set_text(sg_ui.w_city_lbl, "--");

    sg_ui.w_temp_lbl = lv_label_create(body);
    lv_obj_set_style_text_font(sg_ui.w_temp_lbl, FONT_CLOCK_BIG, 0);
    lv_obj_set_style_text_color(sg_ui.w_temp_lbl, lv_color_white(), 0);
    lv_label_set_text(sg_ui.w_temp_lbl, "20°");

    sg_ui.w_desc_lbl = lv_label_create(body);
    lv_obj_set_style_text_color(sg_ui.w_desc_lbl, lv_color_hex(0xE0F2FE), 0);
    lv_label_set_text(sg_ui.w_desc_lbl, "--");

    /* 3 Metrics Row */
    lv_obj_t *mrow = lv_obj_create(body);
    lv_obj_remove_style_all(mrow);
    lv_obj_set_size(mrow, LV_PCT(100), 60);
    lv_obj_set_flex_flow(mrow, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(mrow, 8, 0);

    lv_obj_t **m_ptrs[3] = { &sg_ui.w_humi_val, &sg_ui.w_wind_val, &sg_ui.w_aqi_val };
    for (int i = 0; i < 3; i++) {
        lv_obj_t *mc = lv_obj_create(mrow);
        lv_obj_set_flex_grow(mc, 1);
        lv_obj_set_height(mc, LV_PCT(100));
        lv_obj_set_style_radius(mc, 10, 0);
        lv_obj_set_style_bg_color(mc, lv_color_white(), 0);
        lv_obj_set_style_bg_opa(mc, LV_OPA_20, 0);
        lv_obj_set_style_border_width(mc, 0, 0);
        lv_obj_clear_flag(mc, LV_OBJ_FLAG_SCROLLABLE);

        *m_ptrs[i] = lv_label_create(mc);
        lv_obj_set_style_text_color(*m_ptrs[i], lv_color_white(), 0);
        lv_obj_set_style_text_align(*m_ptrs[i], LV_TEXT_ALIGN_CENTER, 0);
        lv_label_set_text(*m_ptrs[i], "--");
        lv_obj_center(*m_ptrs[i]);
    }

    /* 3-day Forecast Card */
    lv_obj_t *fc = lv_obj_create(body);
    lv_obj_set_size(fc, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_style_radius(fc, 12, 0);
    lv_obj_set_style_bg_color(fc, lv_color_white(), 0);
    lv_obj_set_style_bg_opa(fc, LV_OPA_20, 0);
    lv_obj_set_style_border_width(fc, 0, 0);
    lv_obj_set_style_pad_all(fc, 10, 0);
    lv_obj_set_style_pad_row(fc, 6, 0);
    lv_obj_set_flex_flow(fc, LV_FLEX_FLOW_COLUMN);
    lv_obj_clear_flag(fc, LV_OBJ_FLAG_SCROLLABLE);

    for (int i = 0; i < 3; i++) {
        sg_ui.w_fc_lbl[i] = lv_label_create(fc);
        lv_obj_set_style_text_color(sg_ui.w_fc_lbl[i], lv_color_white(), 0);
        lv_label_set_text(sg_ui.w_fc_lbl[i], "--");
    }
}

static void __refresh_ss_bottom_lbl(void)
{
    if (sg_ui.ss_bottom_lbl == NULL) {
        return;
    }
    char line[112];
    snprintf(line, sizeof(line), "%s  ·  %s", sg_ss_date_cache, sg_ss_weather_cache);
    lv_label_set_text(sg_ui.ss_bottom_lbl, line);
}

static void __refresh_weather_ui(void)
{
    APP_WEATHER_INFO_T info;
    app_weather_get(&info);
    const char *desc = app_weather_code_desc(info.weather_code, __is_en());

    char buf[64];
    if (sg_ui.home_w_temp_lbl) {
        snprintf(buf, sizeof(buf), "%d°C", info.temp);
        lv_label_set_text(sg_ui.home_w_temp_lbl, buf);
        snprintf(buf, sizeof(buf), "%s · %s\n%d° / %d°", info.city, desc, info.low_temp, info.high_temp);
        lv_label_set_text(sg_ui.home_w_desc_lbl, buf);
    }

    snprintf(sg_ss_weather_cache, sizeof(sg_ss_weather_cache), "%s %d°C", desc, info.temp);
    __refresh_ss_bottom_lbl();

    if (sg_ui.w_city_lbl == NULL) {
        return;
    }
    lv_label_set_text(sg_ui.w_city_lbl, info.city);
    snprintf(buf, sizeof(buf), "%d°", info.temp);
    lv_label_set_text(sg_ui.w_temp_lbl, buf);
    snprintf(buf, sizeof(buf), "%s · %d° ~ %d°", desc, info.low_temp, info.high_temp);
    lv_label_set_text(sg_ui.w_desc_lbl, buf);

    snprintf(buf, sizeof(buf), __is_en() ? "Humi\n%d%%" : "湿度\n%d%%", info.humi);
    lv_label_set_text(sg_ui.w_humi_val, buf);
    snprintf(buf, sizeof(buf), __is_en() ? "Wind\nLv.%d" : "风力\n%d级", info.wind_level);
    lv_label_set_text(sg_ui.w_wind_val, buf);
    snprintf(buf, sizeof(buf), "AQI\n%d", info.aqi);
    lv_label_set_text(sg_ui.w_aqi_val, buf);

    const char *days_zh[3] = { "今天", "明天", "后天" };
    const char *days_en[3] = { "Today", "Tomorrow", "Day 3" };
    for (int i = 0; i < 3; i++) {
        snprintf(buf, sizeof(buf), "%s:  %d° ~ %d°C",
                 __is_en() ? days_en[i] : days_zh[i], info.fc_low[i], info.fc_high[i]);
        lv_label_set_text(sg_ui.w_fc_lbl[i], buf);
    }
}

/***********************************************************
 *******************6. SETTINGS & ABOUT PAGES***************
 ***********************************************************/
static void __apply_rotation_lvgl(uint16_t rot)
{
    lv_display_t *disp = lv_display_get_default();
    if (disp == NULL) {
        return;
    }
    lv_display_rotation_t r = LV_DISPLAY_ROTATION_0;
    if (rot == 90) {
        r = LV_DISPLAY_ROTATION_90;
    } else if (rot == 180) {
        r = LV_DISPLAY_ROTATION_180;
    }
    lv_display_set_rotation(disp, r);
    __relayout_screen();
}

static void __refresh_settings_seg_styles(void)
{
    uint16_t rot = app_settings_get_rotation();
    uint16_t rots[3] = { 0, 90, 180 };
    for (int i = 0; i < 3; i++) {
        bool act = (rot == rots[i]);
        lv_obj_set_style_bg_color(sg_ui.set_rot_btns[i], act ? lv_color_hex(0x4CAF50) : lv_color_hex(0xF1F5F9), 0);
        lv_obj_set_style_text_color(sg_ui.set_rot_btns[i], act ? lv_color_white() : lv_color_hex(0x334155), 0);
    }

    uint16_t ss = app_settings_get_screensaver_sec();
    uint16_t sss[4] = { 30, 60, 180, 0 };
    for (int i = 0; i < 4; i++) {
        bool act = (ss == sss[i]);
        lv_obj_set_style_bg_color(sg_ui.set_ss_btns[i], act ? lv_color_hex(0x4CAF50) : lv_color_hex(0xF1F5F9), 0);
        lv_obj_set_style_text_color(sg_ui.set_ss_btns[i], act ? lv_color_white() : lv_color_hex(0x334155), 0);
    }

    APP_LANG_E lang = app_settings_get_lang();
    for (int i = 0; i < 2; i++) {
        bool act = ((int)lang == i);
        lv_obj_set_style_bg_color(sg_ui.set_lang_btns[i], act ? lv_color_hex(0x4CAF50) : lv_color_hex(0xF1F5F9), 0);
        lv_obj_set_style_text_color(sg_ui.set_lang_btns[i], act ? lv_color_white() : lv_color_hex(0x334155), 0);
    }
}

static void __bright_slider_cb(lv_event_t *e)
{
    int v = lv_slider_get_value(lv_event_get_target_obj(e));
    app_settings_set_brightness((uint8_t)v);
    char buf[16];
    snprintf(buf, sizeof(buf), "%d%%", v);
    lv_label_set_text(sg_ui.set_bright_val, buf);
}

static void __vol_slider_cb(lv_event_t *e)
{
    int v = lv_slider_get_value(lv_event_get_target_obj(e));
    app_settings_set_volume((uint8_t)v);
    char buf[16];
    snprintf(buf, sizeof(buf), "%d%%", v);
    lv_label_set_text(sg_ui.set_vol_val, buf);
}

static void __sync_external_volume_ui(void)
{
    int cur_vol = 0;
    if (ai_audio_player_get_vol(&cur_vol) != OPRT_OK) {
        return;
    }
    if (cur_vol < 0) {
        cur_vol = 0;
    } else if (cur_vol > 100) {
        cur_vol = 100;
    }
    if ((uint8_t)cur_vol == app_settings_get_volume()) {
        return;
    }

    app_settings_set_volume((uint8_t)cur_vol);
    if (sg_ui.set_vol_slider != NULL) {
        lv_slider_set_value(sg_ui.set_vol_slider, cur_vol, LV_ANIM_OFF);
    }
    if (sg_ui.set_vol_val != NULL) {
        char buf[16];
        snprintf(buf, sizeof(buf), "%d%%", cur_vol);
        lv_label_set_text(sg_ui.set_vol_val, buf);
    }
}

static void __rot_btn_cb(lv_event_t *e)
{
    uint16_t rot = (uint16_t)(uintptr_t)lv_event_get_user_data(e);
    app_settings_set_rotation(rot);
    __apply_rotation_lvgl(rot);
    __refresh_settings_seg_styles();
}

static void __ss_btn_cb(lv_event_t *e)
{
    uint16_t sec = (uint16_t)(uintptr_t)lv_event_get_user_data(e);
    app_settings_set_screensaver_sec(sec);
    __refresh_settings_seg_styles();
}

static void __lang_btn_cb(lv_event_t *e)
{
    APP_LANG_E lang = (APP_LANG_E)(uintptr_t)lv_event_get_user_data(e);
    app_settings_set_lang(lang);
    __refresh_settings_seg_styles();
    __refresh_lang_ui();
}

static void __open_bt_cfg_cb(lv_event_t *e)
{
    (void)e;
#if defined(ENABLE_BT_A2DP_SOURCE) && (ENABLE_BT_A2DP_SOURCE == 1)
    __wechat_bt_spk_open_cb(NULL);
#endif
}

static void __reset_btn_cb(lv_event_t *e)
{
    (void)e;
    __show_reset_confirm_modal();
}

static lv_obj_t *__make_card(lv_obj_t *parent)
{
    lv_obj_t *c = lv_obj_create(parent);
    lv_obj_set_size(c, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_style_radius(c, 12, 0);
    lv_obj_set_style_bg_color(c, lv_color_white(), 0);
    lv_obj_set_style_border_width(c, 0, 0);
    lv_obj_set_style_pad_all(c, 10, 0);
    lv_obj_set_style_pad_row(c, 8, 0);
    lv_obj_set_flex_flow(c, LV_FLEX_FLOW_COLUMN);
    lv_obj_clear_flag(c, LV_OBJ_FLAG_SCROLLABLE);
    return c;
}

static void __build_settings_page(lv_obj_t *scr)
{
    lv_obj_t *p = __create_page_base(scr, 0xF4F5F7);
    lv_obj_set_flex_flow(p, LV_FLEX_FLOW_COLUMN);
    sg_ui.pages[APP_PAGE_SETTINGS] = p;

    __create_header(p, "系统设置", __back_to_launcher_cb, false, &sg_ui.set_title_lbl);

    lv_obj_t *body = lv_obj_create(p);
    lv_obj_set_width(body, LV_PCT(100));
    lv_obj_set_flex_grow(body, 1);
    lv_obj_set_style_bg_opa(body, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(body, 0, 0);
    lv_obj_set_style_pad_all(body, 10, 0);
    lv_obj_set_style_pad_row(body, 10, 0);
    lv_obj_set_flex_flow(body, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_scrollbar_mode(body, LV_SCROLLBAR_MODE_OFF);

    APP_SETTINGS_T cfg;
    app_settings_get(&cfg);
    char buf[16];

    /* Brightness + Volume Card */
    lv_obj_t *c1 = __make_card(body);

    lv_obj_t *br_row = lv_obj_create(c1);
    lv_obj_remove_style_all(br_row);
    lv_obj_set_size(br_row, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(br_row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(br_row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    sg_ui.set_bright_lbl = lv_label_create(br_row);
    lv_label_set_text(sg_ui.set_bright_lbl, "屏幕亮度");
    sg_ui.set_bright_val = lv_label_create(br_row);
    snprintf(buf, sizeof(buf), "%u%%", cfg.brightness);
    lv_label_set_text(sg_ui.set_bright_val, buf);

    sg_ui.set_bright_slider = lv_slider_create(c1);
    lv_obj_set_width(sg_ui.set_bright_slider, LV_PCT(100));
    lv_slider_set_range(sg_ui.set_bright_slider, 15, 100);
    lv_slider_set_value(sg_ui.set_bright_slider, cfg.brightness, LV_ANIM_OFF);
    lv_obj_set_style_bg_color(sg_ui.set_bright_slider, lv_color_hex(0x4CAF50), LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(sg_ui.set_bright_slider, lv_color_hex(0x4CAF50), LV_PART_KNOB);
    lv_obj_add_event_cb(sg_ui.set_bright_slider, __bright_slider_cb, LV_EVENT_VALUE_CHANGED, NULL);

    lv_obj_t *vl_row = lv_obj_create(c1);
    lv_obj_remove_style_all(vl_row);
    lv_obj_set_size(vl_row, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(vl_row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(vl_row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    sg_ui.set_vol_lbl = lv_label_create(vl_row);
    lv_label_set_text(sg_ui.set_vol_lbl, "音量大小");
    sg_ui.set_vol_val = lv_label_create(vl_row);
    snprintf(buf, sizeof(buf), "%u%%", cfg.volume);
    lv_label_set_text(sg_ui.set_vol_val, buf);

    sg_ui.set_vol_slider = lv_slider_create(c1);
    lv_obj_set_width(sg_ui.set_vol_slider, LV_PCT(100));
    lv_slider_set_range(sg_ui.set_vol_slider, 0, 100);
    lv_slider_set_value(sg_ui.set_vol_slider, cfg.volume, LV_ANIM_OFF);
    lv_obj_set_style_bg_color(sg_ui.set_vol_slider, lv_color_hex(0x4CAF50), LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(sg_ui.set_vol_slider, lv_color_hex(0x4CAF50), LV_PART_KNOB);
    lv_obj_add_event_cb(sg_ui.set_vol_slider, __vol_slider_cb, LV_EVENT_VALUE_CHANGED, NULL);

    /* Rotation (0/90/180), Screensaver Timeout, Language Card */
    lv_obj_t *c2 = __make_card(body);

    sg_ui.set_rot_lbl = lv_label_create(c2);
    lv_label_set_text(sg_ui.set_rot_lbl, "屏幕旋转");
    lv_obj_t *r_row = lv_obj_create(c2);
    lv_obj_remove_style_all(r_row);
    lv_obj_set_size(r_row, LV_PCT(100), 32);
    lv_obj_set_flex_flow(r_row, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(r_row, 6, 0);
    const char *rot_txt[3] = { "0°", "90°", "180°" };
    uint16_t rot_val[3] = { 0, 90, 180 };
    for (int i = 0; i < 3; i++) {
        lv_obj_t *b = lv_btn_create(r_row);
        lv_obj_set_flex_grow(b, 1);
        lv_obj_set_height(b, 30);
        lv_obj_set_style_radius(b, 8, 0);
        lv_obj_set_style_shadow_width(b, 0, 0);
        lv_obj_add_event_cb(b, __rot_btn_cb, LV_EVENT_CLICKED, (void *)(uintptr_t)rot_val[i]);
        lv_obj_t *l = lv_label_create(b);
        lv_label_set_text(l, rot_txt[i]);
        lv_obj_center(l);
        sg_ui.set_rot_btns[i] = b;
    }

    sg_ui.set_ss_lbl = lv_label_create(c2);
    lv_label_set_text(sg_ui.set_ss_lbl, "屏保超时");
    lv_obj_t *s_row = lv_obj_create(c2);
    lv_obj_remove_style_all(s_row);
    lv_obj_set_size(s_row, LV_PCT(100), 32);
    lv_obj_set_flex_flow(s_row, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(s_row, 5, 0);
    const char *ss_txt[4] = { "30s", "1m", "3m", "关" };
    uint16_t ss_val[4] = { 30, 60, 180, 0 };
    for (int i = 0; i < 4; i++) {
        lv_obj_t *b = lv_btn_create(s_row);
        lv_obj_set_flex_grow(b, 1);
        lv_obj_set_height(b, 30);
        lv_obj_set_style_radius(b, 8, 0);
        lv_obj_set_style_shadow_width(b, 0, 0);
        lv_obj_add_event_cb(b, __ss_btn_cb, LV_EVENT_CLICKED, (void *)(uintptr_t)ss_val[i]);
        lv_obj_t *l = lv_label_create(b);
        lv_label_set_text(l, ss_txt[i]);
        lv_obj_center(l);
        sg_ui.set_ss_btns[i] = b;
    }

    sg_ui.set_lang_lbl = lv_label_create(c2);
    lv_label_set_text(sg_ui.set_lang_lbl, "语言切换");
    lv_obj_t *l_row = lv_obj_create(c2);
    lv_obj_remove_style_all(l_row);
    lv_obj_set_size(l_row, LV_PCT(100), 32);
    lv_obj_set_flex_flow(l_row, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(l_row, 8, 0);
    const char *lang_txt[2] = { "中文", "English" };
    for (int i = 0; i < 2; i++) {
        lv_obj_t *b = lv_btn_create(l_row);
        lv_obj_set_flex_grow(b, 1);
        lv_obj_set_height(b, 30);
        lv_obj_set_style_radius(b, 8, 0);
        lv_obj_set_style_shadow_width(b, 0, 0);
        lv_obj_add_event_cb(b, __lang_btn_cb, LV_EVENT_CLICKED, (void *)(uintptr_t)i);
        lv_obj_t *l = lv_label_create(b);
        lv_label_set_text(l, lang_txt[i]);
        lv_obj_center(l);
        sg_ui.set_lang_btns[i] = b;
    }

    /* BT Speaker + About Card */
    lv_obj_t *c3 = __make_card(body);

    lv_obj_t *bt_btn = lv_btn_create(c3);
    lv_obj_set_size(bt_btn, LV_PCT(100), 36);
    lv_obj_set_style_bg_color(bt_btn, lv_color_hex(0xF8FAFC), 0);
    lv_obj_set_style_shadow_width(bt_btn, 0, 0);
    lv_obj_set_style_radius(bt_btn, 8, 0);
    lv_obj_add_event_cb(bt_btn, __open_bt_cfg_cb, LV_EVENT_CLICKED, NULL);
    sg_ui.set_bt_lbl = lv_label_create(bt_btn);
    lv_obj_set_style_text_color(sg_ui.set_bt_lbl, lv_color_hex(0x0F172A), 0);
    lv_label_set_text(sg_ui.set_bt_lbl, "蓝牙音箱配置  >");
    lv_obj_align(sg_ui.set_bt_lbl, LV_ALIGN_LEFT_MID, 6, 0);

    lv_obj_t *ab_btn = lv_btn_create(c3);
    lv_obj_set_size(ab_btn, LV_PCT(100), 36);
    lv_obj_set_style_bg_color(ab_btn, lv_color_hex(0xF8FAFC), 0);
    lv_obj_set_style_shadow_width(ab_btn, 0, 0);
    lv_obj_set_style_radius(ab_btn, 8, 0);
    lv_obj_add_event_cb(ab_btn, __nav_click_cb, LV_EVENT_CLICKED, (void *)(intptr_t)APP_PAGE_ABOUT);
    sg_ui.set_about_lbl = lv_label_create(ab_btn);
    lv_obj_set_style_text_color(sg_ui.set_about_lbl, lv_color_hex(0x0F172A), 0);
    lv_label_set_text(sg_ui.set_about_lbl, "关于设备  >");
    lv_obj_align(sg_ui.set_about_lbl, LV_ALIGN_LEFT_MID, 6, 0);

    /* Device Reset Button */
    lv_obj_t *rst_btn = lv_btn_create(body);
    lv_obj_set_size(rst_btn, LV_PCT(100), 40);
    lv_obj_set_style_radius(rst_btn, 10, 0);
    lv_obj_set_style_bg_color(rst_btn, lv_color_hex(0xFEE2E2), 0);
    lv_obj_set_style_shadow_width(rst_btn, 0, 0);
    lv_obj_add_event_cb(rst_btn, __reset_btn_cb, LV_EVENT_CLICKED, NULL);
    sg_ui.set_reset_lbl = lv_label_create(rst_btn);
    lv_obj_set_style_text_color(sg_ui.set_reset_lbl, lv_color_hex(0xDC2626), 0);
    lv_label_set_text(sg_ui.set_reset_lbl, "设备重置 / 重新配网");
    lv_obj_center(sg_ui.set_reset_lbl);

    __refresh_settings_seg_styles();
}

static lv_obj_t *__add_about_row(lv_obj_t *card, const char *k, const char *v)
{
    lv_obj_t *r = lv_obj_create(card);
    lv_obj_remove_style_all(r);
    lv_obj_set_size(r, LV_PCT(100), 28);
    lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(r, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    lv_obj_t *kl = lv_label_create(r);
    lv_obj_set_style_text_color(kl, lv_color_hex(0x64748B), 0);
    lv_label_set_text(kl, k);

    lv_obj_t *vl = lv_label_create(r);
    lv_obj_set_style_text_color(vl, lv_color_hex(0x0F172A), 0);
    lv_label_set_text(vl, v);
    return vl;
}

static void __build_about_page(lv_obj_t *scr)
{
    lv_obj_t *p = __create_page_base(scr, 0xF4F5F7);
    lv_obj_set_flex_flow(p, LV_FLEX_FLOW_COLUMN);
    sg_ui.pages[APP_PAGE_ABOUT] = p;

    __create_header(p, "关于设备", __back_to_settings_cb, false, &sg_ui.about_title_lbl);

    lv_obj_t *body = lv_obj_create(p);
    lv_obj_set_width(body, LV_PCT(100));
    lv_obj_set_flex_grow(body, 1);
    lv_obj_set_style_bg_opa(body, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(body, 0, 0);
    lv_obj_set_style_pad_all(body, 12, 0);

    lv_obj_t *c = __make_card(body);
    __add_about_row(c, "Project", PROJECT_NAME);
    __add_about_row(c, "Version", PROJECT_VERSION);
    sg_ui.about_pid_val = __add_about_row(c, "PID", app_pid_get_active(NULL, 0));

    tuya_iot_license_t lic = {0};
    const char *uuid_str = (tuya_authorize_read(&lic) == OPRT_OK && lic.uuid) ? lic.uuid : "--";
    sg_ui.about_uuid_val = __add_about_row(c, "UUID", uuid_str);
    __add_about_row(c, "Platform", "Tuya T5AI");
    __add_about_row(c, "Display", "3.5\" 320x480");
}

/***********************************************************
 *******************7. SCREENSAVER & MODALS*****************
 ***********************************************************/
static void __decode_ss_wallpaper(void)
{
    if (sg_ss_wp_buf != NULL) {
        return;
    }

    uint32_t buf_sz = (uint32_t)SS_WALLPAPER_W * (uint32_t)SS_WALLPAPER_H * 2u;
#if defined(ENABLE_EXT_RAM) && (ENABLE_EXT_RAM == 1)
    sg_ss_wp_buf = (uint8_t *)tal_psram_malloc(buf_sz);
#else
    sg_ss_wp_buf = (uint8_t *)tal_malloc(buf_sz);
#endif
    if (sg_ss_wp_buf == NULL) {
        PR_ERR("[desktop_ui] wallpaper alloc failed");
        return;
    }

    TAL_IMAGE_JPEG_OUTPUT_T out = {
        .out_buf      = sg_ss_wp_buf,
        .out_buf_size = buf_sz,
        .out_width    = SS_WALLPAPER_W,
        .out_height   = SS_WALLPAPER_H,
    };

    OPERATE_RET rt = tal_image_jpeg_decode_rgb565(ss_wallpaper_jpg, sizeof(ss_wallpaper_jpg), &out);
    if (rt != OPRT_OK) {
        PR_ERR("[desktop_ui] wallpaper jpeg decode failed: %d", rt);
#if defined(ENABLE_EXT_RAM) && (ENABLE_EXT_RAM == 1)
        tal_psram_free(sg_ss_wp_buf);
#else
        tal_free(sg_ss_wp_buf);
#endif
        sg_ss_wp_buf = NULL;
        return;
    }

    memset(&sg_ss_wp_dsc, 0, sizeof(sg_ss_wp_dsc));
    sg_ss_wp_dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
    sg_ss_wp_dsc.header.cf    = LV_COLOR_FORMAT_RGB565;
    sg_ss_wp_dsc.header.w     = SS_WALLPAPER_W;
    sg_ss_wp_dsc.header.h     = SS_WALLPAPER_H;
    sg_ss_wp_dsc.header.stride = SS_WALLPAPER_W * 2;
    sg_ss_wp_dsc.data_size    = buf_sz;
    sg_ss_wp_dsc.data         = sg_ss_wp_buf;
}

static void __build_screensaver(void)
{
    __decode_ss_wallpaper();

    lv_obj_t *ss = lv_obj_create(lv_layer_top());
    lv_obj_set_size(ss, lv_display_get_horizontal_resolution(NULL),
                    lv_display_get_vertical_resolution(NULL));
    lv_obj_align(ss, LV_ALIGN_TOP_LEFT, 0, 0);
    lv_obj_set_style_bg_color(ss, lv_color_hex(0x0B1120), 0);
    lv_obj_set_style_bg_opa(ss, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(ss, 0, 0);
    lv_obj_set_style_radius(ss, 0, 0);
    lv_obj_set_style_pad_all(ss, 0, 0);
    lv_obj_clear_flag(ss, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(ss, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_event_cb(ss, __ss_click_cb, LV_EVENT_PRESSED, NULL);
    sg_ui.ss_overlay = ss;

    /* Fullscreen Wallpaper Image (Image 2) */
    if (sg_ss_wp_buf != NULL) {
        sg_ui.ss_wp_img = lv_image_create(ss);
        lv_image_set_src(sg_ui.ss_wp_img, &sg_ss_wp_dsc);
        lv_obj_center(sg_ui.ss_wp_img);
        lv_obj_clear_flag(sg_ui.ss_wp_img, LV_OBJ_FLAG_CLICKABLE);
    }

    /* Subtle dark scrim for crisp white clock legibility */
    lv_obj_t *scrim = lv_obj_create(ss);
    lv_obj_set_size(scrim, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_color(scrim, lv_color_hex(0x020617), 0);
    lv_obj_set_style_bg_opa(scrim, LV_OPA_20, 0);
    lv_obj_set_style_border_width(scrim, 0, 0);
    lv_obj_set_style_radius(scrim, 0, 0);
    lv_obj_clear_flag(scrim, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);

    /* Stacked Giant Clock (Reference Image 1: HH on top, MM slightly shifted right) */
    sg_ui.ss_clock_box = lv_obj_create(ss);
    lv_obj_remove_style_all(sg_ui.ss_clock_box);
    lv_obj_set_size(sg_ui.ss_clock_box, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(sg_ui.ss_clock_box, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(sg_ui.ss_clock_box, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_row(sg_ui.ss_clock_box, 2, 0);
    lv_obj_set_style_pad_right(sg_ui.ss_clock_box, 48, 0);
    lv_obj_clear_flag(sg_ui.ss_clock_box, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_align(sg_ui.ss_clock_box, LV_ALIGN_TOP_MID, 0, 44);

    sg_ui.ss_hour_lbl = lv_label_create(sg_ui.ss_clock_box);
    lv_obj_set_style_text_font(sg_ui.ss_hour_lbl, &font_clock_88, 0);
    lv_obj_set_style_text_color(sg_ui.ss_hour_lbl, lv_color_white(), 0);
    lv_label_set_text(sg_ui.ss_hour_lbl, "12");

    sg_ui.ss_min_lbl = lv_label_create(sg_ui.ss_clock_box);
    lv_obj_set_style_text_font(sg_ui.ss_min_lbl, &font_clock_88, 0);
    lv_obj_set_style_text_color(sg_ui.ss_min_lbl, lv_color_white(), 0);
    lv_obj_set_style_translate_x(sg_ui.ss_min_lbl, 42, 0);
    lv_label_set_text(sg_ui.ss_min_lbl, "00");

    /* Bottom-Centered Date & Weather Pill (no seconds, no to-do, no status bar) */
    sg_ui.ss_bottom_pill = lv_obj_create(ss);
    lv_obj_set_size(sg_ui.ss_bottom_pill, LV_SIZE_CONTENT, 32);
    lv_obj_set_style_radius(sg_ui.ss_bottom_pill, 16, 0);
    lv_obj_set_style_bg_color(sg_ui.ss_bottom_pill, lv_color_hex(0x0F172A), 0);
    lv_obj_set_style_bg_opa(sg_ui.ss_bottom_pill, LV_OPA_50, 0);
    lv_obj_set_style_border_width(sg_ui.ss_bottom_pill, 1, 0);
    lv_obj_set_style_border_color(sg_ui.ss_bottom_pill, lv_color_white(), 0);
    lv_obj_set_style_border_opa(sg_ui.ss_bottom_pill, LV_OPA_20, 0);
    lv_obj_set_style_pad_hor(sg_ui.ss_bottom_pill, 14, 0);
    lv_obj_set_style_pad_ver(sg_ui.ss_bottom_pill, 0, 0);
    lv_obj_clear_flag(sg_ui.ss_bottom_pill, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_align(sg_ui.ss_bottom_pill, LV_ALIGN_BOTTOM_MID, 0, -14);

    sg_ui.ss_bottom_lbl = lv_label_create(sg_ui.ss_bottom_pill);
    lv_obj_set_style_text_font(sg_ui.ss_bottom_lbl, sg_ui.font_text, 0);
    lv_obj_set_style_text_color(sg_ui.ss_bottom_lbl, lv_color_white(), 0);
    lv_label_set_text(sg_ui.ss_bottom_lbl, "12-16  ·  20°C");
    lv_obj_center(sg_ui.ss_bottom_lbl);
}

static void __modal_close_cb(lv_event_t *e)
{
    (void)e;
    if (sg_ui.modal_bg != NULL) {
        lv_obj_del(sg_ui.modal_bg);
        sg_ui.modal_bg = NULL;
    }
}

static void __modal_do_reset_cb(lv_event_t *e)
{
    __modal_close_cb(e);
    tuya_iot_client_t *cli = tuya_iot_client_get();
    if (cli != NULL) {
        tuya_iot_reset(cli);
    }
}

static void __show_modal(const char *title, const char *desc, bool is_reset)
{
    if (sg_ui.modal_bg != NULL) {
        lv_obj_del(sg_ui.modal_bg);
        sg_ui.modal_bg = NULL;
    }
    lv_obj_t *bg = lv_obj_create(lv_layer_top());
    lv_obj_set_size(bg, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_color(bg, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(bg, LV_OPA_50, 0);
    lv_obj_set_style_border_width(bg, 0, 0);
    lv_obj_set_style_radius(bg, 0, 0);
    lv_obj_clear_flag(bg, LV_OBJ_FLAG_SCROLLABLE);
    sg_ui.modal_bg = bg;

    lv_obj_t *box = lv_obj_create(bg);
    lv_obj_set_size(box, 250, LV_SIZE_CONTENT);
    lv_obj_center(box);
    lv_obj_set_style_radius(box, 14, 0);
    lv_obj_set_style_bg_color(box, lv_color_white(), 0);
    lv_obj_set_style_pad_all(box, 14, 0);
    lv_obj_set_style_pad_row(box, 10, 0);
    lv_obj_set_style_text_font(box, sg_ui.font_text, 0);
    lv_obj_set_flex_flow(box, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(box, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    lv_obj_t *tl = lv_label_create(box);
    lv_obj_set_style_text_color(tl, lv_color_hex(0x0F172A), 0);
    lv_label_set_text(tl, title);

    lv_obj_t *dl = lv_label_create(box);
    lv_obj_set_width(dl, LV_PCT(100));
    lv_label_set_long_mode(dl, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_align(dl, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(dl, lv_color_hex(0x475569), 0);
    lv_label_set_text(dl, desc);

    lv_obj_t *brow = lv_obj_create(box);
    lv_obj_remove_style_all(brow);
    lv_obj_set_size(brow, LV_PCT(100), 36);
    lv_obj_set_flex_flow(brow, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(brow, 8, 0);

    if (is_reset) {
        lv_obj_t *bc = lv_btn_create(brow);
        lv_obj_set_flex_grow(bc, 1);
        lv_obj_set_height(bc, 34);
        lv_obj_set_style_bg_color(bc, lv_color_hex(0xE2E8F0), 0);
        lv_obj_set_style_shadow_width(bc, 0, 0);
        lv_obj_add_event_cb(bc, __modal_close_cb, LV_EVENT_CLICKED, NULL);
        lv_obj_t *bcl = lv_label_create(bc);
        lv_obj_set_style_text_color(bcl, lv_color_hex(0x334155), 0);
        lv_label_set_text(bcl, __tr("取消", "Cancel"));
        lv_obj_center(bcl);

        lv_obj_t *bo = lv_btn_create(brow);
        lv_obj_set_flex_grow(bo, 1);
        lv_obj_set_height(bo, 34);
        lv_obj_set_style_bg_color(bo, lv_color_hex(0xEF4444), 0);
        lv_obj_set_style_shadow_width(bo, 0, 0);
        lv_obj_add_event_cb(bo, __modal_do_reset_cb, LV_EVENT_CLICKED, NULL);
        lv_obj_t *bol = lv_label_create(bo);
        lv_obj_set_style_text_color(bol, lv_color_white(), 0);
        lv_label_set_text(bol, __tr("确认重置", "Reset"));
        lv_obj_center(bol);
    } else {
        lv_obj_t *bo = lv_btn_create(brow);
        lv_obj_set_flex_grow(bo, 1);
        lv_obj_set_height(bo, 34);
        lv_obj_set_style_bg_color(bo, lv_color_hex(0xFF5A5F), 0);
        lv_obj_set_style_shadow_width(bo, 0, 0);
        lv_obj_add_event_cb(bo, __modal_close_cb, LV_EVENT_CLICKED, NULL);
        lv_obj_t *bol = lv_label_create(bo);
        lv_obj_set_style_text_color(bol, lv_color_white(), 0);
        lv_label_set_text(bol, __tr("知道了", "OK"));
        lv_obj_center(bol);
    }
}

static void __show_pomo_done_modal(void)
{
    __show_modal(__tr("番茄时间到！", "Time's Up!"),
                 __tr("滴滴滴~ 本轮倒计时已完成。", "Beep~ Pomodoro session complete!"),
                 false);
}

static void __show_reset_confirm_modal(void)
{
    __show_modal(__tr("确认重置设备？", "Reset Device?"),
                 __tr("将清除配网与绑定信息并重启进入重新配网模式。", "Wi-Fi & pairing data will be cleared."),
                 true);
}

/***********************************************************
 *******************clock, language & relayout**************
 ***********************************************************/
static void __refresh_clock_ui(void)
{
    POSIX_TM_S tm = {0};
    bool synced = (tal_time_check_time_sync() == OPRT_OK &&
                   tal_time_get_local_time_custom(0, &tm) == OPRT_OK);

    char tbuf[16];
    char hbuf[8];
    char mbuf[8];
    char dbuf[48];
    if (synced) {
        static const char *wk_zh[7] = { "周日", "周一", "周二", "周三", "周四", "周五", "周六" };
        static const char *wk_en[7] = { "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat" };
        int w = (tm.tm_wday >= 0 && tm.tm_wday < 7) ? tm.tm_wday : 0;
        snprintf(tbuf, sizeof(tbuf), "%02d:%02d", tm.tm_hour, tm.tm_min);
        snprintf(hbuf, sizeof(hbuf), "%02d", tm.tm_hour);
        snprintf(mbuf, sizeof(mbuf), "%02d", tm.tm_min);
        if (__is_en()) {
            snprintf(dbuf, sizeof(dbuf), "%02d/%02d %s",
                     tm.tm_mon + 1, tm.tm_mday, wk_en[w]);
        } else {
            snprintf(dbuf, sizeof(dbuf), "%d月%d日 %s",
                     tm.tm_mon + 1, tm.tm_mday, wk_zh[w]);
        }
    } else {
        snprintf(tbuf, sizeof(tbuf), "--:--");
        snprintf(hbuf, sizeof(hbuf), "--");
        snprintf(mbuf, sizeof(mbuf), "--");
        snprintf(dbuf, sizeof(dbuf), __tr("等待时间同步", "Syncing time"));
    }

    if (sg_ui.home_time_lbl)      lv_label_set_text(sg_ui.home_time_lbl, tbuf);
    if (sg_ui.home_date_lbl)      lv_label_set_text(sg_ui.home_date_lbl, dbuf);
    if (sg_ui.ss_hour_lbl)        lv_label_set_text(sg_ui.ss_hour_lbl, hbuf);
    if (sg_ui.ss_min_lbl)         lv_label_set_text(sg_ui.ss_min_lbl, mbuf);
    if (sg_ui.chat_emo_clock_lbl) lv_label_set_text(sg_ui.chat_emo_clock_lbl, tbuf);
    snprintf(sg_ss_date_cache, sizeof(sg_ss_date_cache), "%s", dbuf);
    __refresh_ss_bottom_lbl();
}

static void __refresh_lang_ui(void)
{
    lv_label_set_text(sg_ui.home_btn_chat_lbl, __tr("AI 聊天", "AI Chat"));
    lv_label_set_text(sg_ui.home_btn_pomo_lbl, __tr("番茄时钟", "Pomodoro"));
    lv_label_set_text(sg_ui.launcher_title_lbl, __tr("应用菜单", "Apps"));

    const char *app_zh[6] = { "主页", "AI 聊天", "今日待办", "番茄时钟", "天气", "系统设置" };
    const char *app_en[6] = { "Home", "AI Chat", "To-Do", "Pomodoro", "Weather", "Settings" };
    for (int i = 0; i < 6; i++) {
        lv_label_set_text(sg_ui.tile_labels[i], __is_en() ? app_en[i] : app_zh[i]);
    }

    lv_label_set_text(sg_ui.todo_title_lbl, __tr("今日待办", "Today's To-Do"));
    lv_label_set_text(sg_ui.todo_slogan_lbl, __tr("暖阳之下，把重要的事一件件完成", "Finish what matters, one by one"));
    lv_label_set_text(sg_ui.todo_clear_done_lbl, __tr("清除", "Clear"));
    lv_label_set_text(sg_ui.pomo_title_lbl, __tr("番茄时钟", "Pomodoro"));
    lv_label_set_text(sg_ui.w_title_lbl, __tr("实时天气", "Weather"));
    lv_label_set_text(sg_ui.set_title_lbl, __tr("系统设置", "Settings"));
    lv_label_set_text(sg_ui.set_bright_lbl, __tr("屏幕亮度", "Brightness"));
    lv_label_set_text(sg_ui.set_vol_lbl, __tr("音量大小", "Volume"));
    lv_label_set_text(sg_ui.set_rot_lbl, __tr("屏幕旋转", "Rotation"));
    lv_label_set_text(sg_ui.set_ss_lbl, __tr("屏保超时", "Screensaver"));
    lv_label_set_text(sg_ui.set_lang_lbl, __tr("语言切换", "Language"));
    lv_label_set_text(sg_ui.set_bt_lbl, __tr("蓝牙音箱配置  >", "BT Speaker  >"));
    lv_label_set_text(sg_ui.set_about_lbl, __tr("关于设备  >", "About  >"));
    lv_label_set_text(sg_ui.set_reset_lbl, __tr("设备重置 / 重新配网", "Factory Reset / Re-pair"));
    lv_label_set_text(sg_ui.about_title_lbl, __tr("关于设备", "About Device"));

    __refresh_todo_ui();
    __refresh_pomo_ui();
    __refresh_weather_ui();
    __refresh_emotion_ui();
    __refresh_clock_ui();
}

static bool __is_wechat_subpage_open(void)
{
    if (sg_ui.wechat_screen != NULL) {
        uint32_t cnt = lv_obj_get_child_cnt(sg_ui.wechat_screen);
        for (uint32_t i = 1; i < cnt; i++) {
            lv_obj_t *ch = lv_obj_get_child(sg_ui.wechat_screen, i);
            if (ch != NULL && !lv_obj_has_flag(ch, LV_OBJ_FLAG_HIDDEN)) {
                return true;
            }
        }
    }
    if (sg_ui.wechat_picture != NULL && !lv_obj_has_flag(sg_ui.wechat_picture, LV_OBJ_FLAG_HIDDEN)) {
        return true;
    }
    return false;
}

static void __relayout_wechat_ui(int32_t w, int32_t h, bool is_land)
{
    if (sg_ui.wechat_screen == NULL) {
        return;
    }

    lv_obj_set_size(sg_ui.wechat_screen, w, h);
    if (sg_ui.wechat_picture != NULL) {
        lv_obj_set_size(sg_ui.wechat_picture, w, h);
        lv_obj_align(sg_ui.wechat_picture, LV_ALIGN_CENTER, 0, 0);
    }

    uint32_t root_cnt = lv_obj_get_child_cnt(sg_ui.wechat_screen);
    if (root_cnt == 0) {
        return;
    }

    /* child[0]: sg_main.container (status_bar, content, attach_bar, plus_btn, popup_menu) */
    lv_obj_t *chat_cont = lv_obj_get_child(sg_ui.wechat_screen, 0);
    if (chat_cont != NULL) {
        int32_t chat_w = is_land ? 320 : w;
        int32_t content_h = (h > STATUS_BAR_H) ? (h - STATUS_BAR_H) : h;
        lv_obj_set_size(chat_cont, chat_w, h);
        lv_obj_set_pos(chat_cont, 0, 0);

        uint32_t cc = lv_obj_get_child_cnt(chat_cont);
        if (cc >= 1) {
            lv_obj_t *sb = lv_obj_get_child(chat_cont, 0);
            lv_obj_set_size(sb, chat_w, STATUS_BAR_H);
        }
        if (cc >= 2) {
            lv_obj_t *content = lv_obj_get_child(chat_cont, 1);
            lv_obj_set_size(content, chat_w, content_h);
            lv_obj_align(content, LV_ALIGN_BOTTOM_MID, 0, 0);
        }
        if (cc >= 3) {
            lv_obj_t *attach_bar = lv_obj_get_child(chat_cont, 2);
            lv_obj_set_size(attach_bar, chat_w, 56);
            lv_obj_align(attach_bar, LV_ALIGN_BOTTOM_MID, 0, 0);
        }
        if (cc >= 4) {
            lv_obj_t *plus_btn = lv_obj_get_child(chat_cont, 3);
            lv_obj_align(plus_btn, LV_ALIGN_BOTTOM_RIGHT, -24, -20);
            if (cc >= 5) {
                lv_obj_t *popup_menu = lv_obj_get_child(chat_cont, 4);
                lv_obj_align_to(popup_menu, plus_btn, LV_ALIGN_OUT_TOP_RIGHT, 0, -4);
            }
        }
    }

#if defined(ENABLE_COMP_AI_VIDEO) && (ENABLE_COMP_AI_VIDEO == 1)
    /* child[1]: sg_camera.page (preview_canvas, close_btn, shutter_btn, thumb_img, ai_vision_btn) */
    if (root_cnt >= 2) {
        lv_obj_t *cam_page = lv_obj_get_child(sg_ui.wechat_screen, 1);
        if (cam_page != NULL) {
            lv_obj_set_size(cam_page, w, h);
            lv_obj_set_pos(cam_page, 0, 0);
            uint32_t cam_c = lv_obj_get_child_cnt(cam_page);
            if (cam_c >= 1) {
                lv_obj_center(lv_obj_get_child(cam_page, 0));
            }
            if (cam_c >= 2) {
                lv_obj_align(lv_obj_get_child(cam_page, 1), LV_ALIGN_TOP_LEFT, 4, 4);
            }
            if (cam_c >= 3) {
                lv_obj_t *shutter = lv_obj_get_child(cam_page, 2);
                if (is_land) {
                    lv_obj_align(shutter, LV_ALIGN_RIGHT_MID, -22, 0);
                } else {
                    lv_obj_align(shutter, LV_ALIGN_BOTTOM_MID, 0, -56);
                }
                if (cam_c >= 4) {
                    lv_obj_t *thumb = lv_obj_get_child(cam_page, 3);
                    if (is_land) {
                        lv_obj_align(thumb, LV_ALIGN_BOTTOM_RIGHT, -28, -14);
                    } else {
                        lv_obj_align_to(thumb, shutter, LV_ALIGN_OUT_RIGHT_MID, 38, 28);
                    }
                }
            }
            if (cam_c >= 5) {
                lv_obj_align(lv_obj_get_child(cam_page, 4), LV_ALIGN_TOP_RIGHT, -4, 4);
            }
        }
    }
    uint32_t album_start = 2;
#else
    uint32_t album_start = 1;
#endif

    /* Album subpages (view_page, all_page, select_page) */
    for (uint32_t i = album_start; i < root_cnt; i++) {
        lv_obj_t *sub = lv_obj_get_child(sg_ui.wechat_screen, i);
        if (sub != NULL) {
            lv_obj_set_size(sub, w, h);
            lv_obj_set_pos(sub, 0, 0);
        }
    }
}

static void __relayout_screen(void)
{
    int32_t w = lv_display_get_horizontal_resolution(NULL);
    int32_t h = lv_display_get_vertical_resolution(NULL);
    bool is_land = (w > h);

    __relayout_wechat_ui(w, h, is_land);

    for (int i = 0; i < APP_PAGE_MAX; i++) {
        if (sg_ui.pages[i] != NULL) {
            lv_obj_set_size(sg_ui.pages[i], w, h);
            lv_obj_align(sg_ui.pages[i], LV_ALIGN_TOP_LEFT, 0, 0);
        }
    }
    if (sg_ui.ss_overlay != NULL) {
        lv_obj_set_size(sg_ui.ss_overlay, w, h);
        if (sg_ui.ss_wp_img != NULL) {
            lv_obj_center(sg_ui.ss_wp_img);
        }
        if (sg_ui.ss_clock_box != NULL) {
            if (is_land) {
                lv_obj_align(sg_ui.ss_clock_box, LV_ALIGN_TOP_LEFT, 28, 26);
            } else {
                lv_obj_align(sg_ui.ss_clock_box, LV_ALIGN_TOP_MID, 0, 44);
            }
        }
        if (sg_ui.ss_bottom_pill != NULL) {
            lv_obj_align(sg_ui.ss_bottom_pill, LV_ALIGN_BOTTOM_MID, 0, -14);
        }
    }
    if (sg_ui.menu_fab != NULL) {
        lv_obj_align(sg_ui.menu_fab, LV_ALIGN_BOTTOM_LEFT, 20, -20);
    }

    /* 1. App Launcher Grid: strictly 3 columns x 2 rows in both portrait & landscape */
    if (sg_ui.launcher_grid != NULL) {
        if (is_land) {
            lv_obj_set_style_pad_hor(sg_ui.launcher_grid, 22, 0);
            lv_obj_set_style_pad_ver(sg_ui.launcher_grid, 14, 0);
            lv_obj_set_style_pad_row(sg_ui.launcher_grid, 12, 0);
            lv_obj_set_style_pad_column(sg_ui.launcher_grid, 16, 0);
        } else {
            lv_obj_set_style_pad_all(sg_ui.launcher_grid, 14, 0);
            lv_obj_set_style_pad_row(sg_ui.launcher_grid, 18, 0);
            lv_obj_set_style_pad_column(sg_ui.launcher_grid, 12, 0);
        }
        for (int i = 0; i < 6; i++) {
            if (sg_ui.tile_objs[i] != NULL) {
                lv_obj_set_size(sg_ui.tile_objs[i], is_land ? 132 : 86, is_land ? 108 : 94);
            }
        }
    }

    /* 2. Pomodoro: side-by-side in landscape with 144x144 ring so slider never overlaps */
    if (sg_ui.pomo_body != NULL) {
        if (is_land) {
            lv_obj_set_flex_flow(sg_ui.pomo_body, LV_FLEX_FLOW_ROW);
            lv_obj_set_style_pad_all(sg_ui.pomo_body, 8, 0);
            lv_obj_set_size(sg_ui.pomo_left_box, 172, LV_PCT(100));
            lv_obj_set_size(sg_ui.pomo_arc, 144, 144);
            lv_obj_set_size(sg_ui.pomo_right_box, 254, LV_PCT(100));
        } else {
            lv_obj_set_flex_flow(sg_ui.pomo_body, LV_FLEX_FLOW_COLUMN);
            lv_obj_set_style_pad_all(sg_ui.pomo_body, 10, 0);
            lv_obj_set_size(sg_ui.pomo_left_box, LV_PCT(100), LV_SIZE_CONTENT);
            lv_obj_set_size(sg_ui.pomo_arc, 164, 164);
            lv_obj_set_size(sg_ui.pomo_right_box, LV_PCT(100), LV_SIZE_CONTENT);
        }
    }

    /* 3. Landscape-only right emotion companion panel on AI Chat page */
    if (sg_ui.chat_emo_panel != NULL) {
        int32_t side_w = (w > 320) ? (w - 320) : 160;
        lv_obj_set_size(sg_ui.chat_emo_panel, side_w, h);
        lv_obj_align(sg_ui.chat_emo_panel, LV_ALIGN_TOP_RIGHT, 0, 0);
        if (sg_ui.cur_page == APP_PAGE_CHAT && is_land && !__is_wechat_subpage_open()) {
            lv_obj_clear_flag(sg_ui.chat_emo_panel, LV_OBJ_FLAG_HIDDEN);
            lv_obj_move_foreground(sg_ui.chat_emo_panel);
        } else {
            lv_obj_add_flag(sg_ui.chat_emo_panel, LV_OBJ_FLAG_HIDDEN);
        }
    }
}

/***********************************************************
 *******************LVGL periodic timer (200ms)*************
 ***********************************************************/
static void __ui_poll_timer_cb(lv_timer_t *timer)
{
    (void)timer;

    if (sg_req_page >= 0 && sg_req_page < APP_PAGE_MAX) {
        APP_PAGE_E p = (APP_PAGE_E)sg_req_page;
        sg_req_page = -1;
        __switch_page(p);
        if (p == APP_PAGE_POMODORO && sg_req_pomo_auto) {
            sg_req_pomo_auto = false;
            app_pomodoro_start();
            __refresh_pomo_ui();
        }
    }

    if (sg_dirty_todo) {
        sg_dirty_todo = false;
        __refresh_todo_ui();
    }
    if (sg_dirty_pomo) {
        sg_dirty_pomo = false;
        __refresh_pomo_ui();
    }
    if (sg_pomo_finished) {
        sg_pomo_finished = false;
        __show_pomo_done_modal();
    }
    if (sg_dirty_weather) {
        sg_dirty_weather = false;
        __refresh_weather_ui();
    }
    if (sg_dirty_emo) {
        sg_dirty_emo = false;
        __refresh_emotion_ui();
    }

    __sync_external_volume_ui();

    /* Hide chat overlay controls while fullscreen camera / album / picture is open */
    if (sg_ui.cur_page == APP_PAGE_CHAT) {
        bool sub_open = __is_wechat_subpage_open();
        if (sub_open != sg_ui.wechat_subpage_was_open) {
            sg_ui.wechat_subpage_was_open = sub_open;
            int32_t w = lv_display_get_horizontal_resolution(NULL);
            int32_t h = lv_display_get_vertical_resolution(NULL);
            bool is_land = (w > h);
            if (sub_open) {
                if (sg_ui.chat_emo_panel != NULL) {
                    lv_obj_add_flag(sg_ui.chat_emo_panel, LV_OBJ_FLAG_HIDDEN);
                }
                if (sg_ui.menu_fab != NULL) {
                    lv_obj_add_flag(sg_ui.menu_fab, LV_OBJ_FLAG_HIDDEN);
                }
            } else {
                if (sg_ui.chat_emo_panel != NULL && is_land) {
                    lv_obj_clear_flag(sg_ui.chat_emo_panel, LV_OBJ_FLAG_HIDDEN);
                    lv_obj_move_foreground(sg_ui.chat_emo_panel);
                }
                if (sg_ui.menu_fab != NULL) {
                    lv_obj_clear_flag(sg_ui.menu_fab, LV_OBJ_FLAG_HIDDEN);
                    lv_obj_move_foreground(sg_ui.menu_fab);
                }
            }
        }
    }

    sg_tick_div++;
    if (sg_tick_div >= 5) { /* every 1 second */
        sg_tick_div = 0;
        __refresh_clock_ui();

        /* Screensaver idle check (disabled while on Pomodoro page) */
        uint16_t ss_sec = app_settings_get_screensaver_sec();
        if (!sg_ui.ss_active && ss_sec > 0 && sg_ui.cur_page != APP_PAGE_POMODORO) {
            uint32_t inactive_ms = lv_display_get_inactive_time(NULL);
            if (inactive_ms >= (uint32_t)ss_sec * 1000u) {
                __show_screensaver();
            }
        }
    }
}

/***********************************************************
 *******************public init*****************************
 ***********************************************************/
OPERATE_RET app_desktop_ui_init(void)
{
    app_todo_register_callbacks(__on_todo_changed, __on_todo_due_ui);
    app_pomodoro_register_cb(__on_pomo_tick);
    app_weather_register_cb(__on_weather_update);

    lv_vendor_disp_lock();

    lv_obj_t *scr = lv_scr_act();
    if (scr == NULL) {
        lv_vendor_disp_unlock();
        return OPRT_COM_ERROR;
    }

    sg_ui.font_text = ai_ui_get_text_font();
    sg_ui.font_icon = ai_ui_get_icon_font();
    if (sg_ui.font_text == NULL) sg_ui.font_text = LV_FONT_DEFAULT;
    if (sg_ui.font_icon == NULL) sg_ui.font_icon = LV_FONT_DEFAULT;

    /* Capture underlying SDK WeChat UI roots before mounting desktop overlay pages */
    uint32_t base_cnt = lv_obj_get_child_cnt(scr);
    if (base_cnt >= 1) {
        sg_ui.wechat_screen = lv_obj_get_child(scr, 0);
    }
    if (base_cnt >= 2) {
        sg_ui.wechat_picture = lv_obj_get_child(scr, 1);
    }

    __build_home_page(scr);
    __build_launcher_page(scr);
    __build_chat_emo_panel(scr);
    __build_todo_page(scr);
    __build_pomodoro_page(scr);
    __build_weather_page(scr);
    __build_settings_page(scr);
    __build_about_page(scr);
    __build_screensaver();

    /* Bottom-Left Floating Action Button (Home: Menu, Chat: Back arrow) */
    sg_ui.menu_fab = lv_obj_create(scr);
    lv_obj_set_size(sg_ui.menu_fab, FAB_SIZE, FAB_SIZE);
    lv_obj_align(sg_ui.menu_fab, LV_ALIGN_BOTTOM_LEFT, 20, -20);
    lv_obj_set_style_bg_color(sg_ui.menu_fab, lv_color_white(), 0);
    lv_obj_set_style_bg_opa(sg_ui.menu_fab, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(sg_ui.menu_fab, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_shadow_width(sg_ui.menu_fab, 8, 0);
    lv_obj_set_style_shadow_color(sg_ui.menu_fab, lv_color_hex(0xBBBBBB), 0);
    lv_obj_set_style_border_width(sg_ui.menu_fab, 1, 0);
    lv_obj_set_style_border_color(sg_ui.menu_fab, lv_color_hex(0xDDDDDD), 0);
    lv_obj_set_style_pad_all(sg_ui.menu_fab, 0, 0);
    lv_obj_clear_flag(sg_ui.menu_fab, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(sg_ui.menu_fab, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_ext_click_area(sg_ui.menu_fab, 10);
    lv_obj_add_event_cb(sg_ui.menu_fab, __nav_click_cb, LV_EVENT_CLICKED, (void *)(intptr_t)APP_PAGE_LAUNCHER);

    sg_ui.menu_fab_icon = lv_label_create(sg_ui.menu_fab);
    lv_obj_set_style_text_font(sg_ui.menu_fab_icon, sg_ui.font_icon, 0);
    lv_obj_set_style_text_color(sg_ui.menu_fab_icon, lv_color_black(), 0);
    lv_label_set_text(sg_ui.menu_fab_icon, FONT_AWESOME_HOME);
    lv_obj_center(sg_ui.menu_fab_icon);

    sg_ui.fab_badge = lv_obj_create(sg_ui.menu_fab);
    lv_obj_set_size(sg_ui.fab_badge, 16, 16);
    lv_obj_set_style_radius(sg_ui.fab_badge, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(sg_ui.fab_badge, lv_color_hex(0xEF4444), 0);
    lv_obj_set_style_border_width(sg_ui.fab_badge, 0, 0);
    lv_obj_set_style_pad_all(sg_ui.fab_badge, 0, 0);
    lv_obj_add_flag(sg_ui.fab_badge, LV_OBJ_FLAG_FLOATING | LV_OBJ_FLAG_HIDDEN);
    lv_obj_align(sg_ui.fab_badge, LV_ALIGN_TOP_RIGHT, 2, -2);
    lv_obj_clear_flag(sg_ui.fab_badge, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);

    sg_ui.fab_badge_lbl = lv_label_create(sg_ui.fab_badge);
    lv_obj_set_style_text_font(sg_ui.fab_badge_lbl, FONT_ASCII_14, 0);
    lv_obj_set_style_text_color(sg_ui.fab_badge_lbl, lv_color_white(), 0);
    lv_label_set_text(sg_ui.fab_badge_lbl, "0");
    lv_obj_center(sg_ui.fab_badge_lbl);

    /* Apply persisted rotation & language, start on Home page */
    __apply_rotation_lvgl(app_settings_get_rotation());
    __refresh_lang_ui();
    __switch_page(APP_PAGE_HOME);

    sg_ui.ui_timer = lv_timer_create(__ui_poll_timer_cb, 200, NULL);

    lv_vendor_disp_unlock();
    PR_NOTICE("[desktop_ui] initialized successfully");
    return OPRT_OK;
}

#else
OPERATE_RET app_desktop_ui_init(void)
{
    return OPRT_OK;
}
void app_desktop_ui_open_pomodoro(bool auto_start) { (void)auto_start; }
void app_desktop_ui_open_chat(void) {}
void app_desktop_ui_set_emotion(const char *emo_name, const char *state_zh, const char *state_en)
{
    (void)emo_name; (void)state_zh; (void)state_en;
}
#endif
