/**
 * @file ki_todo.c
 * @brief Thread-safe, KV-persisted Todo store for ki-board UI and MCP tools.
 */

#include "ki_todo.h"
#include "ki_lang.h"

#include <stdio.h>
#include <string.h>

#include "tal_api.h"
#include "tal_time_service.h"
#include "tuya_ai_agent.h"
#include "tuya_ai_input.h"
#if defined(ENABLE_COMP_AI_AUDIO) && (ENABLE_COMP_AI_AUDIO == 1)
#include "ai_audio_player.h"
#endif

#define KI_TODO_KV_KEY   "ki_todos_v2"
#define KI_TODO_KV_MAGIC 0x544F4432U /* "TOD2" */

typedef struct {
    uint32_t       magic;
    uint32_t       next_id;
    uint16_t       count;
    uint16_t       reserved;
    ki_todo_item_t items[KI_TODO_MAX];
} ki_todo_blob_t;

typedef struct {
    uint32_t id;
    char     content[KI_TODO_CONTENT_LEN];
    char     time[KI_TODO_TIME_LEN];
} ki_todo_rem_job_t;

static MUTEX_HANDLE      s_lock;
static ki_todo_blob_t    s_store;
static volatile uint32_t s_ver = 1;
static bool              s_inited;
static TIMER_ID          s_remind_tm;
static volatile uint32_t s_rem_active_until;
static volatile uint8_t  s_rem_pending;
static char              s_rem_msg[96];

static void todo_lock(void)
{
    if (s_lock) {
        tal_mutex_lock(s_lock);
    }
}

static void todo_unlock(void)
{
    if (s_lock) {
        tal_mutex_unlock(s_lock);
    }
}

static void todo_save_locked(void)
{
    s_store.magic = KI_TODO_KV_MAGIC;
    (void)tal_kv_set(KI_TODO_KV_KEY, (const uint8_t *)&s_store, sizeof(s_store));
    s_ver++;
}

static void default_time_str(char *out, size_t n)
{
    POSIX_TM_S tm;
    memset(&tm, 0, sizeof(tm));
    if (tal_time_get_local_time_custom(0, &tm) == OPRT_OK && tm.tm_year >= 120) {
        snprintf(out, n, "%02d:%02d", tm.tm_hour, tm.tm_min);
    } else {
        snprintf(out, n, "%s", KI_TR("今日", "Today"));
    }
}

static int parse_cn_num_prefix(const char *s, size_t *consumed)
{
    static const struct {
        const char *str;
        int         val;
    } digits[] = {
        {"零", 0}, {"一", 1}, {"二", 2}, {"两", 2}, {"三", 3}, {"四", 4},
        {"五", 5}, {"六", 6}, {"七", 7}, {"八", 8}, {"九", 9},
    };
    size_t ten_len = strlen("十");
    if (strncmp(s, "十", ten_len) == 0) {
        int v = 10;
        size_t off = ten_len;
        for (size_t i = 1; i < sizeof(digits) / sizeof(digits[0]); i++) {
            size_t dl = strlen(digits[i].str);
            if (strncmp(s + off, digits[i].str, dl) == 0) {
                v += digits[i].val;
                off += dl;
                break;
            }
        }
        if (consumed) {
            *consumed = off;
        }
        return v;
    }
    for (size_t i = 0; i < sizeof(digits) / sizeof(digits[0]); i++) {
        size_t dl = strlen(digits[i].str);
        if (strncmp(s, digits[i].str, dl) == 0) {
            size_t off = dl;
            int v = digits[i].val;
            if (v >= 1 && v <= 5 && strncmp(s + off, "十", ten_len) == 0) {
                v *= 10;
                off += ten_len;
                for (size_t j = 1; j < sizeof(digits) / sizeof(digits[0]); j++) {
                    size_t dl2 = strlen(digits[j].str);
                    if (strncmp(s + off, digits[j].str, dl2) == 0) {
                        v += digits[j].val;
                        off += dl2;
                        break;
                    }
                }
            }
            if (consumed) {
                *consumed = off;
            }
            return v;
        }
    }
    return -1;
}

