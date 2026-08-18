/**
 * @file app_tools.c
 * @brief Voltage ADC, bidirectional continuity, servo PWM, speaker beep
 * @version 0.1
 * @date 2026-08-14
 * @copyright Copyright (c) Tuya Inc.
 */
#include "app_tools.h"
#include "app_ui.h"
#include "tal_api.h"
#include "tkl_adc.h"
#include "tkl_gpio.h"
#include "tkl_pwm.h"
#include "tdl_audio_manage.h"
#include "tdl_led_manage.h"
#include <string.h>

/* ---------------------------------------------------------------------------
 * Macros
 * --------------------------------------------------------------------------- */
#define TOOL_ADC_PORT        TUYA_ADC_NUM_0
#define TOOL_ADC_CH          5
#define TOOL_PIN_ADC         TUYA_GPIO_NUM_22
#define TOOL_PWM_CH          TUYA_PWM_NUM_6
#define TOOL_PIN_DRIVE       TUYA_GPIO_NUM_6
#define TOOL_PIN_SENSE       TUYA_GPIO_NUM_7
#define TOOL_VOLT_MAX_MV     3300
#define TOOL_VOLT_LOG_MS     1000
#define TOOL_VOLT_GPIO_LOG_MS 5000
#define TOOL_CONT_LOG_MS     1000
#define TOOL_SERVO_MAX       180
#define TOOL_SERVO_HZ        50
#define TOOL_SERVO_MIN_US    500
#define TOOL_SERVO_SPAN_US   2000
#define TOOL_SERVO_PERIOD_US 20000
#define TOOL_PWM_DUTY_MAX    10000
#define TOOL_BEEP_HZ         2000
#define TOOL_BEEP_RATE       16000
#define TOOL_BEEP_MS         90
#define TOOL_BEEP_GAP_MS     70
#define TOOL_BEEP_AMP        18000
#define TOOL_POLL_MS         40
#define TOOL_CONT_SETTLE_MS  5
#define TOOL_CONT_STABLE     3
#define TOOL_VOLT_AVG        4

/* ---------------------------------------------------------------------------
 * File scope variables
 * --------------------------------------------------------------------------- */
static MUTEX_HANDLE s_lock;
static THREAD_HANDLE s_tools_th;
static THREAD_HANDLE s_beep_th;
static TDL_AUDIO_HANDLE_T s_audio;
static TDL_LED_HANDLE_T s_led;
static int16_t *s_tone;
static uint32_t s_tone_bytes;
static volatile bool s_beep_on;
static volatile bool s_beep_enabled = true;
static volatile bool s_toolbox_on;
static volatile APP_UI_TAB_E s_tab = APP_UI_TAB_VOLT;
static volatile bool s_sweep_on;
static volatile uint32_t s_sweep_period_ms = 1000;
static volatile uint32_t s_servo_deg = 90;
static bool s_adc_on;
static bool s_pwm_on;
static int32_t s_sweep_dir = 1;
static uint32_t s_sweep_acc;
static uint8_t s_cont_hits;
static uint8_t s_open_hits;
static bool s_cont_closed;
static uint32_t s_volt_log_ms;
static uint32_t s_volt_gpio_log_ms;
static uint32_t s_cont_log_ms;

/* ---------------------------------------------------------------------------
 * Function implementations
 * --------------------------------------------------------------------------- */
/**
 * @brief Convert 0~180 degrees to a 50 Hz PWM duty (0.01% units)
 * @param[in] deg servo angle
 * @return duty in 1~10000
 */
static uint32_t __servo_duty(uint32_t deg)
{
    uint32_t us;
    uint32_t duty;
    if (deg > TOOL_SERVO_MAX) {
        deg = TOOL_SERVO_MAX;
    }
    us = TOOL_SERVO_MIN_US + (deg * TOOL_SERVO_SPAN_US) / TOOL_SERVO_MAX;
    duty = (us * TOOL_PWM_DUTY_MAX) / TOOL_SERVO_PERIOD_US;
    if (duty < 1) {
        duty = 1;
    }
    if (duty > TOOL_PWM_DUTY_MAX) {
        duty = TOOL_PWM_DUTY_MAX;
    }
    return duty;
}

