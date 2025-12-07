/**
 * @file task_config.h
 * @brief FreeRTOS Task Configuration - Priorities, Stack Sizes, Core Affinity
 * 
 * Explicit task configuration for deterministic real-time behavior
 * on ESP32-S3 dual-core system.
 */

#ifndef TASK_CONFIG_H
#define TASK_CONFIG_H

#include <stdint.h>
#include <stdbool.h>

/* ============================================================================
 * FreeRTOS Task Priorities (0 = Idle, Higher number = Higher priority)
 * ============================================================================ */

#define TASK_SAFETY_PRIORITY        6   // Highest - immediate safety response
#define TASK_SENSOR_PRIORITY        5   // High - sensor sampling must be timely
#define TASK_PROCESSING_PRIORITY    4   // Medium - analytics and computations
#define TASK_COMM_PRIORITY          3   // Medium-Low - network communication
#define TASK_OTA_PRIORITY           2   // Low - background updates
#define TASK_BLE_PRIORITY           1   // Idle - administrative interface

/* ============================================================================
 * FreeRTOS Task Stack Sizes (in bytes)
 * ============================================================================ */

#define TASK_SAFETY_STACK_SIZE      (6 * 1024)   // 6KB - minimal, fast response
#define TASK_SENSOR_STACK_SIZE      (8 * 1024)   // 8KB - sensor drivers + queues
#define TASK_PROCESSING_STACK_SIZE  (10 * 1024)  // 10KB - analytics computations
#define TASK_COMM_STACK_SIZE        (12 * 1024)  // 12KB - MQTT + TLS buffers
#define TASK_OTA_STACK_SIZE         (8 * 1024)   // 8KB - HTTP client + flash ops
#define TASK_BLE_STACK_SIZE         (6 * 1024)   // 6KB - BLE stack

/* ============================================================================
 * Core Affinity Strategy
 * ============================================================================
 * Core 0: Safety-critical and sensor tasks (low latency)
 * Core 1: Communication and processing tasks (network I/O)
 */

#define CORE_SAFETY         0
#define CORE_SENSOR         0
#define CORE_PROCESSING     1
#define CORE_COMM           1
#define CORE_OTA            1
#define CORE_BLE            0

/* ============================================================================
 * Data Structures
 * ============================================================================ */

/**
 * @brief Sensor data structure passed via sensor_queue
 */
typedef struct {
    uint64_t timestamp_us;          // Microsecond timestamp
    float zone_preheat_temp_c;      // Preheat zone avg temp
    float zone_main_temp_c;         // Main bake zone avg temp
    float zone_cooling_temp_c;      // Cooling zone avg temp
    float ir_preheat_c;             // IR surface temp preheat
    float ir_main_c;                // IR surface temp main
    float ir_cooling_c;             // IR surface temp cooling
    float conveyor_speed_cm_per_min;// Conveyor speed
    float gas_flow_lpm;             // Gas flow rate
    bool burner_status;             // Burner on/off
    bool flame_ok;                  // Flame sensor status
    uint16_t gas_leak_ppm;          // Gas leak sensor (MQ series)
} sensor_data_t;

/**
 * @brief Telemetry message structure passed via telemetry_queue
 */
typedef struct {
    char device_id[32];
    char timestamp_iso[32];
    uint32_t seq;
    char firmware[16];
    float conveyor_speed_cm_per_min;
    
    struct {
        uint16_t start_pos_cm;
        uint16_t end_pos_cm;
        float avg_metal_temp_c;
        float ir_surface_c;
    } zone_preheat, zone_main, zone_cooling;
    
    float gas_flow_lpm;
    const char* burner_status;
    bool flame_ok;
    char alarms[256];
    const char* schema_version;
} telemetry_message_t;

/**
 * @brief Command message structure from cloud (C2D)
 */
typedef struct {
    enum {
        CMD_STOP_CONVEYOR,
        CMD_START_CONVEYOR,
        CMD_SET_SPEED,
        CMD_UPDATE_CONFIG,
        CMD_EMERGENCY_STOP
    } type;
    
    union {
        float speed_cm_per_min;
        uint32_t telemetry_interval_ms;
        char json_config[512];
    } payload;
} command_message_t;

/**
 * @brief Device configuration (persisted in NVS, protected by config_mutex)
 */
typedef struct {
    uint32_t telemetry_interval_ms;
    float conveyor_speed_limit;
    uint8_t ota_window_start_hour;
    uint8_t ota_window_end_hour;
    uint16_t zone_preheat_start;
    uint16_t zone_preheat_end;
    uint16_t zone_main_start;
    uint16_t zone_main_end;
    uint16_t zone_cooling_start;
    uint16_t zone_cooling_end;
} device_config_t;

/* ============================================================================
 * Global Variables (extern declarations - defined in main.c)
 * ============================================================================ */

extern QueueHandle_t sensor_queue;
extern QueueHandle_t telemetry_queue;
extern QueueHandle_t command_queue;
extern SemaphoreHandle_t config_mutex;
extern EventGroupHandle_t system_events;
extern device_config_t device_config;
extern char device_id[32];
extern char firmware_version[];

/* ============================================================================
 * Task Function Prototypes
 * ============================================================================ */

void task_sensor_read(void *pvParameters);
void task_processing(void *pvParameters);
void task_comm(void *pvParameters);
void task_ota(void *pvParameters);
void task_safety(void *pvParameters);
void task_ble_admin(void *pvParameters);

#endif // TASK_CONFIG_H
