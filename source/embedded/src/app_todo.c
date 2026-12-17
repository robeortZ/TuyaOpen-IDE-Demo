/**
 * @file app_todo.c
 * @brief To-do list manager with KV persistence and 1-second reminder clock.
 *        When a task is due, dispatches a text prompt to AI via ai_agent_send_text().
 */

#include "app_todo.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "tal_api.h"
#include "tal_kv.h"
#include "tal_time_service.h"
#include "ai_agent.h"

#define APP_TODO_KV_KEY   "app_todo_v1"
#define APP_TODO_MAGIC    0x544F4431u /* "TOD1" */

typedef struct {
    uint32_t        magic;
    uint32_t        next_id;
    uint16_t        count;
    uint16_t        reserved;
    APP_TODO_ITEM_T items[APP_TODO_MAX_ITEMS];
} APP_TODO_STORE_T;

static APP_TODO_STORE_T   sg_store = {0};
static MUTEX_HANDLE       sg_lock = NULL;
static TIMER_ID           sg_clock_tm = NULL;
static APP_TODO_CHANGE_CB sg_on_change = NULL;
static APP_TODO_DUE_UI_CB sg_on_due = NULL;

static void __save_store_locked(void)
{
    sg_store.magic = APP_TODO_MAGIC;
    tal_kv_set(APP_TODO_KV_KEY, (const uint8_t *)&sg_store, sizeof(sg_store));
}

static void __notify_change(void)
{
    if (sg_on_change != NULL) {
        sg_on_change();
    }
}

static bool __parse_time_str(const char *s, uint8_t *month, uint8_t *day,
                             uint8_t *hour, uint8_t *minute, char *norm, size_t norm_sz)
{
    int m = 0, d = 0, h = 0, min = 0;
    if (s == NULL || s[0] == '\0') {
        return false;
    }

    if (sscanf(s, "%d-%d %d:%d", &m, &d, &h, &min) == 4 ||
        sscanf(s, "%d/%d %d:%d", &m, &d, &h, &min) == 4) {
        if (m < 1 || m > 12 || d < 1 || d > 31 || h < 0 || h > 23 || min < 0 || min > 59) {
            return false;
        }
        *month  = (uint8_t)m;
        *day    = (uint8_t)d;
        *hour   = (uint8_t)h;
        *minute = (uint8_t)min;
        snprintf(norm, norm_sz, "%02d-%02d %02d:%02d", m, d, h, min);
        return true;
    }

    if (sscanf(s, "%d:%d", &h, &min) == 2) {
        if (h < 0 || h > 23 || min < 0 || min > 59) {
            return false;
        }
        *month  = 0;
        *day    = 0;
        *hour   = (uint8_t)h;
        *minute = (uint8_t)min;
        snprintf(norm, norm_sz, "%02d:%02d", h, min);
        return true;
    }

    return false;
}

static int __find_idx_locked(uint32_t id, const char *keyword)
{
    if (id != 0) {
        for (uint16_t i = 0; i < sg_store.count; i++) {
            if (sg_store.items[i].id == id) {
                return (int)i;
            }
        }
    }
    if (keyword != NULL && keyword[0] != '\0') {
        for (uint16_t i = 0; i < sg_store.count; i++) {
            if (strstr(sg_store.items[i].title, keyword) != NULL) {
                return (int)i;
            }
        }
    }
    return -1;
}

static void __due_remind_work_cb(void *data)
{
    APP_TODO_ITEM_T *item = (APP_TODO_ITEM_T *)data;
    if (item == NULL) {
        return;
    }

    if (sg_on_due != NULL) {
        sg_on_due(item);
    }

    char prompt[220] = {0};
    snprintf(prompt, sizeof(prompt),
             "请用亲切简短的语气提醒用户：现在时间到了(%s)，待办事项「%s」需要处理。",
             item->time_str, item->title);
    PR_NOTICE("[todo] Due reminder -> ai_agent_send_text: %s", prompt);
    OPERATE_RET rt = ai_agent_send_text(prompt);
    if (rt != OPRT_OK) {
        PR_WARN("[todo] ai_agent_send_text failed: %d", rt);
    }

    tal_free(item);
}