/**
 * @brief Rate-limit a periodic log by millisecond tick
 * @param[in,out] last last fire time, 0 means fire now
 * @param[in] interval_ms minimum gap between fires
 * @return true if it is time to log
 */
static bool __ms_due(uint32_t *last, uint32_t interval_ms)
{
    uint32_t now = (uint32_t)tal_system_get_millisecond();
    if (*last == 0 || (now - *last) >= interval_ms) {
        *last = now;
        return true;
    }
    return false;
}

/**
 * @brief Release the voltage ADC on P22
 * @return none
 */
static void __adc_release(void)
{
    if (s_adc_on) {
        PR_NOTICE("volt: release ADC on P%d", (int)TOOL_PIN_ADC);
        tkl_adc_deinit(TOOL_ADC_PORT);
        s_adc_on = false;
    }
}

/**
 * @brief Claim P22 as ADC channel 5
 * @return OPRT_OK on success
 */
static OPERATE_RET __adc_claim(void)
{
    TUYA_ADC_BASE_CFG_T cfg;
    OPERATE_RET rt;
    if (s_adc_on) {
        return OPRT_OK;
    }
    memset(&cfg, 0, sizeof(cfg));
    cfg.ch_list.data = 1u << TOOL_ADC_CH;
    cfg.ch_nums = 1;
    cfg.width = 12;
    cfg.mode = TUYA_ADC_CONTINUOUS;
    cfg.type = TUYA_ADC_INNER_SAMPLE_VOL;
    cfg.conv_cnt = 1;
    rt = tkl_adc_init(TOOL_ADC_PORT, &cfg);
    if (rt == OPRT_OK) {
        s_adc_on = true;
        PR_NOTICE("volt: adc init ok port=%d ch=%d pin=P%d mask=0x%x conv=%u type=%d",
                  (int)TOOL_ADC_PORT, TOOL_ADC_CH, (int)TOOL_PIN_ADC,
                  (unsigned)cfg.ch_list.data, (unsigned)cfg.conv_cnt, (int)cfg.type);
    } else {
        PR_ERR("volt: adc init fail rt=%d ch=%d pin=P%d", rt, TOOL_ADC_CH, (int)TOOL_PIN_ADC);
    }
    return rt;
}

/**
 * @brief Stop servo PWM on P8
 * @return none
 */
static void __pwm_release(void)
{
    if (s_pwm_on) {
        tkl_pwm_stop(TOOL_PWM_CH);
        tkl_pwm_deinit(TOOL_PWM_CH);
        s_pwm_on = false;
    }
}

/**
 * @brief Claim P8 as 50 Hz servo PWM
 * @return OPRT_OK on success
 */
static OPERATE_RET __pwm_claim(void)
{
    TUYA_PWM_BASE_CFG_T cfg;
    OPERATE_RET rt;
    if (s_pwm_on) {
        return OPRT_OK;
    }
    memset(&cfg, 0, sizeof(cfg));
    cfg.duty = __servo_duty(s_servo_deg);
    cfg.frequency = TOOL_SERVO_HZ;
    cfg.polarity = TUYA_PWM_POSITIVE;
    rt = tkl_pwm_init(TOOL_PWM_CH, &cfg);
    if (rt != OPRT_OK) {
        PR_ERR("pwm init %d", rt);
        return rt;
    }
    rt = tkl_pwm_start(TOOL_PWM_CH);
    if (rt == OPRT_OK) {
        s_pwm_on = true;
        PR_NOTICE("servo: pwm init ok ch=%d pin=P8", (int)TOOL_PWM_CH);
    } else {
        tkl_pwm_deinit(TOOL_PWM_CH);
        PR_ERR("pwm start %d", rt);
    }
    return rt;
}