static bool extract_hm_from_text(const char *s, const POSIX_TM_S *now_tm, int *out_h, int *out_m)
{
    if (s == NULL || s[0] == '\0' || out_h == NULL || out_m == NULL) {
        return false;
    }
    bool explicit_pm = (strstr(s, "下午") != NULL || strstr(s, "晚上") != NULL ||
                        strstr(s, "傍晚") != NULL || strstr(s, "今晚") != NULL);
    bool explicit_am = (strstr(s, "上午") != NULL || strstr(s, "早上") != NULL ||
                        strstr(s, "凌晨") != NULL || strstr(s, "清晨") != NULL);

    /* 1. Try HH:MM anywhere in string */
    for (const char *p = s; *p; p++) {
        if (*p == ':' && p > s && p[-1] >= '0' && p[-1] <= '9' && p[1] >= '0' && p[1] <= '9') {
            const char *hs = p - 1;
            if (hs > s && hs[-1] >= '0' && hs[-1] <= '9') {
                hs--;
            }
            int h = -1, m = -1;
            if (sscanf(hs, "%d:%d", &h, &m) == 2 && h >= 0 && h <= 23 && m >= 0 && m <= 59) {
                if (explicit_pm && h >= 1 && h < 12) {
                    h += 12;
                }
                *out_h = h;
                *out_m = m;
                return true;
            }
        }
    }

    /* 2. Try "<hour>点[半|一刻|三刻|<min>]" with Arabic or Chinese digits */
    const char *dian = strstr(s, "点");
    if (dian != NULL && dian > s) {
        int h = -1;
        int m = 0;
        if (dian[-1] >= '0' && dian[-1] <= '9') {
            const char *hs = dian - 1;
            while (hs > s && hs[-1] >= '0' && hs[-1] <= '9') {
                hs--;
            }
            if (sscanf(hs, "%d", &h) != 1 || h < 0 || h > 23) {
                h = -1;
            }
        } else {
            const char *start = (dian - s > 9) ? (dian - 9) : s;
            for (const char *p = start; p < dian; p++) {
                size_t used = 0;
                int v = parse_cn_num_prefix(p, &used);
                if (v >= 0 && v <= 23 && p + used == dian) {
                    h = v;
                    break;
                }
            }
        }
        if (h >= 0) {
            const char *after = dian + strlen("点");
            if (strncmp(after, "半", strlen("半")) == 0) {
                m = 30;
            } else if (strncmp(after, "一刻", strlen("一刻")) == 0) {
                m = 15;
            } else if (strncmp(after, "三刻", strlen("三刻")) == 0) {
                m = 45;
            } else if (after[0] >= '0' && after[0] <= '9') {
                int tmp_m = 0;
                if (sscanf(after, "%d", &tmp_m) == 1 && tmp_m >= 0 && tmp_m <= 59) {
                    m = tmp_m;
                }
            } else {
                const char *mp = after;
                if (strncmp(mp, "零", strlen("零")) == 0) {
                    mp += strlen("零");
                }
                int cv = parse_cn_num_prefix(mp, NULL);
                if (cv >= 0 && cv <= 59) {
                    m = cv;
                }
            }

            if (explicit_pm && h >= 1 && h < 12) {
                h += 12;
            } else if (!explicit_am && !explicit_pm && h >= 1 && h < 12 &&
                       now_tm != NULL && now_tm->tm_year >= 120) {
                int now_min = now_tm->tm_hour * 60 + now_tm->tm_min;
                if (h * 60 + m <= now_min && (h + 12) * 60 + m > now_min) {
                    h += 12;
                }
            }
            *out_h = h;
            *out_m = m;
            return true;
        }
    }
    return false;
}

