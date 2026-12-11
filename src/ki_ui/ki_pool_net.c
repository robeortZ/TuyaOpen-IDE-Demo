/**
 * @file ki_pool_net.c
 * @brief Host-authoritative UDP snapshots. Guest input is unicast back.
 */

#include "ki_pool_net.h"

#include <stdio.h>
#include <string.h>

#include "tal_api.h"
#include "tal_network.h"
#include "tal_wifi.h"
#if defined(ENABLE_WIFI) && (ENABLE_WIFI == 1)
#include "netmgr.h"
#include "netconn_wifi.h"
#endif

#define POOL_PORT 28765
#define POOL_MAGIC 0xB8
#define JOIN_RETRY_MS 300U
#define JOIN_TIMEOUT_MS 8000U
#define JOIN_AP_TIMEOUT_MS 15000U

#define POOL_AP_PREFIX "KI-POOL-"
#define POOL_AP_PASS   "kipool88"
#define POOL_AP_IP     "192.168.4.1"
#define POOL_AP_MASK   "255.255.255.0"
#define POOL_AP_GW     "192.168.4.1"

#define PKT_BEACON 1
#define PKT_JOIN   2
#define PKT_WELCOME 3
#define PKT_INPUT  4
#define PKT_STATE  5
#define PKT_SEEK   6

typedef struct __attribute__((packed)) {
    uint8_t magic;
    uint8_t type;
    uint8_t seq;
    uint8_t flags;
    uint16_t room;
    uint32_t token;
} pool_pkt_hdr_t;

typedef struct __attribute__((packed)) {
    pool_pkt_hdr_t h;
    int16_t angle10;
    int16_t power;
    int16_t place_x;
    int16_t place_y;
} pool_pkt_input_t;

typedef struct __attribute__((packed)) {
    pool_pkt_hdr_t h;
    uint8_t phase;
    uint8_t turn;
    int8_t group0;
    int8_t group1;
    int8_t winner;
    uint8_t sfx;
    int16_t angle10;
    int16_t power;
    int16_t x[POOL_BALLS];
    int16_t y[POOL_BALLS];
    int16_t vx[POOL_BALLS];
    int16_t vy[POOL_BALLS];
} pool_pkt_state_t;

static int s_fd = -1;
static int s_hosting;
static uint16_t s_room;
static uint32_t s_token;
static uint32_t s_peer;
static uint16_t s_peer_port;
static uint32_t s_peer_token;
static int s_peer_ok;
static uint8_t s_seq;
static uint32_t s_beacon_ms;
static uint32_t s_local_ip;
static uint32_t s_bcast;
static char s_ip_str[16] = "0.0.0.0";
static int s_send_logged;

static struct {
    pool_join_status_t status;
    uint32_t addr;
    uint16_t port;
    uint16_t room;
    uint32_t token;
    uint32_t started;
    uint32_t last_send;
    uint32_t timeout_ms;
    int welcomed;
    int via_ap;
} s_join;

static uint16_t s_found_room[POOL_NET_ROOMS];
static uint32_t s_found_addr[POOL_NET_ROOMS];
static uint16_t s_found_port[POOL_NET_ROOMS];
static uint32_t s_found_token[POOL_NET_ROOMS];
static uint32_t s_found_ms[POOL_NET_ROOMS];
static uint8_t  s_found_is_ap[POOL_NET_ROOMS];
static char     s_found_ssid[POOL_NET_ROOMS][WIFI_SSID_LEN + 1];
static int s_found_n;

/* SoftAP + AP-scan direct P2P state. */
static int         s_ap_active;
static WF_WK_MD_E  s_prev_mode = WWM_STATION;
static char        s_ap_ssid[WIFI_SSID_LEN + 1];
static int         s_sta_swapped;
static int         s_netmgr_paused;
#if defined(ENABLE_WIFI) && (ENABLE_WIFI == 1)
static netconn_wifi_info_t s_saved_wifi;
#endif

static volatile uint8_t s_worker_started;
static volatile uint8_t s_want_ap_scan;
static volatile uint8_t s_want_ap_conn;
static volatile uint8_t s_ap_conn_ready;
static volatile uint8_t s_ap_conn_fail;
static char             s_conn_ssid[WIFI_SSID_LEN + 1];
static MUTEX_HANDLE     s_ap_lock;

typedef struct {
    uint16_t room;
    char     ssid[WIFI_SSID_LEN + 1];
} pool_ap_entry_t;
static pool_ap_entry_t s_ap_list[POOL_NET_ROOMS];
static int             s_ap_list_n;
static uint32_t        s_ap_list_ver;
static uint32_t        s_ap_seen_ver;

