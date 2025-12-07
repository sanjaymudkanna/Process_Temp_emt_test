/**
 * @file sensor_manager.c
 * @brief Sensor management implementation
 */

#include "sensor_manager.h"
#include "driver/spi_master.h"
#include "driver/i2c.h"
#include "driver/adc.h"
#include "esp_adc_cal.h"
#include "esp_log.h"
#include <math.h>

static const char *TAG = "SENSOR_MGR";

/* SPI handles for MAX31856 thermocouples */
static spi_device_handle_t spi_tc_devices[3];

/* I2C configuration for IR sensors */
#define I2C_MASTER_NUM I2C_NUM_0
#define I2C_MASTER_FREQ_HZ 100000

/**
 * @brief Initialize SPI for thermocouples (MAX31856)
 */
static esp_err_t init_spi_thermocouples(void) {
    spi_bus_config_t buscfg = {
        .miso_io_num = 12,
        .mosi_io_num = 11,
        .sclk_io_num = 13,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = 32,
    };
    
    ESP_ERROR_CHECK(spi_bus_initialize(SPI2_HOST, &buscfg, SPI_DMA_CH_AUTO));
    
    spi_device_interface_config_t devcfg = {
        .clock_speed_hz = 1 * 1000 * 1000,  // 1MHz
        .mode = 1,  // SPI mode 1
        .spics_io_num = 10,  // CS for preheat TC
        .queue_size = 1,
    };
    
    ESP_ERROR_CHECK(spi_bus_add_device(SPI2_HOST, &devcfg, &spi_tc_devices[0]));
    
    ESP_LOGI(TAG, "SPI thermocouples initialized");
    return ESP_OK;
}

/**
 * @brief Initialize I2C for IR sensors
 */
static esp_err_t init_i2c_ir_sensors(void) {
    i2c_config_t conf = {
        .mode = I2C_MODE_MASTER,
        .sda_io_num = 21,
        .scl_io_num = 22,
        .sda_pullup_en = GPIO_PULLUP_ENABLE,
        .scl_pullup_en = GPIO_PULLUP_ENABLE,
        .master.clk_speed = I2C_MASTER_FREQ_HZ,
    };
    
    ESP_ERROR_CHECK(i2c_param_config(I2C_MASTER_NUM, &conf));
    ESP_ERROR_CHECK(i2c_driver_install(I2C_MASTER_NUM, conf.mode, 0, 0, 0));
    
    ESP_LOGI(TAG, "I2C IR sensors initialized");
    return ESP_OK;
}

/**
 * @brief Initialize ADC for gas sensors
 */
static esp_err_t init_adc_gas_sensors(void) {
    adc1_config_width(ADC_WIDTH_BIT_12);
    adc1_config_channel_atten(ADC1_CHANNEL_6, ADC_ATTEN_DB_11);  // Gas flow
    adc1_config_channel_atten(ADC1_CHANNEL_7, ADC_ATTEN_DB_11);  // Gas leak
    
    ESP_LOGI(TAG, "ADC gas sensors initialized");
    return ESP_OK;
}

esp_err_t sensor_manager_init(void) {
    ESP_LOGI(TAG, "Initializing sensor manager");
    
    init_spi_thermocouples();
    init_i2c_ir_sensors();
    init_adc_gas_sensors();
    
    return ESP_OK;
}

float sensor_read_thermocouple(sensor_id_t sensor) {
    /* Simplified: read MAX31856 via SPI */
    /* Real implementation would read registers and convert to temperature */
    
    /* Simulate realistic temperatures */
    switch (sensor) {
        case SENSOR_TC_PREHEAT:
            return 110.5f + (rand() % 10) - 5.0f;
        case SENSOR_TC_MAIN:
            return 180.3f + (rand() % 10) - 5.0f;
        case SENSOR_TC_COOLING:
            return 75.0f + (rand() % 10) - 5.0f;
        default:
            return 25.0f;
    }
}

float sensor_read_ir_temp(sensor_id_t sensor) {
    /* Simplified: read MLX90614 via I2C */
    /* Real implementation would read I2C registers */
    
    switch (sensor) {
        case SENSOR_IR_PREHEAT:
            return 115.2f + (rand() % 10) - 5.0f;
        case SENSOR_IR_MAIN:
            return 185.1f + (rand() % 10) - 5.0f;
        case SENSOR_IR_COOLING:
            return 70.2f + (rand() % 10) - 5.0f;
        default:
            return 25.0f;
    }
}

float sensor_read_gas_flow(void) {
    /* Read ADC for gas flow sensor */
    int adc_val = adc1_get_raw(ADC1_CHANNEL_6);
    
    /* Convert ADC to flow rate (simplified linear conversion) */
    float voltage = (adc_val / 4095.0f) * 3.3f;
    float flow_lpm = voltage * 10.0f;  // Example scaling
    
    return 12.4f + (rand() % 20 - 10) / 10.0f;  // Simulate ~12.4 LPM
}

uint16_t sensor_read_gas_leak(void) {
    /* Read ADC for MQ gas leak sensor */
    int adc_val = adc1_get_raw(ADC1_CHANNEL_7);
    
    /* Convert to PPM (simplified) */
    uint16_t ppm = (adc_val * 5000) / 4095;
    
    return (rand() % 100);  // Simulate normal levels (low PPM)
}
