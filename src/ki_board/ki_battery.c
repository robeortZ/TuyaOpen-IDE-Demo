/**
 * @file ki_battery.c
 * @brief 1S Li-ion gauge for the ki-board (ADC tap on P28 + CHG_DET_N on P38).
 *
 * The maths (trimmed mean, divider calibration, 3.0..4.2 V curve, display
 * hysteresis) is the one verified on this board by
 * apps/ki-board-on-tuya/firmware/app/common/src/ak_bat_gauge.c; only the
 * scheduling lives here.
 */

#include "ki_battery.h"

#include <stdbool.h>
#include <string.h>

#include "ki_board.h"
#include "tal_api.h"
#include "tkl_adc.h"
#include "tkl_gpio.h"

#define KI_BAT_ADC_PORT   TUYA_ADC_NUM_0
#define KI_BAT_DIVIDER   4
#define KI_BAT_SAMPLES   8
#define KI_BAT_TRIM      2
#define KI_BAT_NODE_MIN  600
#define KI_BAT_NODE_MAX  1200
#define KI_BAT_CELL_MIN  2400
#define KI_BAT_CELL_MAX  5200
#define KI_BAT_CELL_CLAMP 4250
#define KI_BAT_EMA_SHIFT 3
#define KI_BAT_RISE_HYST 15
/* Measured on this cell: 4.16 V at the cell, 875 mV at the tap (the ADC input
 * loads the 3M/1M divider). 4160 / (875 * 4) = 1.19. */
#define KI_BAT_CAL_PERMILLE 1190

#define KI_BAT_PERIOD_MS 5000
#define KI_BAT_CHG_PIN   TUYA_GPIO_NUM_38

static bool     s_adc_ok    = false;
static bool     s_chg_ok    = false;
static bool     s_seeded    = false;
static bool     s_charging  = false;
static int32_t  s_ema_mv    = 0;
static uint8_t  s_percent   = 0;
static TIMER_ID s_timer     = NULL;

static const int32_t s_curve[11] = {3000, 3120, 3240, 3360, 3480, 3600,
                                    3720, 3840, 3960, 4080, 4200};

static int32_t bat_trimmed_mean(const int32_t *samples, int n)
{
    int32_t v[KI_BAT_SAMPLES];
    int     k = 0;

    if (samples == NULL || n <= 0 || n > KI_BAT_SAMPLES) {
        return -1;
    }
    for (int i = 0; i < n; i++) {
        if (samples[i] >= KI_BAT_NODE_MIN && samples[i] <= KI_BAT_NODE_MAX) {
            v[k++] = samples[i];
        }
    }
    if (k < 2 * KI_BAT_TRIM + 1) {
        return -1;
    }
    for (int i = 1; i < k; i++) {
        int32_t x = v[i];
        int     j = i - 1;
        while (j >= 0 && v[j] > x) {
            v[j + 1] = v[j];
            j--;
        }
        v[j + 1] = x;
    }
    int32_t sum = 0;
    int     cnt = k - 2 * KI_BAT_TRIM;
    for (int i = KI_BAT_TRIM; i < k - KI_BAT_TRIM; i++) {
        sum += v[i];
    }
    return (sum + cnt / 2) / cnt;
}

static uint8_t bat_curve_percent(int32_t cell_mv)
{
    if (cell_mv <= s_curve[0]) {
        return 0U;
    }
    if (cell_mv >= s_curve[10]) {
        return 100U;
    }
    for (int i = 1; i < 11; i++) {
        if (cell_mv < s_curve[i]) {
            int32_t lo   = s_curve[i - 1];
            int32_t hi   = s_curve[i];
            int32_t base = (int32_t)(i - 1) * 10;
            int32_t frac = ((cell_mv - lo) * 10 + (hi - lo) / 2) / (hi - lo);
            return (uint8_t)(base + frac);
        }
    }
    return 100U;
}

static void bat_gauge_update(int32_t cell_mv, bool charging)
{
    if (!s_seeded || charging != s_charging) {
        s_seeded   = true;
        s_charging = charging;
        s_ema_mv   = cell_mv;
        s_percent  = bat_curve_percent(cell_mv);
        return;
    }

    uint8_t now_p = bat_curve_percent(cell_mv);
    if (!charging && now_p >= s_percent + KI_BAT_RISE_HYST) {
        s_ema_mv  = cell_mv;
        s_percent = now_p;
        return;
    }

    int32_t step = (cell_mv - s_ema_mv) / (1 << KI_BAT_EMA_SHIFT);
    if (step == 0) {
        step = (cell_mv > s_ema_mv) - (cell_mv < s_ema_mv);
    }
    s_ema_mv += step;

    uint8_t p = bat_curve_percent(s_ema_mv);
    if (charging || p < s_percent) {
        s_percent = p;
    }
}

