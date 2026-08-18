/**
 * @file app_ldr.c
 * @brief Photoresistor (LDR) on GPIO23 / ADC0_CH3
 * @version 1.1
 * @date 2026-08-13
 * @copyright Copyright (c) Tuya Inc.
 *
 * @note Typical 3-wire module: VCC, GND, AO. Power from 3.3V.
 *       This module: raw HIGHER = darker, raw LOWER = brighter (measured).
 */
#include "app_ldr.h"

#include "tal_api.h"
#include "tkl_adc.h"

#include <stdio.h>

/* ---------------------------------------------------------------------------
 * Macros
 * --------------------------------------------------------------------------- */
#define LDR_ADC_PORT           TUYA_ADC_NUM_0
#define LDR_ADC_CH             3U   /* GPIO23 / P23 */
#define LDR_ADC_WIDTH          12U
#define LDR_PRINT_INTERVAL_MS  300U
#define LDR_PRINT_DELTA        80
#define LDR_CALIB_SAMPLES      16U
#define LDR_TREND_DELTA        400

/*
 * Measured on this board's module:
 *   cover light  → raw ≈ 8190
 *   shine light  → raw ≈ 180
 *   room ambient → raw ≈ 2600
 */
#define LDR_RAW_DARK           8200
#define LDR_RAW_BRIGHT         150
#define LDR_BAR_WIDTH          10

/* ---------------------------------------------------------------------------
 * File scope variables
 * --------------------------------------------------------------------------- */
static uint8_t s_ready = 0;
static uint32_t s_last_print_ms = 0;
static int32_t s_last_raw = 0;
static int32_t s_ambient = 0;
static int32_t s_raw_min = LDR_RAW_BRIGHT; /* brightest seen (lowest raw) */
static int32_t s_raw_max = LDR_RAW_DARK;   /* darkest seen (highest raw) */

/* ---------------------------------------------------------------------------
 * Function implementations
 * --------------------------------------------------------------------------- */
/**
 * @brief Read LDR ADC raw value
 * @param[out] raw output sample
 * @return OPRT_OK on success
 */
static OPERATE_RET __ldr_read(int32_t *raw)
{
    if (raw == NULL) {
        return OPRT_INVALID_PARM;
    }
    return tkl_adc_read_single_channel(LDR_ADC_PORT, LDR_ADC_CH, raw);
}

/**
 * @brief Capture ambient light baseline
 * @return OPRT_OK on success
 */
static OPERATE_RET __ldr_calibrate_ambient(void)
{
    uint32_t i = 0;
    int64_t sum = 0;
    int32_t raw = 0;

    for (i = 0; i < LDR_CALIB_SAMPLES; i++) {
        if (__ldr_read(&raw) != OPRT_OK) {
            return OPRT_COM_ERROR;
        }
        sum += raw;
        tal_system_sleep(5);
    }
    s_ambient = (int32_t)(sum / (int64_t)LDR_CALIB_SAMPLES);
    s_raw_min = s_ambient;
    s_raw_max = s_ambient;
    PR_NOTICE("ldr: ambient raw=%d (cover=darker/raw↑, shine=brighter/raw↓)",
              (int)s_ambient);
    return OPRT_OK;
}

/**
 * @brief Map raw → light percent 0..100 (100 = brightest)
 * @param[in] raw ADC raw
 * @return percent 0..100
 * @note Inverted: lower raw = more light on this module
 */
static int32_t __ldr_light_percent(int32_t raw)
{
    int32_t lo = s_raw_min;
    int32_t hi = s_raw_max;
    int32_t span = 0;
    int32_t pct = 0;

    /* Prefer measured span; fall back to module defaults until extremes seen */
    if (hi < LDR_RAW_DARK) {
        hi = LDR_RAW_DARK;
    }
    if (lo > LDR_RAW_BRIGHT) {
        lo = LDR_RAW_BRIGHT;
    }
    if (raw < lo) {
        lo = raw;
    }
    if (raw > hi) {
        hi = raw;
    }

    span = hi - lo;
    if (span < 100) {
        span = 100;
    }

    /* raw==hi → 0% light; raw==lo → 100% light */
    pct = ((hi - raw) * 100) / span;
    if (pct < 0) {
        pct = 0;
    }
    if (pct > 100) {
        pct = 100;
    }
    return pct;
}

/**
 * @brief Coarse light level name from percent
 * @param[in] pct 0..100
 * @return static string
 */
static const char *__ldr_level_name(int32_t pct)
{
    if (pct <= 15) {
        return "dark";
    }
    if (pct <= 35) {
        return "dim";
    }
    if (pct <= 65) {
        return "normal";
    }
    if (pct <= 85) {
        return "bright";
    }
    return "very-bright";
}

/**
 * @brief Trend vs ambient (polarity: raw↑ = darker)
 * @param[in] raw ADC raw
 * @return static string
 */
static const char *__ldr_vs_ambient(int32_t raw)
{
    int32_t d = raw - s_ambient;

    if (d >= LDR_TREND_DELTA) {
        return "darker";
    }
    if (d <= -LDR_TREND_DELTA) {
        return "brighter";
    }
    return "same";
}