static void __todo_1s_timer_cb(TIMER_ID timer_id, void *arg)
{
    (void)timer_id;
    (void)arg;

    if (tal_time_check_time_sync() != OPRT_OK) {
        return;
    }

    POSIX_TM_S tm = {0};
    if (tal_time_get_local_time_custom(0, &tm) != OPRT_OK) {
        return;
    }

    uint8_t cur_mon = (uint8_t)(tm.tm_mon + 1);
    uint8_t cur_day = (uint8_t)tm.tm_mday;
    uint8_t cur_hr  = (uint8_t)tm.tm_hour;
    uint8_t cur_min = (uint8_t)tm.tm_min;

    APP_TODO_ITEM_T due_copy = {0};
    bool has_due = false;

    tal_mutex_lock(sg_lock);
    for (uint16_t i = 0; i < sg_store.count; i++) {
        APP_TODO_ITEM_T *it = &sg_store.items[i];
        if (it->done || it->reminded) {
            continue;
        }
        bool date_ok = (it->month == 0 && it->day == 0) ||
                       (it->month == cur_mon && it->day == cur_day);
        if (date_ok && it->hour == cur_hr && it->minute == cur_min) {
            it->reminded = 1;
            due_copy = *it;
            has_due = true;
            __save_store_locked();
            break;
        }
    }
    tal_mutex_unlock(sg_lock);

    if (has_due) {
        __notify_change();
        APP_TODO_ITEM_T *heap_item = (APP_TODO_ITEM_T *)tal_malloc(sizeof(APP_TODO_ITEM_T));
        if (heap_item != NULL) {
            *heap_item = due_copy;
            if (tal_workq_schedule(WORKQ_SYSTEM, __due_remind_work_cb, heap_item) != OPRT_OK) {
                tal_free(heap_item);
            }
        }
    }
}

OPERATE_RET app_todo_init(void)
{
    OPERATE_RET rt = OPRT_OK;
    if (sg_lock == NULL) {
        TUYA_CALL_ERR_RETURN(tal_mutex_create_init(&sg_lock));
    }

    tal_mutex_lock(sg_lock);
    memset(&sg_store, 0, sizeof(sg_store));
    sg_store.magic   = APP_TODO_MAGIC;
    sg_store.next_id = 1;

    uint8_t *val = NULL;
    size_t len = 0;
    if (tal_kv_get(APP_TODO_KV_KEY, &val, &len) == OPRT_OK && val != NULL) {
        if (len == sizeof(APP_TODO_STORE_T)) {
            APP_TODO_STORE_T tmp;
            memcpy(&tmp, val, sizeof(tmp));
            if (tmp.magic == APP_TODO_MAGIC && tmp.count <= APP_TODO_MAX_ITEMS) {
                sg_store = tmp;
                if (sg_store.next_id == 0) {
                    sg_store.next_id = 1;
                }
            }
        }
        tal_kv_free(val);
    }
    tal_mutex_unlock(sg_lock);

    if (sg_clock_tm == NULL) {
        TUYA_CALL_ERR_RETURN(tal_sw_timer_create(__todo_1s_timer_cb, NULL, &sg_clock_tm));
        TUYA_CALL_ERR_RETURN(tal_sw_timer_start(sg_clock_tm, 1000, TAL_TIMER_CYCLE));
    }

    PR_NOTICE("[todo] initialized with %u items, 1s clock started", sg_store.count);
    return OPRT_OK;
}

void app_todo_register_callbacks(APP_TODO_CHANGE_CB on_change, APP_TODO_DUE_UI_CB on_due)
{
    sg_on_change = on_change;
    sg_on_due = on_due;
}

OPERATE_RET app_todo_add(const char *title, const char *time_str, uint32_t *out_id)
{
    if (title == NULL || title[0] == '\0' || sg_lock == NULL) {
        return OPRT_INVALID_PARM;
    }

    uint8_t mon = 0, day = 0, hr = 9, min = 0;
    char norm[APP_TODO_TIME_STR_MAX] = {0};
    if (!__parse_time_str(time_str, &mon, &day, &hr, &min, norm, sizeof(norm))) {
        snprintf(norm, sizeof(norm), "09:00");
    }

    tal_mutex_lock(sg_lock);
    if (sg_store.count >= APP_TODO_MAX_ITEMS) {
        tal_mutex_unlock(sg_lock);
        return OPRT_EXCEED_UPPER_LIMIT;
    }

    APP_TODO_ITEM_T *it = &sg_store.items[sg_store.count++];
    memset(it, 0, sizeof(*it));
    it->id = sg_store.next_id++;
    snprintf(it->title, sizeof(it->title), "%s", title);
    snprintf(it->time_str, sizeof(it->time_str), "%s", norm);
    it->month    = mon;
    it->day      = day;
    it->hour     = hr;
    it->minute   = min;
    it->done     = 0;
    it->reminded = 0;

    if (out_id != NULL) {
        *out_id = it->id;
    }
    __save_store_locked();
    tal_mutex_unlock(sg_lock);

    __notify_change();
    return OPRT_OK;
}

