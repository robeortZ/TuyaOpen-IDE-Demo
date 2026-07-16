/**
 * @file app_chat_bot.c
 * @brief AI chat and picture generation integration
 * @copyright Copyright (c) Tuya Inc.
 */
#include "app_chat_bot.h"
#include "app_pixel_picture.h"
#include "app_pixel_anim.h"
#include "app_pixel_scroll_text.h"
#include "ai_chat_main.h"
#include "ai_picture.h"
#include "ai_user_event.h"
#include "tal_api.h"

#if defined(ENABLE_COMP_AI_MCP) && (ENABLE_COMP_AI_MCP == 1)
#include "ai_mcp.h"
#include "app_pixel_mcp_tools.h"
#endif

#define PRINTF_FREE_HEAP_TIME_MS (10 * 1000)

static TIMER_ID s_printf_heap_tm = NULL;

/**
 * @brief Periodic heap usage logger
 * @param[in] timer_id timer handle
 * @param[in] arg unused
 * @return none
 */
static void __printf_free_heap_tm_cb(TIMER_ID timer_id, void *arg)
{
    (void)timer_id;
    (void)arg;
#if defined(ENABLE_EXT_RAM) && (ENABLE_EXT_RAM == 1)
    PR_INFO("Free heap:%u, psram:%u", tal_system_get_free_heap_size(), tal_psram_get_free_heap_size());
#else
    PR_INFO("Free heap:%u", tal_system_get_free_heap_size());
#endif
}

typedef struct {
    char filename[AI_PICTURE_NAME_MAX_LEN + 1];
} AI_PICTURE_LOAD_MSG_T;

/**
 * @brief Workqueue handler: decode AI picture and switch display mode
 * @param[in] data pointer to AI_PICTURE_LOAD_MSG_T
 * @return none
 */
static void __ai_picture_load_work(void *data)
{
    AI_PICTURE_LOAD_MSG_T *msg = (AI_PICTURE_LOAD_MSG_T *)data;
    if (msg == NULL) {
        return;
    }

    if (app_pixel_picture_load_from_album(msg->filename) == OPRT_OK) {
        app_pixel_anim_show_ai_picture();
    }

    Free(msg);
}

/**
 * @brief Handle AI user events for chat text and generated pictures
 * @param[in] event AI notify event
 * @return none
 */
static void __ai_chat_handle_event(AI_NOTIFY_EVENT_T *event)
{
    AI_NOTIFY_TEXT_T *text = NULL;
    AI_PICTURE_LOAD_MSG_T *msg = NULL;

    if (event == NULL) {
        return;
    }

    switch (event->type) {
    case AI_USER_EVT_ASR_OK:
        text = (AI_NOTIFY_TEXT_T *)event->data;
        if (text != NULL && text->datalen > 0 && text->data != NULL) {
            PR_DEBUG("ASR: %.*s", text->datalen, text->data);
            app_pixel_scroll_text_handle_asr(text->data);
        }
        break;
    case AI_USER_EVT_SKILL: {
        cJSON *root = (cJSON *)event->data;
        if (root != NULL) {
            app_pixel_scroll_text_try_skill(root);
        }
    } break;
    case AI_USER_EVT_TEXT_STREAM_START:
    case AI_USER_EVT_TEXT_STREAM_DATA:
    case AI_USER_EVT_TEXT_STREAM_STOP:
        text = (AI_NOTIFY_TEXT_T *)event->data;
        if (text != NULL && text->datalen > 0 && text->data != NULL) {
            PR_DEBUG("AI text: %.*s", text->datalen, text->data);
        }
        break;
#if defined(ENABLE_COMP_AI_PICTURE) && (ENABLE_COMP_AI_PICTURE == 1)
    case AI_USER_EVT_GENERATE_PICTURE:
    case AI_USER_EVT_GET_PICTURE_FROM_APP: {
        const char *name = (const char *)event->data;
        if (name == NULL || name[0] == '\0') {
            break;
        }
        msg = (AI_PICTURE_LOAD_MSG_T *)Malloc(sizeof(AI_PICTURE_LOAD_MSG_T));
        if (msg == NULL) {
            PR_ERR("malloc picture load msg failed");
            break;
        }
        memset(msg, 0, sizeof(AI_PICTURE_LOAD_MSG_T));
        snprintf(msg->filename, sizeof(msg->filename), "%s", name);
        tal_workq_schedule(WORKQ_SYSTEM, __ai_picture_load_work, msg);
    } break;
#endif
    default:
        break;
    }
}

/**
 * @brief Initialize AI chat and picture modules
 * @return OPRT_OK on success
 */
OPERATE_RET app_chat_bot_init(void)
{
    OPERATE_RET rt = OPRT_OK;
    AI_CHAT_MODE_CFG_T ai_chat_cfg = {
        .default_mode = AI_CHAT_MODE_WAKEUP,
        .default_vol  = 70,
        .evt_cb       = __ai_chat_handle_event,
    };

    TUYA_CALL_ERR_RETURN(ai_chat_init(&ai_chat_cfg));

#if defined(ENABLE_COMP_AI_PICTURE) && (ENABLE_COMP_AI_PICTURE == 1)
    TUYA_CALL_ERR_RETURN(ai_picture_init());
#endif

#if defined(ENABLE_COMP_AI_MCP) && (ENABLE_COMP_AI_MCP == 1)
    TUYA_CALL_ERR_RETURN(ai_mcp_init());
    TUYA_CALL_ERR_RETURN(app_pixel_mcp_tools_init());
#endif

    tal_sw_timer_create(__printf_free_heap_tm_cb, NULL, &s_printf_heap_tm);
    if (s_printf_heap_tm != NULL) {
        tal_sw_timer_start(s_printf_heap_tm, PRINTF_FREE_HEAP_TIME_MS, TAL_TIMER_CYCLE);
    }

    return rt;
}
