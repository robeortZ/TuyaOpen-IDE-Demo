/**
 * @file ki_board.h
 * @brief ki-board (T5AI Core + 320x240 ST7789 + 6 keys + EC11) board layer.
 *
 * The qianwen firmware owns this board: it registers the ST7789 panel as the
 * TuyaOpen display (so LVGL can render to it), scans the six physical keys and
 * the EC11 rotary encoder, and measures the 1S Li-ion cell.
 *
 * Pin map mirrors apps/ki-board-on-tuya/firmware/app/common/include/ak_board_io.h
 * (v0.3 expansion baseboard). Do not change one side without the other.
 */

#ifndef __KI_BOARD_H__
#define __KI_BOARD_H__

#include <stdbool.h>
#include <stdint.h>

#include "tuya_cloud_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/***********************************************************
************************macro define************************
***********************************************************/

/* Six keys, numbered in physical order on the board. */
#define KI_KEY_COUNT        6
#define KI_KEY1_PIN         TUYA_GPIO_NUM_24
#define KI_KEY2_PIN         TUYA_GPIO_NUM_26
#define KI_KEY3_PIN         TUYA_GPIO_NUM_23
#define KI_KEY4_PIN         TUYA_GPIO_NUM_32
#define KI_KEY5_PIN         TUYA_GPIO_NUM_27
#define KI_KEY6_PIN         TUYA_GPIO_NUM_25

/* EC11: A/P20, B/P21 quadrature (external pull-ups), SW/P22 active-low push. */
#define KI_ENC_A_PIN        TUYA_GPIO_NUM_20
#define KI_ENC_B_PIN        TUYA_GPIO_NUM_21
#define KI_ENC_SW_PIN       TUYA_GPIO_NUM_22

/* ST7789 240x320 panel wired as a 320x240 landscape screen on SPI0. */
#define KI_LCD_NAME         "ki_lcd"
#define KI_LCD_SPI_PORT     TUYA_SPI_NUM_0
#define KI_LCD_CS_PIN       TUYA_GPIO_NUM_15
#define KI_LCD_DC_PIN       TUYA_GPIO_NUM_17
#define KI_LCD_RST_PIN      TUYA_GPIO_NUM_6
#define KI_LCD_BL_PIN       TUYA_GPIO_NUM_8
#define KI_LCD_TE_PIN       TUYA_GPIO_NUM_7
#define KI_LCD_WIDTH        320
#define KI_LCD_HEIGHT       240
#define KI_LCD_SPI_CLOCK_HZ 48000000U
#define KI_LCD_MADCTL       0xA0 /* MY | MV: landscape, rotated 180 deg vs 0x60 */

/* Battery: BAT -> 3M/1M divider -> ADC_BAT = P28 = SARADC channel 4. */
#define KI_BAT_ADC_CHANNEL  4

/** One input event, consumed by the UI from its own (LVGL) thread. */
typedef enum {
    KI_EVT_NONE = 0,
    KI_EVT_KEY_DOWN,   /**< id = 0..5 (K1..K6) or KI_EVT_ID_ENC */
    KI_EVT_KEY_UP,
    KI_EVT_KEY_LONG,   /**< held >= 700 ms, emitted once */
    KI_EVT_ENCODER,    /**< delta = -1 / +1 per detent */
} KI_EVT_TYPE_E;

/** Event-source id for the encoder push switch. */
#define KI_EVT_ID_ENC 6

typedef struct {
    uint8_t  type;  /**< KI_EVT_TYPE_E */
    uint8_t  id;    /**< key index 0..5, KI_EVT_ID_ENC for the encoder push */
    int8_t   delta; /**< encoder detents, -1 / +1 */
} KI_EVENT_T;

/***********************************************************
***********************typedef define***********************
***********************************************************/

/***********************************************************
********************function declaration********************
***********************************************************/

/**
 * @brief Register the ST7789 panel under CONFIG_DISPLAY_NAME so that
 *        lv_vendor_init() finds it. Must be called before tuya_lvgl_init().
 */
OPERATE_RET ki_display_register(void);

/**
 * @brief Start key / encoder scanning and the battery measurement timer.
 *        Safe to call before the UI exists; events are queued until polled.
 */
OPERATE_RET ki_board_init(void);

/**
 * @brief Pop one input event. Non-blocking, callable from the LVGL thread.
 */
bool ki_board_poll_event(KI_EVENT_T *out);

/**
 * @brief Battery state, refreshed every few seconds in the background.
 */
uint8_t ki_board_battery_percent(void);
bool    ki_board_battery_charging(void);

/**
 * @brief Display backlight level, 0..100.
 *
 * The panel backlight is a GPIO switch: hardware is off at 0 and on at any
 * non-zero value. The UI applies an LVGL dim overlay for intermediate levels.
 */
OPERATE_RET ki_board_set_brightness(uint8_t percent);
uint8_t     ki_board_get_brightness(void);

#ifdef __cplusplus
}
#endif

#endif /* __KI_BOARD_H__ */
