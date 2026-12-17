/**
 * @file app_chat_bot.c
 * @brief app_chat_bot module is used to
 * @version 0.1
 * @date 2025-03-25
 */

#include "tal_api.h"

#include <string.h>

#include "netmgr.h"

#include "ai_chat_main.h"
#include "app_chat_bot.h"
#include "app_lowpower.h"

#if defined(ENABLE_WIFI) && (ENABLE_WIFI == 1)
#include "tkl_wifi.h"
#endif

#if defined(ENABLE_PRINTER) && (ENABLE_PRINTER == 1)
#include "app_printer.h"
#endif

#if defined(KI_BOARD_UI) && (KI_BOARD_UI == 1)
#include "ki_ui.h"
#include "ki_mcp_tools.h"
#include "ki_qianwen.h"
#include "ki_todo.h"
#include "ai_audio_player.h"
#if defined(ENABLE_BUTTON) && (ENABLE_BUTTON == 1)
#include "ai_manage_mode.h"
#endif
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

#if defined(KI_BOARD_UI) && (KI_BOARD_UI == 1)
/* The chat screen is the only place where the Tuya agent may speak. On every
 * other screen 千问办公 owns the microphone: only the user's ASR text is
 * forwarded to the BFF, while the agent's answer, streamed text, TTS, local
 * alerts and music skills are suppressed locally. */
static uint32_t sg_office_mute_until;

static bool office_mode(void)
{
    if (ki_todo_reminder_active()) {
        return false;
    }
    if (!ki_qianwen_is_enabled()) {
        return false;
    }
    return ki_ui_current() != KI_VIEW_CHAT && ki_ui_current() != KI_VIEW_TODO;
}

static bool tuya_answer_muted(void)
{
    if (office_mode()) {
        return true;
    }
    /* An office question may still have answer/TTS in flight when the user
     * opens the chat screen; keep it quiet for a short grace period. */
    return sg_office_mute_until != 0 &&
           (int32_t)(tal_system_get_millisecond() - sg_office_mute_until) < 0;
}

static volatile uint8_t sg_stop_pending;

static void office_stop_player_work(void *arg)
{
    (void)arg;
    sg_stop_pending = 0;
    if (tuya_answer_muted()) {
        ai_audio_player_stop(AI_AUDIO_PLAYER_ALL);
    }
}

/* Always stop the player asynchronously on WORKQ_SYSTEM: AI_USER_EVT_PLAY_CTL_*
 * runs on the ai_player thread (stopping synchronously deadlocks it), and
 * AI_USER_EVT_PLAY_ALERT / ASR / TTS callbacks run on ai_client/ai_agent_output
 * (blocking them stalls cloud ASR/TTS reception). */
static void office_stop_player_async(void)
{
    if (sg_stop_pending) {
        return;
    }
    sg_stop_pending = 1;
    if (tal_workq_schedule(WORKQ_SYSTEM, office_stop_player_work, NULL) != OPRT_OK) {
        sg_stop_pending = 0;
    }
}

static void office_cut_agent(void)
{
#if defined(ENABLE_BUTTON) && (ENABLE_BUTTON == 1)
    /* HOLD mode's single-click handler stops every player, resets the audio
     * input and sends AI_EVENT_CHAT_BREAK to the cloud agent. */
    ai_mode_handle_key(TDL_BUTTON_PRESS_SINGLE_CLICK, NULL);
#endif
    office_stop_player_async();
}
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
        #if defined(ENABLE_PRINTER) && (ENABLE_PRINTER == 1)
        case AI_USER_EVT_GENERATE_PICTURE:
        case AI_USER_EVT_GET_PICTURE_FROM_APP: {
            #if defined(ENABLE_COMP_AI_PICTURE) && (ENABLE_COMP_AI_PICTURE == 1)
            app_print_img_from_album((const char *)event->data);
            #endif
        } break;
        #endif

