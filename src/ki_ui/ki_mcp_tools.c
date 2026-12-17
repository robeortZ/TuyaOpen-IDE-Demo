/**
 * @file ki_mcp_tools.c
 * @brief Register voice-controllable theme tools through end-side AI MCP.
 */

#include "ki_mcp_tools.h"

#include "tal_api.h"

#if defined(ENABLE_COMP_AI_MCP) && (ENABLE_COMP_AI_MCP == 1)

#include "ai_mcp_server.h"
#include "ki_theme.h"
#include "ki_todo.h"

#include <stdio.h>
#include <string.h>

static const char *__ki_mcp_get_str(const MCP_PROPERTY_LIST_T *properties, const char *name)
{
    int i;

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

static bool __ki_mcp_get_int(const MCP_PROPERTY_LIST_T *properties, const char *name, int *out)
{
    int i;

    if (properties == NULL || name == NULL || out == NULL) {
        return false;
    }
    for (i = 0; i < properties->count; i++) {
        MCP_PROPERTY_T *prop = properties->properties[i];
        if (prop != NULL && strcmp(prop->name, name) == 0 &&
            prop->type == MCP_PROPERTY_TYPE_INTEGER) {
            *out = prop->default_val.int_val;
            return true;
        }
    }
    return false;
}

/**
 * MCP: self.ki_board.set_theme
 * mode = light | dark | toggle
 */
static OPERATE_RET __ki_mcp_set_theme(const MCP_PROPERTY_LIST_T *properties,
                                      MCP_RETURN_VALUE_T *ret_val, void *user_data)
{
    const char *mode;

    (void)user_data;
    mode = __ki_mcp_get_str(properties, "mode");
    if (mode == NULL) {
        PR_ERR("ki_mcp set_theme: missing mode");
        ai_mcp_return_value_set_bool(ret_val, false);
        return OPRT_INVALID_PARM;
    }

    if (strcmp(mode, "light") == 0 || strcmp(mode, "亮色") == 0 || strcmp(mode, "日间") == 0) {
        ki_theme_request(KI_THEME_LIGHT);
    } else if (strcmp(mode, "dark") == 0 || strcmp(mode, "暗色") == 0 || strcmp(mode, "夜间") == 0) {
        ki_theme_request(KI_THEME_DARK);
    } else if (strcmp(mode, "toggle") == 0 || strcmp(mode, "切换") == 0) {
        ki_theme_request_toggle();
    } else {
        PR_ERR("ki_mcp set_theme: unknown mode %s", mode);
        ai_mcp_return_value_set_bool(ret_val, false);
        return OPRT_INVALID_PARM;
    }

    PR_NOTICE("ki_mcp set_theme mode=%s", mode);
    ai_mcp_return_value_set_bool(ret_val, true);
    return OPRT_OK;
}

static OPERATE_RET __ki_mcp_get_theme(const MCP_PROPERTY_LIST_T *properties,
                                      MCP_RETURN_VALUE_T *ret_val, void *user_data)
{
    (void)properties;
    (void)user_data;
    ai_mcp_return_value_set_str(ret_val, ki_theme_is_dark() ? "dark" : "light");
    return OPRT_OK;
}

static OPERATE_RET __ki_mcp_todo_add(const MCP_PROPERTY_LIST_T *properties,
                                     MCP_RETURN_VALUE_T *ret_val, void *user_data)
{
    (void)user_data;
    const char *content = __ki_mcp_get_str(properties, "content");
    const char *time_s  = __ki_mcp_get_str(properties, "time");
    int delay_sec = 0;
    (void)__ki_mcp_get_int(properties, "delay_seconds", &delay_sec);
    if (content == NULL || content[0] == '\0') {
        ai_mcp_return_value_set_str(ret_val, "{\"ok\":false,\"error\":\"missing content\"}");
        return OPRT_INVALID_PARM;
    }
    uint32_t id = (delay_sec > 0) ? ki_todo_add_delay(content, delay_sec)
                                  : ki_todo_add(content, time_s);
    if (id == 0U) {
        ai_mcp_return_value_set_str(ret_val, "{\"ok\":false,\"error\":\"todo list full\"}");
        return OPRT_COM_ERROR;
    }
    char resp[128];
    snprintf(resp, sizeof(resp), "{\"ok\":true,\"id\":%u}", (unsigned)id);
    PR_NOTICE("ki_mcp todo_add id=%u content=%s time=%s delay=%d",
              (unsigned)id, content, time_s ? time_s : "", delay_sec);
    ai_mcp_return_value_set_str(ret_val, resp);
    return OPRT_OK;
}

static OPERATE_RET __ki_mcp_todo_list(const MCP_PROPERTY_LIST_T *properties,
                                      MCP_RETURN_VALUE_T *ret_val, void *user_data)
{
    (void)properties;
    (void)user_data;
    static char buf[1536];
    ki_todo_format_json(buf, sizeof(buf));
    ai_mcp_return_value_set_str(ret_val, buf);
    return OPRT_OK;
}

static OPERATE_RET __ki_mcp_todo_update(const MCP_PROPERTY_LIST_T *properties,
                                        MCP_RETURN_VALUE_T *ret_val, void *user_data)
{
    (void)user_data;
    int id = 0;
    int done = -1;
    if (!__ki_mcp_get_int(properties, "id", &id) || id <= 0) {
        ai_mcp_return_value_set_bool(ret_val, false);
        return OPRT_INVALID_PARM;
    }
    const char *content = __ki_mcp_get_str(properties, "content");
    const char *time_s  = __ki_mcp_get_str(properties, "time");
    (void)__ki_mcp_get_int(properties, "done", &done);
    bool ok = ki_todo_update((uint32_t)id, content, time_s, done);
    PR_NOTICE("ki_mcp todo_update id=%d done=%d ok=%d", id, done, ok ? 1 : 0);
    ai_mcp_return_value_set_bool(ret_val, ok);
    return ok ? OPRT_OK : OPRT_NOT_FOUND;
}

static OPERATE_RET __ki_mcp_todo_delete(const MCP_PROPERTY_LIST_T *properties,
                                        MCP_RETURN_VALUE_T *ret_val, void *user_data)
{
    (void)user_data;
    int id = 0;
    if (!__ki_mcp_get_int(properties, "id", &id) || id <= 0) {
        ai_mcp_return_value_set_bool(ret_val, false);
        return OPRT_INVALID_PARM;
    }
    bool ok = ki_todo_delete((uint32_t)id);
    PR_NOTICE("ki_mcp todo_delete id=%d ok=%d", id, ok ? 1 : 0);
    ai_mcp_return_value_set_bool(ret_val, ok);
    return ok ? OPRT_OK : OPRT_NOT_FOUND;
}

static OPERATE_RET __ki_mcp_todo_clear(const MCP_PROPERTY_LIST_T *properties,
                                       MCP_RETURN_VALUE_T *ret_val, void *user_data)
{
    (void)properties;
    (void)user_data;
    int removed = ki_todo_clear();
    char resp[64];
    snprintf(resp, sizeof(resp), "{\"ok\":true,\"cleared\":%d}", removed);
    PR_NOTICE("ki_mcp todo_clear removed=%d", removed);
    ai_mcp_return_value_set_str(ret_val, resp);
    return OPRT_OK;
}

static OPERATE_RET __ki_mcp_tools_register(void)
{
    OPERATE_RET rt = OPRT_OK;

    TUYA_CALL_ERR_GOTO(AI_MCP_TOOL_ADD(
        "self.ki_board.set_theme",
        "Switch the ki-board UI between warm light mode and soft dark mode. "
        "Use when the user asks to change theme, day/night mode, 亮色, 暗色, "
        "日间模式, 夜间模式, or toggle appearance.\n"
        "Parameters:\n"
        "- mode (string): light, dark, or toggle (also accepts 亮色/暗色/切换).\n"
        "Response: true if accepted (applied on the UI thread).",
        __ki_mcp_set_theme,
        NULL,
        MCP_PROP_STR("mode", "Theme mode: light, dark, or toggle")
    ), err);

    TUYA_CALL_ERR_GOTO(AI_MCP_TOOL_ADD(
        "self.ki_board.get_theme",
        "Return the current UI theme mode: \"light\" or \"dark\".",
        __ki_mcp_get_theme,
        NULL
    ), err);

    TUYA_CALL_ERR_GOTO(AI_MCP_TOOL_ADD(
        "self.ki_board.todo_add",
        "Add a new Todo item to the ki-board local Todo list (待办事项).\n"
        "Use when the user wants to create/add a todo, reminder, or task (添加待办/新建待办/提醒我).\n"
        "IMPORTANT RULES:\n"
        "1. 'content' MUST be ONLY the concise core task action — NEVER include time words or '提醒/提醒我/帮我记一下'.\n"
        "2. For absolute times (e.g. '6点半提醒我点外卖' or '晚上8点开会'), ALWAYS put 24-hour HH:MM in 'time' (e.g. time='18:30', content='点外卖'; time='20:00', content='开会').\n"
        "3. For relative times (e.g. '一分钟后提醒我提交PPT'), put seconds in 'delay_seconds' (e.g. delay_seconds=60, content='提交PPT').\n"
        "Parameters:\n"
        "- content (string): Concise core task title ONLY (no time/reminder filler words, e.g. '点外卖', '提交PPT').\n"
        "- time (string, optional): Absolute 24-hour HH:MM time (e.g. \"18:30\"). Required when user mentions a clock time.\n"
        "- delay_seconds (int, optional): Relative countdown in seconds (e.g. 60 for 1 minute later, 300 for 5 minutes later).",
        __ki_mcp_todo_add,
        NULL,
        MCP_PROP_STR("content", "Concise core task title only without time words, e.g. 点外卖"),
        MCP_PROP_STR_DEF("time", "Absolute 24-hour HH:MM clock time, e.g. 18:30", ""),
        MCP_PROP_INT_DEF_RANGE("delay_seconds", "Relative delay in seconds from now (0 if absolute time)", 0, 0, 86400)
    ), err);

    TUYA_CALL_ERR_GOTO(AI_MCP_TOOL_ADD(
        "self.ki_board.todo_list",
        "List all Todo items on the ki-board (查询待办/查看待办列表). "
        "Returns a JSON array of {id, content, time, done}.",
        __ki_mcp_todo_list,
        NULL
    ), err);

    TUYA_CALL_ERR_GOTO(AI_MCP_TOOL_ADD(
        "self.ki_board.todo_update",
        "Update a Todo item by id (修改待办/标记完成/取消完成). Call todo_list first if id is unknown.\n"
        "Parameters:\n"
        "- id (int): Todo item id.\n"
        "- content (string, optional): New content, empty to keep unchanged.\n"
        "- time (string, optional): New time, empty to keep unchanged.\n"
        "- done (int, optional): 1=done, 0=undone, -1=unchanged.",
        __ki_mcp_todo_update,
        NULL,
        MCP_PROP_INT_RANGE("id", "Todo item id", 1, 999999),
        MCP_PROP_STR_DEF("content", "New content (empty to keep)", ""),
        MCP_PROP_STR_DEF("time", "New time (empty to keep)", ""),
        MCP_PROP_INT_DEF_RANGE("done", "Completion state: 1=done, 0=undone, -1=unchanged", -1, -1, 1)
    ), err);

    TUYA_CALL_ERR_GOTO(AI_MCP_TOOL_ADD(
        "self.ki_board.todo_delete",
        "Delete a Todo item by id (删除待办). Call todo_list first if id is unknown.",
        __ki_mcp_todo_delete,
        NULL,
        MCP_PROP_INT_RANGE("id", "Todo item id to delete", 1, 999999)
    ), err);

    TUYA_CALL_ERR_GOTO(AI_MCP_TOOL_ADD(
        "self.ki_board.todo_clear",
        "Clear all Todo items from the ki-board (清空待办/删除全部待办).",
        __ki_mcp_todo_clear,
        NULL
    ), err);

    PR_NOTICE("ki MCP theme & todo tools registered");
    return OPRT_OK;

err:
    PR_ERR("ki MCP tools register failed: %d", rt);
    return rt;
}

static OPERATE_RET __ki_mcp_on_mqtt_connected(void *data)
{
    (void)data;
    return __ki_mcp_tools_register();
}

OPERATE_RET ki_mcp_tools_init(void)
{
    return tal_event_subscribe(EVENT_MQTT_CONNECTED, "ki_mcp_tools", __ki_mcp_on_mqtt_connected,
                               SUBSCRIBE_TYPE_ONETIME);
}

#else /* !ENABLE_COMP_AI_MCP */

OPERATE_RET ki_mcp_tools_init(void)
{
    return OPRT_OK;
}

#endif /* ENABLE_COMP_AI_MCP */
