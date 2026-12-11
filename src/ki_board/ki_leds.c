/**
 * @file ki_leds.c
 * @brief Keyboard RGB on the 7x WS2812 chain: all 7 LEDs stay continuously lit
 *        with a synchronized breathing effect, changing color every 3 cycles,
 *        plus a water-ripple flash on key press.
 */

#include "ki_leds.h"

#include <string.h>

#include "tal_api.h"
#include "tkl_gpio.h"

#if defined(ENABLE_LEDS_PIXEL) && (ENABLE_LEDS_PIXEL == 1)

#include "tdd_pixel_ws2812.h"
#include "tdd_pixel_type.h"
#include "tdl_pixel_dev_manage.h"
#include "tdl_pixel_color_manage.h"

#define KI_LEDS_NAME               "ki_ws2812"
#define KI_LEDS_SPI                TUYA_SPI_NUM_1
#define KI_LEDS_PWR_PIN            TUYA_GPIO_NUM_18
#define KI_KV_RGB                  "ki_rgb_on"

/* 7-LED always-on breathing parameters (brightness 0..255). */
#define KI_BREATH_MIN_VAL          8U
#define KI_BREATH_MAX_VAL          60U
#define KI_LED_RIPPLE_VAL          64U

#define KI_BREATH_FRAME_MS         32U
#define KI_BREATH_CYCLE_MS         2400U
#define KI_BREATH_CYCLES_PER_COLOR 3U
#define KI_RIPPLE_MS               480U
#define KI_KEYS_N                  6U

/* Logical K1..K6 + ENC -> physical chain index (v0.3 swaps positions 3/4). */
static const uint8_t s_chain[KI_LEDS_COUNT] = {0, 1, 2, 4, 3, 5, 6};

/* 2x3 key grid for K1..K6 (logical ids 0..5). */
static const int8_t s_gx[KI_KEYS_N] = {0, 1, 2, 0, 1, 2};
static const int8_t s_gy[KI_KEYS_N] = {0, 0, 0, 1, 1, 1};

/* Distinct hues cycled every KI_BREATH_CYCLES_PER_COLOR breathing rounds. */
static const uint16_t s_palette_hues[] = {
    195U, /* ice cyan */
    275U, /* violet */
    340U, /* coral pink */
    145U, /* mint green */
    38U,  /* warm amber */
    225U, /* royal blue */
    305U, /* magenta */
};
#define KI_PALETTE_N (sizeof(s_palette_hues) / sizeof(s_palette_hues[0]))

static bool           s_ok;
static bool           s_enabled;
static PIXEL_HANDLE_T s_px;
static PIXEL_COLOR_T  s_buf[KI_LEDS_COUNT];

static uint8_t  s_color_idx;
static uint8_t  s_breath_rounds;
static uint32_t s_breath_t0;
static uint32_t s_breath_last_ms;
static uint8_t  s_ripple_src = 0xFF;
static uint16_t s_ripple_hue;
static uint32_t s_ripple_t0;

static void hsv_to_rgb(uint16_t hue_deg, uint8_t val, uint8_t *r, uint8_t *g, uint8_t *b)
{
    uint16_t h   = hue_deg % 360U;
    uint8_t  sec = (uint8_t)(h / 60U);
    uint8_t  rem = (uint8_t)(h % 60U);
    uint8_t  up  = (uint8_t)((uint16_t)val * rem / 60U);
    uint8_t  dn  = (uint8_t)((uint16_t)val * (60U - rem) / 60U);

    switch (sec) {
    case 0: *r = val; *g = up;  *b = 0;   break;
    case 1: *r = dn;  *g = val; *b = 0;   break;
    case 2: *r = 0;   *g = val; *b = up;  break;
    case 3: *r = 0;   *g = dn;  *b = val; break;
    case 4: *r = up;  *g = 0;   *b = val; break;
    default:*r = val; *g = 0;   *b = dn;  break;
    }
}

static void pwr_on(bool on)
{
    static bool inited;
    if (!inited) {
        TUYA_GPIO_BASE_CFG_T cfg = {
            .mode = TUYA_GPIO_PUSH_PULL, .direct = TUYA_GPIO_OUTPUT, .level = TUYA_GPIO_LEVEL_LOW,
        };
        (void)tkl_gpio_init(KI_LEDS_PWR_PIN, &cfg);
        inited = true;
    }
    (void)tkl_gpio_write(KI_LEDS_PWR_PIN, on ? TUYA_GPIO_LEVEL_HIGH : TUYA_GPIO_LEVEL_LOW);
}