/**
 * @brief Build ASCII bar for light percent
 * @param[in] pct 0..100
 * @param[out] bar output buffer
 * @param[in] bar_size buffer size
 * @return none
 */
static void __ldr_fill_bar(int32_t pct, char *bar, uint32_t bar_size)
{
    uint32_t i = 0;
    uint32_t filled = 0;

    if ((bar == NULL) || (bar_size < (LDR_BAR_WIDTH + 3U))) {
        return;
    }
    filled = (uint32_t)((pct * LDR_BAR_WIDTH) / 100);
    if (filled > LDR_BAR_WIDTH) {
        filled = LDR_BAR_WIDTH;
    }
    bar[0] = '[';
    for (i = 0; i < LDR_BAR_WIDTH; i++) {
        bar[1U + i] = (i < filled) ? '#' : '.';
    }
    bar[1U + LDR_BAR_WIDTH] = ']';
    bar[2U + LDR_BAR_WIDTH] = '\0';
}

/**
 * @brief Initialize LDR ADC channel
 * @return OPRT_OK on success
 */
OPERATE_RET app_ldr_init(void)
{
    OPERATE_RET rt = OPRT_OK;
    TUYA_ADC_BASE_CFG_T adc_cfg = {0};

    if (s_ready) {
        return OPRT_OK;
    }

    adc_cfg.ch_list.data = (1U << LDR_ADC_CH);
    adc_cfg.ch_nums = 1;
    adc_cfg.width = LDR_ADC_WIDTH;
    adc_cfg.mode = TUYA_ADC_CONTINUOUS;
    adc_cfg.type = TUYA_ADC_INNER_SAMPLE_VOL;
    adc_cfg.conv_cnt = 1;

    rt = tkl_adc_init(LDR_ADC_PORT, &adc_cfg);
    if (rt != OPRT_OK) {
        PR_ERR("ldr: adc init failed %d", rt);
        return rt;
    }

    tal_system_sleep(50);
    rt = __ldr_calibrate_ambient();
    if (rt != OPRT_OK) {
        PR_ERR("ldr: calibrate failed %d", rt);
        (void)tkl_adc_deinit(LDR_ADC_PORT);
        return rt;
    }

    s_last_print_ms = 0;
    s_last_raw = s_ambient;
    s_ready = 1;
    PR_NOTICE("ldr: ready AO=P23 / ADC0_CH%u (VCC=3.3V)", (unsigned)LDR_ADC_CH);
    return OPRT_OK;
}

/**
 * @brief Deinitialize LDR and release ADC
 * @return OPRT_OK on success
 */
OPERATE_RET app_ldr_deinit(void)
{
    if (!s_ready) {
        return OPRT_OK;
    }
    (void)tkl_adc_deinit(LDR_ADC_PORT);
    s_ready = 0;
    PR_NOTICE("ldr: deinit, ADC0_CH%u released", (unsigned)LDR_ADC_CH);
    return OPRT_OK;
}

/**
 * @brief Self-test init
 * @return OPRT_OK on success
 */
OPERATE_RET app_ldr_test_init(void)
{
    OPERATE_RET rt = app_ldr_init();
    if (rt != OPRT_OK) {
        PR_ERR("ldr test: init failed %d", rt);
        return rt;
    }
    PR_NOTICE("ldr test: cover sensor or shine light; watch light%%");
    return OPRT_OK;
}

/**
 * @brief Self-test tick: print light intensity
 * @return OPRT_OK on success
 */
OPERATE_RET app_ldr_test_once(void)
{
    int32_t raw = 0;
    int32_t pct = 0;
    uint32_t now = 0;
    int32_t d = 0;
    uint8_t need_print = 0;
    char bar[16];

    if (!s_ready) {
        return OPRT_COM_ERROR;
    }

    if (__ldr_read(&raw) != OPRT_OK) {
        PR_ERR("ldr: read failed");
        return OPRT_COM_ERROR;
    }

    /* Expand live range for better percent mapping */
    if (raw < s_raw_min) {
        s_raw_min = raw;
    }
    if (raw > s_raw_max) {
        s_raw_max = raw;
    }

    now = tal_system_get_millisecond();
    d = (raw > s_last_raw) ? (raw - s_last_raw) : (s_last_raw - raw);
    if ((s_last_print_ms == 0U) ||
        ((uint32_t)(now - s_last_print_ms) >= LDR_PRINT_INTERVAL_MS) ||
        (d >= LDR_PRINT_DELTA)) {
        need_print = 1;
    }
    if (need_print) {
        s_last_print_ms = now;
        s_last_raw = raw;
        pct = __ldr_light_percent(raw);
        __ldr_fill_bar(pct, bar, sizeof(bar));
        PR_NOTICE("ldr: light=%d%% %s %-11s  (%s vs ambient, raw=%d)",
                  (int)pct, bar, __ldr_level_name(pct), __ldr_vs_ambient(raw), (int)raw);
    }
    return OPRT_OK;
}

/**
 * @brief Self-test teardown: release resources
 * @return none
 */
void app_ldr_test_deinit(void)
{
    (void)app_ldr_deinit();
}
