/**
 * @file task_processing.c
 * @brief Medium-priority data processing and analytics task
 * 
 * Computes rolling averages, RMS, dwell time, baking completeness score
 * 
 * Priority: 4 (Medium)
 * Core: 1
 * Stack: 10KB
 */

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "esp_log.h"
#include "task_config.h"
#include "telemetry_formatter.h"
#include <math.h>
#include <string.h>

static const char *TAG = "TASK_PROC";

/* Ring buffer for temperature history (for integration) */
#define TEMP_HISTORY_SIZE 300  // 30 seconds at 10Hz
typedef struct {
    uint64_t timestamp_us;
    float zone_preheat_temp;
    float zone_main_temp;
    float zone_cooling_temp;
    float conveyor_speed;
} temp_history_entry_t;

static temp_history_entry_t temp_history[TEMP_HISTORY_SIZE];
static uint16_t history_idx = 0;
static uint16_t history_count = 0;

/* Analytics state */
static uint32_t telemetry_seq = 0;

/**
 * @brief Compute dwell time for a zone
 * @param conveyor_speed_cm_per_min Conveyor speed
 * @param zone_length_cm Zone length in cm
 * @return Dwell time in seconds
 */
static float compute_dwell_time(float conveyor_speed_cm_per_min, float zone_length_cm) {
    if (conveyor_speed_cm_per_min < 0.1f) {
        return 0.0f;  // Avoid division by zero
    }
    float dwell_time_min = zone_length_cm / conveyor_speed_cm_per_min;
    return dwell_time_min * 60.0f;  // Convert to seconds
}

/**
 * @brief Compute RMS (Root Mean Square) of temperature fluctuations
 * @param temps Array of temperature samples
 * @param count Number of samples
 * @param mean Mean temperature
 * @return RMS value
 */
static float compute_rms(const float *temps, uint16_t count, float mean) {
    if (count == 0) return 0.0f;
    
    float sum_sq = 0.0f;
    for (uint16_t i = 0; i < count; i++) {
        float diff = temps[i] - mean;
        sum_sq += diff * diff;
    }
    return sqrtf(sum_sq / count);
}

/**
 * @brief Compute baking completeness score
 * 
 * Integrates temperature over time (area under curve) and compares to ideal profile.
 * Ideal profile: Main zone should accumulate 180°C * 20min = 3600 °C·min
 * 
 * @param zone_temps Array of temperature samples for main zone
 * @param zone_times Array of timestamps (microseconds)
 * @param count Number of samples
 * @return Completeness score (0.0 = undercooked, 1.0 = perfect, >1.0 = overcooked)
 */
static float compute_baking_completeness(const float *zone_temps, const uint64_t *zone_times, uint16_t count) {
    if (count < 2) return 0.0f;
    
    /* Ideal target: 3600 °C·min (180°C for 20 minutes) */
    const float IDEAL_INTEGRAL = 3600.0f;
    
    /* Compute area under temperature-time curve using trapezoidal integration */
    float integral = 0.0f;
    for (uint16_t i = 1; i < count; i++) {
        float dt_minutes = (zone_times[i] - zone_times[i-1]) / 60000000.0f;  // Convert us to minutes
        float avg_temp = (zone_temps[i] + zone_temps[i-1]) / 2.0f;
        integral += avg_temp * dt_minutes;
    }
    
    /* Compute completeness score */
    float completeness = integral / IDEAL_INTEGRAL;
    return completeness;
}

/**
 * @brief Check for anomalies in sensor data
 * @param data Sensor data
 * @param alarms Output string for alarm descriptions
 * @return Number of anomalies detected
 */
