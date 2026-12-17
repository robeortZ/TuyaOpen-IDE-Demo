/**
 * @file ki_qianwen.c
 * @brief 千问办公 device client (see ki_qianwen.h for the protocol).
 *
 * Worker thread: polls the session list and sends queued questions. The LVGL
 * task only reads the latest snapshot and drains the answer queue, so a slow
 * or unreachable BFF can never stall the screen.
 */

#include "ki_qianwen.h"
#include "ki_lang.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#if defined(KI_QIANWEN_DEMO) && (KI_QIANWEN_DEMO >= 1)

/* ------------------------------------------------------------------------- *
 * Host harness / UI bring-up: no network, small canned tables so the screens
 * can be rendered without a BFF. The firmware never defines KI_QIANWEN_DEMO.
 * ------------------------------------------------------------------------- */

static const ki_qw_session_t s_demo[5] = {
    {.id = "sess_9f2c", .name = "整理季度销售数据", .agent = "数据助手", .status = "running", .updated_at = 0,
     .summary = "正在读取 3 个区域的销售明细，共 42 张表。"},
    {.id = "sess_41ab", .name = "生成产品需求文档", .agent = "文档助手", .status = "running", .updated_at = 0,
     .summary = "正在按模板生成，包含验收标准与上线检查项。"},
    {.id = "sess_7c05", .name = "周报汇总",         .agent = "周报助手", .status = "idle",    .updated_at = 0,
     .summary = "本周共汇总 6 个项目：2 个按计划、3 个有延期风险、1 个已上线。"},
    {.id = "sess_2d18", .name = "合同要点提取",     .agent = "法务助手", .status = "idle",    .updated_at = 0,
     .summary = "合同 12 页，提取 7 个关键条款，付款周期 30 天。"},
    {.id = "sess_b640", .name = "客户反馈归类",     .agent = "客服助手", .status = "idle",    .updated_at = 0,
     .summary = "148 条反馈归为 5 类，「交付延迟」占比最高（31%）。"},
};

#define ANS_N 4
#define ANS_LEN KI_ANS_LEN_MAX
static char s_ans[ANS_N][ANS_LEN];
static bool s_ans_ok[ANS_N];
static volatile int s_ans_head, s_ans_tail;

static bool s_demo_qw_enabled = false;
void ki_qianwen_init(void) {}
bool ki_qianwen_is_enabled(void) { return s_demo_qw_enabled; }
void ki_qianwen_set_enabled(bool on) { s_demo_qw_enabled = on; }

void ki_qianwen_get_url(char *out, size_t n)
{
    if (out && n) {
        snprintf(out, n, "http://127.0.0.1:3000");
    }
}

bool ki_qianwen_set_url(const char *url)
{
    (void)url;
    return true;
}

void ki_qianwen_get_endpoint(char *out, size_t n)
{
    if (out && n) {
        snprintf(out, n, "127.0.0.1:3000");
    }
}

KI_QW_AUTH_E ki_qianwen_auth_state(void)
{
#if KI_QIANWEN_DEMO == 2
    return KI_QW_AUTH_UNCONFIGURED;
#else
    return KI_QW_AUTH_OK;
#endif
}

const char *ki_qianwen_hint(void)
{
#if KI_QIANWEN_DEMO == 2
    return "未配置千问办公";
#else
    return "";
#endif
}

uint32_t ki_qianwen_version(void)
{
    return 1;
}

int ki_qianwen_sessions(ki_qw_session_t *out, int max)
{
#if KI_QIANWEN_DEMO == 2
    (void)out;
    (void)max;
    return 0;
#else
    int n = 5 < max ? 5 : max;
    memcpy(out, s_demo, sizeof(ki_qw_session_t) * (size_t)n);
    return n;
#endif
}

void ki_qianwen_ask(const char *session_id, const char *text, uint16_t len)
{
    (void)session_id;
    int next = (s_ans_head + 1) % ANS_N;
    if (next == s_ans_tail) {
        return;
    }
    (void)text;
    (void)len;
    /* Markdown sample: the task screen renders headings, bullets, tables,
     * quotes and lists, so the harness can check the whole renderer. */
    snprintf(s_ans[s_ans_head], ANS_LEN,
             "## 本周销售回顾\n"
             "\n"
             "**华东** 完成率 118%%，**华南** 96%%，**华北** 82%%。\n"
             "\n"
             "- 华东 1.28 亿，同比 +18%%\n"
             "- 华南 9,640 万，同比 +6%%\n"
             "- 华北 8,120 万，同比 -3%%\n"
             "\n"
             "| 区域 | 销售额 | 同比 |\n"
             "|---|---|---|\n"
             "| 华东 | 1.28 亿 | +18%% |\n"
             "| 华北 | 8,120 万 | -3%% |\n"
             "\n"
             "> 华北下滑主要来自渠道库存积压。\n"
             "\n"
             "建议：\n"
             "1. 复核华北经销商库存\n"
             "2. 华东促销节奏复制到华南\n");
    s_ans_ok[s_ans_head] = true;
    s_ans_head = next;
}

void ki_qianwen_ask_latest(const char *text, uint16_t len)
{
    ki_qianwen_ask(s_demo[0].id, text, len);
}

bool ki_qianwen_answer_pop(char *out, uint16_t max, bool *ok)
{
    if (s_ans_tail == s_ans_head) {
        return false;
    }
    snprintf(out, max, "%s", s_ans[s_ans_tail]);
    *ok = s_ans_ok[s_ans_tail];
    s_ans_tail = (s_ans_tail + 1) % ANS_N;
    return true;
}

bool ki_qianwen_busy(void)
{
    return false; /* the demo answers synchronously */
}

bool ki_qianwen_session_busy(const char *session_id)
{
    (void)session_id;
    return false;
}

void ki_qianwen_fetch_history(const char *session_id)
{
    (void)session_id;
}

bool ki_qianwen_get_history(const char *session_id, ki_qw_turn_t *out)
{
    (void)session_id;
    (void)out;
    return false;
}

uint32_t ki_qianwen_history_version(void)
{
    return 0;
}

#else /* ---- real BFF client -------------------------------------------- */

#include "tal_api.h"
#include "cJSON.h"
#include "http_client_interface.h"
#include "transport_interface.h"
#include "core_http_client.h"
#include "tuya_tls.h"
#include "tuya_iot.h"
#include "tal_cli.h"

#ifndef KI_QIANWEN_BFF_URL
#define KI_QIANWEN_BFF_URL ""
#endif
#ifndef KI_QIANWEN_POLL_S
#define KI_QIANWEN_POLL_S 10
#endif
#ifndef KI_QIANWEN_INSECURE_TLS
#define KI_QIANWEN_INSECURE_TLS 0
#endif

#define KI_QW_MAX       12 /* matches KI_TASK_MAX: the rail keeps the newest 12 */
#define KI_QW_BUF       8192
#define KI_QW_TIMEOUT   8000
#define KI_ASK_N        4
#define KI_ASK_TEXT     160
#define KI_ANS_N        4
#define KI_ANS_LEN      KI_ANS_LEN_MAX

#define KI_QW_URL_MAX 96
#define KI_QW_KV_URL  "ki_bff_url"

static char        s_url[KI_QW_URL_MAX];
static char        s_host[64];
static char        s_base_path[64];
static char        s_hint_buf[96];
static uint16_t    s_port;
static bool        s_tls;
static bool        s_configured;

static ki_qw_session_t s_sessions[KI_QW_MAX];
static int             s_count;
static volatile uint32_t s_version;
static volatile uint8_t  s_auth = KI_QW_AUTH_UNCONFIGURED;
static MUTEX_HANDLE    s_lock;

typedef struct {
    char     sid[KI_QW_ID_LEN];
    uint16_t len;
    char     text[KI_ASK_TEXT];
} ki_ask_t;

static ki_ask_t       s_asks[KI_ASK_N];
static volatile int   s_ask_head, s_ask_tail;

/* Direct mode (no BFF): credentials live in device KV, see the block above
 * KI_QW_KV_ON. Forward declarations for the worker-thread entry points. */
static bool direct_active(void);
static void direct_poll_sessions(void);
static void direct_ask_post(const ki_ask_t *a);
static void direct_answer_poll(void);
static void hist_update(const char *sid, const char *q, const char *a, bool running);

static char           s_ans[KI_ANS_N][KI_ANS_LEN];
static bool           s_ans_ok[KI_ANS_N];
static volatile int   s_ans_head, s_ans_tail;

/* ---- URL ---- */

static bool url_parse_str(const char *src)
{
    const char *u = src;
    if (!u || !u[0]) {
        return false;
    }
    if (strncmp(u, "https://", 8) == 0) {
        s_tls  = true;
        s_port = 443;
        u += 8;
    } else if (strncmp(u, "http://", 7) == 0) {
        s_tls  = false;
        s_port = 80;
        u += 7;
    } else {
        return false;
    }

    const char *slash = strchr(u, '/');
    size_t hl = slash ? (size_t)(slash - u) : strlen(u);
    if (hl == 0 || hl >= sizeof(s_host)) {
        return false;
    }
    memcpy(s_host, u, hl);
    s_host[hl] = '\0';

    char *colon = strchr(s_host, ':');
    if (colon) {
        *colon = '\0';
        s_port = (uint16_t)atoi(colon + 1);
    }
    snprintf(s_base_path, sizeof(s_base_path), "%s", slash ? slash : "");
    size_t bl = strlen(s_base_path);
    while (bl && s_base_path[bl - 1] == '/') {
        s_base_path[--bl] = '\0';
    }
    return s_host[0] != '\0' && s_port != 0;
}