static bool parse_todo_time(const char *s, const POSIX_TM_S *now_tm, int *out_sec, bool *out_past_day)
{
    if (out_past_day) {
        *out_past_day = false;
    }
    if (s == NULL || s[0] == '\0' || now_tm == NULL || out_sec == NULL) {
        return false;
    }
    if (strstr(s, "明天") != NULL || strstr(s, "后天") != NULL) {
        return false;
    }

    /* Optional date check: YYYY-MM-DD */
    for (const char *p = s; *p; p++) {
        if (p[0] >= '0' && p[0] <= '9') {
            int y = 0, mo = 0, d = 0;
            if (sscanf(p, "%d-%d-%d", &y, &mo, &d) == 3 && y >= 2020 && mo >= 1 && mo <= 12 && d >= 1 && d <= 31) {
                int now_y = now_tm->tm_year + 1900;
                int now_m = now_tm->tm_mon + 1;
                int now_d = now_tm->tm_mday;
                if (y < now_y || (y == now_y && (mo < now_m || (mo == now_m && d < now_d)))) {
                    if (out_past_day) {
                        *out_past_day = true;
                    }
                    *out_sec = 0;
                    return true;
                }
                if (y != now_y || mo != now_m || d != now_d) {
                    return false;
                }
                break;
            }
        }
    }

    /* Try HH:MM(:SS) anywhere in the string. */
    for (const char *p = s; *p; p++) {
        if (*p == ':' && p > s && p[-1] >= '0' && p[-1] <= '9' && p[1] >= '0' && p[1] <= '9') {
            const char *hs = p - 1;
            if (hs > s && hs[-1] >= '0' && hs[-1] <= '9') {
                hs--;
            }
            int h = -1, m = -1, sec = 0;
            int n = sscanf(hs, "%d:%d:%d", &h, &m, &sec);
            if (n >= 2 && h >= 0 && h <= 23 && m >= 0 && m <= 59 && sec >= 0 && sec <= 59) {
                if ((strstr(s, "下午") != NULL || strstr(s, "晚上") != NULL) && h >= 1 && h < 12) {
                    h += 12;
                }
                *out_sec = h * 3600 + m * 60 + sec;
                return true;
            }
        }
    }

    int h = 0, m = 0;
    if (extract_hm_from_text(s, now_tm, &h, &m)) {
        *out_sec = h * 3600 + m * 60;
        return true;
    }
    return false;
}

static void todo_remind_work(void *arg)
{
    ki_todo_rem_job_t *job = (ki_todo_rem_job_t *)arg;
    if (job == NULL) {
        return;
    }
    PR_NOTICE("ki_todo: REMINDER fired id=%u time=%s content=%s",
              (unsigned)job->id, job->time, job->content);

    if (tuya_ai_agent_is_ready()) {
        char prompt[192];
        snprintf(prompt, sizeof(prompt),
                 "现在时间到了，请直接用简短亲切的语音提醒我：我有一条待办任务「%s」，时间是%s。不要调用任何工具。",
                 job->content, job->time);
        UINT_T len = (UINT_T)strlen(prompt);
        tuya_ai_input_start(TRUE);
        OPERATE_RET rt = tuya_ai_text_input((BYTE_T *)prompt, len, len);
        tuya_ai_input_stop();
        PR_NOTICE("ki_todo: AI voice reminder sent rt=%d", rt);
    } else {
        PR_WARN("ki_todo: AI agent not ready, playing local alert");
#if defined(ENABLE_COMP_AI_AUDIO) && (ENABLE_COMP_AI_AUDIO == 1)
        (void)ai_audio_player_alert(AI_AUDIO_ALERT_WAKEUP);
#endif
    }
    tal_free(job);
}

