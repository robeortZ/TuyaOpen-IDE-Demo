/**
 * @file app_pixel_mcp_tools.c
 * @brief MCP tools for scrolling text on the 32x32 pixel matrix
 * @copyright Copyright (c) Tuya Inc.
 */
#include "app_pixel_mcp_tools.h"
#include "app_pixel_scroll_text.h"
#include "app_pixel_slideshow.h"
#include "app_pixel_slide_effect.h"
#include "ai_mcp_server.h"
#include "tal_api.h"
#include <string.h>

static bool s_pixel_mcp_registered = false;

typedef struct {
    uint32_t interval_ms;
} PIXEL_MCP_SLIDESHOW_MSG_T;

/**
 * @brief Find string property value by name in MCP tools/call arguments
 * @param[in] properties MCP property list
 * @param[in] name Property name
 * @return String pointer or NULL
 */
static const char *__pixel_mcp_get_str_prop(const MCP_PROPERTY_LIST_T *properties, const char *name)
{
    int i = 0;

    if (properties == NULL || name == NULL) {
        return NULL;
    }

    for (i = 0; i < properties->count; i++) {
        MCP_PROPERTY_T *prop = properties->properties[i];
        if (prop != NULL && strcmp(prop->name, name) == 0 &&
            prop->type == MCP_PROPERTY_TYPE_STRING && prop->default_val.str_val != NULL) {
            return prop->default_val.str_val;
        }
    }

    return NULL;
}

/**
 * @brief Find integer property value by name in MCP tools/call arguments
 * @param[in] properties MCP property list
 * @param[in] name Property name
 * @param[in] default_val fallback when missing
 * @return property value
 */
static int __pixel_mcp_get_int_prop(const MCP_PROPERTY_LIST_T *properties, const char *name, int default_val)
{
    int i = 0;

    if (properties == NULL || name == NULL) {
        return default_val;
    }

    for (i = 0; i < properties->count; i++) {
        MCP_PROPERTY_T *prop = properties->properties[i];
        if (prop != NULL && strcmp(prop->name, name) == 0 &&
            prop->type == MCP_PROPERTY_TYPE_INTEGER) {
            return prop->default_val.int_val;
        }
    }

    return default_val;
}

static OPERATE_RET __pixel_mcp_slideshow_start(const MCP_PROPERTY_LIST_T *properties,
                                               MCP_RETURN_VALUE_T *ret_val, void *user_data);
static OPERATE_RET __pixel_mcp_slideshow_cycle_effect(const MCP_PROPERTY_LIST_T *properties,
                                                      MCP_RETURN_VALUE_T *ret_val, void *user_data);

/**
 * @brief MCP tool: show scrolling rainbow text on the pixel matrix
 * @param[in] properties text (string, ASCII or Pinyin)
 * @param[out] ret_val MCP return value
 * @param[in] user_data Unused
 * @return OPRT_OK on success
 */
static OPERATE_RET __pixel_mcp_display_text(const MCP_PROPERTY_LIST_T *properties,
                                            MCP_RETURN_VALUE_T *ret_val, void *user_data)
{
    const char *text = NULL;
    OPERATE_RET rt = OPRT_OK;

    (void)user_data;

    text = __pixel_mcp_get_str_prop(properties, "text");
    if (text == NULL || text[0] == '\0') {
        PR_ERR("pixel_mcp display_text: missing text");
        ai_mcp_return_value_set_bool(ret_val, FALSE);
        return OPRT_INVALID_PARM;
    }

    PR_NOTICE("pixel_mcp display_text: %s", text);
    rt = app_pixel_scroll_text_show(text);
    ai_mcp_return_value_set_bool(ret_val, (rt == OPRT_OK) ? TRUE : FALSE);
    return OPRT_OK;
}

/**
 * @brief Workqueue: build slideshow from AI picture album
 * @param[in] data PIXEL_MCP_SLIDESHOW_MSG_T pointer
 * @return none
 */
static void __pixel_mcp_slideshow_work(void *data)
{
    PIXEL_MCP_SLIDESHOW_MSG_T *msg = (PIXEL_MCP_SLIDESHOW_MSG_T *)data;
    OPERATE_RET rt = OPRT_OK;

    if (msg == NULL) {
        return;
    }

    rt = app_pixel_slideshow_start(msg->interval_ms);
    if (rt != OPRT_OK) {
        PR_ERR("pixel_mcp slideshow start failed: %d", rt);
    }

    Free(msg);
}

/**
 * @brief MCP tool: cycle AI album pictures like an animated GIF
 * @param[in] properties interval_ms (optional)
 * @param[out] ret_val MCP return value
 * @param[in] user_data Unused
 * @return OPRT_OK on success
 */