static int s_have_state;
static int s_have_input;
static int s_shoot_latch;
static int s_place_latch;
static uint8_t s_sfx_acc;
static pool_pkt_state_t s_state_pkt;
static pool_pkt_input_t s_input_pkt;

static int16_t f2i(float v)
{
    if (v > 32000.0f) {
        return 32000;
    }
    if (v < -32000.0f) {
        return -32000;
    }
    return (int16_t)(v + (v >= 0 ? 0.5f : -0.5f));
}

static void remember_room_ex(uint16_t room, uint32_t addr, uint16_t port, uint32_t token,
                             uint8_t is_ap, const char *ssid, uint32_t now)
{
    int slot = -1;
    for (int i = 0; i < s_found_n; i++) {
        if (is_ap && s_found_is_ap[i] && s_found_room[i] == room) {
            slot = i;
            break;
        }
        if (!is_ap && !s_found_is_ap[i] && s_found_addr[i] == addr &&
            s_found_port[i] == port && s_found_token[i] == token) {
            slot = i;
            break;
        }
    }
    if (slot < 0) {
        if (s_found_n >= POOL_NET_ROOMS) {
            slot = 0;
        } else {
            slot = s_found_n++;
        }
    }
    s_found_room[slot] = room;
    s_found_addr[slot] = addr;
    s_found_port[slot] = port;
    s_found_token[slot] = token;
    s_found_ms[slot] = now;
    s_found_is_ap[slot] = is_ap;
    if (ssid) {
        snprintf(s_found_ssid[slot], sizeof(s_found_ssid[slot]), "%s", ssid);
    } else {
        s_found_ssid[slot][0] = '\0';
    }
}

static void remember_room(uint16_t room, uint32_t addr, uint16_t port, uint32_t token, uint32_t now)
{
    remember_room_ex(room, addr, port, token, 0, NULL, now);
}

static void pause_netmgr_wifi(void)
{
#if defined(ENABLE_WIFI) && (ENABLE_WIFI == 1)
    if (!s_netmgr_paused) {
        memset(&s_saved_wifi, 0, sizeof(s_saved_wifi));
        (void)netmgr_conn_get(NETCONN_WIFI, NETCONN_CMD_SSID_PSWD, &s_saved_wifi);
        /* Stop netconn_wifi auto-reconnect so it won't force WWM_STATION and kill our SoftAP/P2P. */
        (void)netmgr_conn_set(NETCONN_WIFI, NETCONN_CMD_CLOSE, NULL);
        s_netmgr_paused = 1;
        tal_system_sleep(250);
    }
#endif
}

static void restore_netmgr_wifi(void)
{
#if defined(ENABLE_WIFI) && (ENABLE_WIFI == 1)
    if (s_netmgr_paused) {
        s_netmgr_paused = 0;
        if (s_saved_wifi.ssid[0] != '\0') {
            PR_NOTICE("pool p2p: restoring Wi-Fi %s via netmgr", s_saved_wifi.ssid);
            (void)netmgr_conn_set(NETCONN_WIFI, NETCONN_CMD_SSID_PSWD, &s_saved_wifi);
        }
    }
#endif
}