static void todo_remind_timer_cb(TIMER_ID timer_id, void *arg)
{
    (void)timer_id;
    (void)arg;

    POSIX_TM_S tm;
    memset(&tm, 0, sizeof(tm));
    if (tal_time_get_local_time_custom(0, &tm) != OPRT_OK || tm.tm_year < 120) {
        return;
    }
    int now_sec = tm.tm_hour * 3600 + tm.tm_min * 60 + tm.tm_sec;

    ki_todo_rem_job_t *job = NULL;
    todo_lock();
    for (uint16_t i = 0; i < s_store.count; i++) {
        ki_todo_item_t *it = &s_store.items[i];
        if (it->done || it->reminded) {
            continue;
        }
        int target_sec = 0;
        bool past_day = false;
        if (!parse_todo_time(it->time, &tm, &target_sec, &past_day) || past_day) {
            continue;
        }
        int delta = now_sec - target_sec;
        if (delta >= 0 && delta < 120) {
            it->reminded = 1U;
            todo_save_locked();
            snprintf(s_rem_msg, sizeof(s_rem_msg), KI_TR("提醒：%s (%s)", "Reminder: %s (%s)"),
                     it->content, it->time);
            s_rem_pending = 1U;
            s_rem_active_until = tal_system_get_millisecond() + 15000U;
            job = (ki_todo_rem_job_t *)tal_malloc(sizeof(ki_todo_rem_job_t));
            if (job != NULL) {
                job->id = it->id;
                snprintf(job->content, sizeof(job->content), "%s", it->content);
                snprintf(job->time, sizeof(job->time), "%s", it->time);
            }
            break; /* One reminder per second tick to avoid overlapping TTS. */
        }
    }
    todo_unlock();

    if (job != NULL) {
        if (tal_workq_schedule(WORKQ_SYSTEM, todo_remind_work, job) != OPRT_OK) {
            tal_free(job);
        }
    }
}

void ki_todo_init(void)
{
    if (s_inited) {
        return;
    }
    (void)tal_mutex_create_init(&s_lock);
    memset(&s_store, 0, sizeof(s_store));
    s_store.magic   = KI_TODO_KV_MAGIC;
    s_store.next_id = 1U;

    uint8_t *buf = NULL;
    size_t   len = 0;
    if (tal_kv_get(KI_TODO_KV_KEY, &buf, &len) == OPRT_OK && buf != NULL) {
        if (len == sizeof(ki_todo_blob_t)) {
            ki_todo_blob_t tmp;
            memcpy(&tmp, buf, sizeof(tmp));
            if (tmp.magic == KI_TODO_KV_MAGIC && tmp.count <= KI_TODO_MAX) {
                s_store = tmp;
                if (s_store.next_id == 0U) {
                    s_store.next_id = 1U;
                }
            }
        }
        tal_kv_free(buf);
    }

    s_inited = true;
    s_ver++;
    if (tal_sw_timer_create(todo_remind_timer_cb, NULL, &s_remind_tm) == OPRT_OK) {
        (void)tal_sw_timer_start(s_remind_tm, 1000, TAL_TIMER_CYCLE);
    }
    PR_NOTICE("ki_todo: init count=%u next_id=%u (1s reminder timer active)",
              (unsigned)s_store.count, (unsigned)s_store.next_id);
}

uint32_t ki_todo_version(void)
{
    return s_ver;
}

int ki_todo_count(void)
{
    int n;
    todo_lock();
    n = (int)s_store.count;
    todo_unlock();
    return n;
}

int ki_todo_pending_count(void)
{
    int pending = 0;
    todo_lock();
    for (uint16_t i = 0; i < s_store.count; i++) {
        if (!s_store.items[i].done) {
            pending++;
        }
    }
    todo_unlock();
    return pending;
}

bool ki_todo_get(int index, ki_todo_item_t *out)
{
    bool ok = false;
    if (out == NULL || index < 0) {
        return false;
    }
    todo_lock();
    if (index < (int)s_store.count) {
        *out = s_store.items[index];
        ok = true;
    }
    todo_unlock();
    return ok;
}

int ki_todo_list_copy(ki_todo_item_t *out, int max)
{
    if (out == NULL || max <= 0) {
        return 0;
    }
    int n = 0;
    todo_lock();
    n = (int)s_store.count;
    if (n > max) {
        n = max;
    }
    if (n > 0) {
        memcpy(out, s_store.items, sizeof(ki_todo_item_t) * (size_t)n);
    }
    todo_unlock();
    return n;
}

