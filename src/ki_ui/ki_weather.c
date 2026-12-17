/**
 * @file ki_weather.c
 * @brief Lightweight weather card for the dock.
 *
 * Fetches city (and conditions when available) from the Tuya weather service
 * on a workqueue; falls back to a gentle local hour-based sample offline.
 */

#include <stdio.h>
#include <string.h>

#include "ki_ui.h"
#include "ki_lang.h"
#include "ki_theme.h"
#include "netmgr.h"
#include "tal_api.h"
#include "tal_workq_service.h"
#include "tuya_weather.h"

static lv_obj_t *s_scr;
static lv_obj_t *s_temp;
static lv_obj_t *s_cond;
static lv_obj_t *s_meta;
static lv_obj_t *s_city;
static lv_obj_t *s_sun;
static lv_obj_t *s_hint;

static char             s_city_cache[40];
static int              s_cloud_temp = -999;
static int              s_cloud_weather = -1;
static volatile uint8_t s_fetch_state; /* 0 idle, 1 pending, 2 ok, 3 fail */
static uint32_t         s_last_fetch_ms;

static const char *weather_name(int code)
{
    switch (code) {
    case TW_WEATHER_CLEAR:
    case TW_WEATHER_MOSTLY_CLEAR:
        return KI_TR("晴", "Sunny");
    case TW_WEATHER_CLOUDY:
    case TW_WEATHER_PARTLY_CLOUDY:
        return KI_TR("多云", "Cloudy");
    case TW_WEATHER_OVERCAST:
        return KI_TR("阴", "Overcast");
    case TW_WEATHER_LIGHT_RAIN:
    case TW_WEATHER_MODERATE_RAIN:
    case TW_WEATHER_RAIN:
    case TW_WEATHER_SHOWER:
    case TW_WEATHER_LIGHT_SHOWER:
        return KI_TR("雨", "Rain");
    case TW_WEATHER_SNOW_SHOWER:
    case TW_WEATHER_LIGHT_SNOW_SHOWER:
    case TW_WEATHER_MODERATE_SNOW:
    case TW_WEATHER_HEAVY_SNOW:
        return KI_TR("雪", "Snow");
    case TW_WEATHER_HAZE:
    case TW_WEATHER_FOG:
        return KI_TR("雾霾", "Haze");
    case TW_WEATHER_THUNDERSHOWER:
    case TW_WEATHER_THUNDER_AND_LIGHTNING:
        return KI_TR("雷阵雨", "Storm");
    default:
        return NULL;
    }
}

static void weather_work(void *data)
{
    char province[48] = {0};
    char city[48] = {0};
    char area[48] = {0};
    OPERATE_RET rt;

    (void)data;

    rt = tuya_weather_get_city(province, sizeof(province), city, sizeof(city), area, sizeof(area));
    if (rt == OPRT_OK) {
        if (city[0]) {
            snprintf(s_city_cache, sizeof(s_city_cache), "%s", city);
        } else if (area[0]) {
            snprintf(s_city_cache, sizeof(s_city_cache), "%s", area);
        } else if (province[0]) {
            snprintf(s_city_cache, sizeof(s_city_cache), "%s", province);
        }
    }

    {
        WEATHER_CURRENT_CONDITIONS_T cur;
        memset(&cur, 0, sizeof(cur));
        if (tuya_weather_get_current_conditions(&cur) == OPRT_OK) {
            s_cloud_temp = cur.temp;
            s_cloud_weather = cur.weather;
        }
    }

    s_fetch_state = (s_city_cache[0] || s_cloud_temp != -999) ? 2U : 3U;
}

static void maybe_fetch(uint32_t now_ms)
{
    if (!ki_ui_cloud_online()) {
        return;
    }
    if (s_fetch_state == 1U) {
        return;
    }
    /* Refresh at most every 10 minutes, or once when still empty. */
    if (s_fetch_state == 2U && (uint32_t)(now_ms - s_last_fetch_ms) < 600000U) {
        return;
    }
    if (s_fetch_state == 3U && (uint32_t)(now_ms - s_last_fetch_ms) < 60000U) {
        return;
    }
    s_fetch_state = 1U;
    s_last_fetch_ms = now_ms;
    if (tal_workq_schedule(WORKQ_SYSTEM, weather_work, NULL) != OPRT_OK) {
        s_fetch_state = 3U;
    }
}

