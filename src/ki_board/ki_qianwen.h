/**
 * @file ki_qianwen.h
 * @brief 千问办公 device client: session list + questions through the BFF.
 *
 * The device cannot run the OAuth2/PKCE flow (it needs a browser), so the BFF
 * holds the user's 千问办公 token and maps it to this Tuya device id. The wire
 * protocol is documented in docs/qianwen-bff-device-api.md:
 *
 *   GET  {base}/api/device/sessions?device_id=<tuya devid>
 *   POST {base}/api/device/sessions/<session_id>/ask
 *   GET  {base}/api/device/sessions/<session_id>/answer?device_id=..&turn_id=..
 *
 * `/ask` is an acknowledgement: it returns the turn id of THIS question and,
 * when that turn is already finished, its answer. Otherwise the worker polls
 * `/answer` for that turn id (10-60 s tasks). The BFF must never answer an ask
 * with the previous turn's text - that is what made the screen lag one round.
 *
 * Both run on a small worker thread; the UI only ever reads RAM snapshots and
 * drains two queues, so no HTTP call ever blocks the LVGL task.
 */

#ifndef __KI_QIANWEN_H__
#define __KI_QIANWEN_H__

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    KI_QW_AUTH_UNCONFIGURED = 0, /**< no BFF URL compiled in */
    KI_QW_AUTH_WAITING,          /**< BFF reachable, this device is not bound yet */
    KI_QW_AUTH_OK,               /**< session list is real data */
    KI_QW_AUTH_ERROR,            /**< network / protocol failure */
} KI_QW_AUTH_E;

#define KI_QW_NAME_LEN 64
#define KI_QW_ID_LEN   48
#define KI_QW_SUM_LEN  240
/* Answer bubbles are Markdown now (headings, lists, tables): 220 bytes cut a
 * 千问办公 report after ~70 Chinese characters. */
#define KI_ANS_LEN_MAX 1200

typedef struct {
    char    id[KI_QW_ID_LEN];
    char    name[KI_QW_NAME_LEN];
    char    agent[32];
    char    status[16]; /**< starting / running / idle / terminated */
    int64_t updated_at; /**< epoch seconds, 0 when the BFF did not send one */
    char    summary[KI_QW_SUM_LEN]; /**< last result preview, may be empty */
} ki_qw_session_t;

/** Starts the worker thread (or the demo tables, see KI_QIANWEN_DEMO). */
void ki_qianwen_init(void);

/** Master switch in Settings (default OFF: Home shows local Todo list). */
bool ki_qianwen_is_enabled(void);
void ki_qianwen_set_enabled(bool on);

KI_QW_AUTH_E ki_qianwen_auth_state(void);

/** One short Chinese line for the rail's empty state (may include host:port). */
const char *ki_qianwen_hint(void);

/** Current BFF base URL, e.g. "http://192.168.1.102:3000". Empty if unset. */
void ki_qianwen_get_url(char *out, size_t n);

/** Persist a new BFF URL (KV) and reconfigure the client. Returns false if bad. */
bool ki_qianwen_set_url(const char *url);

/** "host:port" for UI (empty when unconfigured). */
void ki_qianwen_get_endpoint(char *out, size_t n);

/** Bumps every time a new session snapshot has been stored. */
uint32_t ki_qianwen_version(void);

/** Copies up to @p max sessions, returns how many were written. */
int ki_qianwen_sessions(ki_qw_session_t *out, int max);

/**
 * Ask the office about one session. Thread-safe, non-blocking: the question is
 * queued for the worker thread. The reply is read back with
 * ki_qianwen_answer_pop() on the LVGL thread.
 */
void ki_qianwen_ask(const char *session_id, const char *text, uint16_t len);

/**
 * Ask the most recently updated session. Used by the home screen (and any
 * non-chat screen) where no task detail has been opened, so the user's ASR
 * text still reaches 千问办公 without picking a session on screen.
 */
void ki_qianwen_ask_latest(const char *text, uint16_t len);

/** Pops the oldest answer; false when the queue is empty. */
bool ki_qianwen_answer_pop(char *out, uint16_t max, bool *ok);

/**
 * True while a question is on the wire or its answer is still being polled.
 * The task screen uses it to keep the "处理中" row alive instead of leaving a
 * dead bubble when the BFF hands the answer back asynchronously.
 */
bool ki_qianwen_busy(void);

/** True while @p session_id has a question currently in flight. */
bool ki_qianwen_session_busy(const char *session_id);

typedef struct {
    char q[160];
    char a[KI_ANS_LEN_MAX];
    bool running;
} ki_qw_turn_t;

/** Ask the worker thread to fetch the latest turn for @p session_id. */
void ki_qianwen_fetch_history(const char *session_id);

/** Copies the cached latest turn for @p session_id; false if none cached yet. */
bool ki_qianwen_get_history(const char *session_id, ki_qw_turn_t *out);

/** Bumps whenever any session's cached turn updates. */
uint32_t ki_qianwen_history_version(void);

#ifdef __cplusplus
}
#endif

#endif /* __KI_QIANWEN_H__ */
