/**
 * @file ki_tasks.c
 * @brief Task rail store: a thin, unread-aware view over ki_qianwen snapshots.
 *
 * The BFF is the only source of sessions. Opening a session clears its green
 * dot; a dot appears when a session we already knew about finishes between two
 * polls (running/starting -> idle/terminated), so a restart does not light up
 * every finished session.
 */

#include "ki_tasks.h"
#include "ki_lang.h"

#include <stdio.h>
#include <string.h>

#if !(defined(KI_QIANWEN_DEMO) && (KI_QIANWEN_DEMO >= 1))
#include "tal_api.h"
#endif

static ki_task_t s_tasks[KI_TASK_MAX];
static int       s_count;
static uint32_t  s_seen_version;

static void rel_time(int64_t ts, char *out, size_t n)
{
    out[0] = '\0';
    if (ts <= 0) {
        return;
    }
#if !(defined(KI_QIANWEN_DEMO) && (KI_QIANWEN_DEMO >= 1))
    int64_t now = (int64_t)tal_time_get_posix();
    int64_t d   = now > ts ? now - ts : 0;
    if (d < 60) {
        snprintf(out, n, "%s", KI_TR("刚刚", "now"));
    } else if (d < 3600) {
        snprintf(out, n, KI_TR("%d 分钟前", "%dm ago"), (int)(d / 60));
    } else if (d < 86400) {
        snprintf(out, n, KI_TR("%d 小时前", "%dh ago"), (int)(d / 3600));
    } else {
        snprintf(out, n, KI_TR("%d 天前", "%dd ago"), (int)(d / 86400));
    }
#else
    snprintf(out, n, "%s", KI_TR("刚刚", "now"));
#endif
}

void ki_tasks_init(void)
{
    ki_qianwen_init();
    s_count        = 0;
    s_seen_version = 0;
}

void ki_tasks_refresh(void)
{
    uint32_t v = ki_qianwen_version();
    if (v == s_seen_version) {
        return;
    }
    s_seen_version = v;

    /* This runs on the LVGL task (8 KB stack), and each array is ~5 KB, so the
     * snapshots must not live on the stack. Only the LVGL task calls here. */
    static ki_qw_session_t snap[KI_TASK_MAX];
    static ki_task_t       next[KI_TASK_MAX];

    int n = ki_qianwen_sessions(snap, KI_TASK_MAX);

    for (int i = 0; i < n; i++) {
        memset(&next[i], 0, sizeof(next[i]));
        snprintf(next[i].id, sizeof(next[i].id), "%s", snap[i].id);
        snprintf(next[i].name, sizeof(next[i].name), "%s", snap[i].name);
        snprintf(next[i].agent, sizeof(next[i].agent), "%s", snap[i].agent);
        snprintf(next[i].summary, sizeof(next[i].summary), "%s", snap[i].summary);
        next[i].state = (strcmp(snap[i].status, "running") == 0 ||
                         strcmp(snap[i].status, "starting") == 0)
                            ? KI_TASK_RUNNING
                            : KI_TASK_DONE;
        rel_time(snap[i].updated_at, next[i].time, sizeof(next[i].time));

        /* Carry the read flag across polls; new sessions arrive read. */
        for (int k = 0; k < s_count; k++) {
            if (strcmp(s_tasks[k].id, next[i].id) != 0) {
                continue;
            }
            next[i].unread = s_tasks[k].unread;
            if (s_tasks[k].state == KI_TASK_RUNNING && next[i].state == KI_TASK_DONE) {
                next[i].unread = true; /* it finished while we were watching */
            }
            break;
        }
    }

    memcpy(s_tasks, next, sizeof(next[0]) * (size_t)n);
    s_count = n;
}

KI_QW_AUTH_E ki_tasks_auth(void)
{
    return ki_qianwen_auth_state();
}

const char *ki_tasks_hint(void)
{
    return ki_qianwen_hint();
}

int ki_tasks_count(void)
{
    return s_count;
}

const ki_task_t *ki_tasks_get(int index)
{
    if (index < 0 || index >= s_count) {
        return NULL;
    }
    return &s_tasks[index];
}

int ki_tasks_unread_count(void)
{
    int n = 0;
    for (int i = 0; i < s_count; i++) {
        if (s_tasks[i].state == KI_TASK_DONE && s_tasks[i].unread) {
            n++;
        }
    }
    return n;
}

bool ki_tasks_open(int index)
{
    if (index < 0 || index >= s_count) {
        return false;
    }
    bool was_unread       = s_tasks[index].unread;
    s_tasks[index].unread = false;
    return was_unread;
}