static void pool_wifi_worker(void *arg)
{
    (void)arg;
    uint32_t last_scan = 0;
    for (;;) {
        if (s_want_ap_conn) {
            char target[WIFI_SSID_LEN + 1];
            if (s_ap_lock) {
                tal_mutex_lock(s_ap_lock);
                snprintf(target, sizeof(target), "%s", s_conn_ssid);
                tal_mutex_unlock(s_ap_lock);
            } else {
                snprintf(target, sizeof(target), "%s", s_conn_ssid);
            }

            pause_netmgr_wifi();
            WF_WK_MD_E cur_mode = WWM_STATION;
            (void)tal_wifi_get_work_mode(&cur_mode);
            if (cur_mode != WWM_STATION) {
                (void)tal_wifi_set_work_mode(WWM_STATION);
            }
            (void)tal_wifi_station_disconnect();
            tal_system_sleep(100);
            PR_NOTICE("pool p2p: connecting AP %s", target);
            OPERATE_RET rt = tal_wifi_station_connect((int8_t *)target, (int8_t *)POOL_AP_PASS);
            s_sta_swapped = 1;
            int got_ip = 0;
            if (rt == OPRT_OK) {
                for (int i = 0; i < 55 && s_want_ap_conn; i++) {
                    WF_STATION_STAT_E st = WSS_IDLE;
                    if (tal_wifi_station_get_status(&st) == OPRT_OK && st == WSS_GOT_IP) {
                        got_ip = 1;
                        break;
                    }
                    tal_system_sleep(200);
                }
            }
            if (s_want_ap_conn) {
                s_want_ap_conn = 0;
                if (got_ip) {
                    PR_NOTICE("pool p2p: connected AP %s, got IP", target);
                    s_ap_conn_ready = 1;
                } else {
                    PR_WARN("pool p2p: connect AP %s failed/timeout", target);
                    s_ap_conn_fail = 1;
                }
            }
            continue;
        }

        if (s_want_ap_scan) {
            uint32_t now = tal_system_get_millisecond();
            if (last_scan == 0 || (uint32_t)(now - last_scan) >= 3000U) {
                last_scan = now;
                AP_IF_S *aps = NULL;
                uint32_t num = 0;
                if (tal_wifi_all_ap_scan(&aps, &num) == OPRT_OK && aps != NULL) {
                    pool_ap_entry_t tmp[POOL_NET_ROOMS];
                    int cnt = 0;
                    size_t plen = strlen(POOL_AP_PREFIX);
                    for (uint32_t i = 0; i < num && cnt < POOL_NET_ROOMS; i++) {
                        const char *ss = (const char *)aps[i].ssid;
                        if (strncmp(ss, POOL_AP_PREFIX, plen) == 0) {
                            unsigned r = 0;
                            if (sscanf(ss + plen, "%u", &r) == 1 && r >= 1000 && r <= 9999) {
                                tmp[cnt].room = (uint16_t)r;
                                snprintf(tmp[cnt].ssid, sizeof(tmp[cnt].ssid), "%s", ss);
                                PR_NOTICE("pool p2p: scan found %s (room %u)", ss, r);
                                cnt++;
                            }
                        }
                    }
                    tal_wifi_release_ap(aps);
                    if (s_ap_lock) {
                        tal_mutex_lock(s_ap_lock);
                        s_ap_list_n = cnt;
                        if (cnt > 0) {
                            memcpy(s_ap_list, tmp, sizeof(pool_ap_entry_t) * (size_t)cnt);
                        }
                        s_ap_list_ver++;
                        tal_mutex_unlock(s_ap_lock);
                    }
                }
            }
        } else {
            last_scan = 0;
        }
        tal_system_sleep(120);
    }
}

static void ensure_wifi_worker(void)
{
    if (s_worker_started) {
        return;
    }
    if (s_ap_lock == NULL) {
        (void)tal_mutex_create_init(&s_ap_lock);
    }
    THREAD_CFG_T cfg;
    THREAD_HANDLE th = NULL;
    cfg.stackDepth = 4096;
    cfg.priority   = 4;
    cfg.thrdname   = "ki_pool_wf";
    cfg.psram_mode = 1;
    if (tal_thread_create_and_start(&th, NULL, NULL, pool_wifi_worker, NULL, &cfg) == OPRT_OK) {
        s_worker_started = 1;
    }
}

static int open_sock(void)
{
    if (s_fd >= 0) {
        return 0;
    }
    s_fd = tal_net_socket_create(PROTOCOL_UDP);
    if (s_fd < 0) {
        return -1;
    }
    (void)tal_net_set_reuse(s_fd);
    (void)tal_net_set_broadcast(s_fd);
    if (tal_net_set_block(s_fd, FALSE) != OPRT_OK) {
        PR_ERR("pool udp set nonblocking failed");
        tal_net_close(s_fd);
        s_fd = -1;
        return -1;
    }
    if (tal_net_bind(s_fd, tal_net_str2addr("0.0.0.0"), POOL_PORT) != 0) {
        PR_ERR("pool udp bind %u fail errno %d", POOL_PORT, tal_net_get_errno());
        tal_net_close(s_fd);
        s_fd = -1;
        return -1;
    }
    return 0;
}

static void refresh_local(void)
{
    NW_IP_S ip;
    memset(&ip, 0, sizeof(ip));
    s_local_ip = 0;
    s_bcast = 0;
    if (s_ap_active) {
        if (tal_wifi_get_ip(WF_AP, &ip) != OPRT_OK || ip.ip[0] == '\0') {
            snprintf(ip.ip, sizeof(ip.ip), "%s", POOL_AP_IP);
            snprintf(ip.mask, sizeof(ip.mask), "%s", POOL_AP_MASK);
        }
    } else if (tal_wifi_get_ip(WF_STATION, &ip) != OPRT_OK || ip.ip[0] == '\0') {
        strcpy(s_ip_str, "0.0.0.0");
        return;
    }
    s_local_ip = tal_net_str2addr(ip.ip);
    if (ip.mask[0] != '\0') {
        TUYA_IP_ADDR_T mask = tal_net_str2addr(ip.mask);
        if (mask != 0 && mask != TY_IPADDR_BROADCAST) {
            s_bcast = s_local_ip | ~mask;
        }
    }
    snprintf(s_ip_str, sizeof(s_ip_str), "%s", ip.ip);
}