static void refresh(void)
{
    POSIX_TM_S tm = {0};
    tal_time_get_local_time_custom(0, &tm);

    netmgr_status_e net = NETMGR_LINK_DOWN;
    netmgr_conn_get(NETCONN_AUTO, NETCONN_CMD_STATUS, &net);
    bool wifi  = (net == NETMGR_LINK_UP);
    bool cloud = ki_ui_cloud_online();

    int hour = tm.tm_hour;
    int base = 18;
    if (hour >= 6 && hour < 11) {
        base = 16 + (hour - 6);
    } else if (hour >= 11 && hour < 16) {
        base = 22 + (hour - 11) / 2;
    } else if (hour >= 16 && hour < 20) {
        base = 24 - (hour - 16);
    } else {
        base = 15;
    }

    int temp = (s_cloud_temp != -999) ? s_cloud_temp : base;
    char buf[48];
    snprintf(buf, sizeof(buf), "%d°", temp);
    lv_label_set_text(s_temp, buf);
    lv_obj_set_style_text_color(s_temp, ki_col(KI_C_TEXT), 0);

    const char *cond = weather_name(s_cloud_weather);
    if (cond == NULL) {
        cond = KI_TR("多云转晴", "Partly Cloudy");
        if (hour < 6 || hour >= 19) {
            cond = KI_TR("夜间晴朗", "Clear Night");
        } else if (hour >= 11 && hour < 15) {
            cond = KI_TR("暖阳舒适", "Warm & Sunny");
        }
    }
    lv_label_set_text(s_cond, cond);
    lv_obj_set_style_text_color(s_cond, ki_col(KI_C_DIM), 0);

    if (s_city_cache[0]) {
        lv_label_set_text(s_city, s_city_cache);
    } else if (!wifi) {
        lv_label_set_text(s_city, KI_TR("定位待联网", "No Wi-Fi"));
    } else if (!cloud) {
        lv_label_set_text(s_city, KI_TR("定位同步中", "Syncing..."));
    } else if (s_fetch_state == 1U) {
        lv_label_set_text(s_city, KI_TR("定位中…", "Locating..."));
    } else {
        lv_label_set_text(s_city, KI_TR("城市未知", "Unknown"));
    }
    lv_obj_set_style_text_color(s_city, ki_col(KI_C_TEXT), 0);

    if (s_cloud_temp != -999) {
        snprintf(buf, sizeof(buf), KI_TR("%02d:%02d 云端天气", "%02d:%02d Cloud"), tm.tm_hour, tm.tm_min);
    } else if (!wifi) {
        snprintf(buf, sizeof(buf), "%s", KI_TR("本地估算 · Wi-Fi 未连接", "Estimated · No Wi-Fi"));
    } else if (!cloud) {
        snprintf(buf, sizeof(buf), "%s", KI_TR("本地估算 · 云端同步中", "Estimated · Syncing"));
    } else {
        snprintf(buf, sizeof(buf), KI_TR("%02d:%02d 更新 · 设备在线", "%02d:%02d Updated · Online"),
                 tm.tm_hour, tm.tm_min);
    }
    lv_label_set_text(s_meta, buf);
    lv_obj_set_style_text_color(s_meta, ki_col(KI_C_DIM), 0);

    lv_obj_set_style_bg_color(s_sun, ki_col(KI_C_YELLOW), 0);
}

static void on_enter(void)
{
    lv_obj_set_style_bg_color(s_scr, ki_col(KI_C_BG), 0);
    if (s_hint) {
        lv_label_set_text(s_hint, KI_TR("K6 刷新 · K1 返回", "K6 Refresh · K1 Back"));
    }
    maybe_fetch(lv_tick_get());
    refresh();
}

static void on_tick(uint32_t now_ms)
{
    maybe_fetch(now_ms);
    refresh();
}

static void on_event(const KI_EVENT_T *ev)
{
    if (ev->type == KI_EVT_KEY_LONG && ev->id == KI_EVT_ID_ENC) {
        ki_ui_show(KI_VIEW_DOCK);
        return;
    }
    if (ev->type == KI_EVT_KEY_DOWN && (ev->id == 0 || ev->id == KI_EVT_ID_ENC)) {
        ki_ui_show(KI_VIEW_DOCK);
        return;
    }
    if (ev->type == KI_EVT_KEY_DOWN && ev->id == 5) {
        s_fetch_state = 0;
        s_last_fetch_ms = 0;
        maybe_fetch(lv_tick_get());
        refresh();
    }
}

static void build(void)
{
    s_scr = ki_ui_screen_create();
    ki_ui_status_bar(s_scr, KI_VIEW_WEATHER);

    lv_obj_t *card = ki_ui_card(s_scr, 24, KI_STATUS_H + 24, 272, 150, KI_C_CARD, KI_C_LINE);

    s_sun = lv_obj_create(card);
    lv_obj_remove_style_all(s_sun);
    lv_obj_set_size(s_sun, 42, 42);
    lv_obj_set_pos(s_sun, 20, 28);
    lv_obj_set_style_radius(s_sun, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(s_sun, ki_col(KI_C_YELLOW), 0);
    lv_obj_set_style_bg_opa(s_sun, LV_OPA_COVER, 0);

    s_temp = lv_label_create(card);
    lv_obj_set_style_text_font(s_temp, KI_FONT_BODY, 0);
    lv_obj_set_style_text_color(s_temp, ki_col(KI_C_TEXT), 0);
    lv_label_set_text(s_temp, "--°");
    lv_obj_set_pos(s_temp, 80, 20);

    s_city = lv_label_create(card);
    lv_obj_set_style_text_font(s_city, KI_FONT_BODY, 0);
    lv_obj_set_style_text_color(s_city, ki_col(KI_C_TEXT), 0);
    lv_label_set_text(s_city, "");
    lv_obj_set_pos(s_city, 140, 20);

    s_cond = lv_label_create(card);
    lv_obj_set_style_text_font(s_cond, KI_FONT_BODY, 0);
    lv_obj_set_style_text_color(s_cond, ki_col(KI_C_DIM), 0);
    lv_label_set_text(s_cond, "");
    lv_obj_set_pos(s_cond, 80, 52);

    s_meta = lv_label_create(card);
    lv_obj_set_style_text_font(s_meta, KI_FONT_SMALL, 0);
    lv_obj_set_style_text_color(s_meta, ki_col(KI_C_DIM), 0);
    lv_label_set_text(s_meta, "");
    lv_obj_set_pos(s_meta, 20, 110);

    s_hint = ki_ui_hint(s_scr, KI_TR("K6 刷新 · K1 返回", "K6 Refresh · K1 Back"), 218);
}

static KI_VIEW_DESC_T s_desc = {
    .scr = NULL, .title = "天气", .on_event = on_event, .on_enter = on_enter, .on_tick = on_tick,
};

void ki_weather_init(void)
{
    build();
    s_desc.scr = s_scr;
    ki_ui_register(KI_VIEW_WEATHER, &s_desc);
}
