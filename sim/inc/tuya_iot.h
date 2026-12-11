/* Minimal IoT client stub for the host UI harness. */
#ifndef __TUYA_IOT_H__
#define __TUYA_IOT_H__

#include <stdio.h>
#include <stdbool.h>

#define PR_NOTICE(...) do { printf(__VA_ARGS__); printf("\n"); } while (0)

typedef struct tuya_iot_client_t tuya_iot_client_t;
tuya_iot_client_t *tuya_iot_client_get(void);
const char *tuya_iot_devid_get(tuya_iot_client_t *client);
int tuya_iot_reset(tuya_iot_client_t *client);
bool tuya_iot_activated(tuya_iot_client_t *client);
#endif