static OPERATE_RET __pixel_mcp_slideshow_start(const MCP_PROPERTY_LIST_T *properties,
                                               MCP_RETURN_VALUE_T *ret_val, void *user_data)
{
    PIXEL_MCP_SLIDESHOW_MSG_T *msg = NULL;
    int interval_ms = 0;

    (void)user_data;

    interval_ms = __pixel_mcp_get_int_prop(properties, "interval_ms",
                                           APP_PIXEL_SLIDESHOW_DEFAULT_INTERVAL_MS);

    msg = (PIXEL_MCP_SLIDESHOW_MSG_T *)Malloc(sizeof(PIXEL_MCP_SLIDESHOW_MSG_T));
    if (msg == NULL) {
        ai_mcp_return_value_set_bool(ret_val, FALSE);
        return OPRT_MALLOC_FAILED;
    }

    msg->interval_ms = (uint32_t)interval_ms;
    PR_NOTICE("pixel_mcp slideshow start, interval %d ms", interval_ms);
    tal_workq_schedule(WORKQ_SYSTEM, __pixel_mcp_slideshow_work, msg);
    ai_mcp_return_value_set_bool(ret_val, TRUE);
    return OPRT_OK;
}

/**
 * @brief MCP tool: cycle slideshow effect style without naming it
 * @param[in] properties unused
 * @param[out] ret_val MCP return value
 * @param[in] user_data Unused
 * @return OPRT_OK on success
 */
static OPERATE_RET __pixel_mcp_slideshow_cycle_effect(const MCP_PROPERTY_LIST_T *properties,
                                                      MCP_RETURN_VALUE_T *ret_val, void *user_data)
{
    OPERATE_RET rt = OPRT_OK;

    (void)properties;
    (void)user_data;

    if (!app_pixel_slideshow_is_active()) {
        PR_ERR("pixel_mcp cycle_effect: slideshow not active");
        ai_mcp_return_value_set_bool(ret_val, FALSE);
        return OPRT_COM_ERROR;
    }

    rt = app_pixel_slideshow_cycle_effect();
    PR_NOTICE("pixel_mcp cycle_effect -> %s",
              app_pixel_slide_effect_name(app_pixel_slideshow_get_effect()));
    ai_mcp_return_value_set_bool(ret_val, (rt == OPRT_OK) ? TRUE : FALSE);
    return OPRT_OK;
}

/**
 * @brief Register pixel MCP tools once MCP server is ready
 * @return OPRT_OK on success
 */