OPERATE_RET app_todo_update(uint32_t id, const char *keyword,
                            const char *new_title, const char *new_time,
                            int done_state)
{
    if (sg_lock == NULL) {
        return OPRT_COM_ERROR;
    }

    tal_mutex_lock(sg_lock);
    int idx = __find_idx_locked(id, keyword);
    if (idx < 0) {
        tal_mutex_unlock(sg_lock);
        return OPRT_NOT_FOUND;
    }

    APP_TODO_ITEM_T *it = &sg_store.items[idx];
    if (new_title != NULL && new_title[0] != '\0') {
        snprintf(it->title, sizeof(it->title), "%s", new_title);
    }
    if (new_time != NULL && new_time[0] != '\0') {
        uint8_t mon = 0, day = 0, hr = 0, min = 0;
        char norm[APP_TODO_TIME_STR_MAX] = {0};
        if (__parse_time_str(new_time, &mon, &day, &hr, &min, norm, sizeof(norm))) {
            it->month    = mon;
            it->day      = day;
            it->hour     = hr;
            it->minute   = min;
            it->reminded = 0;
            snprintf(it->time_str, sizeof(it->time_str), "%s", norm);
        }
    }
    if (done_state == 0 || done_state == 1) {
        it->done = (uint8_t)done_state;
    }

    __save_store_locked();
    tal_mutex_unlock(sg_lock);

    __notify_change();
    return OPRT_OK;
}

OPERATE_RET app_todo_set_done(uint32_t id, bool done)
{
    return app_todo_update(id, NULL, NULL, NULL, done ? 1 : 0);
}

OPERATE_RET app_todo_delete(uint32_t id, const char *keyword)
{
    if (sg_lock == NULL) {
        return OPRT_COM_ERROR;
    }

    tal_mutex_lock(sg_lock);
    int idx = __find_idx_locked(id, keyword);
    if (idx < 0) {
        tal_mutex_unlock(sg_lock);
        return OPRT_NOT_FOUND;
    }

    for (uint16_t i = (uint16_t)idx; i + 1 < sg_store.count; i++) {
        sg_store.items[i] = sg_store.items[i + 1];
    }
    sg_store.count--;
    __save_store_locked();
    tal_mutex_unlock(sg_lock);

    __notify_change();
    return OPRT_OK;
}

uint16_t app_todo_clear_done(void)
{
    if (sg_lock == NULL) {
        return 0;
    }

    uint16_t removed = 0;
    tal_mutex_lock(sg_lock);
    uint16_t w = 0;
    for (uint16_t i = 0; i < sg_store.count; i++) {
        if (sg_store.items[i].done) {
            removed++;
        } else {
            if (w != i) {
                sg_store.items[w] = sg_store.items[i];
            }
            w++;
        }
    }
    sg_store.count = w;
    if (removed > 0) {
        __save_store_locked();
    }
    tal_mutex_unlock(sg_lock);

    if (removed > 0) {
        __notify_change();
    }
    return removed;
}

uint16_t app_todo_get_all(APP_TODO_ITEM_T *out, uint16_t max_count)
{
    if (out == NULL || max_count == 0 || sg_lock == NULL) {
        return 0;
    }

    tal_mutex_lock(sg_lock);
    uint16_t n = (sg_store.count < max_count) ? sg_store.count : max_count;
    if (n > 0) {
        memcpy(out, sg_store.items, n * sizeof(APP_TODO_ITEM_T));
    }
    tal_mutex_unlock(sg_lock);
    return n;
}

void app_todo_get_counts(uint16_t *total, uint16_t *active, uint16_t *done)
{
    uint16_t t = 0, a = 0, d = 0;
    if (sg_lock != NULL) {
        tal_mutex_lock(sg_lock);
        t = sg_store.count;
        for (uint16_t i = 0; i < sg_store.count; i++) {
            if (sg_store.items[i].done) {
                d++;
            } else {
                a++;
            }
        }
        tal_mutex_unlock(sg_lock);
    }
    if (total)  *total  = t;
    if (active) *active = a;
    if (done)   *done   = d;
}