void ki_pool_net_close(void)
{
    s_want_ap_scan = 0;
    s_want_ap_conn = 0;
    s_ap_conn_ready = 0;
    s_ap_conn_fail = 0;

    if (s_fd >= 0) {
        tal_net_close(s_fd);
        s_fd = -1;
    }
    if (s_ap_active) {
        (void)tal_wifi_ap_stop();
        (void)tal_wifi_set_work_mode(WWM_STATION);
        s_ap_active = 0;
        s_ap_ssid[0] = '\0';
        PR_NOTICE("pool p2p: SoftAP stopped");
    }
    if (s_sta_swapped) {
        (void)tal_wifi_station_disconnect();
        s_sta_swapped = 0;
    }
    restore_netmgr_wifi();
    s_hosting = 0;
    s_peer_ok = 0;
    s_peer = 0;
    s_peer_token = 0;
    ki_pool_net_cancel_join();
    s_found_n = 0;
    s_have_state = 0;
    s_have_input = 0;
    s_shoot_latch = 0;
    s_place_latch = 0;
    s_sfx_acc = 0;
}

int ki_pool_net_host(uint16_t room)
{
    ki_pool_net_close();

    /* Pause netconn_wifi auto-reconnect first, then start pure SoftAP so
     * Tuya netmgr will not switch back to WWM_STATION and tear down the AP. */
    pause_netmgr_wifi();
    s_prev_mode = WWM_STATION;
    (void)tal_wifi_get_work_mode(&s_prev_mode);
    (void)tal_wifi_set_work_mode(WWM_SOFTAP);

    WF_AP_CFG_IF_S ap;
    memset(&ap, 0, sizeof(ap));
    snprintf(s_ap_ssid, sizeof(s_ap_ssid), "%s%04u", POOL_AP_PREFIX, (unsigned)room);
    snprintf((char *)ap.ssid, sizeof(ap.ssid), "%s", s_ap_ssid);
    ap.s_len = (uint8_t)strlen(s_ap_ssid);
    snprintf((char *)ap.passwd, sizeof(ap.passwd), "%s", POOL_AP_PASS);
    ap.p_len = (uint8_t)strlen(POOL_AP_PASS);
    ap.chan = 6;
    ap.md = WAAM_WPA2_PSK;
    ap.ssid_hidden = 0;
    ap.max_conn = 2;
    ap.ms_interval = 100;
    snprintf(ap.ip.ip, sizeof(ap.ip.ip), "%s", POOL_AP_IP);
    snprintf(ap.ip.mask, sizeof(ap.ip.mask), "%s", POOL_AP_MASK);
    snprintf(ap.ip.gw, sizeof(ap.ip.gw), "%s", POOL_AP_GW);

    if (tal_wifi_ap_start(&ap) == OPRT_OK) {
        s_ap_active = 1;
        PR_NOTICE("pool p2p: SoftAP started SSID=%s ip=%s", s_ap_ssid, POOL_AP_IP);
    } else {
        s_ap_ssid[0] = '\0';
        PR_WARN("pool p2p: SoftAP start failed, falling back to LAN only");
    }

    if (open_sock() != 0) {
        ki_pool_net_close();
        return -1;
    }
    s_hosting = 1;
    s_room = room;
    s_token = tal_system_get_millisecond() ^ (room * 2654435761u);
    if (s_token == 0) {
        s_token = 1;
    }
    s_beacon_ms = 0;
    s_send_logged = 0;
    refresh_local();
    PR_NOTICE("pool host room %u ip %s", (unsigned)room, s_ip_str);
    return 0;
}

int ki_pool_net_scan(void)
{
    ki_pool_net_close();
    (void)open_sock(); /* may still work if LAN is up; AP scan works even offline */
    s_hosting = 0;
    s_token = tal_system_get_millisecond() | 1u;
    s_beacon_ms = 0;
    s_send_logged = 0;
    refresh_local();
    ensure_wifi_worker();
    if (s_ap_lock) {
        tal_mutex_lock(s_ap_lock);
        s_ap_list_n = 0;
        s_ap_seen_ver = s_ap_list_ver;
        tal_mutex_unlock(s_ap_lock);
    }
    s_want_ap_scan = 1;
    PR_NOTICE("pool scan ip %s (LAN + AP scan)", s_ip_str);
    return 0;
}

