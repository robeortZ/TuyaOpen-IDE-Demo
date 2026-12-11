/**
 * @file ki_qianwen.c
 * @brief 千问办公 device client (see ki_qianwen.h for the protocol).
 *
 * Worker thread: polls the session list and sends queued questions. The LVGL
 * task only reads the latest snapshot and drains the answer queue, so a slow
 * or unreachable BFF can never stall the screen.
 */

#include "ki_qianwen.h"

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

#else /* ---- real BFF client -------------------------------------------- */

#include "tal_api.h"
#include "cJSON.h"
#include "http_client_interface.h"
#include "tuya_iot.h"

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

    device_id(dev, sizeof(dev));
    snprintf(path, sizeof(path), "/api/device/sessions/%s/ask", a->sid);

    cJSON *root = cJSON_CreateObject();
    if (root == NULL) {
        push_answer("千问办公暂不可用", false);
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
        push_answer("千问办公暂不可用", false);
        s_pending = 0;
        return;
    }
    if (http_call("POST", path, body, ans, KI_QW_BUF, &code) != OPRT_OK) {
        push_answer("千问办公未连接", false);
        tal_free(ans);
        s_pending = 0;
        return;
    }
    if (code == 401 || code == 403) {
        push_answer("等待千问授权", false);
        tal_free(ans);
        s_pending = 0;
        return;
    }
    if (code != 200) {
        push_answer("千问办公没有返回内容", false);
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
        push_answer(s_reply.answer, true);
        s_pending = 0;
        return;
    }
    if (s_turn[0]) {
        /* Accepted, no text yet: poll the turn. */
        s_answer_start = tal_system_get_millisecond();
        s_answer_next  = s_answer_start + KI_QW_ANSWER_STEP_MS;
        s_answer_404   = 0;
        return;
    }
    if (s_reply.answer[0]) {
        /* BFF without turn ids: this is all we can get. */
        push_answer(s_reply.answer, true);
    } else {
        push_answer("千问办公处理中，请稍后按 K6 刷新", false);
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
            push_answer("千问办公处理中，请稍后按 K6 刷新", false);
            answer_done();
        }
        return;
    }
    if (code == 401 || code == 403) {
        push_answer("等待千问授权", false);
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
        push_answer(s_reply.answer, true);
        answer_done();
    } else if (status_failed(s_reply.status)) {
        push_answer(s_reply.error[0] ? s_reply.error : "千问办公处理失败", false);
        answer_done();
    }
}

#define KI_QW_KV_ON "ki_qw_on"
static volatile uint8_t s_qw_enabled;

static void worker(void *arg)
{
    (void)arg;
    uint32_t last  = 0;
    uint32_t every = (uint32_t)KI_QIANWEN_POLL_S * 1000U;

    for (;;) {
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
                push_answer("千问办公还在处理，请稍后按 K6 刷新", false);
                answer_done();
            }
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
    cfg.psram_mode = 1;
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
        return "暂无任务";
    case KI_QW_AUTH_WAITING:
        return "等待千问授权";
    case KI_QW_AUTH_ERROR:
        if (s_host[0]) {
            snprintf(s_hint_buf, sizeof(s_hint_buf), "未连接\n%s:%u", s_host, (unsigned)s_port);
            return s_hint_buf;
        }
        return "千问办公未连接";
    case KI_QW_AUTH_UNCONFIGURED:
    default:
        return "未配置千问办公";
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
        push_answer("千问办公未连接，请先在网页端绑定设备", false);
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

#endif /* KI_QIANWEN_DEMO */