static void url_load_default(void)
{
    uint8_t *kv = NULL;
    size_t   kn = 0;

    s_url[0] = '\0';
    if (tal_kv_get(KI_QW_KV_URL, &kv, &kn) == OPRT_OK && kv && kn > 0) {
        size_t n = kn < sizeof(s_url) - 1 ? kn : sizeof(s_url) - 1;
        memcpy(s_url, kv, n);
        s_url[n] = '\0';
        tal_kv_free(kv);
    }
    if (!s_url[0] && KI_QIANWEN_BFF_URL[0]) {
        snprintf(s_url, sizeof(s_url), "%s", KI_QIANWEN_BFF_URL);
    }
}

static bool url_parse(void)
{
    url_load_default();
    return url_parse_str(s_url);
}

static void device_id(char *out, size_t n)
{
    const char *id = NULL;
    tuya_iot_client_t *c = tuya_iot_client_get();
    if (c) {
        id = tuya_iot_devid_get(c);
    }
    snprintf(out, n, "%s", id ? id : "");
}

/* ---- transport ---- */

static int http_call(const char *method, const char *path, const char *body, char *out, size_t outmax,
                     uint16_t *status)
{
    char full[160];
    snprintf(full, sizeof(full), "%s%s", s_base_path, path);

    http_client_header_t headers[2];
    uint8_t             nh = 0;
    headers[nh++] = (http_client_header_t){.key = "Accept", .value = "application/json"};
    if (body) {
        headers[nh++] = (http_client_header_t){.key = "Content-Type", .value = "application/json"};
    }

    uint8_t *buf = tal_malloc(KI_QW_BUF);
    if (buf == NULL) {
        return OPRT_MALLOC_FAILED;
    }
    http_client_response_t resp = {.buffer = buf, .buffer_length = KI_QW_BUF};
    http_client_request_t  req  = {
         .host        = s_host,
         .port        = s_port,
         .path        = full,
         .method      = method,
         .headers     = headers,
         .headers_count = nh,
         .body        = (const uint8_t *)body,
         .body_length = body ? strlen(body) : 0,
         .timeout_ms  = KI_QW_TIMEOUT,
         .tls_no_verify = s_tls && KI_QIANWEN_INSECURE_TLS,
    };

    http_client_status_t st = http_client_request(&req, &resp);
    int rt = OPRT_OK;
    if (st != HTTP_CLIENT_SUCCESS) {
        rt = OPRT_COM_ERROR;
    } else {
        *status = resp.status_code;
        size_t n = resp.body_length < outmax - 1 ? resp.body_length : outmax - 1;
        if (resp.body && n) {
            memcpy(out, resp.body, n);
        }
        out[n] = '\0';
        (void)http_client_free(&resp);
    }
    tal_free(buf);
    return rt;
}

/* ---- session list ---- */

static void poll_sessions(void)
{
    char     q[128];
    char     path[192];
    char     dev[64];
    char    *json;
    uint16_t code = 0;

    if (direct_active()) {
        direct_poll_sessions();
        return;
    }
    device_id(dev, sizeof(dev));
    snprintf(q, sizeof(q), "?device_id=%s", dev);
    snprintf(path, sizeof(path), "/api/device/sessions%s", q);

    json = tal_malloc(KI_QW_BUF);
    if (json == NULL) {
        return;
    }

    if (http_call("GET", path, NULL, json, KI_QW_BUF, &code) != OPRT_OK) {
        s_auth = KI_QW_AUTH_ERROR;
        tal_free(json);
        return;
    }

    int     n    = 0;
    uint8_t auth = KI_QW_AUTH_ERROR;

    if (code == 401 || code == 403) {
        auth = KI_QW_AUTH_WAITING;
    } else if (code == 200) {
        cJSON *root = cJSON_Parse(json);
        if (root) {
            cJSON *authorized = cJSON_GetObjectItem(root, "authorized");
            cJSON *arr        = cJSON_GetObjectItem(root, "sessions");
            bool   ok         = authorized ? cJSON_IsTrue(authorized) : (arr != NULL);
            if (!ok) {
                auth = KI_QW_AUTH_WAITING;
            } else {
                auth = KI_QW_AUTH_OK;
                /* Fill the published array in place: a tmp[KI_QW_MAX] copy would
                 * add ~5 KB to this thread's small stack. */
                tal_mutex_lock(s_lock);
                for (cJSON *it = arr ? arr->child : NULL; it && n < KI_QW_MAX; it = it->next) {
                    cJSON *id    = cJSON_GetObjectItem(it, "session_id");
                    cJSON *name  = cJSON_GetObjectItem(it, "name");
                    cJSON *agent = cJSON_GetObjectItem(it, "agent_name");
                    cJSON *st    = cJSON_GetObjectItem(it, "status");
                    cJSON *upd   = cJSON_GetObjectItem(it, "updated_at");
                    cJSON *sum   = cJSON_GetObjectItem(it, "summary");
                    if (!cJSON_IsString(id)) {
                        continue;
                    }
                    memset(&s_sessions[n], 0, sizeof(s_sessions[n]));
                    snprintf(s_sessions[n].id, sizeof(s_sessions[n].id), "%s", id->valuestring);
                    snprintf(s_sessions[n].name, sizeof(s_sessions[n].name), "%s",
                             cJSON_IsString(name) ? name->valuestring : id->valuestring);
                    snprintf(s_sessions[n].agent, sizeof(s_sessions[n].agent), "%s",
                             cJSON_IsString(agent) ? agent->valuestring : "");
                    snprintf(s_sessions[n].status, sizeof(s_sessions[n].status), "%s",
                             cJSON_IsString(st) ? st->valuestring : "idle");
                    s_sessions[n].updated_at = cJSON_IsNumber(upd) ? (int64_t)upd->valuedouble : 0;
                    if (cJSON_IsString(sum)) {
                        snprintf(s_sessions[n].summary, sizeof(s_sessions[n].summary), "%s",
                                 sum->valuestring);
                    }
                    n++;
                }
                tal_mutex_unlock(s_lock);
            }
            cJSON_Delete(root);
        }
    }

    tal_mutex_lock(s_lock);
    /* revoked / unknown: the rail must not keep stale sessions */
    s_count = (auth == KI_QW_AUTH_OK) ? n : 0;
    s_auth  = auth;
    if (auth == KI_QW_AUTH_OK || auth == KI_QW_AUTH_WAITING) {
        s_version++;
    }
    tal_mutex_unlock(s_lock);

    tal_free(json);
}

/* ---- questions ---- */

static bool ask_pop(ki_ask_t *out)
{
    if (s_ask_tail == s_ask_head) {
        return false;
    }
    *out       = s_asks[s_ask_tail];
    s_ask_tail = (s_ask_tail + 1) % KI_ASK_N;
    return true;
}

static void push_answer(const char *text, bool ok)
{
    int next = (s_ans_head + 1) % KI_ANS_N;
    if (next == s_ans_tail) {
        return;
    }
    snprintf(s_ans[s_ans_head], KI_ANS_LEN, "%s", text ? text : "");
    s_ans_ok[s_ans_head] = ok;
    s_ans_head = next;
}

/* ---- ask / answer exchange --------------------------------------------
 *
 * 千问办公 tasks take 10-60 s. The BFF answers `/ask` immediately after the
 * prompt is accepted, so the body of that response may still be the PREVIOUS
 * turn (that is exactly the "always one round behind" symptom). The device
 * therefore treats `/ask` as an acknowledgement: it remembers the turn id and
 * polls `/answer` until that specific turn has text. */

#define KI_QW_ANSWER_STEP_MS 2000U
#define KI_QW_ANSWER_WAIT_MS 90000U
#define KI_QW_TURN_LEN       64

typedef struct {
    char answer[KI_ANS_LEN];
    char status[24];
    char turn[KI_QW_TURN_LEN];
    char error[48];
} ki_reply_t;

static ki_reply_t        s_reply;   /* worker thread only */
static ki_ask_t          s_inflight;
static char              s_turn[KI_QW_TURN_LEN];
static uint32_t          s_answer_start;
static uint32_t          s_answer_next;
static uint8_t           s_answer_404;
static volatile uint8_t  s_pending;

static void utf8_trim(char *s)
{
    size_t n = strlen(s);
    /* A truncated multibyte sequence would render as a box in LVGL. */
    while (n > 0 && ((uint8_t)s[n - 1] & 0xC0) == 0x80) {
        s[--n] = '\0';
    }
    if (n > 0 && ((uint8_t)s[n - 1] & 0x80)) {
        s[n - 1] = '\0';
    }
}

static bool status_done(const char *st)
{
    static const char *done[] = {"completed", "complete", "done", "finished",
                                 "success",   "succeeded", "idle", "terminated"};
    if (st == NULL || st[0] == '\0') {
        return true; /* BFF did not tell us: trust a non-empty answer */
    }
    for (size_t i = 0; i < sizeof(done) / sizeof(done[0]); i++) {
        if (strcasecmp(st, done[i]) == 0) {
            return true;
        }
    }
    return false;
}

static bool status_failed(const char *st)
{
    if (st == NULL) {
        return false;
    }
    return strcasecmp(st, "failed") == 0 || strcasecmp(st, "error") == 0 ||
           strcasecmp(st, "cancelled") == 0 || strcasecmp(st, "canceled") == 0 ||
           strcasecmp(st, "timeout") == 0;
}

static void reply_clear(void)
{
    s_reply.answer[0] = '\0';
    s_reply.status[0] = '\0';
    s_reply.error[0]  = '\0';
}

