/**
 * @file app_dht11.h
 * @brief DHT11 temperature/humidity sensor driver + self-test
 * @version 1.2
 * @date 2026-08-13
 * @copyright Copyright (c) Tuya Inc.
 */
#ifndef __APP_DHT11_H__
#define __APP_DHT11_H__

#ifdef __cplusplus
extern "C" {
#endif

#include "tuya_cloud_types.h"

/* ---------------------------------------------------------------------------
 * Type definitions
 * --------------------------------------------------------------------------- */
typedef struct {
    uint8_t humidity;     /* Relative humidity, integer %RH */
    uint8_t temperature;  /* Temperature, integer °C */
} APP_DHT11_DATA_T;

/* ---------------------------------------------------------------------------
 * Function declarations
 * --------------------------------------------------------------------------- */
/**
 * @brief Initialize DHT11 (GPIO2 + timer0)
 * @return OPRT_OK on success
 */
OPERATE_RET app_dht11_init(void);

/**
 * @brief Deinitialize DHT11 and release GPIO + timer
 * @return OPRT_OK on success
 */
OPERATE_RET app_dht11_deinit(void);

/**
 * @brief Read one DHT11 sample
 * @param[out] data humidity and temperature
 * @return OPRT_OK on success
 * @note Interval between calls should be >= 2 seconds
 */
OPERATE_RET app_dht11_read(APP_DHT11_DATA_T *data);

/**
 * @brief Self-test init
 * @return OPRT_OK on success
 */
OPERATE_RET app_dht11_test_init(void);

/**
 * @brief Self-test one sample: read + print logs
 * @return OPRT_OK on success
 */
OPERATE_RET app_dht11_test_once(void);

/**
 * @brief Self-test teardown: release resources
 * @return none
 */
void app_dht11_test_deinit(void);

#ifdef __cplusplus
}
#endif

#endif /* __APP_DHT11_H__ */