static void paint(void)
{
    static const PIXEL_COLOR_T dark = {0};
    if (!s_ok) {
        return;
    }
    for (uint32_t i = 0; i < KI_LEDS_COUNT; i++) {
        const PIXEL_COLOR_T *c = s_enabled ? &s_buf[s_chain[i]] : &dark;
        (void)tdl_pixel_set_single_color(s_px, i, 1U, (PIXEL_COLOR_T *)c);
    }
    (void)tdl_pixel_dev_refresh(s_px);
}

static void set_logical(uint8_t id, uint8_t r, uint8_t g, uint8_t b)
{
    if (id >= KI_LEDS_COUNT) {
        return;
    }
    s_buf[id].red = r;
    s_buf[id].green = g;
    s_buf[id].blue = b;
}

static void clear_all(void)
{
    memset(s_buf, 0, sizeof(s_buf));
}

static void paint_breathing(uint32_t now_ms)
{
    int32_t diff = (int32_t)(now_ms - s_breath_t0);
    if (diff < 0) {
        s_breath_t0 = now_ms;
        diff = 0;
    }
    uint32_t elapsed = (uint32_t)diff;
    if (elapsed >= KI_BREATH_CYCLE_MS) {
        s_breath_t0 = now_ms;
        elapsed = 0U;
        s_breath_rounds++;
        if (s_breath_rounds >= KI_BREATH_CYCLES_PER_COLOR) {
            s_breath_rounds = 0U;
            s_color_idx = (uint8_t)((s_color_idx + 1U) % KI_PALETTE_N);
        }
    }

    /* Smooth inhale/exhale wave in [0.0, 1.0] using cubic smoothstep. */
    float p = (float)elapsed / (float)KI_BREATH_CYCLE_MS;
    float t = (p < 0.5f) ? (p * 2.0f) : ((1.0f - p) * 2.0f);
    float wave = t * t * (3.0f - 2.0f * t);

    uint8_t val = (uint8_t)(KI_BREATH_MIN_VAL +
                            (uint8_t)((float)(KI_BREATH_MAX_VAL - KI_BREATH_MIN_VAL) * wave + 0.5f));
    uint8_t r, g, b;
    hsv_to_rgb(s_palette_hues[s_color_idx], val, &r, &g, &b);

    for (uint8_t i = 0; i < KI_LEDS_COUNT; i++) {
        set_logical(i, r, g, b);
    }
    paint();
}

static int8_t grid_dist(uint8_t a, uint8_t b)
{
    int8_t dx = (int8_t)(s_gx[a] - s_gx[b]);
    int8_t dy = (int8_t)(s_gy[a] - s_gy[b]);
    if (dx < 0) {
        dx = (int8_t)(-dx);
    }
    if (dy < 0) {
        dy = (int8_t)(-dy);
    }
    return (int8_t)(dx + dy);
}

static void paint_ripple(uint32_t now_ms)
{
    uint32_t elapsed = now_ms - s_ripple_t0;
    if (elapsed >= KI_RIPPLE_MS || s_ripple_src >= KI_KEYS_N) {
        s_ripple_src = 0xFF;
        s_breath_last_ms = now_ms;
        paint_breathing(now_ms);
        return;
    }

    /* Expanding ring radius in Manhattan steps (0 → ~3). */
    float progress = (float)elapsed / (float)KI_RIPPLE_MS;
    float radius   = progress * 3.2f;

    uint8_t rr, rg, rb;
    hsv_to_rgb(s_ripple_hue, KI_LED_RIPPLE_VAL, &rr, &rg, &rb);

    clear_all();
    for (uint8_t i = 0; i < KI_KEYS_N; i++) {
        float d = (float)grid_dist(s_ripple_src, i);
        float band = d - radius;
        if (band < 0.0f) {
            band = -band;
        }
        /* Soft ring: bright near the wavefront, fade elsewhere. */
        float intensity = 1.0f - band * 1.4f;
        if (intensity < 0.0f) {
            intensity = 0.0f;
        }
        /* Also fade the whole effect out toward the end. */
        intensity *= (1.0f - progress * 0.55f);
        if (intensity <= 0.02f) {
            continue;
        }
        set_logical(i,
                    (uint8_t)(rr * intensity),
                    (uint8_t)(rg * intensity),
                    (uint8_t)(rb * intensity));
    }
    /* Encoder pulse on any key press. */
    {
        float e = (1.0f - progress);
        if (e < 0.0f) {
            e = 0.0f;
        }
        set_logical(6, (uint8_t)(rr * e * 0.4f),
                    (uint8_t)(rg * e * 0.4f),
                    (uint8_t)(rb * e * 0.4f));
    }
    paint();
}

