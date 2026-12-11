/**
 * @file ki_board.c
 * @brief Key scanning, EC11 decoding and the input event queue.
 *
 * A 8 ms software timer debounces the six keys, decodes the EC11 quadrature
 * pulses and queues KI_EVENT_T records; the LVGL thread drains the queue with
 * ki_board_poll_event(), so no UI code ever runs in timer context.
 */

#include "ki_board.h"

#include <string.h>

#include "ki_battery.h"
#include "ki_leds.h"
#include "tal_api.h"
#include "tkl_gpio.h"

#define KI_SCAN_PERIOD_MS 8
#define KI_DEBOUNCE_N     2 /* stable scans before a change counts */
#define KI_LONG_PRESS_MS  700
#define KI_EVENT_QUEUE_N  24
#define KI_ENC_STEP_ACC   3 /* quadrature transitions per detent */

typedef struct {
    TUYA_GPIO_NUM_E pin;
    uint8_t         stable;  /* debounced level, 1 = released */
    uint8_t         raw;     /* last raw level */
    uint8_t         stable_n;
    uint8_t         long_sent;
    uint32_t        down_ms;
} ki_key_t;

static ki_key_t s_keys[KI_KEY_COUNT];
static ki_key_t s_enc_sw;

static uint8_t  s_enc_prev_ab;
static int8_t   s_enc_acc;

static volatile uint8_t s_q_head;
static volatile uint8_t s_q_tail;
static KI_EVENT_T       s_q[KI_EVENT_QUEUE_N];

static TIMER_ID s_scan_timer;

static const TUYA_GPIO_NUM_E s_key_pins[KI_KEY_COUNT] = {
    KI_KEY1_PIN, KI_KEY2_PIN, KI_KEY3_PIN, KI_KEY4_PIN, KI_KEY5_PIN, KI_KEY6_PIN,
};

static void queue_push(uint8_t type, uint8_t id, int8_t delta)
{
    if (id == 4) { /* K5: voice key, useful when diagnosing push-to-talk */
        const char *name = type == KI_EVT_KEY_DOWN ? "DOWN" :
                           type == KI_EVT_KEY_UP   ? "UP" :
                           type == KI_EVT_KEY_LONG ? "LONG" : "OTHER";
        PR_NOTICE("ki: K5 %s", name);
    }
    uint8_t next = (uint8_t)((s_q_head + 1U) % KI_EVENT_QUEUE_N);
    if (next == s_q_tail) {
        return; /* full: drop the newest rather than corrupt the queue */
    }
    s_q[s_q_head].type  = type;
    s_q[s_q_head].id    = id;
    s_q[s_q_head].delta = delta;
    s_q_head            = next;
}

bool ki_board_poll_event(KI_EVENT_T *out)
{
    if (out == NULL || s_q_tail == s_q_head) {
        return false;
    }
    *out   = s_q[s_q_tail];
    s_q_tail = (uint8_t)((s_q_tail + 1U) % KI_EVENT_QUEUE_N);
    return true;
}

static bool gpio_level(TUYA_GPIO_NUM_E pin, uint8_t *out)
{
    TUYA_GPIO_LEVEL_E lv = TUYA_GPIO_LEVEL_HIGH;
    if (tkl_gpio_read(pin, &lv) != OPRT_OK) {
        return false;
    }
    *out = (lv == TUYA_GPIO_LEVEL_HIGH) ? 1U : 0U;
    return true;
}

static void key_scan_one(ki_key_t *k, uint8_t id)
{
    uint8_t raw = 1U;
    if (!gpio_level(k->pin, &raw)) {
        return;
    }

    if (raw != k->raw) {
        k->raw      = raw;
        k->stable_n = 0;
    } else if (k->stable_n < KI_DEBOUNCE_N) {
        k->stable_n++;
    }

    if (k->stable_n < KI_DEBOUNCE_N || raw == k->stable) {
        /* no debounced edge */
    } else {
        k->stable = raw;
        if (raw == 0U) { /* pressed */
            k->down_ms   = tal_system_get_millisecond();
            k->long_sent = 0;
            queue_push(KI_EVT_KEY_DOWN, id, 0);
        } else { /* released */
            queue_push(KI_EVT_KEY_UP, id, 0);
        }
    }

    if (k->stable == 0U && !k->long_sent &&
        (uint32_t)(tal_system_get_millisecond() - k->down_ms) >= KI_LONG_PRESS_MS) {
        k->long_sent = 1;
        queue_push(KI_EVT_KEY_LONG, id, 0);
    }
}