static void send_to(const void *buf, uint32_t len, uint32_t addr, uint16_t port)
{
    int n;
    if (s_fd < 0 || addr == 0) {
        return;
    }
    n = tal_net_send_to(s_fd, buf, len, addr, port);
    if (n < (int)len && !s_send_logged) {
        s_send_logged = 1;
        PR_NOTICE("pool udp send fail %d errno %d", n, tal_net_get_errno());
    }
}

static void send_both(const void *buf, uint32_t len)
{
    send_to(buf, len, TY_IPADDR_BROADCAST, POOL_PORT);
    if (s_bcast != 0 && s_bcast != TY_IPADDR_BROADCAST) {
        send_to(buf, len, s_bcast, POOL_PORT);
    }
}

static void send_beacon_to(uint32_t addr, uint16_t port)
{
    pool_pkt_hdr_t pkt;
    memset(&pkt, 0, sizeof(pkt));
    pkt.magic = POOL_MAGIC;
    pkt.type = PKT_BEACON;
    pkt.room = s_room;
    pkt.token = s_token;
    send_to(&pkt, sizeof(pkt), addr, port ? port : POOL_PORT);
}

static void send_beacon(void)
{
    pool_pkt_hdr_t pkt;
    memset(&pkt, 0, sizeof(pkt));
    pkt.magic = POOL_MAGIC;
    pkt.type = PKT_BEACON;
    pkt.room = s_room;
    pkt.token = s_token;
    send_both(&pkt, sizeof(pkt));
}

static void send_seek(void)
{
    pool_pkt_hdr_t pkt;
    memset(&pkt, 0, sizeof(pkt));
    pkt.magic = POOL_MAGIC;
    pkt.type = PKT_SEEK;
    pkt.token = s_token;
    send_both(&pkt, sizeof(pkt));
    /* Always also probe the SoftAP host IP 192.168.4.1 directly. */
    uint32_t ap_ip = tal_net_str2addr(POOL_AP_IP);
    if (ap_ip != 0 && ap_ip != s_local_ip) {
        send_to(&pkt, sizeof(pkt), ap_ip, POOL_PORT);
    }
}

static void poll_join(uint32_t now_ms)
{
    if (s_join.status != POOL_JOIN_WAITING) {
        return;
    }
    uint32_t limit = s_join.timeout_ms ? s_join.timeout_ms : JOIN_TIMEOUT_MS;
    if ((uint32_t)(now_ms - s_join.started) >= limit) {
        s_join.status = POOL_JOIN_TIMEOUT;
        s_want_ap_conn = 0;
        PR_NOTICE("pool join timeout room %u welcome %d", (unsigned)s_join.room, s_join.welcomed);
        return;
    }
    if (s_join.via_ap && s_join.addr == 0) {
        /* Still waiting for STA to associate with host's SoftAP and get DHCP IP. */
        return;
    }
    if ((uint32_t)(now_ms - s_join.last_send) >= JOIN_RETRY_MS) {
        pool_pkt_hdr_t pkt = {
            .magic = POOL_MAGIC, .type = s_join.room ? PKT_JOIN : PKT_SEEK, .room = s_join.room, .token = s_token,
        };
        s_join.last_send = now_ms;
        send_to(&pkt, sizeof(pkt), s_join.addr, s_join.port);
    }
}

