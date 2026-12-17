/**
 * @file app_mcp_ext.c
 * @brief On-device MCP tool registration for Pomodoro timer and To-Do CRUD.
 */

#include "app_mcp_ext.h"

#include <string.h>

#include "cJSON.h"
#include "tal_api.h"

#if defined(ENABLE_COMP_AI_MCP) && (ENABLE_COMP_AI_MCP == 1)
#include "ai_mcp_server.h"
#include "app_pomodoro.h"
#include "app_todo.h"
#include "app_desktop_ui.h"

static const char *__prop_get_str(const MCP_PROPERTY_LIST_T *props, const char *name)
{
    if (props == NULL || name == NULL) {
        return NULL;
    }
    for (int i = 0; i < props->count; i++) {
        MCP_PROPERTY_T *p = props->properties[i];
        if (p && strcmp(p->name, name) == 0 && p->type == MCP_PROPERTY_TYPE_STRING) {
            return p->default_val.str_val;
        }
    }
    return NULL;
}

static bool __prop_get_int(const MCP_PROPERTY_LIST_T *props, const char *name, int *out)
{
    if (props == NULL || name == NULL || out == NULL) {
        return false;
    }
    for (int i = 0; i < props->count; i++) {
        MCP_PROPERTY_T *p = props->properties[i];
        if (p && strcmp(p->name, name) == 0 && p->type == MCP_PROPERTY_TYPE_INTEGER) {
            *out = p->default_val.int_val;
            return true;
        }
    }
    return false;
}

static bool __prop_get_bool(const MCP_PROPERTY_LIST_T *props, const char *name, bool *out)
{
    if (props == NULL || name == NULL || out == NULL) {
        return false;
    }
    for (int i = 0; i < props->count; i++) {
        MCP_PROPERTY_T *p = props->properties[i];
        if (p && strcmp(p->name, name) == 0 && p->type == MCP_PROPERTY_TYPE_BOOLEAN) {
            *out = p->default_val.bool_val;
            return true;
        }
    }
    return false;
}

static OPERATE_RET __mcp_pomodoro_control(const MCP_PROPERTY_LIST_T *properties,
                                          MCP_RETURN_VALUE_T *ret_val, void *user_data)
{
    (void)user_data;
    const char *action = __prop_get_str(properties, "action");
    int minutes = 25;
    bool has_min = __prop_get_int(properties, "minutes", &minutes);

    if (action == NULL) {
        action = "start";
    }

    if (has_min && minutes >= 1 && minutes <= 60) {
        app_pomodoro_set_minutes((uint8_t)minutes);
    }

    if (strcmp(action, "pause") == 0) {
        app_pomodoro_pause();
    } else if (strcmp(action, "reset") == 0) {
        app_pomodoro_reset();
    } else if (strcmp(action, "open") == 0) {
        app_desktop_ui_open_pomodoro(false);
    } else {
        app_desktop_ui_open_pomodoro(true);
    }

    cJSON *res = cJSON_CreateObject();
    if (res) {
        cJSON_AddBoolToObject(res, "ok", true);
        cJSON_AddStringToObject(res, "action", action);
        cJSON_AddNumberToObject(res, "minutes", app_pomodoro_get_minutes());
        ai_mcp_return_value_set_json(ret_val, res);
    }
    return OPRT_OK;
}

static OPERATE_RET __mcp_todo_add(const MCP_PROPERTY_LIST_T *properties,
                                  MCP_RETURN_VALUE_T *ret_val, void *user_data)
{
    (void)user_data;
    const char *title = __prop_get_str(properties, "title");
    const char *time_str = __prop_get_str(properties, "time");

    uint32_t id = 0;
    OPERATE_RET rt = app_todo_add(title, time_str ? time_str : "09:00", &id);

    cJSON *res = cJSON_CreateObject();
    if (res) {
        cJSON_AddBoolToObject(res, "ok", rt == OPRT_OK);
        cJSON_AddNumberToObject(res, "id", (double)id);
        if (title) {
            cJSON_AddStringToObject(res, "title", title);
        }
        ai_mcp_return_value_set_json(ret_val, res);
    }
    return OPRT_OK;
}

static OPERATE_RET __mcp_todo_list(const MCP_PROPERTY_LIST_T *properties,
                                   MCP_RETURN_VALUE_T *ret_val, void *user_data)
{
    (void)user_data;
    const char *status = __prop_get_str(properties, "status");
    if (status == NULL) {
        status = "active";
    }

    APP_TODO_ITEM_T items[APP_TODO_MAX_ITEMS];
    uint16_t count = app_todo_get_all(items, APP_TODO_MAX_ITEMS);

    cJSON *res = cJSON_CreateObject();
    cJSON *arr = cJSON_CreateArray();
    for (uint16_t i = 0; i < count; i++) {
        if (strcmp(status, "active") == 0 && items[i].done) {
            continue;
        }
        if (strcmp(status, "done") == 0 && !items[i].done) {
            continue;
        }
        cJSON *obj = cJSON_CreateObject();
        cJSON_AddNumberToObject(obj, "id", (double)items[i].id);
        cJSON_AddStringToObject(obj, "title", items[i].title);
        cJSON_AddStringToObject(obj, "time", items[i].time_str);
        cJSON_AddBoolToObject(obj, "done", items[i].done ? true : false);
        cJSON_AddItemToArray(arr, obj);
    }
    cJSON_AddItemToObject(res, "todos", arr);
    ai_mcp_return_value_set_json(ret_val, res);
    return OPRT_OK;
}