uint32_t ki_todo_add(const char *content, const char *time_str)
{
    if (content == NULL || content[0] == '\0') {
        return 0U;
    }
    uint32_t id = 0U;
    todo_lock();
    if (s_store.count < KI_TODO_MAX) {
        ki_todo_item_t *it = &s_store.items[s_store.count];
        memset(it, 0, sizeof(*it));
        id = s_store.next_id++;
        if (s_store.next_id == 0U) {
            s_store.next_id = 1U;
        }
        it->id = id;
        snprintf(it->content, sizeof(it->content), "%s", content);
        POSIX_TM_S now_tm;
        memset(&now_tm, 0, sizeof(now_tm));
        (void)tal_time_get_local_time_custom(0, &now_tm);
        int eh = 0, em = 0;
        if (time_str != NULL && time_str[0] != '\0') {
            if (strchr(time_str, ':') == NULL && extract_hm_from_text(time_str, &now_tm, &eh, &em)) {
                snprintf(it->time, sizeof(it->time), "%02d:%02d", eh, em);
            } else {
                snprintf(it->time, sizeof(it->time), "%s", time_str);
            }
            it->reminded = 0U; /* Explicit time: arm the 1s reminder timer. */
        } else if (extract_hm_from_text(content, &now_tm, &eh, &em)) {
            snprintf(it->time, sizeof(it->time), "%02d:%02d", eh, em);
            it->reminded = 0U;
        } else {
            default_time_str(it->time, sizeof(it->time));
            it->reminded = 1U; /* No scheduled reminder time: don't alarm immediately. */
        }
        it->done = 0U;
        s_store.count++;
        todo_save_locked();
    }
    todo_unlock();
    return id;
}

uint32_t ki_todo_add_delay(const char *content, int delay_seconds)
{
    if (content == NULL || content[0] == '\0' || delay_seconds <= 0) {
        return ki_todo_add(content, NULL);
    }
    POSIX_TM_S tm;
    memset(&tm, 0, sizeof(tm));
    char tbuf[KI_TODO_TIME_LEN];
    if (tal_time_get_local_time_custom(0, &tm) == OPRT_OK && tm.tm_year >= 120) {
        int total = tm.tm_hour * 3600 + tm.tm_min * 60 + tm.tm_sec + delay_seconds;
        int day_wrap = total / 86400;
        total %= 86400;
        int h = total / 3600;
        int m = (total % 3600) / 60;
        int s = total % 60;
        if (day_wrap > 0) {
            snprintf(tbuf, sizeof(tbuf), "明天%02d:%02d", h, m);
        } else {
            snprintf(tbuf, sizeof(tbuf), "%02d:%02d:%02d", h, m, s);
        }
        return ki_todo_add(content, tbuf);
    }
    return ki_todo_add(content, NULL);
}

bool ki_todo_is_overdue(const ki_todo_item_t *item)
{
    if (item == NULL || item->done) {
        return false;
    }
    POSIX_TM_S tm;
    memset(&tm, 0, sizeof(tm));
    if (tal_time_get_local_time_custom(0, &tm) != OPRT_OK || tm.tm_year < 120) {
        return false;
    }
    int target_sec = 0;
    bool past_day = false;
    if (!parse_todo_time(item->time, &tm, &target_sec, &past_day)) {
        return false;
    }
    if (past_day) {
        return true;
    }
    int now_sec = tm.tm_hour * 3600 + tm.tm_min * 60 + tm.tm_sec;
    return now_sec > target_sec;
}

bool ki_todo_update(uint32_t id, const char *content, const char *time_str, int done_state)
{
    bool ok = false;
    todo_lock();
    for (uint16_t i = 0; i < s_store.count; i++) {
        if (s_store.items[i].id == id) {
            if (content != NULL && content[0] != '\0') {
                snprintf(s_store.items[i].content, sizeof(s_store.items[i].content), "%s", content);
            }
            if (time_str != NULL && time_str[0] != '\0') {
                snprintf(s_store.items[i].time, sizeof(s_store.items[i].time), "%s", time_str);
                s_store.items[i].reminded = 0U;
            }
            if (done_state == 0 || done_state == 1) {
                s_store.items[i].done = (uint8_t)done_state;
            }
            todo_save_locked();
            ok = true;
            break;
        }
    }
    todo_unlock();
    return ok;
}