static bool bat_charging_read(void)
{
    TUYA_GPIO_LEVEL_E lv = TUYA_GPIO_LEVEL_HIGH;
    if (!s_chg_ok || tkl_gpio_read(KI_BAT_CHG_PIN, &lv) != OPRT_OK) {
        return false;
    }
    return lv == TUYA_GPIO_LEVEL_LOW;
}

static void bat_refresh(void)
{
    bool charging = bat_charging_read();

    if (s_adc_ok) {
        int32_t samples[KI_BAT_SAMPLES];
        for (int i = 0; i < KI_BAT_SAMPLES; i++) {
            int32_t mv = -1;
            if (tkl_adc_read_voltage(KI_BAT_ADC_PORT, &mv, 1) != OPRT_OK) {
                mv = -1;
            }
            samples[i] = mv;
        }
        int32_t node_mv = bat_trimmed_mean(samples, KI_BAT_SAMPLES);
        int32_t cell_mv = node_mv < 0 ? -1
                                      : (node_mv * KI_BAT_DIVIDER * KI_BAT_CAL_PERMILLE + 500) / 1000;
        if (node_mv < 0 || cell_mv < KI_BAT_CELL_MIN || cell_mv > KI_BAT_CELL_MAX) {
            /* First conversion after boot can read high; retry once. */
            for (int i = 0; i < KI_BAT_SAMPLES; i++) {
                int32_t mv = -1;
                if (tkl_adc_read_voltage(KI_BAT_ADC_PORT, &mv, 1) != OPRT_OK) {
                    mv = -1;
                }
                samples[i] = mv;
            }
            node_mv = bat_trimmed_mean(samples, KI_BAT_SAMPLES);
            cell_mv = node_mv < 0 ? -1
                                  : (node_mv * KI_BAT_DIVIDER * KI_BAT_CAL_PERMILLE + 500) / 1000;
        }
        if (cell_mv >= KI_BAT_CELL_MIN && cell_mv <= KI_BAT_CELL_MAX) {
            int32_t clamped_mv = cell_mv > KI_BAT_CELL_CLAMP ? KI_BAT_CELL_CLAMP : cell_mv;
            bool was_seeded = s_seeded;
            bat_gauge_update(clamped_mv, charging);
            if (!was_seeded) {
                PR_NOTICE("ki: bat node=%ldmV cell=%ldmV chg=%d pct=%u",
                          (long)node_mv, (long)cell_mv, charging ? 1 : 0, (unsigned)s_percent);
            }
        } else {
            PR_WARN("ki: bat sample dropped node=%ldmV cell=%ldmV", (long)node_mv, (long)cell_mv);
        }
    }

    s_charging = charging;
}

static void bat_timer_cb(TIMER_ID timer_id, void *arg)
{
    (void)timer_id;
    (void)arg;
    bat_refresh();
}

OPERATE_RET ki_battery_init(void)
{
    TUYA_ADC_BASE_CFG_T cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.ch_list.data = 1U << KI_BAT_ADC_CHANNEL;
    cfg.ch_nums      = 1U;
    cfg.width        = 12U;
    cfg.freq         = 0U;
    cfg.type         = TUYA_ADC_INNER_SAMPLE_VOL;
    cfg.mode         = TUYA_ADC_CONTINUOUS; /* SINGLE returned 0 mV on T5 */
    cfg.conv_cnt     = 1U;
    cfg.ref_vol      = 0U;

    s_adc_ok = (tkl_adc_init(KI_BAT_ADC_PORT, &cfg) == OPRT_OK);
    if (!s_adc_ok) {
        PR_WARN("ki: battery ADC init failed; gauge disabled");
    }

    TUYA_GPIO_BASE_CFG_T gc = {
        .mode   = TUYA_GPIO_PULLUP,
        .direct = TUYA_GPIO_INPUT,
        .level  = TUYA_GPIO_LEVEL_HIGH,
    };
    s_chg_ok = (tkl_gpio_init(KI_BAT_CHG_PIN, &gc) == OPRT_OK);

    bat_refresh();

    tal_sw_timer_create(bat_timer_cb, NULL, &s_timer);
    tal_sw_timer_start(s_timer, KI_BAT_PERIOD_MS, TAL_TIMER_CYCLE);
    return OPRT_OK;
}

uint8_t ki_battery_percent(void)
{
    return s_percent;
}

bool ki_battery_charging(void)
{
    return s_charging;
}