static OPERATE_RET __pixel_mcp_tools_register_once(void)
{
    OPERATE_RET rt = OPRT_OK;
    bool need_display = false;
    bool need_slideshow = false;
    bool need_cycle = false;

    if (s_pixel_mcp_registered) {
        return OPRT_OK;
    }

    if (ai_mcp_server_find_tool("device_info_get") == NULL) {
        return OPRT_RESOURCE_NOT_READY;
    }

    need_display = (ai_mcp_server_find_tool("pixel_display_text") == NULL);
    need_slideshow = (ai_mcp_server_find_tool("pixel_picture_slideshow") == NULL);
    need_cycle = (ai_mcp_server_find_tool("pixel_slideshow_cycle_effect") == NULL);

    if (!need_display && !need_slideshow && !need_cycle) {
        s_pixel_mcp_registered = true;
        return OPRT_OK;
    }

    if (need_display) {
        TUYA_CALL_ERR_GOTO(AI_MCP_TOOL_ADD(
            "pixel_display_text",
            "Display scrolling rainbow text on the device's 32x32 LED pixel matrix.\n"
            "MUST call this tool when the user asks to show/display/write text on the screen.\n"
            "Examples: '在屏幕上显示xxx', '屏幕上显示xxx', 'show xxx on screen'.\n"
            "Do NOT use for image generation; use picture tools instead.\n"
            "Parameters:\n"
            "- text (string, required): UTF-8. Prefer the user's wording when possible.\n"
            "  Supports printable ASCII (8x8) and a built-in common Chinese glyph subset (16x16).\n"
            "  Pass Chinese directly for everyday words (e.g. 你好/欢迎/哈喽/涂鸦).\n"
            "  If a rare character is unsupported on-device, simplify to common words or ASCII.\n"
            "  Examples:\n"
            "    user: 屏幕上显示哈喽涂鸦 -> text=\"哈喽涂鸦\"\n"
            "    user: 屏幕上显示欢迎 -> text=\"欢迎\"\n"
            "    user: show hello on screen -> text=\"HELLO\"\n"
            "Response: true if scrolling display started.",
            __pixel_mcp_display_text,
            NULL,
            MCP_PROP_STR("text",
                         "UTF-8 ASCII and/or common Chinese. Prefer original wording.")
        ), err);
    }

    if (need_slideshow) {
        TUYA_CALL_ERR_GOTO(AI_MCP_TOOL_ADD(
            "pixel_picture_slideshow",
            "Start AI picture album slideshow on the 32x32 LED matrix.\n"
            "Each picture plays ONE effect animation on that picture; when the effect "
            "finishes, the next picture is shown.\n"
            "MUST call when the user asks to animate AI pictures, e.g. "
            "'把生成的图片做成动画', 'play my AI pictures as animation'.\n"
            "Default style is pixel rain (user does NOT need to name effects).\n"
            "To change style later, call pixel_slideshow_cycle_effect when user says "
            "'换一种动画效果', '换个效果', '换一个动画', etc.\n"
            "Requires at least 2 pictures in the AI picture album.\n"
            "Effect rotation (device cycles automatically): "
            "pixel rain -> ripple -> checkerboard center-out -> checkerboard outside-in.\n"
            "Parameters:\n"
            "- interval_ms (int, optional): legacy hint 200-5000, default 800.\n"
            "Response: true if slideshow build was queued.",
            __pixel_mcp_slideshow_start,
            NULL,
            MCP_PROP_INT_DEF_RANGE("interval_ms",
                                   "Legacy timing hint (200-5000).",
                                   APP_PIXEL_SLIDESHOW_DEFAULT_INTERVAL_MS,
                                   APP_PIXEL_SLIDESHOW_MIN_INTERVAL_MS,
                                   APP_PIXEL_SLIDESHOW_MAX_INTERVAL_MS)
        ), err);
    }

    if (need_cycle) {
        TUYA_CALL_ERR_GOTO(AI_MCP_TOOL_ADD(
            "pixel_slideshow_cycle_effect",
            "Switch to the NEXT slideshow animation style while AI picture slideshow "
            "is already playing.\n"
            "MUST call when the user asks to change the animation style WITHOUT naming "
            "a specific effect, e.g. "
            "'换一种动画效果', '换个效果', '换一个动画', 'change animation style', "
            "'try another effect'.\n"
            "Do NOT call when starting slideshow (use pixel_picture_slideshow).\n"
            "Do NOT call if slideshow is not already running.\n"
            "No parameters. Device cycles: pixel rain -> ripple -> checkerboard out -> "
            "checkerboard in -> repeat.\n"
            "Response: true if effect was switched.",
            __pixel_mcp_slideshow_cycle_effect,
            NULL
        ), err);
    }

    s_pixel_mcp_registered = true;
    PR_NOTICE("Pixel MCP tools registered");
    return OPRT_OK;

err:
    PR_ERR("Pixel MCP tools register failed: %d", rt);
    return rt;
}

/**
 * @brief Workqueue: retry MCP tool registration until ai_mcp server is ready
 * @param[in] arg unused
 * @return none
 */
static void __pixel_mcp_register_work(void *arg)
{
    int retry = 0;

    (void)arg;

    for (retry = 0; retry < 15; retry++) {
        if (__pixel_mcp_tools_register_once() == OPRT_OK) {
            return;
        }
        tal_system_sleep(200);
    }

    PR_ERR("Pixel MCP tools register timeout (ai_mcp server not ready?)");
}

/**
 * @brief MQTT connected handler: deferred register after ai_mcp_init
 * @param[in] data Unused
 * @return OPRT_OK on success
 */
static OPERATE_RET __pixel_mcp_on_mqtt_connected(void *data)
{
    (void)data;
    tal_workq_schedule(WORKQ_SYSTEM, __pixel_mcp_register_work, NULL);
    return OPRT_OK;
}

/**
 * @brief Register pixel_display_text MCP tool (requires ai_mcp server ready)
 * @return OPRT_OK on success, OPRT_RESOURCE_NOT_READY if server not initialized yet
 */
OPERATE_RET app_pixel_mcp_tools_register(void)
{
    return __pixel_mcp_tools_register_once();
}

/**
 * @brief Subscribe deferred MCP tool registration on MQTT connect
 * @return OPRT_OK on success
 */
OPERATE_RET app_pixel_mcp_tools_init(void)
{
    return tal_event_subscribe(EVENT_MQTT_CONNECTED, "pixel_mcp_tools", __pixel_mcp_on_mqtt_connected,
                               SUBSCRIBE_TYPE_ONETIME);
}
