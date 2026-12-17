/**
 * @file app_weather.h
 * @brief Async weather fetcher backed by Tuya Cloud Weather service (tuya_weather.h).
 */

#ifndef __APP_WEATHER_H__
#define __APP_WEATHER_H__

#include <stdint.h>
#include "tuya_cloud_types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    bool valid;
    char city[48];
    int  weather_code;
    int  temp;
    int  humi;
    int  high_temp;
    int  low_temp;
    int  aqi;
    int  wind_level;
    char wind_dir[24];
    char aqi_rank[24];
    int  fc_high[3];
    int  fc_low[3];
} APP_WEATHER_INFO_T;

typedef void (*APP_WEATHER_UPDATE_CB)(const APP_WEATHER_INFO_T *info);

OPERATE_RET app_weather_init(void);
void app_weather_register_cb(APP_WEATHER_UPDATE_CB cb);
void app_weather_request_refresh(void);
void app_weather_get(APP_WEATHER_INFO_T *out);
const char *app_weather_code_desc(int code, bool is_en);

#ifdef __cplusplus
}
#endif

#endif /* __APP_WEATHER_H__ */
