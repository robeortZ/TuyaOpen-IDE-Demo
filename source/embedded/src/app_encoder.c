/**
 * @file app_encoder.c
 * @brief Rotary encoder on GPIO3/4/5 (CLK/DT/SW)
 * @version 1.0
 * @date 2026-08-13
 * @copyright Copyright (c) Tuya Inc.
 *
 * @note KY-040 style: CLK fall + sample DT for direction; SW active-low.
 */
#include "app_encoder.h"

#include "tal_api.h"
#include "tkl_gpio.h"

/* ---------------------------------------------------------------------------
 * Macros
 * --------------------------------------------------------------------------- */
#define ENC_PIN_CLK            TUYA_GPIO_NUM_3
#define ENC_PIN_DT             TUYA_GPIO_NUM_4
#define ENC_PIN_SW             TUYA_GPIO_NUM_5
#define ENC_SW_DEBOUNCE_MS     40U

/* ---------------------------------------------------------------------------
 * File scope variables
 * --------------------------------------------------------------------------- */
static uint8_t s_ready = 0;
static volatile int32_t s_position = 0;
static volatile uint8_t s_pos_dirty = 0;
static uint8_t s_sw_last = 1; /* released = high with pull-up */
static uint32_t s_sw_change_ms = 0;

/* ---------------------------------------------------------------------------
 * Function implementations
 * --------------------------------------------------------------------------- */
/**
 * @brief CLK falling-edge IRQ: sample DT to decide direction
 * @param[in] args unused
 * @return none
 * @note Keep short — IRQ context
 */
static void __enc_clk_irq(void *args)
{
    TUYA_GPIO_LEVEL_E dt = TUYA_GPIO_LEVEL_HIGH;

    (void)args;
    if (tkl_gpio_read(ENC_PIN_DT, &dt) != OPRT_OK) {
        return;
    }
    /* Common KY-040: on CLK fall, DT high = CW, low = CCW (swap if reversed) */
    if (dt == TUYA_GPIO_LEVEL_HIGH) {
        s_position++;
    } else {
        s_position--;
    }
    s_pos_dirty = 1;
}

/**
 * @brief Initialize encoder GPIOs (CLK IRQ + DT/SW input)
 * @return OPRT_OK on success
 */
OPERATE_RET app_encoder_init(void)
{
    OPERATE_RET rt = OPRT_OK;
    TUYA_GPIO_BASE_CFG_T in_cfg = {
        .mode = TUYA_GPIO_PULLUP,
        .direct = TUYA_GPIO_INPUT,
        .level = TUYA_GPIO_LEVEL_HIGH,
    };
    TUYA_GPIO_IRQ_T irq = {
        .mode = TUYA_GPIO_IRQ_FALL,
        .cb = __enc_clk_irq,
        .arg = NULL,
    };

    if (s_ready) {
        return OPRT_OK;
    }

    rt = tkl_gpio_init(ENC_PIN_DT, &in_cfg);
    if (rt != OPRT_OK) {
        PR_ERR("encoder: DT gpio init failed %d", rt);
        return rt;
    }
    rt = tkl_gpio_init(ENC_PIN_SW, &in_cfg);
    if (rt != OPRT_OK) {
        PR_ERR("encoder: SW gpio init failed %d", rt);
        (void)tkl_gpio_deinit(ENC_PIN_DT);
        return rt;
    }
    rt = tkl_gpio_init(ENC_PIN_CLK, &in_cfg);
    if (rt != OPRT_OK) {
        PR_ERR("encoder: CLK gpio init failed %d", rt);
        (void)tkl_gpio_deinit(ENC_PIN_SW);
        (void)tkl_gpio_deinit(ENC_PIN_DT);
        return rt;
    }

    rt = tkl_gpio_irq_init(ENC_PIN_CLK, &irq);
    if (rt != OPRT_OK) {
        PR_ERR("encoder: CLK irq init failed %d", rt);
        (void)tkl_gpio_deinit(ENC_PIN_CLK);
        (void)tkl_gpio_deinit(ENC_PIN_SW);
        (void)tkl_gpio_deinit(ENC_PIN_DT);
        return rt;
    }
    rt = tkl_gpio_irq_enable(ENC_PIN_CLK);
    if (rt != OPRT_OK) {
        PR_ERR("encoder: CLK irq enable failed %d", rt);
        (void)tkl_gpio_irq_disable(ENC_PIN_CLK);
        (void)tkl_gpio_deinit(ENC_PIN_CLK);
        (void)tkl_gpio_deinit(ENC_PIN_SW);
        (void)tkl_gpio_deinit(ENC_PIN_DT);
        return rt;
    }

    s_position = 0;
    s_pos_dirty = 0;
    s_sw_last = 1;
    s_sw_change_ms = 0;
    s_ready = 1;

    PR_NOTICE("encoder: ready CLK=P%d DT=P%d SW=P%d",
              (int)ENC_PIN_CLK, (int)ENC_PIN_DT, (int)ENC_PIN_SW);
    return OPRT_OK;
}