static bool reply_parse(const char *json)
{
    reply_clear();
    if (json == NULL) {
        return false;
    }
    cJSON *root = cJSON_Parse(json);
    if (root == NULL) {
        return false;
    }
    cJSON *a = cJSON_GetObjectItem(root, "answer");
    cJSON *s = cJSON_GetObjectItem(root, "status");
    cJSON *t = cJSON_GetObjectItem(root, "turn_id");
    cJSON *e = cJSON_GetObjectItem(root, "error");
    if (cJSON_IsString(a)) {
        snprintf(s_reply.answer, sizeof(s_reply.answer), "%s", a->valuestring);
        utf8_trim(s_reply.answer);
    }
    if (cJSON_IsString(s)) {
        snprintf(s_reply.status, sizeof(s_reply.status), "%s", s->valuestring);
    }
    if (cJSON_IsString(t) && !s_turn[0]) {
        snprintf(s_turn, sizeof(s_turn), "%s", t->valuestring);
    }
    if (cJSON_IsString(e)) {
        snprintf(s_reply.error, sizeof(s_reply.error), "%s", e->valuestring);
    }
    cJSON_Delete(root);
    return true;
}

static void answer_done(void)
{
    s_pending     = 0;
    s_turn[0]     = '\0';
    s_answer_404  = 0;
    s_answer_start = 0;
}

static void ask_post(const ki_ask_t *a)
{
    char     body[KI_ASK_TEXT + 160];
    char     path[160];
    char     dev[64];
    char    *ans;
    uint16_t code = 0;

    if (direct_active()) {
        direct_ask_post(a);
        return;
    }
    device_id(dev, sizeof(dev));
    snprintf(path, sizeof(path), "/api/device/sessions/%s/ask", a->sid);

    cJSON *root = cJSON_CreateObject();
    if (root == NULL) {
        push_answer(KI_TR("千问办公暂不可用", "Qwen Office unavailable"), false);
        s_pending = 0;
        return;
    }
    cJSON_AddStringToObject(root, "device_id", dev);
    cJSON_AddStringToObject(root, "text", a->text);
    char *js = cJSON_PrintUnformatted(root);
    snprintf(body, sizeof(body), "%s", js ? js : "{}");
    if (js) {
        cJSON_free(js);
    }
    cJSON_Delete(root);

    /* KI_QW_BUF is 8 KB: keep it on the heap, the worker stack is small. */
    ans = tal_malloc(KI_QW_BUF);
    if (ans == NULL) {
        push_answer(KI_TR("千问办公暂不可用", "Qwen Office unavailable"), false);
        s_pending = 0;
        return;
    }
    if (http_call("POST", path, body, ans, KI_QW_BUF, &code) != OPRT_OK) {
        push_answer(KI_TR("千问办公未连接", "Qwen Office offline"), false);
        tal_free(ans);
        s_pending = 0;
        return;
    }
    if (code == 401 || code == 403) {
        push_answer(KI_TR("等待千问授权", "Waiting for Qwen auth"), false);
        tal_free(ans);
        s_pending = 0;
        return;
    }
    if (code != 200) {
        push_answer(KI_TR("千问办公没有返回内容", "Empty response from Qwen"), false);
        tal_free(ans);
        s_pending = 0;
        return;
    }

    reply_parse(ans);
    tal_free(ans);

    PR_NOTICE("ki_qw: ask -> status=%s turn=%s len=%u", s_reply.status,
              s_turn[0] ? s_turn : "-", (unsigned)strlen(s_reply.answer));

    if (s_reply.error[0] && !s_reply.answer[0]) {
        push_answer(s_reply.error, false);
        s_pending = 0;
        return;
    }
    if (s_reply.answer[0] && status_done(s_reply.status)) {
        hist_update(a->sid, a->text, s_reply.answer, false);
        push_answer(s_reply.answer, true);
        s_pending = 0;
        return;
    }
    if (s_turn[0]) {
        /* Accepted, no text yet: poll the turn. */
        hist_update(a->sid, a->text, NULL, true);
        s_answer_start = tal_system_get_millisecond();
        s_answer_next  = s_answer_start + KI_QW_ANSWER_STEP_MS;
        s_answer_404   = 0;
        return;
    }
    if (s_reply.answer[0]) {
        /* BFF without turn ids: this is all we can get. */
        push_answer(s_reply.answer, true);
    } else {
        push_answer(KI_TR("千问办公处理中，请稍后按 K6 刷新", "Processing, press K6 to refresh"), false);
    }
    s_pending = 0;
}

/* One poll of GET /api/device/sessions/{id}/answer. Sets s_pending = 0 when the
 * answer (or a hard failure) has been delivered. */
static void answer_poll(void)
{
    char     path[256];
    char     dev[64];
    char    *buf;
    uint16_t code = 0;

    if (direct_active()) {
        direct_answer_poll();
        return;
    }
    buf = tal_malloc(KI_QW_BUF);
    if (buf == NULL) {
        return;
    }
    device_id(dev, sizeof(dev));
    snprintf(path, sizeof(path), "/api/device/sessions/%s/answer?device_id=%s&turn_id=%s",
             s_inflight.sid, dev, s_turn);

    if (http_call("GET", path, NULL, buf, KI_QW_BUF, &code) != OPRT_OK) {
        tal_free(buf);
        return; /* transient: keep waiting until the deadline */
    }

    if (code == 404 || code == 405) {
        tal_free(buf);
        /* Older BFF without the endpoint: two more tries, then give up. */
        if (++s_answer_404 >= 3) {
            push_answer(KI_TR("千问办公处理中，请稍后按 K6 刷新", "Processing, press K6 to refresh"), false);
            answer_done();
        }
        return;
    }
    if (code == 401 || code == 403) {
        push_answer(KI_TR("等待千问授权", "Waiting for Qwen auth"), false);
        tal_free(buf);
        answer_done();
        return;
    }
    if (code != 200) {
        tal_free(buf);
        return;
    }

    reply_parse(buf);
    tal_free(buf);

    if (s_reply.answer[0]) {
        hist_update(s_inflight.sid, NULL, s_reply.answer, false);
        push_answer(s_reply.answer, true);
        answer_done();
    } else if (status_failed(s_reply.status)) {
        const char *err = s_reply.error[0] ? s_reply.error : KI_TR("千问办公处理失败", "Qwen task failed");
        hist_update(s_inflight.sid, NULL, err, false);
        push_answer(err, false);
        answer_done();
    }
}

/* ==== Direct mode: the device talks to the 千问办公 open platform itself =====
 *
 * After a ONE-TIME hand-over (serial `qwcred ...` or `qwsync` from the LAN BFF)
 * the device keeps {api_base, client_id, client_secret, refresh_token} in KV,
 * refreshes its own access token (the platform rotates refresh tokens, so the
 * new one is written back to KV every time) and calls /v1/session directly over
 * HTTPS. No BFF, no shared LAN. The secrets are in flash, not in the firmware
 * image; see docs/qianwen-direct-mode.md for the trade-offs. */

#define KI_D_API_LEN 96
#define KI_D_CID_LEN 64
#define KI_D_SEC_LEN 96
#define KI_D_RT_LEN  640
#define KI_D_AT_LEN  1600
#define KI_D_BUF     (128 * 1024) /* PSRAM: raw /turns JSON easily exceeds 8 KB */
#define KI_D_LIST    KI_QW_MAX

static void *qw_alloc(size_t n)
{
#if defined(ENABLE_EXT_RAM) && (ENABLE_EXT_RAM == 1)
    return tal_psram_malloc(n);
#else
    return tal_malloc(n);
#endif
}

static void qw_free(void *p)
{
    if (p == NULL) {
        return;
    }
#if defined(ENABLE_EXT_RAM) && (ENABLE_EXT_RAM == 1)
    tal_psram_free(p);
#else
    tal_free(p);
#endif
}

#define KI_D_KV_API "ki_qw_api"
#define KI_D_KV_CID "ki_qw_cid"
#define KI_D_KV_SEC "ki_qw_sec"
#define KI_D_KV_RT  "ki_qw_rt"
#define KI_D_KV_CA  "ki_qw_ca"

static volatile uint8_t s_qw_enabled; /* defined below */

static char     s_d_api[KI_D_API_LEN];
static char     s_d_cid[KI_D_CID_LEN];
static char     s_d_sec[KI_D_SEC_LEN];
static char     s_d_rt[KI_D_RT_LEN];
static char     s_d_at[KI_D_AT_LEN];
static uint32_t s_d_at_deadline; /* tal ms; token usable while now < deadline */
static bool     s_d_at_valid;
static char     s_d_host[64];
static char     s_d_base[64];
static uint16_t s_d_port;
static bool     s_d_tls;
static uint8_t *s_d_ca;
static size_t   s_d_ca_len;
static volatile uint8_t s_d_on;
static volatile uint8_t s_sync_req;
static int64_t  s_asked_at;

static bool direct_active(void)
{
    return s_d_on != 0;
}

static void kv_str(const char *key, char *out, size_t n)
{
    uint8_t *kv = NULL;
    size_t   kn = 0;

    out[0] = '\0';
    if (tal_kv_get(key, &kv, &kn) == OPRT_OK && kv && kn > 0) {
        size_t m = kn < n - 1 ? kn : n - 1;
        memcpy(out, kv, m);
        out[m] = '\0';
    }
    if (kv) {
        tal_kv_free(kv);
    }
}

