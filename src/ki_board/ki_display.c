/**
 * @file ki_display.c
 * @brief Register the ki-board ST7789 panel as the TuyaOpen display device.
 *
 * The panel is a 240x320 ST7789P3 driven landscape through MADCTL 0xA0, so the
 * logical display is 320x240. The init sequence is the one verified on this
 * board by apps/ki-board-on-tuya (12P T280C7-C12-26, INVON required).
 */

#include "ki_board.h"

#include <string.h>

#include "tal_api.h"
#include "tdd_disp_st7789.h"
#include "tdd_display_spi.h"
#include "tdl_display_manage.h"
#include "tkl_gpio.h"

#define KI_LCD_CTRL_ACTIVE TUYA_GPIO_LEVEL_HIGH

static uint8_t s_brightness = 100;

/* Command list format: count, delay ms, count bytes... 0 terminates. */
static const uint8_t s_st7789_init_seq[] = {
    1,
    100,
    ST7789_SWRESET,
    1,
    50,
    ST7789_SLPOUT,
    2,
    10,
    ST7789_COLMOD,
    0x55,
    2,
    0,
    ST7789_VCMOFSET,
    0x1a,
    6,
    0,
    ST7789_PORCTRL,
    0x0c,
    0x0c,
    0x00,
    0x33,
    0x33,
    1,
    0,
    ST7789_INVON,
    2,
    0,
    ST7789_GCTRL,
    0x56,
    2,
    0,
    ST7789_VCOMS,
    0x18,
    2,
    0,
    ST7789_LCMCTRL,
    0x2c,
    2,
    0,
    ST7789_VDVVRHEN,
    0x01,
    2,
    0,
    ST7789_VRHS,
    0x1f,
    2,
    0,
    ST7789_VDVSET,
    0x20,
    2,
    0,
    ST7789_FRCTR2,
    0x0f,
    3,
    0,
    ST7789_PWCTRL1,
    0xa6,
    0xa1,
    2,
    0,
    ST7789_PWCTRL2,
    0x03,
    2,
    0,
    ST7789_MADCTL,
    KI_LCD_MADCTL,
    15,
    0,
    ST7789_PVGAMCTRL,
    0xd0,
    0x0d,
    0x14,
    0x0b,
    0x0b,
    0x07,
    0x3a,
    0x44,
    0x50,
    0x08,
    0x13,
    0x13,
    0x2d,
    0x32,
    15,
    0,
    ST7789_NVGAMCTRL,
    0xd0,
    0x0d,
    0x14,
    0x0b,
    0x0b,
    0x07,
    0x3a,
    0x44,
    0x50,
    0x08,
    0x13,
    0x13,
    0x2d,
    0x32,
    1,
    0,
    ST7789_SPI2EN,
    1,
    10,
    ST7789_INVON,
    1,
    10,
    ST7789_DISPON,
    0,
};

OPERATE_RET ki_display_register(void)
{
    DISP_SPI_DEVICE_CFG_T config;

    memset(&config, 0, sizeof(config));
    config.width     = KI_LCD_WIDTH;
    config.height    = KI_LCD_HEIGHT;
    config.pixel_fmt = TUYA_PIXEL_FMT_RGB565;
    config.rotation  = TUYA_DISPLAY_ROTATION_0; /* landscape is in MADCTL */
    config.port      = KI_LCD_SPI_PORT;
    config.spi_clk   = KI_LCD_SPI_CLOCK_HZ;
    config.cs_pin    = KI_LCD_CS_PIN;
    config.dc_pin    = KI_LCD_DC_PIN;
    config.rst_pin   = KI_LCD_RST_PIN;

    config.bl.type              = TUYA_DISP_BL_TP_GPIO;
    config.bl.gpio.pin          = KI_LCD_BL_PIN;
    config.bl.gpio.active_level = KI_LCD_CTRL_ACTIVE;
    config.power.pin            = TUYA_GPIO_NUM_MAX; /* panel VDD is 3V3 */
    config.power.active_level   = KI_LCD_CTRL_ACTIVE;

    /* FPC pin 7 (TE) reaches P7 through 10k; the panel drives it, so keep P7
     * high-impedance or it fights the panel's tearing output. */
    TUYA_GPIO_BASE_CFG_T te_cfg = {
        .mode   = TUYA_GPIO_FLOATING,
        .direct = TUYA_GPIO_INPUT,
        .level  = TUYA_GPIO_LEVEL_HIGH,
    };
    (void)tkl_gpio_init(KI_LCD_TE_PIN, &te_cfg);

    tdd_disp_spi_st7789_set_init_seq(s_st7789_init_seq);

    OPERATE_RET rt = tdd_disp_spi_st7789_register(DISPLAY_NAME, &config);
    if (rt != OPRT_OK) {
        PR_ERR("ki: ST7789 register failed (%d)", rt);
        return rt;
    }

    /* The LVGL port opens the device itself; make sure the registry knows it. */
    if (tdl_disp_find_dev(DISPLAY_NAME) == NULL) {
        PR_ERR("ki: display %s not found after register", DISPLAY_NAME);
        return OPRT_NOT_FOUND;
    }

    PR_NOTICE("ki: display %s registered (%dx%d)", DISPLAY_NAME, KI_LCD_WIDTH, KI_LCD_HEIGHT);
    return OPRT_OK;
}

OPERATE_RET ki_board_set_brightness(uint8_t percent)
{
    TDL_DISP_HANDLE_T hdl = tdl_disp_find_dev(DISPLAY_NAME);
    OPERATE_RET rt;

    if (hdl == NULL) {
        return OPRT_NOT_FOUND;
    }
    if (percent > 100) {
        percent = 100;
    }

    /* Backlight is GPIO: 0 = off, any non-zero = on. Intermediate dimming is
     * done by the LVGL overlay in the settings screen. */
    rt = tdl_disp_set_brightness(hdl, percent);
    if (rt == OPRT_OK) {
        s_brightness = percent;
    }
    PR_NOTICE("ki: backlight %u%% (GPIO %s), rt:%d", (unsigned)percent,
              percent ? "on" : "off", rt);
    return rt;
}

uint8_t ki_board_get_brightness(void)
{
    return s_brightness;
}