static int detect_anomalies(const sensor_data_t *data, char *alarms, size_t max_len) {
    int anomaly_count = 0;
    alarms[0] = '\0';
    
    /* High temperature alarms */
    if (data->zone_preheat_temp_c > 150.0f) {
        strncat(alarms, "PREHEAT_OVERHEAT;", max_len - strlen(alarms) - 1);
        anomaly_count++;
    }
    if (data->zone_main_temp_c > 220.0f) {
        strncat(alarms, "MAIN_OVERHEAT;", max_len - strlen(alarms) - 1);
        anomaly_count++;
    }
    
    /* Low temperature alarms */
    if (data->burner_status && data->zone_main_temp_c < 100.0f) {
        strncat(alarms, "MAIN_UNDERHEAT;", max_len - strlen(alarms) - 1);
        anomaly_count++;
    }
    
    /* Conveyor speed alarms */
    xSemaphoreTake(config_mutex, portMAX_DELAY);
    float speed_limit = device_config.conveyor_speed_limit;
    xSemaphoreGive(config_mutex);
    
    if (data->conveyor_speed_cm_per_min > speed_limit) {
        strncat(alarms, "CONVEYOR_OVERSPEED;", max_len - strlen(alarms) - 1);
        anomaly_count++;
    }
    if (data->conveyor_speed_cm_per_min < 10.0f && data->burner_status) {
        strncat(alarms, "CONVEYOR_STALL;", max_len - strlen(alarms) - 1);
        anomaly_count++;
    }
    
    /* Gas leak alarm */
    if (data->gas_leak_ppm > 1000) {
        strncat(alarms, "GAS_LEAK_DETECTED;", max_len - strlen(alarms) - 1);
        anomaly_count++;
    }
    
    /* Flame loss alarm */
    if (!data->flame_ok && data->burner_status) {
        strncat(alarms, "FLAME_LOSS;", max_len - strlen(alarms) - 1);
        anomaly_count++;
    }
    
    return anomaly_count;
}

/**
 * @brief Processing task - analytics and telemetry preparation
 */
