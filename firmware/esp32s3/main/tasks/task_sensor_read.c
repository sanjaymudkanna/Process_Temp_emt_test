/**
 * @file task_sensor_read.c
 * @brief High-priority sensor reading task with ISR integration
 * 
 * Priority: 5 (High)
 * Core: 0
 * Stack: 8KB
 * Period: 100ms
 */

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "esp_log.h"
#include "driver/gpio.h"
#include "task_config.h"
#include "sensor_manager.h"
#include "conveyor_manager.h"

static const char *TAG = "TASK_SENSOR";

/* Conveyor encoder ISR variables */
static volatile uint32_t encoder_pulse_count = 0;
static portMUX_TYPE encoder_spinlock = portMUX_INITIALIZER_UNLOCKED;

/**
 * @brief Conveyor encoder GPIO ISR handler
 * 
 * Minimal work in ISR - just increment counter
 * Actual processing happens in task
 */
static void IRAM_ATTR conveyor_encoder_isr_handler(void* arg) {
    portENTER_CRITICAL_ISR(&encoder_spinlock);
    encoder_pulse_count++;
    portEXIT_CRITICAL_ISR(&encoder_spinlock);
}

/**
 * @brief Setup conveyor encoder interrupt
 */
static void setup_conveyor_encoder_isr(void) {
    gpio_config_t io_conf = {
        .intr_type = GPIO_INTR_POSEDGE,
        .mode = GPIO_MODE_INPUT,
        .pin_bit_mask = (1ULL << CONFIG_CONVEYOR_ENCODER_GPIO),
        .pull_down_en = 0,
        .pull_up_en = 1,
    };
    gpio_config(&io_conf);
    
    gpio_install_isr_service(ESP_INTR_FLAG_IRAM);
    gpio_isr_handler_add(CONFIG_CONVEYOR_ENCODER_GPIO, conveyor_encoder_isr_handler, NULL);
    
    ESP_LOGI(TAG, "Encoder ISR configured on GPIO %d", CONFIG_CONVEYOR_ENCODER_GPIO);
}

/**
 * @brief Get conveyor speed from encoder pulses
 * @param interval_ms Measurement interval in milliseconds
 * @return Speed in cm/min
 */
static float get_conveyor_speed(uint32_t interval_ms) {
    portENTER_CRITICAL(&encoder_spinlock);
    uint32_t pulses = encoder_pulse_count;
    encoder_pulse_count = 0;
    portEXIT_CRITICAL(&encoder_spinlock);
    
    // Calculate speed: pulses per interval -> cm/min
    // Assuming 100 pulses/cm on encoder wheel
    float cm_per_pulse = 0.01f;  // 1/100
    float cm_traveled = pulses * cm_per_pulse;
    float speed_cm_per_min = (cm_traveled / interval_ms) * 60000.0f;
    
    return speed_cm_per_min;
}

/**
 * @brief Sensor reading task - samples all sensors at 10Hz
 */
void task_sensor_read(void *pvParameters) {
    ESP_LOGI(TAG, "Sensor read task started on core %d, priority %d",
             xPortGetCoreID(), uxTaskPriorityGet(NULL));
    
    /* Setup encoder ISR */
    setup_conveyor_encoder_isr();
    
    /* Sensor reading period */
    const TickType_t sample_period = pdMS_TO_TICKS(100);  // 10Hz
    TickType_t last_wake_time = xTaskGetTickCount();
    
    while (1) {
        /* Wait for next sample period */
        vTaskDelayUntil(&last_wake_time, sample_period);
        
        /* Check if OTA in progress - pause non-critical sampling if needed */
        EventBits_t bits = xEventGroupGetBits(system_events);
        if (bits & OTA_IN_PROGRESS_BIT) {
            continue;  // Skip this sample during OTA
        }
        
        /* Read all sensors */
        sensor_data_t sensor_data = {0};
        sensor_data.timestamp_us = esp_timer_get_time();
        
        /* Read thermocouples via SPI */
        sensor_data.zone_preheat_temp_c = sensor_read_thermocouple(SENSOR_TC_PREHEAT);
        sensor_data.zone_main_temp_c = sensor_read_thermocouple(SENSOR_TC_MAIN);
        sensor_data.zone_cooling_temp_c = sensor_read_thermocouple(SENSOR_TC_COOLING);
        
        /* Read IR sensors via I2C */
        sensor_data.ir_preheat_c = sensor_read_ir_temp(SENSOR_IR_PREHEAT);
        sensor_data.ir_main_c = sensor_read_ir_temp(SENSOR_IR_MAIN);
        sensor_data.ir_cooling_c = sensor_read_ir_temp(SENSOR_IR_COOLING);
        
        /* Get conveyor speed from encoder ISR count */
        sensor_data.conveyor_speed_cm_per_min = get_conveyor_speed(100);
        
        /* Read gas flow sensor (analog ADC) */
        sensor_data.gas_flow_lpm = sensor_read_gas_flow();
        
        /* Read burner status (GPIO) */
        sensor_data.burner_status = gpio_get_level(CONFIG_BURNER_STATUS_GPIO);
        
        /* Read flame sensor (GPIO) - critical for safety */
        sensor_data.flame_ok = gpio_get_level(CONFIG_FLAME_SENSOR_GPIO);
        
        /* Read gas leak sensor (ADC) */
        sensor_data.gas_leak_ppm = sensor_read_gas_leak();
        
        /* Push to sensor queue for processing task */
        if (xQueueSend(sensor_queue, &sensor_data, 0) != pdTRUE) {
            ESP_LOGW(TAG, "Sensor queue full, dropping sample");
        }
        
        /* If flame lost or gas leak detected, notify safety task immediately */
        if (!sensor_data.flame_ok || sensor_data.gas_leak_ppm > 1000) {
            xEventGroupSetBits(system_events, SAFETY_LOCKOUT_BIT);
        }
    }
}
