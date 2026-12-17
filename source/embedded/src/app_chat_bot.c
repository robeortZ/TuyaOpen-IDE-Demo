/**
 * @file app_chat_bot.c
 * @brief app_chat_bot module is used to
 * @version 0.1
 * @date 2025-03-25
 */

#include "tal_api.h"

#include "netmgr.h"

#include "ai_chat_main.h"
#include "app_chat_bot.h"
#include "app_lowpower.h"
#include "app_settings.h"
#include "app_todo.h"
#include "app_weather.h"
#include "app_pomodoro.h"
#include "app_mcp_ext.h"
#include "app_desktop_ui.h"

#if defined(ENABLE_WIFI) && (ENABLE_WIFI == 1)
#include "tkl_wifi.h"
#endif

#if defined(ENABLE_PRINTER) && (ENABLE_PRINTER == 1)
#include "app_printer.h"
#endif

/***********************************************************
************************macro define************************
***********************************************************/
#define PRINTF_FREE_HEAP_TTIME (10 * 1000)
/* Net-status refresh cadence. Under idle low-power, stretch it way out: in ULP the screen is
   usually suspended and a 1s timer would keep waking the CPU for a refresh nobody sees. */
#if defined(ENABLE_APP_LOWPOWER) && (ENABLE_APP_LOWPOWER == 1)
#define DISP_NET_STATUS_TIME (30 * 1000)
#else
#define DISP_NET_STATUS_TIME (1 * 1000)
#endif

/***********************************************************
***********************typedef define***********************
***********************************************************/

/***********************************************************
***********************const declaration********************
***********************************************************/

/***********************************************************
***********************variable define**********************
***********************************************************/
static TIMER_ID sg_printf_heap_tm;

#if defined(ENABLE_COMP_AI_DISPLAY) && (ENABLE_COMP_AI_DISPLAY == 1)
static AI_UI_WIFI_STATUS_E sg_wifi_status = AI_UI_WIFI_STATUS_DISCONNECTED;
static TIMER_ID            sg_disp_status_tm;
#endif

/***********************************************************
***********************function define**********************
***********************************************************/
#if defined(ENABLE_COMP_AI_DISPLAY) && (ENABLE_COMP_AI_DISPLAY == 1)
extern void app_ui_action_register(void);
#endif

static void __printf_free_heap_tm_cb(TIMER_ID timer_id, void *arg)
{
#if defined(ENABLE_EXT_RAM) && (ENABLE_EXT_RAM == 1)
    uint32_t free_heap       = tal_system_get_free_heap_size();
    uint32_t free_psram_heap = tal_psram_get_free_heap_size();
    PR_INFO("Free heap size:%d, Free psram heap size:%d", free_heap, free_psram_heap);
#else
    uint32_t free_heap = tal_system_get_free_heap_size();
    PR_INFO("Free heap size:%d", free_heap);
#endif
}

#if defined(ENABLE_COMP_AI_DISPLAY) && (ENABLE_COMP_AI_DISPLAY == 1)
static void __display_net_status_update(void)
{
    AI_UI_WIFI_STATUS_E wifi_status = AI_UI_WIFI_STATUS_DISCONNECTED;
    netmgr_status_e     net_status  = NETMGR_LINK_DOWN;

    netmgr_conn_get(NETCONN_AUTO, NETCONN_CMD_STATUS, &net_status);
    if (net_status == NETMGR_LINK_UP) {
#if defined(ENABLE_WIFI) && (ENABLE_WIFI == 1)
        // get rssi
        int8_t rssi = 0;
#ifndef PLATFORM_T5
        // BUG: Getting RSSI causes a crash on T5 platform
        tkl_wifi_station_get_conn_ap_rssi(&rssi);
#endif
        if (rssi >= -60) {
            wifi_status = AI_UI_WIFI_STATUS_GOOD;
        } else if (rssi >= -70) {
            wifi_status = AI_UI_WIFI_STATUS_FAIR;
        } else {
            wifi_status = AI_UI_WIFI_STATUS_WEAK;
        }
#else
        wifi_status = AI_UI_WIFI_STATUS_GOOD;
#endif
    } else {
        wifi_status = AI_UI_WIFI_STATUS_DISCONNECTED;
    }

    if (wifi_status != sg_wifi_status) {
        sg_wifi_status = wifi_status;
        ai_ui_disp_msg(AI_UI_DISP_NETWORK, (uint8_t *)&wifi_status, sizeof(AI_UI_WIFI_STATUS_E));
    }
}

static void __display_status_tm_cb(TIMER_ID timer_id, void *arg)
{
    __display_net_status_update();
}

#endif