void ki_pool_net_poll(uint32_t now_ms)
{
    uint8_t buf[sizeof(pool_pkt_state_t) + 8];

    /* Merge newly scanned SoftAP rooms from the background worker. */
    if (!s_hosting && !s_peer_ok && s_ap_lock) {
        tal_mutex_lock(s_ap_lock);
        if (s_ap_list_ver != s_ap_seen_ver) {
            s_ap_seen_ver = s_ap_list_ver;
            for (int i = 0; i < s_ap_list_n; i++) {
                remember_room_ex(s_ap_list[i].room, 0, POOL_PORT, 0, 1, s_ap_list[i].ssid, now_ms);
            }
        }
        tal_mutex_unlock(s_ap_lock);
    }

    /* Check if background SoftAP connection finished. */
    if (s_ap_conn_ready) {
        s_ap_conn_ready = 0;
        if (s_join.status == POOL_JOIN_WAITING && s_join.via_ap) {
            (void)open_sock();
            refresh_local();
            s_join.addr = tal_net_str2addr(POOL_AP_IP);
            s_join.port = POOL_PORT;
            s_join.room = 0; /* probe host beacon first to obtain token & room */
            s_join.last_send = now_ms - JOIN_RETRY_MS;
            PR_NOTICE("pool p2p: probing host %s", POOL_AP_IP);
        }
    }
    if (s_ap_conn_fail) {
        s_ap_conn_fail = 0;
        if (s_join.status == POOL_JOIN_WAITING && s_join.via_ap) {
            s_join.status = POOL_JOIN_TIMEOUT;
        }
    }

    if (s_fd < 0) {
        poll_join(now_ms);
        return;
    }
    if (!s_peer_ok && (s_beacon_ms == 0 || (uint32_t)(now_ms - s_beacon_ms) >= 400U)) {
        s_beacon_ms = now_ms;
        refresh_local();
        if (s_hosting) {
            send_beacon();
        } else if (s_join.status != POOL_JOIN_WAITING) {
            send_seek();
        }
    }

    for (int n = 0; n < 6; n++) {
        TUYA_IP_ADDR_T addr = 0;
        uint16_t port = 0;
        int got = tal_net_recvfrom(s_fd, buf, sizeof(buf), &addr, &port);
        if (got <= 0) {
            break;
        }
        if (got < (int)sizeof(pool_pkt_hdr_t)) {
            continue;
        }
        pool_pkt_hdr_t *h = (pool_pkt_hdr_t *)buf;
        if (h->magic != POOL_MAGIC) {
            continue;
        }
        if (s_local_ip != 0 && addr == s_local_ip) {
            continue;
        }
        if (port == 0) {
            continue;
        }
        int from_join_target = s_join.status == POOL_JOIN_WAITING && addr == s_join.addr && port == s_join.port;
        if (h->type == PKT_BEACON && !s_hosting && !s_peer_ok && h->token != 0 && h->room >= 1000 && h->room <= 9999) {
            if (from_join_target && s_join.room == 0) {
                s_join.room = h->room;
                s_join.token = h->token;
                s_join.last_send = now_ms - JOIN_RETRY_MS;
                PR_NOTICE("pool direct found room %u", (unsigned)h->room);
            }
            int known = 0;
            for (int i = 0; i < s_found_n; i++) {
                if (s_found_addr[i] == addr && s_found_port[i] == port && s_found_token[i] == h->token) {
                    known = 1;
                    break;
                }
            }
            remember_room(h->room, addr, port, h->token, now_ms);
            if (!known) {
                PR_NOTICE("pool found room %u", (unsigned)h->room);
            }
        } else if (h->type == PKT_SEEK && s_hosting && !s_peer_ok) {
            send_beacon_to(addr, port);
        } else if (h->type == PKT_JOIN && s_hosting && h->room == s_room && h->token != 0 &&
                   (!s_peer_ok || (addr == s_peer && port == s_peer_port && h->token == s_peer_token))) {
            if (!s_peer_ok) {
                s_peer = addr;
                s_peer_port = port;
                s_peer_token = h->token;
                s_peer_ok = 1;
                PR_NOTICE("pool host accepted room %u", (unsigned)s_room);
            }
            /* A repeated JOIN may mean the guest never received our WELCOME. */
            pool_pkt_hdr_t welcome;
            memset(&welcome, 0, sizeof(welcome));
            welcome.magic = POOL_MAGIC;
            welcome.type = PKT_WELCOME;
            welcome.room = s_room;
            welcome.token = s_token;
            send_to(&welcome, sizeof(welcome), addr, port);
        } else if (h->type == PKT_WELCOME && !s_hosting && from_join_target && s_join.room != 0 &&
                   h->room == s_join.room && h->token == s_join.token) {
            s_join.welcomed = 1;
        } else if (h->type == PKT_INPUT && s_hosting && s_peer_ok && addr == s_peer && port == s_peer_port &&
                   h->room == s_room && got == (int)sizeof(pool_pkt_input_t)) {
            memcpy(&s_input_pkt, buf, sizeof(s_input_pkt));
            if (s_input_pkt.h.flags & 1) {
                s_shoot_latch = 1;
            }
            if (s_input_pkt.h.flags & 2) {
                s_place_latch = 1;
            }
            s_have_input = 1;
        } else if (h->type == PKT_STATE && !s_hosting && got == (int)sizeof(pool_pkt_state_t) &&
                   ((s_peer_ok && addr == s_peer && port == s_peer_port && h->room == s_room) ||
                    (from_join_target && s_join.welcomed && h->room == s_join.room))) {
            if (!s_peer_ok) {
                s_peer = addr;
                s_peer_port = port;
                s_room = h->room;
                s_peer_ok = 1;
                ki_pool_net_cancel_join();
                PR_NOTICE("pool guest joined room %u", (unsigned)s_room);
            }
            memcpy(&s_state_pkt, buf, sizeof(s_state_pkt));
            s_sfx_acc |= s_state_pkt.sfx;
            s_have_state = 1;
        }
    }
    poll_join(now_ms);

    int w = 0;
    for (int i = 0; i < s_found_n; i++) {
        uint32_t ttl = s_found_is_ap[i] ? 8000U : 2500U;
        if ((uint32_t)(now_ms - s_found_ms[i]) < ttl) {
            if (w != i) {
                s_found_room[w] = s_found_room[i];
                s_found_addr[w] = s_found_addr[i];
                s_found_port[w] = s_found_port[i];
                s_found_token[w] = s_found_token[i];
                s_found_ms[w] = s_found_ms[i];
                s_found_is_ap[w] = s_found_is_ap[i];
                memcpy(s_found_ssid[w], s_found_ssid[i], sizeof(s_found_ssid[w]));
            }
            w++;
        }
    }
    s_found_n = w;
}

