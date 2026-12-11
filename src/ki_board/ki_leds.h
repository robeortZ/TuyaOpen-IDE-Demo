/**
 * @file ki_leds.h
 * @brief 7x WS2812 under K1–K6 + EC11 (SPI1 MOSI / P4).
 */

#ifndef __KI_LEDS_H__
#define __KI_LEDS_H__

#include <stdbool.h>
#include <stdint.h>

#include "tuya_cloud_types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define KI_LEDS_COUNT 7U

OPERATE_RET ki_leds_init(void);

/** Master enable from Settings. Off = all dark. */
void ki_leds_set_enabled(bool on);
bool ki_leds_get_enabled(void);

/** Soft idle glow when enabled; call from the UI housekeeping timer. */
void ki_leds_tick(uint32_t now_ms);

/** Flash one key LED (id 0..5 = K1..K6, 6 = encoder). */
void ki_leds_key_flash(uint8_t id);

#ifdef __cplusplus
}
#endif

#endif /* __KI_LEDS_H__ */
