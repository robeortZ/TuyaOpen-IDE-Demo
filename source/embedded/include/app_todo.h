/**
 * @file app_todo.h
 * @brief To-do list manager with KV persistence, 1-second reminder clock,
 *        and AI text-chat proactive reminder dispatch.
 */

#ifndef __APP_TODO_H__
#define __APP_TODO_H__

#include <stdint.h>
#include "tuya_cloud_types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define APP_TODO_MAX_ITEMS     16
#define APP_TODO_TITLE_MAX     96
#define APP_TODO_TIME_STR_MAX  24

typedef struct {
    uint32_t id;
    char     title[APP_TODO_TITLE_MAX];
    char     time_str[APP_TODO_TIME_STR_MAX]; /* Display string e.g. "12-15 18:00" or "18:00" */
    uint8_t  month;    /* 0 = today/any day, 1..12 */
    uint8_t  day;      /* 0 = today/any day, 1..31 */
    uint8_t  hour;     /* 0..23 */
    uint8_t  minute;   /* 0..59 */
    uint8_t  done;     /* 0 = active, 1 = completed */
    uint8_t  reminded; /* 0 = not yet reminded, 1 = reminded */
} APP_TODO_ITEM_T;

typedef void (*APP_TODO_CHANGE_CB)(void);
typedef void (*APP_TODO_DUE_UI_CB)(const APP_TODO_ITEM_T *item);

OPERATE_RET app_todo_init(void);
void app_todo_register_callbacks(APP_TODO_CHANGE_CB on_change, APP_TODO_DUE_UI_CB on_due);

/**
 * @brief Add a new to-do item.
 * @param title    Task description
 * @param time_str Time string: "HH:MM" or "MM-DD HH:MM"
 * @param out_id   Optional output ID
 */
OPERATE_RET app_todo_add(const char *title, const char *time_str, uint32_t *out_id);

/**
 * @brief Update an existing to-do item by ID or title keyword.
 *        Pass NULL for unchanged string fields, and -1 for unchanged done_state.
 */
OPERATE_RET app_todo_update(uint32_t id, const char *keyword,
                            const char *new_title, const char *new_time,
                            int done_state);

/**
 * @brief Toggle or set completion state by ID.
 */
OPERATE_RET app_todo_set_done(uint32_t id, bool done);

/**
 * @brief Delete a to-do item by ID or title keyword.
 */
OPERATE_RET app_todo_delete(uint32_t id, const char *keyword);

/**
 * @brief Delete all completed to-do items.
 */
uint16_t app_todo_clear_done(void);

/**
 * @brief Copy current to-do list snapshot.
 */
uint16_t app_todo_get_all(APP_TODO_ITEM_T *out, uint16_t max_count);

/**
 * @brief Get counts of total, active, and completed tasks.
 */
void app_todo_get_counts(uint16_t *total, uint16_t *active, uint16_t *done);

#ifdef __cplusplus
}
#endif

#endif /* __APP_TODO_H__ */