int ki_pool_net_peer(void)
{
    return s_peer_ok;
}

const char *ki_pool_net_local_ip(void)
{
    return s_ip_str;
}

const char *ki_pool_net_ap_ssid(void)
{
    return s_ap_ssid;
}

int ki_pool_net_room_count(void)
{
    return s_found_n;
}

uint16_t ki_pool_net_room_code(int index)
{
    if (index < 0 || index >= s_found_n) {
        return 0;
    }
    return s_found_room[index];
}

int ki_pool_net_room_is_ap(int index)
{
    if (index < 0 || index >= s_found_n) {
        return 0;
    }
    return s_found_is_ap[index] ? 1 : 0;
}

uint16_t ki_pool_net_joined_room(void)
{
    return s_room;
}

static int can_join(void)
{
    return !s_hosting && !s_peer_ok && s_join.status != POOL_JOIN_WAITING;
}

static void start_join(uint32_t addr, uint16_t port, uint16_t room, uint32_t token, uint32_t now_ms)
{
    s_join.status = POOL_JOIN_WAITING;
    s_join.addr = addr;
    s_join.port = port;
    s_join.room = room;
    s_join.token = token;
    s_join.started = now_ms;
    s_join.last_send = now_ms - JOIN_RETRY_MS;
    s_join.timeout_ms = JOIN_TIMEOUT_MS;
    s_join.welcomed = 0;
    s_join.via_ap = 0;
    poll_join(now_ms);
}

void ki_pool_net_join_sel(int index, uint32_t now_ms)
{
    if (index >= 0 && index < s_found_n && can_join()) {
        if (s_found_is_ap[index]) {
            s_want_ap_scan = 0;
            s_ap_conn_ready = 0;
            s_ap_conn_fail = 0;
            if (s_ap_lock) {
                tal_mutex_lock(s_ap_lock);
                snprintf(s_conn_ssid, sizeof(s_conn_ssid), "%s", s_found_ssid[index]);
                tal_mutex_unlock(s_ap_lock);
            } else {
                snprintf(s_conn_ssid, sizeof(s_conn_ssid), "%s", s_found_ssid[index]);
            }
            s_join.status = POOL_JOIN_WAITING;
            s_join.addr = 0;
            s_join.port = POOL_PORT;
            s_join.room = s_found_room[index];
            s_join.token = 0;
            s_join.started = now_ms;
            s_join.last_send = now_ms;
            s_join.timeout_ms = JOIN_AP_TIMEOUT_MS;
            s_join.welcomed = 0;
            s_join.via_ap = 1;
            ensure_wifi_worker();
            s_want_ap_conn = 1;
            return;
        }
        start_join(s_found_addr[index], s_found_port[index], s_found_room[index], s_found_token[index], now_ms);
    }
}

int ki_pool_net_join_ip(const uint8_t octets[4], uint32_t now_ms)
{
    if (s_fd < 0 || !can_join() || !octets || octets[0] == 0 || octets[0] == 127 || octets[0] >= 224) {
        return -1;
    }
    char ip[16];
    snprintf(ip, sizeof(ip), "%u.%u.%u.%u", (unsigned)octets[0], (unsigned)octets[1],
             (unsigned)octets[2], (unsigned)octets[3]);
    uint32_t addr = tal_net_str2addr(ip);
    if (addr == s_local_ip || addr == s_bcast) {
        return -1;
    }
    PR_NOTICE("pool direct seek %s", ip);
    start_join(addr, POOL_PORT, 0, 0, now_ms);
    return 0;
}

void ki_pool_net_cancel_join(void)
{
    s_want_ap_conn = 0;
    s_ap_conn_ready = 0;
    s_ap_conn_fail = 0;
    memset(&s_join, 0, sizeof(s_join));
}

pool_join_status_t ki_pool_net_join_status(void)
{
    return s_join.status;
}