OPERATE_RET ki_leds_init(void)
{
    OPERATE_RET rt;
    uint8_t    *kv = NULL;
    size_t      kn = 0;

    s_enabled = true;
    if (tal_kv_get(KI_KV_RGB, &kv, &kn) == OPRT_OK && kv && kn >= 1) {
        s_enabled = (kv[0] != 0);
        tal_kv_free(kv);
    }

    pwr_on(s_enabled);
    if (s_enabled) {
        tal_system_sleep(20);
    }

    PIXEL_DRIVER_CONFIG_T drv = {.port = KI_LEDS_SPI, .line_seq = GRB_ORDER};
    rt = tdd_ws2812_driver_register(KI_LEDS_NAME, &drv);
    if (rt != OPRT_OK) {
        PR_ERR("ki_leds: register %d", rt);
        return rt;
    }
    rt = tdl_pixel_dev_find(KI_LEDS_NAME, &s_px);
    if (rt != OPRT_OK) {
        return rt;
    }
    PIXEL_DEV_CONFIG_T cfg = {.pixel_num = KI_LEDS_COUNT, .pixel_resolution = 255};
    rt = tdl_pixel_dev_open(s_px, &cfg);
    if (rt != OPRT_OK) {
        return rt;
    }

    memset(s_buf, 0, sizeof(s_buf));
    s_ok = true;
    s_color_idx = 0;
    s_breath_rounds = 0;
    s_breath_t0 = tal_system_get_millisecond();
    s_breath_last_ms = s_breath_t0;
    s_ripple_src = 0xFF;
    if (s_enabled) {
        paint_breathing(s_breath_t0);
    } else {
        paint();
    }
    PR_NOTICE("ki_leds: ok, enabled=%d", s_enabled);
    return OPRT_OK;
}

void ki_leds_set_enabled(bool on)
{
    uint8_t v = on ? 1U : 0U;
    s_enabled = on;
    (void)tal_kv_set(KI_KV_RGB, &v, 1);
    pwr_on(on);
    if (on) {
        tal_system_sleep(20);
        s_color_idx = 0;
        s_breath_rounds = 0;
        s_breath_t0 = tal_system_get_millisecond();
        s_breath_last_ms = s_breath_t0;
        s_ripple_src = 0xFF;
        paint_breathing(s_breath_t0);
    } else {
        memset(s_buf, 0, sizeof(s_buf));
        paint();
    }
}

bool ki_leds_get_enabled(void)
{
    return s_enabled;
}

void ki_leds_key_flash(uint8_t id)
{
    if (!s_ok || !s_enabled) {
        return;
    }
    if (id < KI_KEYS_N) {
        s_ripple_src = id;
        s_ripple_hue = (uint16_t)((s_palette_hues[s_color_idx] + 180U) % 360U);
        s_ripple_t0 = tal_system_get_millisecond();
        paint_ripple(s_ripple_t0);
        return;
    }
    /* Encoder press: brief complementary pulse, then resume breathing. */
    if (id == 6) {
        uint8_t r, g, b;
        uint16_t pulse_hue = (uint16_t)((s_palette_hues[s_color_idx] + 180U) % 360U);
        hsv_to_rgb(pulse_hue, KI_LED_RIPPLE_VAL, &r, &g, &b);
        set_logical(6, r, g, b);
        paint();
        s_ripple_t0 = tal_system_get_millisecond();
        /* Reuse ripple timer as a short hold before breathing resumes. */
        s_ripple_src = KI_KEYS_N; /* sentinel: enc-only pulse */
    }
}

void ki_leds_tick(uint32_t now_ms)
{
    if (!s_ok || !s_enabled) {
        return;
    }

    if (s_ripple_src < KI_KEYS_N) {
        paint_ripple(now_ms);
        return;
    }
    if (s_ripple_src == KI_KEYS_N) {
        /* Short encoder pulse window (~120 ms). */
        if ((int32_t)(now_ms - s_ripple_t0) >= 120) {
            s_ripple_src = 0xFF;
            s_breath_last_ms = now_ms;
            paint_breathing(now_ms);
        }
        return;
    }

    if ((uint32_t)(now_ms - s_breath_last_ms) >= KI_BREATH_FRAME_MS) {
        s_breath_last_ms = now_ms;
        paint_breathing(now_ms);
    }
}

#else /* !ENABLE_LEDS_PIXEL */

OPERATE_RET ki_leds_init(void)
{
    return OPRT_OK;
}
void ki_leds_set_enabled(bool on)
{
    (void)on;
}
bool ki_leds_get_enabled(void)
{
    return false;
}
void ki_leds_tick(uint32_t now_ms)
{
    (void)now_ms;
}
void ki_leds_key_flash(uint8_t id)
{
    (void)id;
}

#endif /* ENABLE_LEDS_PIXEL */