static OPERATE_RET __mcp_todo_update(const MCP_PROPERTY_LIST_T *properties,
                                     MCP_RETURN_VALUE_T *ret_val, void *user_data)
{
    (void)user_data;
    int id = 0;
    __prop_get_int(properties, "id", &id);
    const char *keyword   = __prop_get_str(properties, "keyword");
    const char *new_title = __prop_get_str(properties, "new_title");
    const char *new_time  = __prop_get_str(properties, "new_time");
    bool done_val = false;
    int done_state = __prop_get_bool(properties, "done", &done_val) ? (done_val ? 1 : 0) : -1;

    OPERATE_RET rt = app_todo_update((uint32_t)id, keyword, new_title, new_time, done_state);
    ai_mcp_return_value_set_bool(ret_val, (rt == OPRT_OK) ? TRUE : FALSE);
    return OPRT_OK;
}

static OPERATE_RET __mcp_todo_delete(const MCP_PROPERTY_LIST_T *properties,
                                     MCP_RETURN_VALUE_T *ret_val, void *user_data)
{
    (void)user_data;
    int id = 0;
    __prop_get_int(properties, "id", &id);
    const char *keyword = __prop_get_str(properties, "keyword");

    OPERATE_RET rt = app_todo_delete((uint32_t)id, keyword);
    ai_mcp_return_value_set_bool(ret_val, (rt == OPRT_OK) ? TRUE : FALSE);
    return OPRT_OK;
}

static int __register_ext_tools_cb(void *data)
{
    (void)data;

    AI_MCP_TOOL_ADD(
        "pomodoro_control",
        "Open or control the Pomodoro focus timer UI on screen. "
        "Use when user asks to open/start/pause/reset Pomodoro timer.",
        __mcp_pomodoro_control, NULL,
        MCP_PROP_STR_DEF("action", "Action: open, start, pause, or reset", "start"),
        MCP_PROP_INT_DEF_RANGE("minutes", "Duration in minutes (1-60)", 25, 1, 60)
    );

    AI_MCP_TOOL_ADD(
        "todo_add",
        "Add a new to-do reminder task to the device to-do list.",
        __mcp_todo_add, NULL,
        MCP_PROP_STR("title", "Task title/description"),
        MCP_PROP_STR_DEF("time", "Reminder time in HH:MM or MM-DD HH:MM format", "09:00")
    );

    AI_MCP_TOOL_ADD(
        "todo_list",
        "List to-do tasks stored on the device.",
        __mcp_todo_list, NULL,
        MCP_PROP_STR_DEF("status", "Filter: active, done, or all", "active")
    );

    AI_MCP_TOOL_ADD(
        "todo_update",
        "Update a to-do task (rename, reschedule, or mark completed/uncompleted).",
        __mcp_todo_update, NULL,
        MCP_PROP_INT_DEF_RANGE("id", "Task ID (0 if matching by keyword)", 0, 0, 1000000),
        MCP_PROP_STR_DEF("keyword", "Keyword in task title to match", ""),
        MCP_PROP_STR_DEF("new_title", "New task title (empty to keep)", ""),
        MCP_PROP_STR_DEF("new_time", "New time HH:MM or MM-DD HH:MM (empty to keep)", ""),
        MCP_PROP_BOOL_DEF("done", "Completion state (true=completed, false=active)", false)
    );

    AI_MCP_TOOL_ADD(
        "todo_delete",
        "Delete a to-do task from the device list by id or title keyword.",
        __mcp_todo_delete, NULL,
        MCP_PROP_INT_DEF_RANGE("id", "Task ID (0 if matching by keyword)", 0, 0, 1000000),
        MCP_PROP_STR_DEF("keyword", "Keyword in task title to match", "")
    );

    PR_NOTICE("[mcp_ext] Registered pomodoro & todo MCP tools");
    return 0;
}

OPERATE_RET app_mcp_ext_init(void)
{
    return tal_event_subscribe(EVENT_MQTT_CONNECTED, "app_mcp_ext",
                               __register_ext_tools_cb, SUBSCRIBE_TYPE_ONETIME);
}

#else
OPERATE_RET app_mcp_ext_init(void)
{
    return OPRT_OK;
}
#endif