static void enc_scan(void)
{
    uint8_t a = 1U, b = 1U;
    if (!gpio_level(KI_ENC_A_PIN, &a) || !gpio_level(KI_ENC_B_PIN, &b)) {
        return;
    }

    uint8_t ab = (uint8_t)((a << 1) | b);
    if (ab == s_enc_prev_ab) {
        return;
    }

    /* Gray-code transition table: index = (prev << 2) | now. */
    static const int8_t table[16] = {0, -1, 1, 0, 1, 0, 0, -1, -1, 0, 0, 1, 0, 1, -1, 0};
    int8_t dir = table[((s_enc_prev_ab << 2) | ab) & 0x0F];
    s_enc_prev_ab = ab;

    if (dir == 0) {
        return;
    }
    s_enc_acc = (int8_t)(s_enc_acc + dir);
    if (s_enc_acc >= KI_ENC_STEP_ACC) {
        s_enc_acc = 0;
        queue_push(KI_EVT_ENCODER, KI_EVT_ID_ENC, 1);
    } else if (s_enc_acc <= -KI_ENC_STEP_ACC) {
        s_enc_acc = 0;
        queue_push(KI_EVT_ENCODER, KI_EVT_ID_ENC, -1);
    }
}

static void scan_timer_cb(TIMER_ID timer_id, void *arg)
{
    (void)timer_id;
    (void)arg;

    for (uint8_t i = 0; i < KI_KEY_COUNT; i++) {
        key_scan_one(&s_keys[i], i);
    }
    key_scan_one(&s_enc_sw, KI_EVT_ID_ENC);
    enc_scan();
}

static OPERATE_RET input_pin_init(TUYA_GPIO_NUM_E pin, TUYA_GPIO_MODE_E mode)
{
    TUYA_GPIO_BASE_CFG_T cfg = {
        .mode   = mode,
        .direct = TUYA_GPIO_INPUT,
        .level  = TUYA_GPIO_LEVEL_HIGH,
    };
    return tkl_gpio_init(pin, &cfg);
}

OPERATE_RET ki_board_init(void)
{
    for (uint8_t i = 0; i < KI_KEY_COUNT; i++) {
        memset(&s_keys[i], 0, sizeof(s_keys[i]));
        s_keys[i].pin    = s_key_pins[i];
        s_keys[i].stable = 1U;
        s_keys[i].raw    = 1U;
        input_pin_init(s_keys[i].pin, TUYA_GPIO_PULLUP);
    }

    memset(&s_enc_sw, 0, sizeof(s_enc_sw));
    s_enc_sw.pin    = KI_ENC_SW_PIN;
    s_enc_sw.stable = 1U;
    s_enc_sw.raw    = 1U;
    input_pin_init(KI_ENC_SW_PIN, TUYA_GPIO_PULLUP);

    /* A/B have external 10k pull-ups and an RC filter: no internal pull. */
    input_pin_init(KI_ENC_A_PIN, TUYA_GPIO_FLOATING);
    input_pin_init(KI_ENC_B_PIN, TUYA_GPIO_FLOATING);

    uint8_t a = 1U, b = 1U;
    (void)gpio_level(KI_ENC_A_PIN, &a);
    (void)gpio_level(KI_ENC_B_PIN, &b);
    s_enc_prev_ab = (uint8_t)((a << 1) | b);
    s_enc_acc     = 0;

    ki_battery_init();
    (void)ki_leds_init();

    tal_sw_timer_create(scan_timer_cb, NULL, &s_scan_timer);
    tal_sw_timer_start(s_scan_timer, KI_SCAN_PERIOD_MS, TAL_TIMER_CYCLE);

    PR_NOTICE("ki: board input started (6 keys + EC11 + RGB)");
    return OPRT_OK;
}

uint8_t ki_board_battery_percent(void)
{
    return ki_battery_percent();
}

bool ki_board_battery_charging(void)
{
    return ki_battery_charging();
}