static void kv_put(const char *key, const char *s)
{
    (void)tal_kv_set(key, (const uint8_t *)s, strlen(s) + 1);
}

static bool parse_base(const char *src, char *host, size_t hn, uint16_t *port, bool *tls, char *base,
                       size_t bn)
{
    const char *u = src;

    if (strncmp(u, "https://", 8) == 0) {
        *tls  = true;
        *port = 443;
        u += 8;
    } else if (strncmp(u, "http://", 7) == 0) {
        *tls  = false;
        *port = 80;
        u += 7;
    } else {
        return false;
    }
    const char *slash = strchr(u, '/');
    size_t      hl    = slash ? (size_t)(slash - u) : strlen(u);
    if (hl == 0 || hl >= hn) {
        return false;
    }
    memcpy(host, u, hl);
    host[hl]    = '\0';
    char *colon = strchr(host, ':');
    if (colon) {
        *colon = '\0';
        *port  = (uint16_t)atoi(colon + 1);
    }
    snprintf(base, bn, "%s", slash ? slash : "");
    size_t l = strlen(base);
    while (l && base[l - 1] == '/') {
        base[--l] = '\0';
    }
    return host[0] != '\0' && *port != 0;
}

/* Loads KV into RAM; true when a complete credential set is present. */
static bool direct_load(void)
{
    uint8_t *ca = NULL;
    size_t   cn = 0;

    s_d_on = 0;
    kv_str(KI_D_KV_API, s_d_api, sizeof(s_d_api));
    kv_str(KI_D_KV_CID, s_d_cid, sizeof(s_d_cid));
    kv_str(KI_D_KV_SEC, s_d_sec, sizeof(s_d_sec));
    kv_str(KI_D_KV_RT, s_d_rt, sizeof(s_d_rt));
    s_d_at_valid = false;
    s_d_at[0]    = '\0';

    if (s_d_ca) {
        tal_free(s_d_ca);
        s_d_ca     = NULL;
        s_d_ca_len = 0;
    }
    if (tal_kv_get(KI_D_KV_CA, &ca, &cn) == OPRT_OK && ca && cn > 0) {
        s_d_ca = tal_malloc(cn + 1);
        if (s_d_ca) {
            memcpy(s_d_ca, ca, cn);
            s_d_ca[cn] = '\0'; /* mbedtls wants the NUL counted for PEM */
            s_d_ca_len = cn + 1;
        }
    }
    if (ca) {
        tal_kv_free(ca);
    }

    if (!s_d_api[0] || !s_d_cid[0] || !s_d_sec[0] || !s_d_rt[0]) {
        return false;
    }
    if (!parse_base(s_d_api, s_d_host, sizeof(s_d_host), &s_d_port, &s_d_tls, s_d_base, sizeof(s_d_base))) {
        PR_ERR("ki_qw: direct api base invalid");
        return false;
    }
    s_d_on = 1;
    PR_NOTICE("ki_qw: DIRECT mode -> %s://%s:%u (ca=%s)", s_d_tls ? "https" : "http", s_d_host,
              (unsigned)s_d_port, s_d_ca ? "kv" : (KI_QIANWEN_INSECURE_TLS ? "none/insecure" : "none"));
    return true;
}

static void direct_clear(void)
{
    (void)tal_kv_del(KI_D_KV_API);
    (void)tal_kv_del(KI_D_KV_CID);
    (void)tal_kv_del(KI_D_KV_SEC);
    (void)tal_kv_del(KI_D_KV_RT);
    (void)tal_kv_del(KI_D_KV_CA);
    s_d_on = 0;
    memset(s_d_sec, 0, sizeof(s_d_sec));
    memset(s_d_rt, 0, sizeof(s_d_rt));
    memset(s_d_at, 0, sizeof(s_d_at));
    s_d_at_valid = false;
}

/* One HTTP exchange against the open platform using coreHTTP directly with a
 * caller-supplied KI_D_BUF (128 KB PSRAM) buffer, bypassing the 8 KB cap in
 * http_client_wrapper.c (which causes HTTPInsufficientMemory on /turns).
 * On success *body points into `buf`, NUL-terminated. */
static int dcall(const char *method, const char *path, const char *ctype, const char *body_in, uint8_t *buf,
                 const char **body, uint16_t *status, bool bearer)
{
    char full[200];
    char *auth    = NULL;
    uint8_t *hbuf = NULL;
    int rt        = OPRT_COM_ERROR;

    *status = 0;
    *body   = "";
    snprintf(full, sizeof(full), "%s%s", s_d_base, path);

    if (bearer) {
        auth = tal_malloc(KI_D_AT_LEN + 16);
        if (auth == NULL) {
            return OPRT_MALLOC_FAILED;
        }
        snprintf(auth, KI_D_AT_LEN + 16, "Bearer %s", s_d_at);
    }

    bool use_tls = s_d_tls && (s_d_ca != NULL || KI_QIANWEN_INSECURE_TLS);
    NetworkContext_t network =
        tuya_transporter_create(use_tls ? TRANSPORT_TYPE_TLS : TRANSPORT_TYPE_TCP, NULL);
    if (network == NULL) {
        rt = OPRT_MALLOC_FAILED;
        goto cleanup_auth;
    }

    if (use_tls) {
        tuya_tls_config_t tls_cfg = {
            .ca_cert      = s_d_ca ? (char *)s_d_ca : NULL,
            .ca_cert_size = s_d_ca ? s_d_ca_len : 0,
            .hostname     = s_d_host,
            .port         = s_d_port ? s_d_port : 443,
            .timeout      = KI_QW_TIMEOUT,
            .mode         = TUYA_TLS_SERVER_CERT_MODE,
            .verify       = (s_d_ca != NULL),
        };
        if (tuya_transporter_ctrl(network, TUYA_TRANSPORTER_SET_TLS_CONFIG, &tls_cfg) != OPRT_OK ||
            tuya_transporter_connect(network, tls_cfg.hostname, tls_cfg.port, tls_cfg.timeout) != OPRT_OK) {
            goto cleanup_net;
        }
    } else {
        if (tuya_transporter_connect(network, s_d_host, s_d_port ? s_d_port : 80, KI_QW_TIMEOUT) != OPRT_OK) {
            goto cleanup_net;
        }
    }

    hbuf = tal_malloc(768);
    if (hbuf == NULL) {
        rt = OPRT_MALLOC_FAILED;
        goto cleanup_net;
    }

    HTTPRequestInfo_t req_info = {
        .pMethod   = method,
        .methodLen = strlen(method),
        .pHost     = s_d_host,
        .hostLen   = strlen(s_d_host),
        .pPath     = full,
        .pathLen   = strlen(full),
    };
    HTTPRequestHeaders_t req_hdrs = {
        .pBuffer   = hbuf,
        .bufferLen = 768,
    };
    HTTPStatus_t hst = HTTPClient_InitializeRequestHeaders(&req_hdrs, &req_info);
    hst |= HTTPClient_AddHeader(&req_hdrs, "Accept", 6, "application/json", 16);
    if (auth) {
        hst |= HTTPClient_AddHeader(&req_hdrs, "Authorization", 13, auth, strlen(auth));
    }
    if (body_in && ctype) {
        hst |= HTTPClient_AddHeader(&req_hdrs, "Content-Type", 12, ctype, strlen(ctype));
    }
    if (hst != HTTPSuccess) {
        PR_ERR("ki_qw: direct header build err=%d", (int)hst);
        goto cleanup_hbuf;
    }

    TransportInterface_t transport = {
        .pNetworkContext = (NetworkContext_t *)&network,
        .recv            = (TransportRecv_t)NetworkTransportRecv,
        .send            = (TransportSend_t)NetworkTransportSend,
    };
    HTTPResponse_t http_resp = {
        .pBuffer   = buf,
        .bufferLen = KI_D_BUF - 1, /* leave 1 byte for trailing NUL */
    };
    hst = HTTPClient_Send(&transport, &req_hdrs, (const uint8_t *)body_in, body_in ? strlen(body_in) : 0,
                          &http_resp, 0);
    if (hst != HTTPSuccess) {
        PR_ERR("ki_qw: direct %s %s err=%s", method, path, HTTPClient_strerror(hst));
        goto cleanup_hbuf;
    }

    *status = http_resp.statusCode;
    if (http_resp.pBody && http_resp.bodyLen > 0) {
        uint8_t *b = (uint8_t *)http_resp.pBody;
        b[http_resp.bodyLen] = '\0';
        *body                = (const char *)b;
    }
    rt = OPRT_OK;

cleanup_hbuf:
    tal_free(hbuf);
cleanup_net:
    tuya_transporter_close(network);
    tuya_transporter_destroy(network);
cleanup_auth:
    if (auth) {
        memset(auth, 0, KI_D_AT_LEN + 16);
        tal_free(auth);
    }
    return rt;
}

