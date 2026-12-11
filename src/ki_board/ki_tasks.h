/**
 * @file ki_tasks.h
 * @brief 千问办公 sessions shown in the home task rail.
 *
 * The data comes from the BFF through ki_qianwen (GET /api/device/sessions).
 * Nothing is fabricated here: until the BFF reports that this device is bound
 * to a 千问办公 account the rail shows the authorization hint and no rows.
 */

#ifndef __KI_TASKS_H__
#define __KI_TASKS_H__

#include <stdbool.h>
#include <stdint.h>

#include "ki_qianwen.h"

#ifdef __cplusplus
extern "C" {
#endif

/** The rail shows five rows at a time; more sessions scroll. */
#define KI_TASK_VISIBLE 5
/** Upper bound on the sessions kept from one BFF poll. */
#define KI_TASK_MAX 12

typedef enum {
    KI_TASK_RUNNING = 0,
    KI_TASK_DONE,
} KI_TASK_STATE_E;

typedef struct {
    char    id[KI_QW_ID_LEN];     /**< session_id */
    char    name[KI_QW_NAME_LEN]; /**< session name */
    char    agent[32];            /**< agent_name */
    char    time[16];             /**< relative updated_at, e.g. "2 分钟前" */
    char    summary[KI_QW_SUM_LEN]; /**< last result preview */
    uint8_t state;                /**< KI_TASK_STATE_E */
    bool    unread;               /**< finished since we last looked: green dot */
} ki_task_t;

/** Starts the BFF client. */
void ki_tasks_init(void);

/** Pulls a new snapshot when the client published one; call from the UI timer. */
void ki_tasks_refresh(void);

/** Authorization state of the 千问办公 account behind the BFF. */
KI_QW_AUTH_E ki_tasks_auth(void);

/** One short line for the rail when there is nothing to show. */
const char *ki_tasks_hint(void);

int              ki_tasks_count(void);
const ki_task_t *ki_tasks_get(int index);

/** Number of finished sessions not opened yet (the rail badge). */
int ki_tasks_unread_count(void);

/** Open a session: marks it read, returns true if a green dot was cleared. */
bool ki_tasks_open(int index);

#ifdef __cplusplus
}
#endif

#endif /* __KI_TASKS_H__ */