static void __ai_chat_handle_event(AI_NOTIFY_EVENT_T *event)
{
    app_lowpower_feed_event(event); // power mgmt: activity / key-mode gate

    switch(event->type) {
        case AI_USER_EVT_EMOTION:
        case AI_USER_EVT_LLM_EMOTION: {
            AI_NOTIFY_EMO_T *emo = (AI_NOTIFY_EMO_T *)event->data;
            if (emo != NULL && emo->name != NULL) {
                app_desktop_ui_set_emotion(emo->name, NULL, NULL);
            }
        } break;
        case AI_USER_EVT_ASR_OK:
        case AI_USER_EVT_TEXT_STREAM_START:
            app_desktop_ui_set_emotion(EMOJI_THINKING, "思考中...", "Thinking...");
            break;
        case AI_USER_EVT_TTS_START:
            app_desktop_ui_set_emotion(NULL, "播报中...", "Speaking...");
            break;
        case AI_USER_EVT_TTS_STOP:
        case AI_USER_EVT_TTS_ABORT:
        case AI_USER_EVT_END:
            app_desktop_ui_set_emotion(NULL, "待命", "Standby");
            break;
        #if defined(ENABLE_PRINTER) && (ENABLE_PRINTER == 1)
        case AI_USER_EVT_GENERATE_PICTURE:
        case AI_USER_EVT_GET_PICTURE_FROM_APP: {
            #if defined(ENABLE_COMP_AI_PICTURE) && (ENABLE_COMP_AI_PICTURE == 1)
            app_print_img_from_album((const char *)event->data);
            #endif
        } break;
        #endif
        default:
        break;
    }

}

void app_chat_bot_set_online(BOOL_T online)
{
    app_lowpower_set_online(online);
}

OPERATE_RET app_chat_bot_init(void)
{
    OPERATE_RET rt = OPRT_OK;

    AI_CHAT_MODE_CFG_T ai_chat_cfg = {
        .default_mode = AI_CHAT_MODE_HOLD, // push-to-talk; idle low-power gates on this mode
        .default_vol  = 70,
        .evt_cb       = __ai_chat_handle_event,
    };
    TUYA_CALL_ERR_RETURN(ai_chat_init(&ai_chat_cfg));

    app_lowpower_init();

#if defined(ENABLE_COMP_AI_DISPLAY) && (ENABLE_COMP_AI_DISPLAY == 1)
    app_ui_action_register();
#if defined(ENABLE_BT_A2DP_SOURCE) && (ENABLE_BT_A2DP_SOURCE == 1)
    {
        extern void guided_bt_spk_scan_start(void);
        extern void guided_bt_spk_scan_stop(void);
        extern int  guided_bt_spk_get_status(char *peer_name, size_t name_len, int *is_scanning);
        extern int  guided_bt_spk_get_devices(uint8_t bdas[][6], char names[][33], uint8_t flags[], int max_count);
        extern void guided_bt_spk_connect(const uint8_t bda[6], const char *name);
        extern void guided_bt_spk_disconnect(void);
        static const AI_UI_BT_SPEAKER_INTFS_T s_bt_ui_intfs = {
            .scan_start  = guided_bt_spk_scan_start,
            .scan_stop   = guided_bt_spk_scan_stop,
            .get_status  = guided_bt_spk_get_status,
            .get_devices = guided_bt_spk_get_devices,
            .connect     = guided_bt_spk_connect,
            .disconnect  = guided_bt_spk_disconnect,
        };
        ai_ui_bt_speaker_register(&s_bt_ui_intfs);
    }
#endif
#endif

#if defined(ENABLE_COMP_AI_VIDEO) && (ENABLE_COMP_AI_VIDEO == 1)
    TUYA_CALL_ERR_LOG(ai_video_init());
#endif

#if defined(ENABLE_COMP_AI_MCP) && (ENABLE_COMP_AI_MCP == 1)
    TUYA_CALL_ERR_RETURN(ai_mcp_init());
    TUYA_CALL_ERR_LOG(app_mcp_ext_init());
#endif

    TUYA_CALL_ERR_LOG(app_settings_init());
    TUYA_CALL_ERR_LOG(app_todo_init());
    TUYA_CALL_ERR_LOG(app_weather_init());
    TUYA_CALL_ERR_LOG(app_pomodoro_init());
#if defined(ENABLE_COMP_AI_DISPLAY) && (ENABLE_COMP_AI_DISPLAY == 1)
    TUYA_CALL_ERR_LOG(app_desktop_ui_init());
#endif

#if defined(ENABLE_COMP_AI_PICTURE) && (ENABLE_COMP_AI_PICTURE == 1)
    TUYA_CALL_ERR_RETURN(ai_picture_init());
#endif

    // Free heap size
    tal_sw_timer_create(__printf_free_heap_tm_cb, NULL, &sg_printf_heap_tm);
    tal_sw_timer_start(sg_printf_heap_tm, PRINTF_FREE_HEAP_TTIME, TAL_TIMER_CYCLE);

#if defined(ENABLE_COMP_AI_DISPLAY) && (ENABLE_COMP_AI_DISPLAY == 1)
    ai_ui_disp_msg(AI_UI_DISP_NETWORK, (uint8_t *)&sg_wifi_status, sizeof(AI_UI_WIFI_STATUS_E));

    ai_ui_disp_msg(AI_UI_DISP_STATUS, (uint8_t *)INITIALIZING, strlen(INITIALIZING));
    ai_ui_disp_msg(AI_UI_DISP_EMOTION, (uint8_t *)EMOJI_NEUTRAL, strlen(EMOJI_NEUTRAL));

    // display status update
    tal_sw_timer_create(__display_status_tm_cb, NULL, &sg_disp_status_tm);
    tal_sw_timer_start(sg_disp_status_tm, DISP_NET_STATUS_TIME, TAL_TIMER_CYCLE);
#endif

    return OPRT_OK;
}
