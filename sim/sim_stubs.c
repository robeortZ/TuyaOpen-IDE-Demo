/**
 * @file sim_stubs.c
 * @brief Host-side stubs for the hardware/AI/IoT symbols the UI links against,
 *        plus a scripted input queue used by sim_main.c.
 */

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "ki_board.h"
#include "ai_chat_main.h"
#include "netmgr.h"
#include "tuya_iot.h"
#include "ki_pool_net.h"

#define SIM_Q_MAX 64

static KI_EVENT_T s_q[SIM_Q_MAX];
static int s_head, s_tail;

void sim_push_event(uint8_t type, uint8_t id, int8_t delta)
{
    int next = (s_head + 1) % SIM_Q_MAX;
    if (next == s_tail) {
        return;
    }
    s_q[s_head].type = type;
    s_q[s_head].id = id;
    s_q[s_head].delta = delta;
    s_head = next;
}

bool ki_board_poll_event(KI_EVENT_T *out)
{
    if (s_tail == s_head) {
        return false;
    }
    *out = s_q[s_tail];
    s_tail = (s_tail + 1) % SIM_Q_MAX;
    return true;
}

static uint8_t s_pct = 76;
static bool    s_charging = true;

void sim_set_battery(uint8_t pct, bool charging)
{
    s_pct = pct;
    s_charging = charging;
}

uint8_t ki_board_battery_percent(void)
{
    return s_pct;
}

bool ki_board_battery_charging(void)
{
    return s_charging;
}

static uint8_t s_brightness = 100;

OPERATE_RET ki_board_set_brightness(uint8_t percent)
{
    s_brightness = percent;
    return 0;
}

uint8_t ki_board_get_brightness(void)
{
    return s_brightness;
}

/* ---- SDK stubs ---- */

static int s_net = NETMGR_LINK_UP;

int netmgr_conn_get(int conn, int cmd, void *out)
{
    (void)conn;
    (void)cmd;
    if (out) {
        *(int *)out = s_net;
    }
    return 0;
}

void sim_set_network(bool up)
{
    s_net = up ? NETMGR_LINK_UP : NETMGR_LINK_DOWN;
}

int ai_mode_handle_key(int event, void *arg)
{
    (void)event;
    (void)arg;
    return 0;
}

static int s_volume = 60;

int ai_chat_set_volume(int volume)
{
    s_volume = volume;
    return 0;
}

int ai_chat_get_volume(void)
{
    return s_volume;
}

tuya_iot_client_t *tuya_iot_client_get(void)
{
    return NULL;
}

int tuya_iot_reset(tuya_iot_client_t *client)
{
    (void)client;
    return 0;
}

bool tuya_iot_activated(tuya_iot_client_t *client)
{
    (void)client;
    return false;
}

/* ---- screens the harness does not drive ---- */

void ki_game2048_init(void) {}
void ki_calendar_init(void) {}
void ki_weather_init(void) {}

/* ---- WS2812 under the keys: nothing to light on the host ---- */

static bool s_leds_on = true;

int ki_leds_init(void)
{
    return 0;
}

void ki_leds_set_enabled(bool on)
{
    s_leds_on = on;
}

bool ki_leds_get_enabled(void)
{
    return s_leds_on;
}

void ki_leds_tick(uint32_t now_ms)
{
    (void)now_ms;
}

void ki_leds_key_flash(uint8_t id)
{
    (void)id;
}

/* ---- LAN pool: the host has no TuyaOpen UDP stack, so versus is inert.
 * The local player still gets a full solo game. ---- */

void ki_pool_net_close(void) {}
int ki_pool_net_host(uint16_t room) { (void)room; return -1; }
int ki_pool_net_scan(void) { return -1; }
void ki_pool_net_poll(uint32_t now_ms) { (void)now_ms; }
int ki_pool_net_peer(void) { return 0; }
const char *ki_pool_net_local_ip(void) { return "0.0.0.0"; }
int ki_pool_net_room_count(void) { return 0; }
uint16_t ki_pool_net_room_code(int index) { (void)index; return 0; }
uint16_t ki_pool_net_joined_room(void) { return 0; }
void ki_pool_net_join_sel(int index, uint32_t now_ms) { (void)index; (void)now_ms; }
int ki_pool_net_join_ip(const uint8_t octets[4], uint32_t now_ms) { (void)octets; (void)now_ms; return -1; }
void ki_pool_net_cancel_join(void) {}
pool_join_status_t ki_pool_net_join_status(void) { return POOL_JOIN_IDLE; }
void ki_pool_net_send_state(const pool_state_t *s) { (void)s; }
void ki_pool_net_send_input(const pool_state_t *s, int shoot, int place_ok)
{
    (void)s;
    (void)shoot;
    (void)place_ok;
}
int ki_pool_net_take_state(pool_state_t *s) { (void)s; return 0; }
int ki_pool_net_take_input(float *angle, int *power, int *charging, int *shoot, float *px, float *py, int *place_ok)
{
    (void)angle; (void)power; (void)charging; (void)shoot; (void)px; (void)py; (void)place_ok;
    return 0;
}

