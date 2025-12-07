/**
 * @file sensor_manager.h
 * @brief Sensor management interface for thermocouple, IR, gas sensors
 */

#ifndef SENSOR_MANAGER_H
#define SENSOR_MANAGER_H

#include "esp_err.h"
#include <stdint.h>

/* Sensor IDs */
typedef enum {
    SENSOR_TC_PREHEAT = 0,
    SENSOR_TC_MAIN,
    SENSOR_TC_COOLING,
    SENSOR_IR_PREHEAT,
    SENSOR_IR_MAIN,
    SENSOR_IR_COOLING,
} sensor_id_t;

/**
 * @brief Initialize sensor manager
 */
esp_err_t sensor_manager_init(void);

/**
 * @brief Read thermocouple temperature via SPI (MAX31856)
 */
float sensor_read_thermocouple(sensor_id_t sensor);

/**
 * @brief Read IR temperature sensor via I2C
 */
float sensor_read_ir_temp(sensor_id_t sensor);

/**
 * @brief Read gas flow sensor (ADC)
 */
float sensor_read_gas_flow(void);

/**
 * @brief Read gas leak sensor (MQ series, ADC)
 */
uint16_t sensor_read_gas_leak(void);

#endif // SENSOR_MANAGER_H
