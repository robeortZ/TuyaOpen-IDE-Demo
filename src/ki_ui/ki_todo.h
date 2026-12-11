/**
 * @file ki_todo.h
 * @brief Persistent Todo list (content, time, done state) shared between
 *        end-side AI MCP tools and the ki-board LVGL UI.
 */

#ifndef __KI_TODO_H__
#define __KI_TODO_H__

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define KI_TODO_MAX         16
#define KI_TODO_CONTENT_LEN 64
#define KI_TODO_TIME_LEN    24

typedef struct {
    uint32_t id;
    char     content[KI_TODO_CONTENT_LEN];
    char     time[KI_TODO_TIME_LEN];
    uint8_t  done;
    uint8_t  reminded;
} ki_todo_item_t;

void     ki_todo_init(void);
uint32_t ki_todo_version(void);
int      ki_todo_count(void);
int      ki_todo_pending_count(void);
bool     ki_todo_get(int index, ki_todo_item_t *out);
int      ki_todo_list_copy(ki_todo_item_t *out, int max);

/** Add a new todo item; returns its assigned id (>0) or 0 on error/full. */
uint32_t ki_todo_add(const char *content, const char *time_str);

/** Add a todo item scheduled @p delay_seconds from now (exact second reminder). */
uint32_t ki_todo_add_delay(const char *content, int delay_seconds);

/** True if the item is not done and its scheduled time has already passed. */
bool ki_todo_is_overdue(const ki_todo_item_t *item);

/**
 * Update an existing todo item by id.
 * - content / time_str: NULL or empty string leaves that field unchanged.
 * - done_state: -1 unchanged, 0 undone, 1 done.
 */
bool ki_todo_update(uint32_t id, const char *content, const char *time_str, int done_state);

/** Toggle done state by 0-based list index (UI helper). */
bool ki_todo_toggle_index(int index);

/** Delete by id or by 0-based list index. */
bool ki_todo_delete(uint32_t id);
bool ki_todo_delete_index(int index);

/** Remove all todo items; returns how many were removed. */
int ki_todo_clear(void);

/** Format all todo items into a compact JSON string for MCP query responses. */
void ki_todo_format_json(char *out, size_t max);

/** Pop a newly fired reminder message for UI display; returns false if none. */
bool ki_todo_pop_reminder(char *out, size_t max);

/** True briefly after a reminder fires so AI TTS reminder is never muted. */
bool ki_todo_reminder_active(void);

#ifdef __cplusplus
}
#endif

#endif /* __KI_TODO_H__ */