/**
 * @brief Update the running servo pulse width
 * @param[in] deg target angle
 * @return none
 */
static void __servo_apply(uint32_t deg)
{
    TUYA_PWM_BASE_CFG_T cfg;
    if (__pwm_claim() != OPRT_OK) {
        return;
    }
    memset(&cfg, 0, sizeof(cfg));
    cfg.duty = __servo_duty(deg);
    cfg.frequency = TOOL_SERVO_HZ;
    cfg.polarity = TUYA_PWM_POSITIVE;
    tkl_pwm_info_set(TOOL_PWM_CH, &cfg);
}

/**
 * @brief Configure a pin as push-pull output
 * @param[in] pin GPIO number
 * @param[in] lvl initial level
 * @return none
 */
static void __pin_out(TUYA_GPIO_NUM_E pin, TUYA_GPIO_LEVEL_E lvl)
{
    TUYA_GPIO_BASE_CFG_T cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.mode = TUYA_GPIO_PUSH_PULL;
    cfg.direct = TUYA_GPIO_OUTPUT;
    cfg.level = lvl;
    tkl_gpio_init(pin, &cfg);
}

/**
 * @brief Configure a pin as input with pulldown
 * @param[in] pin GPIO number
 * @return none
 */
static void __pin_in_pd(TUYA_GPIO_NUM_E pin)
{
    TUYA_GPIO_BASE_CFG_T cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.mode = TUYA_GPIO_PULLDOWN;
    cfg.direct = TUYA_GPIO_INPUT;
    cfg.level = TUYA_GPIO_LEVEL_LOW;
    tkl_gpio_init(pin, &cfg);
}

/**
 * @brief Read whether a GPIO input is high
 * @param[in] pin GPIO number
 * @return true if the pin reads high
 */
static bool __pin_is_high(TUYA_GPIO_NUM_E pin)
{
    TUYA_GPIO_LEVEL_E lvl = TUYA_GPIO_LEVEL_LOW;
    tkl_gpio_read(pin, &lvl);
    return (lvl == TUYA_GPIO_LEVEL_HIGH);
}

/**
 * @brief Test one continuity direction: sense must follow drive high and low
 * @param[in] drive output pin
 * @param[in] sense input pin
 * @return true if the loop is closed in this direction
 * @note Discharge the sense pad first. A floating pin stays low against the
 *       pulldown and must not be reported as closed.
 */
static bool __probe_dir(TUYA_GPIO_NUM_E drive, TUYA_GPIO_NUM_E sense)
{
    __pin_out(sense, TUYA_GPIO_LEVEL_LOW);
    tal_system_sleep(1);
    __pin_in_pd(sense);
    __pin_out(drive, TUYA_GPIO_LEVEL_LOW);
    tal_system_sleep(TOOL_CONT_SETTLE_MS);
    if (__pin_is_high(sense)) {
        return false;
    }
    tkl_gpio_write(drive, TUYA_GPIO_LEVEL_HIGH);
    tal_system_sleep(TOOL_CONT_SETTLE_MS);
    if (!__pin_is_high(sense)) {
        return false;
    }
    tkl_gpio_write(drive, TUYA_GPIO_LEVEL_LOW);
    tal_system_sleep(TOOL_CONT_SETTLE_MS);
    if (__pin_is_high(sense)) {
        return false;
    }
    return true;
}

/**
 * @brief Park both continuity pins as pulldown inputs
 * @return none
 */
static void __cont_idle_pins(void)
{
    __pin_in_pd(TOOL_PIN_DRIVE);
    __pin_in_pd(TOOL_PIN_SENSE);
}

/**
 * @brief Bidirectional continuity sample with simple debounce
 * @param[out] changed true if the published state flipped
 * @param[out] closed latest published state
 * @return none
 */
