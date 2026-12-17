/**
 * @file app_weather.c
 * @brief Async weather fetcher using tuya_weather_* APIs on system workqueue.
 */

#include "app_weather.h"

#include <stdio.h>
#include <string.h>

#include "tal_api.h"
#include "tuya_weather.h"

static APP_WEATHER_INFO_T    sg_info = {0};
static MUTEX_HANDLE          sg_lock = NULL;
static APP_WEATHER_UPDATE_CB sg_cb = NULL;
static volatile bool         sg_refreshing = false;

const char *app_weather_code_desc(int code, bool is_en)
{
    switch (code) {
    case TW_WEATHER_SUNNY:
    case TW_WEATHER_CLEAR:
    case TW_WEATHER_MOSTLY_CLEAR:
        return is_en ? "Sunny" : "晴";
    case TW_WEATHER_PARTLY_CLOUDY:
    case TW_WEATHER_CLOUDY:
        return is_en ? "Cloudy" : "多云";
    case TW_WEATHER_OVERCAST:
        return is_en ? "Overcast" : "阴";
    case TW_WEATHER_LIGHT_RAIN:
    case TW_WEATHER_LIGHT_SHOWER:
    case TW_WEATHER_SHOWER:
    case TW_WEATHER_ISOLATED_SHOWER:
        return is_en ? "Light Rain" : "小雨";
    case TW_WEATHER_RAIN:
    case TW_WEATHER_MODERATE_RAIN:
    case TW_WEATHER_LIGHT_TO_MODERATE_RAIN:
        return is_en ? "Rain" : "中雨";
    case TW_WEATHER_HEAVY_RAIN:
    case TW_WEATHER_RAINSTORM:
    case TW_WEATHER_DOWNPOUR:
    case TW_WEATHER_THUNDERSHOWER:
    case TW_WEATHER_THUNDERSTORM:
        return is_en ? "Heavy Rain" : "大雨";
    case TW_WEATHER_LIGHT_SNOW:
    case TW_WEATHER_SNOW:
    case TW_WEATHER_MODERATE_SNOW:
    case TW_WEATHER_HEAVY_SNOW:
        return is_en ? "Snow" : "雪";
    case TW_WEATHER_FOG:
    case TW_WEATHER_HAZE:
        return is_en ? "Fog/Haze" : "雾霾";
    default:
        return is_en ? "Clear" : "晴间多云";
    }
}

static void __weather_fetch_work_cb(void *data)
{
    (void)data;

    if (!tuya_weather_allow_update()) {
        sg_refreshing = false;
        return;
    }

    APP_WEATHER_INFO_T tmp = {0};
    WEATHER_CURRENT_CONDITIONS_T cond = {0};
    WEATHER_CURRENT_AQI_T aqi = {0};
    char prov[32] = {0}, city[32] = {0}, area[32] = {0};
    char wind_dir[24] = {0}, wind_spd[24] = {0};
    int wind_lvl = 0;

    if (tuya_weather_get_current_conditions(&cond) == OPRT_OK) {
        tmp.valid        = true;
        tmp.weather_code = cond.weather;
        tmp.temp         = cond.temp;
        tmp.humi         = cond.humi;
    }

    if (tuya_weather_get_today_high_low_temp(&tmp.high_temp, &tmp.low_temp) != OPRT_OK) {
        tmp.high_temp = tmp.temp + 3;
        tmp.low_temp  = tmp.temp - 4;
    }

    if (tuya_weather_get_city(prov, sizeof(prov), city, sizeof(city), area, sizeof(area)) == OPRT_OK) {
        if (city[0] != '\0') {
            snprintf(tmp.city, sizeof(tmp.city), "%s", city);
        } else if (area[0] != '\0') {
            snprintf(tmp.city, sizeof(tmp.city), "%s", area);
        }
    }
    if (tmp.city[0] == '\0') {
        snprintf(tmp.city, sizeof(tmp.city), "Local");
    }

    if (tuya_weather_get_current_wind_cn(wind_dir, sizeof(wind_dir), wind_spd, sizeof(wind_spd), &wind_lvl) == OPRT_OK) {
        snprintf(tmp.wind_dir, sizeof(tmp.wind_dir), "%s", wind_dir);
        tmp.wind_level = wind_lvl;
    }

    if (tuya_weather_get_current_aqi_cn(&aqi) == OPRT_OK) {
        tmp.aqi = aqi.aqi;
        snprintf(tmp.aqi_rank, sizeof(tmp.aqi_rank), "%s", aqi.rank);
    }

    if (tuya_weather_get_forecast_high_low_temp(3, tmp.fc_high, tmp.fc_low) != OPRT_OK) {
        tmp.fc_high[0] = tmp.high_temp; tmp.fc_low[0] = tmp.low_temp;
        tmp.fc_high[1] = tmp.high_temp + 1; tmp.fc_low[1] = tmp.low_temp;
        tmp.fc_high[2] = tmp.high_temp - 1; tmp.fc_low[2] = tmp.low_temp - 1;
    }

    if (tmp.valid && sg_lock != NULL) {
        tal_mutex_lock(sg_lock);
        sg_info = tmp;
        tal_mutex_unlock(sg_lock);

        if (sg_cb != NULL) {
            sg_cb(&tmp);
        }
        PR_NOTICE("[weather] Updated: %s %dC humi=%d%% AQI=%d", tmp.city, tmp.temp, tmp.humi, tmp.aqi);
    }

    sg_refreshing = false;
}

static int __mqtt_connected_cb(void *data)
{
    (void)data;
    app_weather_request_refresh();
    return 0;
}

OPERATE_RET app_weather_init(void)
{
    OPERATE_RET rt = OPRT_OK;
    if (sg_lock == NULL) {
        TUYA_CALL_ERR_RETURN(tal_mutex_create_init(&sg_lock));
    }

    tal_mutex_lock(sg_lock);
    memset(&sg_info, 0, sizeof(sg_info));
    snprintf(sg_info.city, sizeof(sg_info.city), "--");
    sg_info.weather_code = TW_WEATHER_PARTLY_CLOUDY;
    sg_info.temp = 20;
    sg_info.humi = 50;
    sg_info.high_temp = 22;
    sg_info.low_temp = 14;
    sg_info.aqi = 30;
    sg_info.wind_level = 2;
    sg_info.fc_high[0] = 22; sg_info.fc_low[0] = 14;
    sg_info.fc_high[1] = 23; sg_info.fc_low[1] = 15;
    sg_info.fc_high[2] = 20; sg_info.fc_low[2] = 12;
    tal_mutex_unlock(sg_lock);

    tal_event_subscribe(EVENT_MQTT_CONNECTED, "app_weather", __mqtt_connected_cb, SUBSCRIBE_TYPE_NORMAL);
    tal_event_subscribe("app.time.sync", "app_weather_tm", __mqtt_connected_cb, SUBSCRIBE_TYPE_ONETIME);
    return OPRT_OK;
}

void app_weather_register_cb(APP_WEATHER_UPDATE_CB cb)
{
    sg_cb = cb;
}

void app_weather_request_refresh(void)
{
    if (sg_refreshing) {
        return;
    }
    sg_refreshing = true;
    if (tal_workq_schedule(WORKQ_SYSTEM, __weather_fetch_work_cb, NULL) != OPRT_OK) {
        sg_refreshing = false;
    }
}

void app_weather_get(APP_WEATHER_INFO_T *out)
{
    if (out == NULL || sg_lock == NULL) {
        return;
    }
    tal_mutex_lock(sg_lock);
    *out = sg_info;
    tal_mutex_unlock(sg_lock);
}