#if defined(KI_BOARD_UI) && (KI_BOARD_UI == 1)
        /* Page-level voice routing: the chat screen shows the real Tuya
         * conversation, every other screen forwards only the ASR text to
         * 千问办公 and keeps the speaker silent. */
        case AI_USER_EVT_ASR_OK: {
            AI_NOTIFY_TEXT_T *text = (AI_NOTIFY_TEXT_T *)event->data;
            if (text && text->data && text->datalen > 0) {
                if (office_mode()) {
                    /* ASR text only. Interrupt the Tuya agent before it can
                     * answer, so no text stream, TTS, alert or music is played. */
                    ki_ui_office_post(text->data, text->datalen);
                    ki_ui_office_listen(false);
                    sg_office_mute_until = tal_system_get_millisecond() + 8000;
                    office_cut_agent();
                    PR_NOTICE("ki: office ASR -> BFF, Tuya TTS muted (view=%d)",
                              (int)ki_ui_current());
                } else {
                    ki_ui_chat_post(KI_CHAT_USER, text->data, text->datalen, true);
                }
            }
        } break;

        case AI_USER_EVT_TEXT_STREAM_START:
        case AI_USER_EVT_TEXT_STREAM_DATA:
        case AI_USER_EVT_TEXT_STREAM_STOP:
        case AI_USER_EVT_TEXT_STREAM_ABORT: {
            AI_NOTIFY_TEXT_T *text = (AI_NOTIFY_TEXT_T *)event->data;
            /* "即将为你播放XXX，请欣赏" → status-bar now-playing marquee. */
            if (text && text->data && text->datalen > 0) {
                const char *p = strstr(text->data, "即将为你播放");
                if (p) {
                    char        song[64];
                    size_t      i = 0;
                    const char *end;
                    p += strlen("即将为你播放");
                    while (*p == ' ' || *p == '"' || *p == '\'') {
                        p++;
                    }
                    /* Skip UTF-8 book-title mark 《 (E3 80 8A). */
                    if ((uint8_t)p[0] == 0xE3 && (uint8_t)p[1] == 0x80 && (uint8_t)p[2] == 0x8A) {
                        p += 3;
                    }
                    end = strstr(p, "请欣赏");
                    if (end == NULL) {
                        end = strchr(p, ',');
                    }
                    if (end == NULL) {
                        end = p + strlen(p);
                    }
                    while (p < end && i + 1 < sizeof(song)) {
                        /* Stop at ， or 》 */
                        if ((uint8_t)p[0] == 0xEF && (uint8_t)p[1] == 0xBC && (uint8_t)p[2] == 0x8C) {
                            break;
                        }
                        if ((uint8_t)p[0] == 0xE3 && (uint8_t)p[1] == 0x80 && (uint8_t)p[2] == 0x8B) {
                            break;
                        }
                        song[i++] = *p++;
                    }
                    while (i > 0 && song[i - 1] == ' ') {
                        i--;
                    }
                    song[i] = '\0';
                    if (song[0]) {
                        ki_ui_set_now_playing(song);
                    }
                }
            }
            if (tuya_answer_muted()) {
                break; /* 千问办公 mode: the Tuya answer is never shown */
            }
            if (event->type == AI_USER_EVT_TEXT_STREAM_STOP) {
                /* Close the streamed bubble so the chat footer can go back to
                 * its idle hint even if the agent sent no text at all. */
                ki_ui_chat_post(KI_CHAT_DONE, "", 0, false);
            } else if (text && text->data && text->datalen > 0) {
                ki_ui_chat_post(KI_CHAT_AI, text->data, text->datalen,
                                event->type == AI_USER_EVT_TEXT_STREAM_START);
            }
        } break;

        /* TTS_PRE is emitted BEFORE tuya_ai_player_start(), TTS_START/DATA
         * after it. Break the cloud stream at PRE and stop the player again at
         * START/DATA so a stray packet can never become audible. */
        case AI_USER_EVT_TTS_PRE: {
            if (tuya_answer_muted()) {
                office_cut_agent();
            }
        } break;
        case AI_USER_EVT_TTS_START:
        case AI_USER_EVT_TTS_DATA: {
            if (tuya_answer_muted()) {
                office_stop_player_async();
            }
        } break;
        case AI_USER_EVT_TTS_STOP:
        case AI_USER_EVT_TTS_ABORT:
        case AI_USER_EVT_TTS_ERROR:
            break;

        /* Local alerts and music skills are queued by ai_chat_main before this
         * callback runs; stop them asynchronously so non-chat screens stay
         * silent without deadlocking ai_player or blocking ai_client. */
        case AI_USER_EVT_PLAY_ALERT:
        case AI_USER_EVT_SKILL:
        case AI_USER_EVT_PLAY_CTL_PLAY:
        case AI_USER_EVT_PLAY_CTL_RESUME:
        case AI_USER_EVT_PLAY_CTL_REPLAY:
        case AI_USER_EVT_PLAY_CTL_NEXT:
        case AI_USER_EVT_PLAY_CTL_PREV: {
            if (event->type == AI_USER_EVT_PLAY_CTL_PLAY && ki_pool_sfx_guarded()) {
                break;
            }
            if (tuya_answer_muted()) {
                office_stop_player_async();
                ki_ui_clear_now_playing();
            }
        } break;
        case AI_USER_EVT_PLAY_CTL_PAUSE:
        case AI_USER_EVT_PLAY_CTL_END: {
            ki_ui_clear_now_playing();
            if (tuya_answer_muted()) {
                office_stop_player_async();
            }
        } break;