static void __poll_cont(bool *changed, bool *closed)
{
    bool raw;
    raw = __probe_dir(TOOL_PIN_DRIVE, TOOL_PIN_SENSE) ||
          __probe_dir(TOOL_PIN_SENSE, TOOL_PIN_DRIVE);
    __cont_idle_pins();
    if (raw) {
        s_open_hits = 0;
        if (s_cont_hits < 255) {
            s_cont_hits++;
        }
        if (!s_cont_closed && s_cont_hits >= TOOL_CONT_STABLE) {
            s_cont_closed = true;
            s_beep_on = s_beep_enabled;
            *changed = true;
        }
    } else {
        s_cont_hits = 0;
        if (s_open_hits < 255) {
            s_open_hits++;
        }
        if (s_cont_closed && s_open_hits >= TOOL_CONT_STABLE) {
            s_cont_closed = false;
            s_beep_on = false;
            *changed = true;
        }
    }
    *closed = s_cont_closed;
    if (__ms_due(&s_cont_log_ms, TOOL_CONT_LOG_MS)) {
        PR_NOTICE("cont: raw=%d closed=%d hits_c=%u hits_o=%u pins=P%d/P%d",
                  (int)raw, (int)s_cont_closed, (unsigned)s_cont_hits,
                  (unsigned)s_open_hits, (int)TOOL_PIN_DRIVE, (int)TOOL_PIN_SENSE);
    }
}

/**
 * @brief Temporarily mux the voltage pin as a floating digital input
 * @param[out] level HIGH if the pin looks like logic-1 (~3.3 V)
 * @return OPRT_OK on success
 * @note Steals the ADC pin. Caller must re-claim ADC afterwards.
 */
static OPERATE_RET __volt_read_gpio(TUYA_GPIO_LEVEL_E *level)
{
    TUYA_GPIO_BASE_CFG_T cfg;
    OPERATE_RET rt;
    memset(&cfg, 0, sizeof(cfg));
    cfg.direct = TUYA_GPIO_INPUT;
    cfg.mode = TUYA_GPIO_FLOATING;
    cfg.level = TUYA_GPIO_LEVEL_LOW;
    __adc_release();
    rt = tkl_gpio_init(TOOL_PIN_ADC, &cfg);
    if (rt != OPRT_OK) {
        return rt;
    }
    rt = tkl_gpio_read(TOOL_PIN_ADC, level);
    tkl_gpio_deinit(TOOL_PIN_ADC);
    return rt;
}

/**
 * @brief Average a few ADC voltage readings
 * @param[out] millivolt averaged millivolts
 * @return true if at least one sample succeeded
 */