static size_t url_enc(const char *in, char *out, size_t n)
{
    static const char hex[] = "0123456789ABCDEF";
    size_t            o     = 0;
    for (; *in && o + 4 < n; in++) {
        uint8_t c = (uint8_t)*in;
        if ((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '-' ||
            c == '_' || c == '.' || c == '~') {
            out[o++] = (char)c;
        } else {
            out[o++] = '%';
            out[o++] = hex[c >> 4];
            out[o++] = hex[c & 15];
        }
    }
    out[o] = '\0';
    return o;
}

/* Returns true when s_d_at is usable. Sets s_auth on hard / soft failure. */
static bool direct_token(bool force)
{
    uint32_t now = tal_system_get_millisecond();

    if (!force && s_d_at_valid && (int32_t)(s_d_at_deadline - now) > 0) {
        return true;
    }
    if (!s_d_on) {
        return false;
    }

    char    *form = tal_malloc(1600);
    uint8_t *buf  = qw_alloc(KI_D_BUF);
    if (form == NULL || buf == NULL) {
        if (form) {
            tal_free(form);
        }
        qw_free(buf);
        return false;
    }
    char enc[KI_D_RT_LEN * 3 + 4];
    size_t o = (size_t)snprintf(form, 1600, "grant_type=refresh_token&client_id=");
    url_enc(s_d_cid, enc, sizeof(enc));
    o += (size_t)snprintf(form + o, 1600 - o, "%s&client_secret=", enc);
    url_enc(s_d_sec, enc, sizeof(enc));
    o += (size_t)snprintf(form + o, 1600 - o, "%s&refresh_token=", enc);
    url_enc(s_d_rt, enc, sizeof(enc));
    snprintf(form + o, 1600 - o, "%s", enc);

    const char *body = "";
    uint16_t    code = 0;
    bool        ok   = false;
    int         rt   = dcall("POST", "/oapi/v1/oauth2/accessToken", "application/x-www-form-urlencoded", form,
                             buf, &body, &code, false);
    memset(form, 0, 1600);
    tal_free(form);

    if (rt != OPRT_OK) {
        s_auth = KI_QW_AUTH_ERROR;
    } else if (code == 200) {
        cJSON *root = cJSON_Parse(body);
        cJSON *at   = root ? cJSON_GetObjectItem(root, "access_token") : NULL;
        cJSON *ex   = root ? cJSON_GetObjectItem(root, "expires_in") : NULL;
        cJSON *nrt  = root ? cJSON_GetObjectItem(root, "refresh_token") : NULL;
        if (cJSON_IsString(at) && strlen(at->valuestring) < sizeof(s_d_at)) {
            snprintf(s_d_at, sizeof(s_d_at), "%s", at->valuestring);
            double life = cJSON_IsNumber(ex) ? ex->valuedouble : 3600;
            if (life < 120) {
                life = 120;
            }
            s_d_at_deadline = tal_system_get_millisecond() + (uint32_t)((life - 60) * 1000);
            s_d_at_valid    = true;
            ok              = true;
            /* Rotation: the old refresh token is dead the moment a new one is
             * issued, so persist it before anything else can fail. */
            if (cJSON_IsString(nrt) && nrt->valuestring[0] && strlen(nrt->valuestring) < sizeof(s_d_rt) &&
                strcmp(nrt->valuestring, s_d_rt) != 0) {
                snprintf(s_d_rt, sizeof(s_d_rt), "%s", nrt->valuestring);
                kv_put(KI_D_KV_RT, s_d_rt);
            }
        }
        if (root) {
            cJSON_Delete(root);
        }
        if (!ok) {
            s_auth = KI_QW_AUTH_ERROR;
        }
    } else if (code == 400 || code == 401 || code == 403) {
        /* invalid_grant / invalid_client / IP not whitelisted: needs a new hand-over. */
        PR_ERR("ki_qw: token refresh rejected (%u): %.120s", (unsigned)code, body);
        s_auth = KI_QW_AUTH_WAITING;
    } else {
        PR_ERR("ki_qw: token refresh http %u", (unsigned)code);
        s_auth = KI_QW_AUTH_ERROR;
    }
    qw_free(buf);
    return ok;
}

/* ---- tolerant field access (same name variants as bff-demo/device.ts) ---- */

static cJSON *jget(cJSON *o, const char *a, const char *b, const char *c, const char *d)
{
    const char *names[4] = {a, b, c, d};
    for (int i = 0; i < 4; i++) {
        if (names[i]) {
            cJSON *v = cJSON_GetObjectItem(o, names[i]);
            if (v && !cJSON_IsNull(v)) {
                return v;
            }
        }
    }
    return NULL;
}

static void jtext(cJSON *v, char *out, size_t n, bool append)
{
    if (!append) {
        out[0] = '\0';
    }
    size_t l = strlen(out);
    if (v == NULL || l + 2 >= n) {
        return;
    }
    if (cJSON_IsString(v)) {
        if (append && l) {
            out[l++] = '\n';
            out[l]   = '\0';
        }
        snprintf(out + l, n - l, "%s", v->valuestring);
    } else if (cJSON_IsArray(v)) {
        for (cJSON *it = v->child; it; it = it->next) {
            if (cJSON_IsString(it)) {
                jtext(it, out, n, true);
            } else if (cJSON_IsObject(it)) {
                jtext(jget(it, "text", "content", "value", "data"), out, n, true);
            }
        }
    } else if (cJSON_IsObject(v)) {
        jtext(jget(v, "text", "content", "value", "data"), out, n, append);
    }
}

static int64_t days_from_civil(int y, int m, int d)
{
    y -= m <= 2;
    int64_t era = (y >= 0 ? y : y - 399) / 400;
    int64_t yoe = y - era * 400;
    int64_t doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    int64_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}

/* epoch seconds from a number (s or ms) or an ISO-8601 string; 0 if unknown. */
static int64_t jtime(cJSON *v)
{
    if (cJSON_IsNumber(v)) {
        double d = v->valuedouble;
        return (int64_t)(d > 1e12 ? d / 1000 : d);
    }
    if (cJSON_IsString(v)) {
        int y, mo, d, h = 0, mi = 0, s = 0;
        if (sscanf(v->valuestring, "%d-%d-%dT%d:%d:%d", &y, &mo, &d, &h, &mi, &s) >= 3) {
            int64_t t  = days_from_civil(y, mo, d) * 86400 + h * 3600 + mi * 60 + s;
            const char *z = strchr(v->valuestring, 'T');
            if (z) {
                const char *sg = strpbrk(z, "+-");
                int oh = 0, om = 0;
                if (sg && sscanf(sg + 1, "%d:%d", &oh, &om) >= 1) {
                    t -= (sg[0] == '+' ? 1 : -1) * (oh * 3600 + om * 60);
                }
            }
            return t;
        }
        double n = atof(v->valuestring);
        return n > 0 ? (int64_t)(n > 1e12 ? n / 1000 : n) : 0;
    }
    return 0;
}

static cJSON *jitems(cJSON *root)
{
    if (cJSON_IsArray(root)) {
        return root;
    }
    cJSON *a = jget(root, "items", "sessions", "turns", "data");
    if (!a) {
        a = jget(root, "results", NULL, NULL, NULL);
    }
    return cJSON_IsArray(a) ? a : NULL;
}

static void direct_poll_sessions(void)
{
    uint8_t *buf = NULL;
    const char *body = "";
    uint16_t code = 0;
    char path[64];
    int  n = 0;
    uint8_t auth = KI_QW_AUTH_ERROR;

    if (!direct_token(false)) {
        goto publish; /* s_auth already set by direct_token */
    }
    buf = qw_alloc(KI_D_BUF);
    if (buf == NULL) {
        return;
    }
    snprintf(path, sizeof(path), "/v1/session/sessions?limit=%d", KI_D_LIST);
    for (int attempt = 0; attempt < 2; attempt++) {
        if (dcall("GET", path, NULL, NULL, buf, &body, &code, true) != OPRT_OK) {
            goto publish;
        }
        if ((code == 401 || code == 403) && attempt == 0 && direct_token(true)) {
            continue; /* access token revoked early: refresh once and retry */
        }
        break;
    }
    if (code == 401 || code == 403) {
        auth = KI_QW_AUTH_WAITING;
    } else if (code == 200) {
        cJSON *root = cJSON_Parse(body);
        cJSON *arr  = root ? jitems(root) : NULL;
        if (arr) {
            auth = KI_QW_AUTH_OK;
            tal_mutex_lock(s_lock);
            for (cJSON *it = arr->child; it && n < KI_QW_MAX; it = it->next) {
                cJSON *id = jget(it, "session_id", "sessionId", "id", NULL);
                if (!cJSON_IsString(id)) {
                    continue;
                }
                cJSON *name  = jget(it, "name", "title", NULL, NULL);
                cJSON *agent = jget(it, "agent_name", "agentName", "agent", "mode");
                cJSON *st    = jget(it, "status", "state", NULL, NULL);
                cJSON *upd   = jget(it, "updated_at", "updatedAt", "created_at", "createdAt");
                cJSON *sum   = jget(it, "summary", "final_message", "finalMessage", "last_message");
                if (!sum) {
                    sum = jget(it, "lastMessage", "latest_message", "latestMessage", "text");
                }
                ki_qw_session_t *s = &s_sessions[n];
                memset(s, 0, sizeof(*s));
                snprintf(s->id, sizeof(s->id), "%s", id->valuestring);
                snprintf(s->name, sizeof(s->name), "%s", cJSON_IsString(name) ? name->valuestring : id->valuestring);
                snprintf(s->agent, sizeof(s->agent), "%s", cJSON_IsString(agent) ? agent->valuestring : "");
                snprintf(s->status, sizeof(s->status), "%s", cJSON_IsString(st) ? st->valuestring : "idle");
                s->updated_at = jtime(upd);
                if (cJSON_IsString(sum)) {
                    snprintf(s->summary, sizeof(s->summary), "%s", sum->valuestring);
                    utf8_trim(s->summary);
                }
                n++;
            }
            tal_mutex_unlock(s_lock);
        }
        if (root) {
            cJSON_Delete(root);
        }
    }

publish:
    qw_free(buf);
    if (s_auth == KI_QW_AUTH_WAITING && auth == KI_QW_AUTH_ERROR && !s_d_at_valid) {
        auth = KI_QW_AUTH_WAITING; /* direct_token() said the grant is dead */
    }
    tal_mutex_lock(s_lock);
    s_count = (auth == KI_QW_AUTH_OK) ? n : 0;
    s_auth  = auth;
    if (auth == KI_QW_AUTH_OK || auth == KI_QW_AUTH_WAITING) {
        s_version++;
    }
    tal_mutex_unlock(s_lock);
}

static void direct_ask_post(const ki_ask_t *a)
{
    uint8_t *buf  = NULL;
    const char *body = "";
    uint16_t code = 0;
    char path[128];

    if (!direct_token(false)) {
        push_answer(s_auth == KI_QW_AUTH_WAITING ? KI_TR("等待千问授权", "Waiting Qwen auth")
                                                 : KI_TR("千问办公未连接", "Qwen offline"),
                    false);
        s_pending = 0;
        return;
    }
    cJSON *root = cJSON_CreateObject();
    buf         = qw_alloc(KI_D_BUF);
    if (root == NULL || buf == NULL) {
        if (root) {
            cJSON_Delete(root);
        }
        qw_free(buf);
        push_answer(KI_TR("千问办公暂不可用", "Qwen Office unavailable"), false);
        s_pending = 0;
        return;
    }
    cJSON_AddStringToObject(root, "text", a->text);
    char *js = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    snprintf(path, sizeof(path), "/v1/session/sessions/%s/prompt", a->sid);
    s_asked_at = tal_time_get_posix();

    int rt = OPRT_COM_ERROR;
    for (int attempt = 0; attempt < 2; attempt++) {
        rt = dcall("POST", path, "application/json", js ? js : "{}", buf, &body, &code, true);
        if (rt == OPRT_OK && (code == 401 || code == 403) && attempt == 0 && direct_token(true)) {
            continue;
        }
        break;
    }
    if (js) {
        cJSON_free(js);
    }
    if (rt != OPRT_OK) {
        push_answer(KI_TR("千问办公未连接", "Qwen offline"), false);
    } else if (code == 401 || code == 403) {
        s_d_at_valid = false; /* next call refreshes */
        push_answer(KI_TR("等待千问授权", "Waiting Qwen auth"), false);
    } else if (code < 200 || code >= 300) {
        char msg[64];
        snprintf(msg, sizeof(msg), KI_TR("千问办公返回 %u", "Qwen HTTP %u"), (unsigned)code);
        push_answer(msg, false);
    } else {
        cJSON *pr = cJSON_Parse(body);
        cJSON *t  = pr ? jget(pr, "turn_id", "turnId", "id", NULL) : NULL;
        /* "-" = accepted but no turn id: answer_poll falls back to the ask time. */
        snprintf(s_turn, sizeof(s_turn), "%s", cJSON_IsString(t) ? t->valuestring : "-");
        if (pr) {
            cJSON_Delete(pr);
        }
        PR_NOTICE("ki_qw: direct ask accepted turn=%s", s_turn);
        hist_update(a->sid, a->text, "", true);
        s_answer_start = tal_system_get_millisecond();
        s_answer_next  = s_answer_start + KI_QW_ANSWER_STEP_MS;
        s_answer_404   = 0;
        qw_free(buf);
        return; /* s_pending stays 1: the worker polls the turn */
    }
    qw_free(buf);
    s_pending = 0;
}

static void direct_answer_poll(void)
{
    uint8_t *buf = qw_alloc(KI_D_BUF);
    const char *body = "";
    uint16_t code = 0;
    char path[128];

    if (buf == NULL) {
        return;
    }
    if (!direct_token(false)) {
        qw_free(buf);
        return; /* transient; the 90 s deadline ends it */
    }
    snprintf(path, sizeof(path), "/v1/session/sessions/%s/turns?limit=12", s_inflight.sid);
    for (int attempt = 0; attempt < 2; attempt++) {
        if (dcall("GET", path, NULL, NULL, buf, &body, &code, true) != OPRT_OK) {
            qw_free(buf);
            return;
        }
        if ((code == 401 || code == 403) && attempt == 0 && direct_token(true)) {
            continue;
        }
        break;
    }
    if (code == 401 || code == 403) {
        s_d_at_valid = false;
        qw_free(buf);
        return;
    }
    if (code != 200) {
        PR_NOTICE("ki_qw: direct poll http %u", (unsigned)code);
        qw_free(buf);
        return;
    }
    cJSON *root = cJSON_Parse(body);
    cJSON *arr  = root ? jitems(root) : NULL;
    cJSON *pick = NULL;
    if (arr) {
        bool by_id = strcmp(s_turn, "-") != 0;
        for (cJSON *it = arr->child; it; it = it->next) {
            cJSON *tid = jget(it, "turn_id", "turnId", "id", NULL);
            if (by_id) {
                if (cJSON_IsString(tid) && strcmp(tid->valuestring, s_turn) == 0) {
                    pick = it;
                    break;
                }
            } else {
                /* No turn id: newest turn that started no earlier than the ask.
                 * Never fall back to "latest" - that is last question's answer. */
                int64_t t = jtime(jget(it, "started_at", "startedAt", "created_at", "createdAt"));
                if (t >= s_asked_at - 2 && (pick == NULL || t >= jtime(jget(pick, "started_at", "startedAt",
                                                                             "created_at", "createdAt")))) {
                    pick = it;
                }
            }
        }
    }
    if (pick) {
        cJSON *st = jget(pick, "status", "state", NULL, NULL);
        reply_clear();
        if (cJSON_IsString(st)) {
            snprintf(s_reply.status, sizeof(s_reply.status), "%s", st->valuestring);
        }
        jtext(jget(pick, "final_message", "finalMessage", "answer", "text"), s_reply.answer,
              sizeof(s_reply.answer), false);
        if (!s_reply.answer[0]) {
            jtext(jget(pick, "content", "message", "summary", NULL), s_reply.answer, sizeof(s_reply.answer),
                  false);
        }
        utf8_trim(s_reply.answer);
        PR_NOTICE("ki_qw: direct poll turn=%s status=%s ans=%u body=%u", s_turn,
                  s_reply.status[0] ? s_reply.status : "-", (unsigned)strlen(s_reply.answer),
                  (unsigned)strlen(body));
        if (s_reply.answer[0] && status_done(s_reply.status)) {
            hist_update(s_inflight.sid, NULL, s_reply.answer, false);
            push_answer(s_reply.answer, true);
            answer_done();
        } else if (status_failed(s_reply.status)) {
            hist_update(s_inflight.sid, NULL, KI_TR("千问办公处理失败", "Qwen task failed"), false);
            push_answer(KI_TR("千问办公处理失败", "Qwen task failed"), false);
            answer_done();
        }
    } else {
        PR_NOTICE("ki_qw: direct poll turn=%s not found yet (body=%u)", s_turn, (unsigned)strlen(body));
    }
    if (root) {
        cJSON_Delete(root);
    }
    qw_free(buf);
}

/* ---- per-session latest turn cache (PSRAM) ---- */

typedef struct {
    char         sid[KI_QW_ID_LEN];
    ki_qw_turn_t turn;
    bool         valid;
} ki_hist_slot_t;

static ki_hist_slot_t   *s_hist;
static volatile uint32_t s_hist_ver;
static char              s_hist_req_sid[KI_QW_ID_LEN];
static volatile uint8_t  s_hist_req;

static void hist_update(const char *sid, const char *q, const char *a, bool running)
{
    if (sid == NULL || !sid[0] || s_lock == NULL) {
        return;
    }
    tal_mutex_lock(s_lock);
    if (s_hist == NULL) {
        s_hist = qw_alloc(sizeof(ki_hist_slot_t) * KI_QW_MAX);
        if (s_hist) {
            memset(s_hist, 0, sizeof(ki_hist_slot_t) * KI_QW_MAX);
        }
    }
    if (s_hist) {
        int slot = -1;
        for (int i = 0; i < KI_QW_MAX; i++) {
            if (s_hist[i].valid && strcmp(s_hist[i].sid, sid) == 0) {
                slot = i;
                break;
            }
            if (!s_hist[i].valid && slot < 0) {
                slot = i;
            }
        }
        if (slot < 0) {
            slot = KI_QW_MAX - 1; /* overwrite oldest tail slot */
        }
        if (!s_hist[slot].valid || strcmp(s_hist[slot].sid, sid) != 0) {
            memset(&s_hist[slot], 0, sizeof(s_hist[slot]));
            snprintf(s_hist[slot].sid, sizeof(s_hist[slot].sid), "%s", sid);
            s_hist[slot].valid = true;
        }
        if (q != NULL && q[0]) {
            snprintf(s_hist[slot].turn.q, sizeof(s_hist[slot].turn.q), "%s", q);
            utf8_trim(s_hist[slot].turn.q);
        }
        if (a != NULL) {
            snprintf(s_hist[slot].turn.a, sizeof(s_hist[slot].turn.a), "%s", a);
            utf8_trim(s_hist[slot].turn.a);
        }
        s_hist[slot].turn.running = running;
        s_hist_ver++;
    }
    tal_mutex_unlock(s_lock);
}

static void direct_fetch_history(const char *sid)
{
    if (!direct_active() || sid == NULL || !sid[0]) {
        return;
    }
    uint8_t    *buf  = qw_alloc(KI_D_BUF);
    const char *body = "";
    uint16_t    code = 0;
    char        path[128];

    if (buf == NULL) {
        return;
    }
    if (!direct_token(false)) {
        qw_free(buf);
        return;
    }
    snprintf(path, sizeof(path), "/v1/session/sessions/%s/turns?limit=12", sid);
    for (int attempt = 0; attempt < 2; attempt++) {
        if (dcall("GET", path, NULL, NULL, buf, &body, &code, true) != OPRT_OK) {
            qw_free(buf);
            return;
        }
        if ((code == 401 || code == 403) && attempt == 0 && direct_token(true)) {
            continue;
        }
        break;
    }
    if (code != 200) {
        PR_NOTICE("ki_qw: hist fetch http %u", (unsigned)code);
        qw_free(buf);
        return;
    }

    cJSON *root = cJSON_Parse(body);
    cJSON *arr  = root ? jitems(root) : NULL;
    cJSON *pick = NULL;
    int64_t best_t = -1;
    if (arr) {
        for (cJSON *it = arr->child; it; it = it->next) {
            int64_t t = jtime(jget(it, "started_at", "startedAt", "created_at", "createdAt"));
            if (pick == NULL || t >= best_t) {
                best_t = t;
                pick   = it;
            }
        }
    }
    if (pick) {
        char *qbuf = tal_malloc(160);
        char *abuf = tal_malloc(KI_ANS_LEN);
        if (qbuf && abuf) {
            qbuf[0] = '\0';
            abuf[0] = '\0';
            cJSON *st = jget(pick, "status", "state", NULL, NULL);
            const char *st_str = cJSON_IsString(st) ? st->valuestring : "";
            cJSON *qv = jget(pick, "prompt", "user_message", "userMessage", "input");
            if (!qv) {
                qv = jget(pick, "question", "request", NULL, NULL);
            }
            if (qv) {
                jtext(qv, qbuf, 160, false);
                utf8_trim(qbuf);
            }
            jtext(jget(pick, "final_message", "finalMessage", "answer", "text"), abuf, KI_ANS_LEN, false);
            if (!abuf[0]) {
                jtext(jget(pick, "content", "message", "summary", NULL), abuf, KI_ANS_LEN, false);
            }
            utf8_trim(abuf);
            bool running = !status_done(st_str) && !status_failed(st_str);
            PR_NOTICE("ki_qw: hist sid=%.8s status=%s q=%u a=%u", sid, st_str[0] ? st_str : "-",
                      (unsigned)strlen(qbuf), (unsigned)strlen(abuf));
            hist_update(sid, qbuf[0] ? qbuf : NULL, abuf, running);
        }
        if (qbuf) {
            tal_free(qbuf);
        }
        if (abuf) {
            tal_free(abuf);
        }
    }
    if (root) {
        cJSON_Delete(root);
    }
    qw_free(buf);
}

/* ---- one-time hand-over ---- */

static bool s_cli_registered;

static void direct_apply(void)
{
    if (direct_load()) {
        s_configured = true;
        s_auth       = KI_QW_AUTH_WAITING;
        s_version++;
    }
}

/* Pull the credentials from the LAN BFF once. Needs BFF mode (URL set) and a
 * BFF that implements GET /api/device/credentials (docs/qianwen-direct-mode.md). */
static void bff_sync(void)
{
    char     path[160];
    char     dev[64];
    char    *buf = tal_malloc(KI_QW_BUF);
    uint16_t code = 0;

    if (buf == NULL) {
        return;
    }
    device_id(dev, sizeof(dev));
    snprintf(path, sizeof(path), "/api/device/credentials?device_id=%s", dev);
    if (http_call("GET", path, NULL, buf, KI_QW_BUF, &code) != OPRT_OK || code != 200) {
        PR_ERR("ki_qw: qwsync failed (http %u): is the BFF reachable and does it expose /api/device/credentials?",
               (unsigned)code);
        tal_free(buf);
        return;
    }
    cJSON *root = cJSON_Parse(buf);
    cJSON *api  = root ? cJSON_GetObjectItem(root, "api_base") : NULL;
    cJSON *cid  = root ? cJSON_GetObjectItem(root, "client_id") : NULL;
    cJSON *sec  = root ? cJSON_GetObjectItem(root, "client_secret") : NULL;
    cJSON *rtk  = root ? cJSON_GetObjectItem(root, "refresh_token") : NULL;
    cJSON *ca   = root ? cJSON_GetObjectItem(root, "ca_pem") : NULL;
    if (cJSON_IsString(api) && cJSON_IsString(cid) && cJSON_IsString(sec) && cJSON_IsString(rtk) &&
        strlen(rtk->valuestring) < KI_D_RT_LEN && strlen(sec->valuestring) < KI_D_SEC_LEN) {
        kv_put(KI_D_KV_API, api->valuestring);
        kv_put(KI_D_KV_CID, cid->valuestring);
        kv_put(KI_D_KV_SEC, sec->valuestring);
        kv_put(KI_D_KV_RT, rtk->valuestring);
        if (cJSON_IsString(ca) && ca->valuestring[0]) {
            (void)tal_kv_set(KI_D_KV_CA, (const uint8_t *)ca->valuestring, strlen(ca->valuestring));
        }
        direct_apply();
        PR_NOTICE("ki_qw: qwsync OK, direct mode %s", s_d_on ? "ON" : "failed");
    } else {
        PR_ERR("ki_qw: qwsync: credentials JSON incomplete");
    }
    if (root) {
        cJSON_Delete(root);
    }
    memset(buf, 0, KI_QW_BUF);
    tal_free(buf);
}

static void ensure_worker(void);

static void cli_qwcred(int argc, char *argv[])
{
    if (argc == 2 && strcmp(argv[1], "clear") == 0) {
        direct_clear();
        tal_cli_echo("qwcred: credentials cleared, back to BFF mode");
        return;
    }
    if (argc >= 5) {
        if (strlen(argv[4]) >= KI_D_RT_LEN || strlen(argv[3]) >= KI_D_SEC_LEN ||
            strlen(argv[2]) >= KI_D_CID_LEN || strlen(argv[1]) >= KI_D_API_LEN) {
            tal_cli_echo("qwcred: argument too long");
            return;
        }
        kv_put(KI_D_KV_API, argv[1]);
        kv_put(KI_D_KV_CID, argv[2]);
        kv_put(KI_D_KV_SEC, argv[3]);
        kv_put(KI_D_KV_RT, argv[4]);
        direct_apply();
        if (s_d_on && s_qw_enabled) {
            ensure_worker();
        }
        tal_cli_echo(s_d_on ? "qwcred: saved, direct mode ON (enable 千问办公 in Settings)"
                            : "qwcred: saved but api_base invalid (need https://host)");
        return;
    }
    tal_cli_echo("usage: qwcred <api_base> <client_id> <client_secret> <refresh_token> | qwcred clear");
    tal_cli_echo(s_d_on ? "state: direct mode ON" : "state: BFF mode (no direct credentials)");
}

static void cli_qwsync(int argc, char *argv[])
{
    (void)argc;
    (void)argv;
    if (!s_configured && !s_url[0]) {
        tal_cli_echo("qwsync: no BFF URL configured");
        return;
    }
    s_sync_req = 1;
    ensure_worker();
    tal_cli_echo("qwsync: requested, watch the log for the result");
}

static const cli_cmd_t s_qw_cli[] = {
    {"qwcred", "set/clear direct 千问 credentials", cli_qwcred},
    {"qwsync", "pull credentials once from the LAN BFF", cli_qwsync},
};

#define KI_QW_KV_ON "ki_qw_on"

static void worker(void *arg)
{
    (void)arg;
    uint32_t last  = 0;
    uint32_t every = (uint32_t)KI_QIANWEN_POLL_S * 1000U;

    for (;;) {
        if (s_sync_req) {
            s_sync_req = 0;
            bff_sync();
        }
        if (!s_qw_enabled) {
            tal_system_sleep(500);
            continue;
        }
        uint32_t now = tal_system_get_millisecond();

        /* Session polling keeps running while an answer is in flight: the home
         * rail must not freeze for the minute a 千问办公 task can take. */
        if (last == 0 || (uint32_t)(now - last) >= every) {
            poll_sessions();
            last = now;
        }

        if (s_pending && s_turn[0]) {
            if ((int32_t)(now - s_answer_next) >= 0) {
                answer_poll();
                s_answer_next = tal_system_get_millisecond() + KI_QW_ANSWER_STEP_MS;
            }
            if (s_pending && (uint32_t)(tal_system_get_millisecond() - s_answer_start) >=
                                 KI_QW_ANSWER_WAIT_MS) {
                push_answer(KI_TR("千问办公还在处理，请稍后按 K6 刷新", "Still running. Press K6 to refresh"),
                            false);
                answer_done();
            }
        }

        if (s_hist_req) {
            char hsid[KI_QW_ID_LEN];
            tal_mutex_lock(s_lock);
            snprintf(hsid, sizeof(hsid), "%s", s_hist_req_sid);
            s_hist_req = 0;
            tal_mutex_unlock(s_lock);
            direct_fetch_history(hsid);
        }

        if (!s_pending) {
            ki_ask_t a;
            if (ask_pop(&a)) {
                s_pending = 1;
                s_turn[0] = '\0';
                s_inflight = a;
                ask_post(&a);
            }
        }
        tal_system_sleep(200);
    }
}


static volatile uint8_t s_worker_started;

static void ensure_worker(void)
{
    THREAD_CFG_T  cfg;
    THREAD_HANDLE th = NULL;

    if (s_worker_started) {
        return;
    }
    if (s_lock == NULL && tal_mutex_create_init(&s_lock) != OPRT_OK) {
        s_auth = KI_QW_AUTH_ERROR;
        return;
    }
    cfg.stackDepth = 12 * 1024;
    cfg.priority   = 4;
    cfg.thrdname   = "ki_qw";
    if (tal_thread_create_and_start(&th, NULL, NULL, worker, NULL, &cfg) != OPRT_OK) {
        PR_ERR("ki_qw: worker thread failed");
        s_auth = KI_QW_AUTH_ERROR;
        return;
    }
    s_worker_started = 1;
}

void ki_qianwen_init(void)
{
    uint8_t *kv = NULL;
    size_t   kn = 0;

    s_qw_enabled = 0; /* Default OFF: Home shows local Todo list. */
    if (tal_kv_get(KI_QW_KV_ON, &kv, &kn) == OPRT_OK && kv && kn >= 1) {
        s_qw_enabled = (kv[0] != 0) ? 1U : 0U;
        tal_kv_free(kv);
    }

    if (!s_cli_registered) {
        s_cli_registered = true;
        (void)tal_cli_cmd_register(s_qw_cli, sizeof(s_qw_cli) / sizeof(s_qw_cli[0]));
    }
    if (direct_load()) {
        /* Direct mode wins over any BFF URL: no LAN dependency. */
        s_configured = true;
        s_auth       = KI_QW_AUTH_WAITING;
        if (s_qw_enabled) {
            ensure_worker();
        }
        (void)url_parse(); /* keep the BFF URL around for qwsync / fallback */
        return;
    }
    if (!url_parse()) {
        PR_NOTICE("ki_qw: BFF URL is empty or invalid, device API disabled");
        s_auth = KI_QW_AUTH_UNCONFIGURED;
        return;
    }
    /* Print the endpoint once: a stale LAN IP is the most common cause of
     * "same Wi-Fi but 千问办公 won't connect". */
    PR_NOTICE("ki_qw: BFF %s://%s:%u%s (enabled=%u)", s_tls ? "https" : "http", s_host,
              (unsigned)s_port, s_base_path, (unsigned)s_qw_enabled);
    s_configured = true;
    s_auth       = KI_QW_AUTH_WAITING;
    if (s_qw_enabled) {
        ensure_worker();
    }
}

bool ki_qianwen_is_enabled(void)
{
    return s_qw_enabled != 0;
}

void ki_qianwen_set_enabled(bool on)
{
    uint8_t v = on ? 1U : 0U;
    s_qw_enabled = v;
    (void)tal_kv_set(KI_QW_KV_ON, &v, 1);
    if (on && s_configured) {
        ensure_worker();
    }
    PR_NOTICE("ki_qw: enabled=%u", (unsigned)v);
}

KI_QW_AUTH_E ki_qianwen_auth_state(void)
{
    if (!s_configured && s_auth == KI_QW_AUTH_UNCONFIGURED) {
        return KI_QW_AUTH_UNCONFIGURED;
    }
    return (KI_QW_AUTH_E)s_auth;
}

const char *ki_qianwen_hint(void)
{
    switch (ki_qianwen_auth_state()) {
    case KI_QW_AUTH_OK:
        return KI_TR("暂无任务", "No tasks");
    case KI_QW_AUTH_WAITING:
        return KI_TR("等待千问授权", "Waiting auth");
    case KI_QW_AUTH_ERROR:
        if (s_d_on) {
            snprintf(s_hint_buf, sizeof(s_hint_buf), KI_TR("未连接\n%s", "Offline\n%s"), s_d_host);
            return s_hint_buf;
        }
        if (s_host[0]) {
            snprintf(s_hint_buf, sizeof(s_hint_buf), KI_TR("未连接\n%s:%u", "Offline\n%s:%u"), s_host,
                     (unsigned)s_port);
            return s_hint_buf;
        }
        return KI_TR("千问办公未连接", "Qwen offline");
    case KI_QW_AUTH_UNCONFIGURED:
    default:
        return KI_TR("未配置千问办公", "Not configured");
    }
}

void ki_qianwen_get_url(char *out, size_t n)
{
    if (out == NULL || n == 0) {
        return;
    }
    snprintf(out, n, "%s", s_url);
}

void ki_qianwen_get_endpoint(char *out, size_t n)
{
    if (out == NULL || n == 0) {
        return;
    }
    if (s_d_on) {
        snprintf(out, n, "%s:%u", s_d_host, (unsigned)s_d_port);
        return;
    }
    if (!s_host[0]) {
        out[0] = '\0';
        return;
    }
    snprintf(out, n, "%s:%u", s_host, (unsigned)s_port);
}

bool ki_qianwen_set_url(const char *url)
{
    char        host_bak[64];
    char        path_bak[64];
    char        url_bak[KI_QW_URL_MAX];
    uint16_t    port_bak;
    bool        tls_bak;
    bool        ok;

    if (url == NULL || !url[0]) {
        return false;
    }

    memcpy(host_bak, s_host, sizeof(host_bak));
    memcpy(path_bak, s_base_path, sizeof(path_bak));
    memcpy(url_bak, s_url, sizeof(url_bak));
    port_bak = s_port;
    tls_bak  = s_tls;

    snprintf(s_url, sizeof(s_url), "%s", url);
    ok = url_parse_str(s_url);
    if (!ok) {
        memcpy(s_host, host_bak, sizeof(s_host));
        memcpy(s_base_path, path_bak, sizeof(s_base_path));
        memcpy(s_url, url_bak, sizeof(s_url));
        s_port = port_bak;
        s_tls  = tls_bak;
        return false;
    }

    (void)tal_kv_set(KI_QW_KV_URL, (const uint8_t *)s_url, strlen(s_url) + 1);
    s_configured = true;
    s_auth       = KI_QW_AUTH_WAITING;
    s_version++;
    ensure_worker();
    PR_NOTICE("ki_qw: BFF set %s://%s:%u%s", s_tls ? "https" : "http", s_host,
              (unsigned)s_port, s_base_path);
    return true;
}

uint32_t ki_qianwen_version(void)
{
    return s_version;
}

int ki_qianwen_sessions(ki_qw_session_t *out, int max)
{
    if (out == NULL || max <= 0 || s_lock == NULL) {
        return 0;
    }
    tal_mutex_lock(s_lock);
    int n = s_count < max ? s_count : max;
    memcpy(out, s_sessions, sizeof(out[0]) * (size_t)n);
    tal_mutex_unlock(s_lock);
    return n;
}

void ki_qianwen_ask(const char *session_id, const char *text, uint16_t len)
{
    if (session_id == NULL || text == NULL || !s_configured) {
        return;
    }
    int next = (s_ask_head + 1) % KI_ASK_N;
    if (next == s_ask_tail) {
        return;
    }
    ki_ask_t *a = &s_asks[s_ask_head];
    snprintf(a->sid, sizeof(a->sid), "%s", session_id);
    a->len = len < KI_ASK_TEXT - 1 ? len : KI_ASK_TEXT - 1;
    memcpy(a->text, text, a->len);
    a->text[a->len] = '\0';
    s_ask_head      = next;
}

void ki_qianwen_ask_latest(const char *text, uint16_t len)
{
    char sid[KI_QW_ID_LEN];

    if (text == NULL || !s_configured || s_lock == NULL) {
        return;
    }
    /* The session list is ordered newest-first by the BFF snapshot. The home
     * screen has no selected task, so route its ASR text to that session. */
    tal_mutex_lock(s_lock);
    snprintf(sid, sizeof(sid), "%s", s_count > 0 ? s_sessions[0].id : "");
    tal_mutex_unlock(s_lock);

    if (!sid[0]) {
        push_answer(KI_TR("千问办公未连接，请先在网页端绑定设备", "Qwen offline, bind device first"), false);
        return;
    }
    ki_qianwen_ask(sid, text, len);
}

bool ki_qianwen_answer_pop(char *out, uint16_t max, bool *ok)
{
    if (s_ans_tail == s_ans_head) {
        return false;
    }
    snprintf(out, max, "%s", s_ans[s_ans_tail]);
    *ok = s_ans_ok[s_ans_tail];
    s_ans_tail = (s_ans_tail + 1) % KI_ANS_N;
    return true;
}

bool ki_qianwen_busy(void)
{
    return s_pending != 0;
}

bool ki_qianwen_session_busy(const char *session_id)
{
    if (!s_pending || session_id == NULL || !session_id[0]) {
        return false;
    }
    return strcmp(s_inflight.sid, session_id) == 0;
}

void ki_qianwen_fetch_history(const char *session_id)
{
    if (session_id == NULL || !session_id[0] || !s_configured || s_lock == NULL) {
        return;
    }
    tal_mutex_lock(s_lock);
    snprintf(s_hist_req_sid, sizeof(s_hist_req_sid), "%s", session_id);
    s_hist_req = 1;
    tal_mutex_unlock(s_lock);
}

bool ki_qianwen_get_history(const char *session_id, ki_qw_turn_t *out)
{
    bool found = false;

    if (session_id == NULL || !session_id[0] || out == NULL || s_lock == NULL) {
        return false;
    }
    tal_mutex_lock(s_lock);
    if (s_hist) {
        for (int i = 0; i < KI_QW_MAX; i++) {
            if (s_hist[i].valid && strcmp(s_hist[i].sid, session_id) == 0) {
                *out  = s_hist[i].turn;
                found = true;
                break;
            }
        }
    }
    tal_mutex_unlock(s_lock);
    return found;
}

uint32_t ki_qianwen_history_version(void)
{
    return s_hist_ver;
}

#endif /* KI_QIANWEN_DEMO */