void task_processing(void *pvParameters) {
    ESP_LOGI(TAG, "Processing task started on core %d, priority %d",
             xPortGetCoreID(), uxTaskPriorityGet(NULL));
    
    sensor_data_t sensor_data;
    uint32_t last_telemetry_time = 0;
    
    while (1) {
        /* Wait for sensor data */
        if (xQueueReceive(sensor_queue, &sensor_data, portMAX_DELAY) != pdTRUE) {
            continue;
        }
        
        /* Add to temperature history ring buffer */
        temp_history[history_idx].timestamp_us = sensor_data.timestamp_us;
        temp_history[history_idx].zone_preheat_temp = sensor_data.zone_preheat_temp_c;
        temp_history[history_idx].zone_main_temp = sensor_data.zone_main_temp_c;
        temp_history[history_idx].zone_cooling_temp = sensor_data.zone_cooling_temp_c;
        temp_history[history_idx].conveyor_speed = sensor_data.conveyor_speed_cm_per_min;
        
        history_idx = (history_idx + 1) % TEMP_HISTORY_SIZE;
        if (history_count < TEMP_HISTORY_SIZE) {
            history_count++;
        }
        
        /* Check if it's time to publish telemetry */
        xSemaphoreTake(config_mutex, portMAX_DELAY);
        uint32_t interval = device_config.telemetry_interval_ms;
        xSemaphoreGive(config_mutex);
        
        uint32_t current_time_ms = (uint32_t)(sensor_data.timestamp_us / 1000);
        if (current_time_ms - last_telemetry_time < interval) {
            continue;  // Not time yet
        }
        last_telemetry_time = current_time_ms;
        
        /* Compute rolling averages over last 10 samples */
        uint16_t avg_window = (history_count < 10) ? history_count : 10;
        float avg_preheat = 0.0f, avg_main = 0.0f, avg_cooling = 0.0f;
        
        for (uint16_t i = 0; i < avg_window; i++) {
            uint16_t idx = (history_idx - 1 - i + TEMP_HISTORY_SIZE) % TEMP_HISTORY_SIZE;
            avg_preheat += temp_history[idx].zone_preheat_temp;
            avg_main += temp_history[idx].zone_main_temp;
            avg_cooling += temp_history[idx].zone_cooling_temp;
        }
        avg_preheat /= avg_window;
        avg_main /= avg_window;
        avg_cooling /= avg_window;
        
        /* Compute dwell times */
        xSemaphoreTake(config_mutex, portMAX_DELAY);
        float preheat_dwell = compute_dwell_time(sensor_data.conveyor_speed_cm_per_min,
                                                  device_config.zone_preheat_end - device_config.zone_preheat_start);
        float main_dwell = compute_dwell_time(sensor_data.conveyor_speed_cm_per_min,
                                               device_config.zone_main_end - device_config.zone_main_start);
        float cooling_dwell = compute_dwell_time(sensor_data.conveyor_speed_cm_per_min,
                                                  device_config.zone_cooling_end - device_config.zone_cooling_start);
        xSemaphoreGive(config_mutex);
        
        ESP_LOGI(TAG, "Dwell times: Preheat=%.1fs, Main=%.1fs, Cooling=%.1fs",
                 preheat_dwell, main_dwell, cooling_dwell);
        
        /* Compute baking completeness for main zone */
        float completeness = 0.0f;
        if (history_count >= 20) {
            float temps[TEMP_HISTORY_SIZE];
            uint64_t times[TEMP_HISTORY_SIZE];
            for (uint16_t i = 0; i < history_count; i++) {
                temps[i] = temp_history[i].zone_main_temp;
                times[i] = temp_history[i].timestamp_us;
            }
            completeness = compute_baking_completeness(temps, times, history_count);
            ESP_LOGI(TAG, "Baking completeness: %.2f (0=under, 1=perfect, >1=over)", completeness);
        }
        
        /* Detect anomalies */
        char alarms[256];
        detect_anomalies(&sensor_data, alarms, sizeof(alarms));
        
        /* Format telemetry message */
        telemetry_message_t telemetry;
        strncpy(telemetry.device_id, device_id, sizeof(telemetry.device_id));
        format_iso8601_timestamp(sensor_data.timestamp_us, telemetry.timestamp_iso, sizeof(telemetry.timestamp_iso));
        telemetry.seq = telemetry_seq++;
        strncpy(telemetry.firmware, firmware_version, sizeof(telemetry.firmware));
        telemetry.conveyor_speed_cm_per_min = sensor_data.conveyor_speed_cm_per_min;
        
        /* Zone data */
        xSemaphoreTake(config_mutex, portMAX_DELAY);
        telemetry.zone_preheat.start_pos_cm = device_config.zone_preheat_start;
        telemetry.zone_preheat.end_pos_cm = device_config.zone_preheat_end;
        telemetry.zone_main.start_pos_cm = device_config.zone_main_start;
        telemetry.zone_main.end_pos_cm = device_config.zone_main_end;
        telemetry.zone_cooling.start_pos_cm = device_config.zone_cooling_start;
        telemetry.zone_cooling.end_pos_cm = device_config.zone_cooling_end;
        xSemaphoreGive(config_mutex);
        
        telemetry.zone_preheat.avg_metal_temp_c = avg_preheat;
        telemetry.zone_preheat.ir_surface_c = sensor_data.ir_preheat_c;
        telemetry.zone_main.avg_metal_temp_c = avg_main;
        telemetry.zone_main.ir_surface_c = sensor_data.ir_main_c;
        telemetry.zone_cooling.avg_metal_temp_c = avg_cooling;
        telemetry.zone_cooling.ir_surface_c = sensor_data.ir_cooling_c;
        
        telemetry.gas_flow_lpm = sensor_data.gas_flow_lpm;
        telemetry.burner_status = sensor_data.burner_status ? "on" : "off";
        telemetry.flame_ok = sensor_data.flame_ok;
        strncpy(telemetry.alarms, alarms, sizeof(telemetry.alarms));
        telemetry.schema_version = "1.0";
        
        /* Send to communication task */
        if (xQueueSend(telemetry_queue, &telemetry, pdMS_TO_TICKS(100)) != pdTRUE) {
            ESP_LOGW(TAG, "Telemetry queue full, dropping message");
        }
    }
}