void ki_pool_net_send_state(const pool_state_t *s)
{
    pool_pkt_state_t pkt;
    if (!s_hosting || !s_peer_ok || s == NULL) {
        return;
    }
    memset(&pkt, 0, sizeof(pkt));
    pkt.h.magic = POOL_MAGIC;
    pkt.h.type = PKT_STATE;
    pkt.h.seq = ++s_seq;
    pkt.h.room = s_room;
    pkt.h.flags = (uint8_t)(s->charging ? 1 : 0);
    pkt.phase = (uint8_t)s->phase;
    pkt.turn = (uint8_t)s->turn;
    pkt.group0 = (int8_t)s->group[0];
    pkt.group1 = (int8_t)s->group[1];
    pkt.winner = (int8_t)s->winner;
    pkt.sfx = s->sfx;
    pkt.angle10 = f2i(s->angle * 572.9578f); /* rad * 1800/pi = deci-degrees */
    pkt.power = (int16_t)s->power;
    for (int i = 0; i < POOL_BALLS; i++) {
        pkt.x[i] = s->b[i].pocketed ? -1000 : f2i(s->b[i].x);
        pkt.y[i] = s->b[i].pocketed ? -1000 : f2i(s->b[i].y);
        pkt.vx[i] = f2i(s->b[i].vx);
        pkt.vy[i] = f2i(s->b[i].vy);
    }
    send_to(&pkt, sizeof(pkt), s_peer, s_peer_port ? s_peer_port : POOL_PORT);
}

void ki_pool_net_send_input(const pool_state_t *s, int shoot, int place_ok)
{
    pool_pkt_input_t pkt;
    if (s_hosting || !s_peer_ok || s == NULL) {
        return;
    }
    memset(&pkt, 0, sizeof(pkt));
    pkt.h.magic = POOL_MAGIC;
    pkt.h.type = PKT_INPUT;
    pkt.h.seq = ++s_seq;
    pkt.h.room = s_room;
    pkt.h.flags = (uint8_t)((shoot ? 1 : 0) | (place_ok ? 2 : 0) | (s->charging ? 4 : 0));
    pkt.angle10 = f2i(s->angle * 572.9578f);
    pkt.power = (int16_t)s->power;
    pkt.place_x = f2i(s->b[0].x);
    pkt.place_y = f2i(s->b[0].y);
    send_to(&pkt, sizeof(pkt), s_peer, s_peer_port ? s_peer_port : POOL_PORT);
}

int ki_pool_net_take_state(pool_state_t *s)
{
    if (!s_have_state || s == NULL) {
        return 0;
    }
    s_have_state = 0;
    s->phase = s_state_pkt.phase;
    s->turn = s_state_pkt.turn;
    s->group[0] = s_state_pkt.group0;
    s->group[1] = s_state_pkt.group1;
    s->winner = s_state_pkt.winner;
    s->charging = (s_state_pkt.h.flags & 1) ? 1 : 0;
    s->power = s_state_pkt.power;
    s->angle = (float)s_state_pkt.angle10 / 572.9578f;
    s->sfx |= s_sfx_acc;
    s_sfx_acc = 0;
    s->foul = (s->phase == POOL_PH_PLACE) ? 1 : 0;
    for (int i = 0; i < POOL_BALLS; i++) {
        if (s_state_pkt.x[i] < 0) {
            s->b[i].pocketed = 1;
            s->b[i].vx = 0;
            s->b[i].vy = 0;
        } else {
            s->b[i].pocketed = 0;
            s->b[i].x = (float)s_state_pkt.x[i];
            s->b[i].y = (float)s_state_pkt.y[i];
            s->b[i].vx = (float)s_state_pkt.vx[i];
            s->b[i].vy = (float)s_state_pkt.vy[i];
        }
    }
    return 1;
}

int ki_pool_net_take_input(float *angle, int *power, int *charging, int *shoot, float *px, float *py, int *place_ok)
{
    if (!s_have_input) {
        return 0;
    }
    s_have_input = 0;
    if (angle) {
        *angle = (float)s_input_pkt.angle10 / 572.9578f;
    }
    if (power) {
        *power = s_input_pkt.power;
    }
    if (charging) {
        *charging = (s_input_pkt.h.flags & 4) ? 1 : 0;
    }
    if (shoot) {
        *shoot = s_shoot_latch;
        s_shoot_latch = 0;
    }
    if (px) {
        *px = (float)s_input_pkt.place_x;
    }
    if (py) {
        *py = (float)s_input_pkt.place_y;
    }
    if (place_ok) {
        *place_ok = s_place_latch;
        s_place_latch = 0;
    }
    (void)charging;
    return 1;
}