static bool __poll_volt(uint32_t *millivolt)
{
    int32_t acc = 0;
    int32_t last_mv = 0;
    int32_t raw = -1;
    uint32_t n = 0;
    uint32_t i;
    OPERATE_RET adc_rt;
    OPERATE_RET raw_rt = OPRT_COM_ERROR;
    OPERATE_RET mv_rt = OPRT_COM_ERROR;
    bool do_log;
    bool do_gpio;
    adc_rt = __adc_claim();
    if (adc_rt != OPRT_OK) {
        PR_ERR("volt: claim ADC fail rt=%d", adc_rt);
        return false;
    }
    do_log = __ms_due(&s_volt_log_ms, TOOL_VOLT_LOG_MS);
    do_gpio = __ms_due(&s_volt_gpio_log_ms, TOOL_VOLT_GPIO_LOG_MS);
    if (do_log) {
        raw = 0;
        raw_rt = tkl_adc_read_single_channel(TOOL_ADC_PORT, TOOL_ADC_CH, &raw);
    }
    for (i = 0; i < TOOL_VOLT_AVG; i++) {
        int32_t mv = 0;
        mv_rt = tkl_adc_read_voltage(TOOL_ADC_PORT, &mv, 1);
        if (mv_rt == OPRT_OK) {
            if (mv < 0) {
                mv = 0;
            }
            last_mv = mv;
            acc += mv;
            n++;
        }
    }
    if (n == 0) {
        PR_ERR("volt: read_voltage fail rt=%d adc_on=%d", mv_rt, (int)s_adc_on);
        return false;
    }
    *millivolt = (uint32_t)(acc / (int32_t)n);
    if (*millivolt > TOOL_VOLT_MAX_MV) {
        *millivolt = TOOL_VOLT_MAX_MV;
    }
    if (do_log) {
        PR_NOTICE("volt: adc_on=%d ch=%d pin=P%d ref=%umV raw_rt=%d raw=%d mv_rt=%d last=%dmV avg=%umV n=%u/%u",
                  (int)s_adc_on, TOOL_ADC_CH, (int)TOOL_PIN_ADC,
                  (unsigned)tkl_adc_ref_voltage_get(TOOL_ADC_PORT),
                  raw_rt, raw, mv_rt, last_mv, (unsigned)*millivolt,
                  (unsigned)n, (unsigned)TOOL_VOLT_AVG);
    }
    if (do_gpio) {
        TUYA_GPIO_LEVEL_E lvl = TUYA_GPIO_LEVEL_LOW;
        OPERATE_RET grt = __volt_read_gpio(&lvl);
        PR_NOTICE("volt: gpio P%d digital rt=%d level=%s (HIGH=3.3V reached the ADC pin)",
                  (int)TOOL_PIN_ADC, grt, (lvl == TUYA_GPIO_LEVEL_HIGH) ? "HIGH" : "LOW");
        adc_rt = __adc_claim();
        if (adc_rt != OPRT_OK) {
            PR_ERR("volt: re-claim ADC after gpio probe rt=%d", adc_rt);
        }
    }
    return true;
}

/**
 * @brief Advance the optional servo sweep
 * @param[in] elapsed_ms tools-thread period
 * @param[out] deg_out angle to publish, or NULL
 * @return true if the UI angle should be refreshed
 */
static bool __poll_servo(uint32_t elapsed_ms, uint32_t *deg_out)
{
    uint32_t step_ms;
    uint32_t deg;
    if (!s_sweep_on) {
        s_sweep_acc = 0;
        __servo_apply(s_servo_deg);
        return false;
    }
    step_ms = s_sweep_period_ms / 36;
    if (step_ms < 20) {
        step_ms = 20;
    }
    s_sweep_acc += elapsed_ms;
    if (s_sweep_acc < step_ms) {
        return false;
    }
    s_sweep_acc = 0;
    deg = s_servo_deg;
    if (deg >= TOOL_SERVO_MAX) {
        s_sweep_dir = -1;
    } else if (deg == 0) {
        s_sweep_dir = 1;
    }
    if ((s_sweep_dir > 0 && deg < TOOL_SERVO_MAX) ||
        (s_sweep_dir < 0 && deg > 0)) {
        deg = (uint32_t)((int32_t)deg + s_sweep_dir * 5);
    }
    s_servo_deg = deg;
    __servo_apply(deg);
    *deg_out = deg;
    return true;
}

/**
 * @brief Stop continuity tone without touching the UI lock
 * @return true if the published continuity state flipped to open
 */
static bool __cont_silence(void)
{
    bool flipped = s_cont_closed;
    s_beep_on = false;
    s_cont_hits = 0;
    s_open_hits = 0;
    s_cont_closed = false;
    return flipped;
}

/**
 * @brief Toolbox page changed
 * @param[in] tab new page
 * @return none
 */
static void __on_tab(APP_UI_TAB_E tab)
{
    tal_mutex_lock(s_lock);
    s_tab = tab;
    if (tab != APP_UI_TAB_CONT) {
        (void)__cont_silence();
    }
    tal_mutex_unlock(s_lock);
}

/**
 * @brief Slider set a new servo angle
 * @param[in] degree 0~180
 * @return none
 */
static void __on_servo(uint32_t degree)
{
    tal_mutex_lock(s_lock);
    s_servo_deg = (degree > TOOL_SERVO_MAX) ? TOOL_SERVO_MAX : degree;
    if (s_toolbox_on && s_tab == APP_UI_TAB_SERVO) {
        __servo_apply(s_servo_deg);
    }
    tal_mutex_unlock(s_lock);
}