#endif
        default:
        break;
    }

}

static BOOL_T sg_cloud_online = FALSE;

void app_chat_bot_set_online(BOOL_T online)
{
    sg_cloud_online = online;
    app_lowpower_set_online(online);
#if defined(KI_BOARD_UI) && (KI_BOARD_UI == 1)
    ki_ui_set_cloud_online(online ? true : false);
#endif
}

BOOL_T app_chat_bot_is_online(void)
{
    return sg_cloud_online;
}

OPERATE_RET app_chat_bot_init(void)
{
    OPERATE_RET rt = OPRT_OK;

    AI_CHAT_MODE_CFG_T ai_chat_cfg = {
        /* HOLD mode: push-to-talk. Long-press K5 enters LISTEN, releasing the
         * key sends AI_EVENT_END so the cloud finalises the ASR without any
         * VAD. This is the only interaction this app needs; it also avoids the
         * WAKEUP/VAD timing that left sessions without an ASR result. */
        .default_mode = AI_CHAT_MODE_HOLD,
        .default_vol  = 70,
        .evt_cb       = __ai_chat_handle_event,
    };
    TUYA_CALL_ERR_RETURN(ai_chat_init(&ai_chat_cfg));

#if defined(KI_BOARD_UI) && (KI_BOARD_UI == 1)
    {
        /* KV may still contain WAKEUP(2) from the earlier firmware. This app
         * is push-to-talk only; force HOLD every boot and persist it with the
         * current volume. */
        AI_CHAT_MODE_E mode    = AI_CHAT_MODE_WAKEUP;
        OPERATE_RET     mode_rt = ai_mode_get_curr_mode(&mode);
        if (mode_rt != OPRT_OK || mode != AI_CHAT_MODE_HOLD) {
            mode_rt = ai_mode_switch(AI_CHAT_MODE_HOLD);
            PR_NOTICE("ki: force AI mode HOLD (push-to-talk), rt:%d", mode_rt);
        }
        ai_chat_set_volume(ai_chat_get_volume());
    }
#endif

    app_lowpower_init();

#if defined(ENABLE_COMP_AI_DISPLAY) && (ENABLE_COMP_AI_DISPLAY == 1)
    app_ui_action_register();
#endif

#if defined(ENABLE_COMP_AI_VIDEO) && (ENABLE_COMP_AI_VIDEO == 1)
    TUYA_CALL_ERR_LOG(ai_video_init());
#endif

#if defined(ENABLE_COMP_AI_MCP) && (ENABLE_COMP_AI_MCP == 1)
    TUYA_CALL_ERR_RETURN(ai_mcp_init());
#if defined(KI_BOARD_UI) && (KI_BOARD_UI == 1)
    {
        OPERATE_RET mcp_rt = ki_mcp_tools_init();
        if (mcp_rt != OPRT_OK) {
            PR_ERR("ki_mcp_tools_init failed: %d", mcp_rt);
        }
    }
#endif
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
