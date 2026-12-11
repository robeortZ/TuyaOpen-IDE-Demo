/**
 * @file ki_pool_net.h
 * @brief LAN UDP sync for two-device Chinese 8-ball.
 *
 * The host simulates. The guest only sends aim / charge / shot / place input.
 * Guests can discover rooms by UDP broadcast or probe a known host IP.
 */

#ifndef __KI_POOL_NET_H__
#define __KI_POOL_NET_H__

#include <stdint.h>

#include "ki_pool_sim.h"

#define POOL_NET_ROOMS 4

typedef enum {
    POOL_JOIN_IDLE,
    POOL_JOIN_WAITING,
    POOL_JOIN_TIMEOUT,
} pool_join_status_t;

void ki_pool_net_close(void);
int ki_pool_net_host(uint16_t room);
int ki_pool_net_scan(void);
void ki_pool_net_join_sel(int index, uint32_t now_ms);
int ki_pool_net_join_ip(const uint8_t octets[4], uint32_t now_ms);
void ki_pool_net_cancel_join(void);
pool_join_status_t ki_pool_net_join_status(void);
void ki_pool_net_poll(uint32_t now_ms);

int ki_pool_net_peer(void);
const char *ki_pool_net_local_ip(void);
const char *ki_pool_net_ap_ssid(void);
int ki_pool_net_room_count(void);
uint16_t ki_pool_net_room_code(int index);
int ki_pool_net_room_is_ap(int index);
uint16_t ki_pool_net_joined_room(void);

void ki_pool_net_send_state(const pool_state_t *s);
void ki_pool_net_send_input(const pool_state_t *s, int shoot, int place_ok);
int ki_pool_net_take_state(pool_state_t *s);
int ki_pool_net_take_input(float *angle, int *power, int *charging, int *shoot, float *px, float *py,
                           int *place_ok);

#endif /* __KI_POOL_NET_H__ */