/**
 * @brief Sweep switch or period chip changed
 * @param[in] on sweep enabled
 * @param[in] period_ms full 0~180~0 period
 * @return none
 */
static void __on_sweep(bool on, uint32_t period_ms)
{
    tal_mutex_lock(s_lock);
    s_sweep_on = on;
    if (period_ms >= 200) {
        s_sweep_period_ms = period_ms;
    }
    s_sweep_acc = 0;
    tal_mutex_unlock(s_lock);
}

/**
 * @brief Toolbox shown or hidden
 * @param[in] toolbox_visible true while the toolbox screen is up
 * @return none
 */
static void __on_visible(bool toolbox_visible)
{
    tal_mutex_lock(s_lock);
    s_toolbox_on = toolbox_visible;
    if (!toolbox_visible) {
        (void)__cont_silence();
        __pwm_release();
    }
    tal_mutex_unlock(s_lock);
}

/**
 * @brief Enable or mute the continuity speaker
 * @param[in] enabled true to allow beeps
 * @return none
 */
static void __on_beep_en(bool enabled)
{
    tal_mutex_lock(s_lock);
    s_beep_enabled = enabled;
    s_beep_on = enabled && s_cont_closed && s_toolbox_on && (s_tab == APP_UI_TAB_CONT);
    tal_mutex_unlock(s_lock);
    if (!enabled && s_audio != NULL) {
        tdl_audio_play_stop(s_audio);
    }
}

/**
 * @brief Play repeating "be" tones while the loop is closed
 * @param[in] arg unused
 * @return none
 */
static void __beep_task(void *arg)
{
    (void)arg;
    while (1) {
        if (s_beep_on && s_audio != NULL && s_tone != NULL) {
            tdl_audio_play(s_audio, (uint8_t *)s_tone, s_tone_bytes);
            tal_system_sleep(TOOL_BEEP_GAP_MS);
        } else {
            tal_system_sleep(20);
        }
    }
}

/**
 * @brief Sample the active tool and refresh the UI
 * @param[in] arg unused
 * @return none
 */
static void __tools_task(void *arg)
{
    (void)arg;
    while (1) {
        bool visible;
        APP_UI_TAB_E tab;
        bool have_mv = false;
        bool cont_changed = false;
        bool cont_closed = false;
        bool have_deg = false;
        bool silenced = false;
        uint32_t mv = 0;
        uint32_t deg = 0;
        tal_mutex_lock(s_lock);
        visible = s_toolbox_on;
        tab = s_tab;
        if (!visible || tab != APP_UI_TAB_CONT) {
            silenced = __cont_silence();
        }
        if (!visible || tab != APP_UI_TAB_SERVO) {
            __pwm_release();
        }
        if (visible) {
            if (tab == APP_UI_TAB_VOLT) {
                have_mv = __poll_volt(&mv);
            } else if (tab == APP_UI_TAB_CONT) {
                __poll_cont(&cont_changed, &cont_closed);
            } else {
                have_deg = __poll_servo(TOOL_POLL_MS, &deg);
            }
        }
        tal_mutex_unlock(s_lock);
        if (silenced || cont_changed) {
            if (s_led != NULL) {
                tdl_led_set_status(s_led, (cont_closed && !silenced) ? TDL_LED_ON : TDL_LED_OFF);
            }
            app_ui_set_continuity(cont_closed && !silenced);
        }
        if (have_mv) {
            app_ui_set_voltage_mv(mv);
        }
        if (have_deg) {
            app_ui_set_servo_deg(deg);
        }
        tal_system_sleep(TOOL_POLL_MS);
    }
}

/**
 * @brief Build one 2 kHz square-wave "be" burst
 * @return OPRT_OK on success
 */
