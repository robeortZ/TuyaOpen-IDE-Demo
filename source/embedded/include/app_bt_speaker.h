/**
 * @file app_bt_speaker.h
 * @brief Classic Bluetooth A2DP Source manager for connecting Bluetooth speakers
 *        (e.g., littleFUN) and routing chatbot PCM audio over SBC.
 */

#ifndef __APP_BT_SPEAKER_H__
#define __APP_BT_SPEAKER_H__

#include <stdint.h>
#include "tuya_cloud_types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define APP_BT_SPK_MAX_DEVICES  16
#define APP_BT_SPK_MAX_BONDS    8
#define APP_BT_SPK_NAME_LEN     32

typedef enum {
    APP_BT_SPK_STATE_IDLE = 0,
    APP_BT_SPK_STATE_CONNECTING,
    APP_BT_SPK_STATE_CONNECTED,
    APP_BT_SPK_STATE_FAILED,
} APP_BT_SPK_STATE_E;

typedef struct {
    uint8_t  bda[6];
    char     name[APP_BT_SPK_NAME_LEN + 1];
    BOOL_T   is_bonded;
    BOOL_T   is_connected;
} APP_BT_SPK_DEV_T;

typedef struct {
    APP_BT_SPK_STATE_E state;
    BOOL_T             streaming;
    BOOL_T             scanning;
    uint8_t            peer_bda[6];
    char               peer_name[APP_BT_SPK_NAME_LEN + 1];
    uint32_t           sample_rate;
    uint8_t            channels;
} APP_BT_SPK_STATUS_T;

OPERATE_RET app_bt_speaker_init(void);
void app_bt_speaker_scan_start(void);
void app_bt_speaker_scan_stop(void);
OPERATE_RET app_bt_speaker_connect(const uint8_t bda[6], const char *name);
OPERATE_RET app_bt_speaker_disconnect(void);
uint16_t app_bt_speaker_get_devices(APP_BT_SPK_DEV_T *out, uint16_t max_count);
void app_bt_speaker_get_status(APP_BT_SPK_STATUS_T *out);
void app_bt_speaker_set_volume(uint8_t vol_0_100);

#ifdef __cplusplus
}
#endif

#endif /* __APP_BT_SPEAKER_H__ */