bool ki_todo_toggle_index(int index)
{
    bool ok = false;
    if (index < 0) {
        return false;
    }
    todo_lock();
    if (index < (int)s_store.count) {
        s_store.items[index].done = s_store.items[index].done ? 0U : 1U;
        todo_save_locked();
        ok = true;
    }
    todo_unlock();
    return ok;
}

bool ki_todo_delete(uint32_t id)
{
    bool ok = false;
    todo_lock();
    for (uint16_t i = 0; i < s_store.count; i++) {
        if (s_store.items[i].id == id) {
            for (uint16_t j = i; j + 1U < s_store.count; j++) {
                s_store.items[j] = s_store.items[j + 1U];
            }
            s_store.count--;
            todo_save_locked();
            ok = true;
            break;
        }
    }
    todo_unlock();
    return ok;
}

bool ki_todo_delete_index(int index)
{
    bool ok = false;
    if (index < 0) {
        return false;
    }
    todo_lock();
    if (index < (int)s_store.count) {
        for (uint16_t j = (uint16_t)index; j + 1U < s_store.count; j++) {
            s_store.items[j] = s_store.items[j + 1U];
        }
        s_store.count--;
        todo_save_locked();
        ok = true;
    }
    todo_unlock();
    return ok;
}

int ki_todo_clear(void)
{
    int removed = 0;
    todo_lock();
    removed = (int)s_store.count;
    s_store.count = 0U;
    s_store.next_id = 1U;
    todo_save_locked();
    todo_unlock();
    return removed;
}

static size_t append_escaped(char *out, size_t max, size_t pos, const char *s)
{
    if (!s) {
        return pos;
    }
    while (*s && pos + 2 < max) {
        if (*s == '"' || *s == '\\') {
            out[pos++] = '\\';
        }
        if ((unsigned char)*s >= 0x20U) {
            out[pos++] = *s;
        }
        s++;
    }
    out[pos] = '\0';
    return pos;
}

void ki_todo_format_json(char *out, size_t max)
{
    if (out == NULL || max < 4) {
        return;
    }
    size_t pos = 0;
    out[pos++] = '[';
    out[pos] = '\0';

    todo_lock();
    for (uint16_t i = 0; i < s_store.count; i++) {
        const ki_todo_item_t *it = &s_store.items[i];
        int n = snprintf(out + pos, max - pos, "%s{\"id\":%u,\"content\":\"",
                         i > 0 ? "," : "", (unsigned)it->id);
        if (n < 0 || pos + (size_t)n >= max - 32) {
            break;
        }
        pos += (size_t)n;
        pos = append_escaped(out, max - 32, pos, it->content);
        n = snprintf(out + pos, max - pos, "\",\"time\":\"");
        if (n < 0 || pos + (size_t)n >= max - 24) {
            break;
        }
        pos += (size_t)n;
        pos = append_escaped(out, max - 24, pos, it->time);
        n = snprintf(out + pos, max - pos, "\",\"done\":%s}", it->done ? "true" : "false");
        if (n < 0 || pos + (size_t)n >= max - 2) {
            break;
        }
        pos += (size_t)n;
    }
    todo_unlock();

    if (pos + 2 <= max) {
        out[pos++] = ']';
        out[pos] = '\0';
    }
}

bool ki_todo_pop_reminder(char *out, size_t max)
{
    if (!s_rem_pending || out == NULL || max == 0) {
        return false;
    }
    todo_lock();
    bool has = (s_rem_pending != 0U);
    if (has) {
        snprintf(out, max, "%s", s_rem_msg);
        s_rem_pending = 0U;
    }
    todo_unlock();
    return has;
}

bool ki_todo_reminder_active(void)
{
    uint32_t until = s_rem_active_until;
    if (until == 0U) {
        return false;
    }
    return (int32_t)(tal_system_get_millisecond() - until) < 0;
}