static OPERATE_RET __tone_build(void)
{
    uint32_t samples = (TOOL_BEEP_RATE * TOOL_BEEP_MS) / 1000;
    uint32_t half = TOOL_BEEP_RATE / (TOOL_BEEP_HZ * 2);
    uint32_t i;
    if (samples < 16 || half == 0) {
        return OPRT_INVALID_PARM;
    }
    s_tone = (int16_t *)tal_malloc(samples * sizeof(int16_t));
    if (s_tone == NULL) {
        return OPRT_MALLOC_FAILED;
    }
    s_tone_bytes = samples * sizeof(int16_t);
    for (i = 0; i < samples; i++) {
        s_tone[i] = ((i / half) & 1u) ? (int16_t)TOOL_BEEP_AMP : (int16_t)(-TOOL_BEEP_AMP);
    }
    return OPRT_OK;
}

/**
 * @brief Open the board speaker for playback-only beeps
 * @return OPRT_OK on success
 */
static OPERATE_RET __audio_open(void)
{
    OPERATE_RET rt;
    TDL_AUDIO_INFO_T info;
    rt = tdl_audio_find(AUDIO_CODEC_NAME, &s_audio);
    if (rt != OPRT_OK) {
        PR_ERR("audio find %d", rt);
        return rt;
    }
    rt = tdl_audio_open(s_audio, NULL);
    if (rt != OPRT_OK) {
        PR_ERR("audio open %d", rt);
        s_audio = NULL;
        return rt;
    }
    memset(&info, 0, sizeof(info));
    tdl_audio_get_info(s_audio, &info);
    tdl_audio_volume_set(s_audio, 70);
    PR_NOTICE("audio beep rate=%u ch=%u bits=%u",
              info.sample_rate, info.sample_ch_num, info.sample_bits);
    return OPRT_OK;
}

/**
 * @brief Open the onboard LED used as continuity feedback
 * @return none
 */
static void __led_open(void)
{
#if defined(LED_NAME)
    s_led = tdl_led_find_dev(LED_NAME);
    if (s_led != NULL && tdl_led_open(s_led) == OPRT_OK) {
        tdl_led_set_status(s_led, TDL_LED_OFF);
    } else {
        s_led = NULL;
    }
#endif
}

/**
 * @brief Open ADC / GPIO / PWM / speaker and start the tools thread
 * @return OPRT_OK on success
 */
OPERATE_RET app_tools_init(void)
{
    THREAD_CFG_T thrd;
    OPERATE_RET rt;
    if (tal_mutex_create_init(&s_lock) != OPRT_OK) {
        return OPRT_COM_ERROR;
    }
    __cont_idle_pins();
    __led_open();
    rt = __tone_build();
    if (rt != OPRT_OK) {
        PR_ERR("tone build %d", rt);
        return rt;
    }
    rt = __audio_open();
    if (rt != OPRT_OK) {
        PR_ERR("speaker unavailable, continuity stays silent");
    }
    app_ui_set_tool_cbs(__on_tab, __on_servo, __on_sweep, __on_visible, __on_beep_en);
    memset(&thrd, 0, sizeof(thrd));
    thrd.stackDepth = 1024 * 4;
    thrd.priority = THREAD_PRIO_2;
    thrd.thrdname = "app_tools";
    rt = tal_thread_create_and_start(&s_tools_th, NULL, NULL, __tools_task, NULL, &thrd);
    if (rt != OPRT_OK) {
        return rt;
    }
    memset(&thrd, 0, sizeof(thrd));
    thrd.stackDepth = 1024 * 6;
    thrd.priority = THREAD_PRIO_3;
    thrd.thrdname = "app_beep";
    rt = tal_thread_create_and_start(&s_beep_th, NULL, NULL, __beep_task, NULL, &thrd);
    if (rt != OPRT_OK) {
        return rt;
    }
    PR_NOTICE("tools ready: volt P22/ch5, cont P6/P7, servo P8/pwm6, beep speaker");
    return OPRT_OK;
}
