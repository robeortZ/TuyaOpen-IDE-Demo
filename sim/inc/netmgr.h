/* Minimal netmgr stub for the host UI harness. */
#ifndef __NETMGR_H__
#define __NETMGR_H__

typedef enum {
    NETMGR_LINK_DOWN = 0,
    NETMGR_LINK_UP,
} netmgr_status_e;

#define NETCONN_AUTO 0
#define NETCONN_CMD_STATUS 0

int netmgr_conn_get(int conn, int cmd, void *out);

#endif
