/**
 * @file ki_battery.h
 * @brief Battery gauge for the ki-board.
 */

#ifndef __KI_BATTERY_H__
#define __KI_BATTERY_H__

#include "tuya_cloud_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Open the ADC tap and start the 5 s gauge refresh. */
OPERATE_RET ki_battery_init(void);

/** @brief Last shown charge in percent (0..100). */
uint8_t ki_battery_percent(void);

/** @brief CHG_DET_N state: true while the charger pulls it low. */
bool ki_battery_charging(void);

#ifdef __cplusplus
}
#endif

#endif /* __KI_BATTERY_H__ */