/**
 * @brief Deinitialize encoder and release GPIOs
 * @return OPRT_OK on success
 */
OPERATE_RET app_encoder_deinit(void)
{
    if (!s_ready) {
        return OPRT_OK;
    }

    (void)tkl_gpio_irq_disable(ENC_PIN_CLK);
    (void)tkl_gpio_deinit(ENC_PIN_CLK);
    (void)tkl_gpio_deinit(ENC_PIN_DT);
    (void)tkl_gpio_deinit(ENC_PIN_SW);
    s_ready = 0;
    s_pos_dirty = 0;
    PR_NOTICE("encoder: deinit, GPIO%d/%d/%d released",
              (int)ENC_PIN_CLK, (int)ENC_PIN_DT, (int)ENC_PIN_SW);
    return OPRT_OK;
}

/**
 * @brief Self-test init
 * @return OPRT_OK on success
 */
OPERATE_RET app_encoder_test_init(void)
{
    OPERATE_RET rt = app_encoder_init();
    if (rt != OPRT_OK) {
        PR_ERR("encoder test: init failed %d", rt);
        return rt;
    }
    PR_NOTICE("encoder test: rotate shaft / press SW; pos starts at 0");
    return OPRT_OK;
}

/**
 * @brief Self-test tick: print on rotate / button press
 * @return OPRT_OK on success
 */
OPERATE_RET app_encoder_test_once(void)
{
    TUYA_GPIO_LEVEL_E sw = TUYA_GPIO_LEVEL_HIGH;
    uint32_t now = 0;
    int32_t pos = 0;
    uint8_t pressed = 0;

    if (!s_ready) {
        return OPRT_COM_ERROR;
    }

    if (s_pos_dirty) {
        TAL_ENTER_CRITICAL();
        pos = s_position;
        s_pos_dirty = 0;
        TAL_EXIT_CRITICAL();
        PR_NOTICE("encoder: position=%d", (int)pos);
    }

    if (tkl_gpio_read(ENC_PIN_SW, &sw) != OPRT_OK) {
        return OPRT_COM_ERROR;
    }
    pressed = (sw == TUYA_GPIO_LEVEL_LOW) ? 1U : 0U;
    now = tal_system_get_millisecond();
    if (pressed != s_sw_last) {
        if ((uint32_t)(now - s_sw_change_ms) >= ENC_SW_DEBOUNCE_MS) {
            s_sw_change_ms = now;
            s_sw_last = pressed;
            if (pressed) {
                PR_NOTICE("encoder: SW pressed (position=%d)", (int)s_position);
            } else {
                PR_NOTICE("encoder: SW released");
            }
        }
    }

    return OPRT_OK;
}

/**
 * @brief Self-test teardown: release resources
 * @return none
 */
void app_encoder_test_deinit(void)
{
    (void)app_encoder_deinit();
}
