/**
 * @file main.c
 * @brief ESP32-S3 Conveyorized Oven Firmware - Main Entry Point
 * 
 * Production-ready firmware for LPG-fired conveyor oven monitoring
 * with AWS IoT Core integration, FreeRTOS task management, and safety interlocks.
 */

#include <stdio.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/event_groups.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "esp_system.h"
#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_log.h"
#include "nvs_flash.h"
#include "esp_netif.h"
#include "esp_err.h"

#include "task_config.h"
#include "sensor_manager.h"
#include "conveyor_manager.h"
#include "safety_manager.h"
#include "mqtt_client_aws.h"
#include "ota_manager.h"
#include "storage_manager.h"
#include "watchdog_manager.h"
#include "telemetry_formatter.h"
#include "ble_admin.h"

static const char *TAG = "MAIN";

/* FreeRTOS synchronization primitives */
QueueHandle_t sensor_queue = NULL;
QueueHandle_t telemetry_queue = NULL;
QueueHandle_t command_queue = NULL;
SemaphoreHandle_t config_mutex = NULL;
EventGroupHandle_t system_events = NULL;

/* Event group bits */
#define WIFI_CONNECTED_BIT      BIT0
#define MQTT_CONNECTED_BIT      BIT1
#define OTA_IN_PROGRESS_BIT     BIT2
#define SAFETY_LOCKOUT_BIT      BIT3
#define PROVISIONED_BIT         BIT4

/* Global device configuration (protected by config_mutex) */
device_config_t device_config = {
    .telemetry_interval_ms = 5000,
    .conveyor_speed_limit = 100.0f,
    .ota_window_start_hour = 2,
    .ota_window_end_hour = 4,
    .zone_preheat_start = 0,
    .zone_preheat_end = 300,
    .zone_main_start = 300,
    .zone_main_end = 1500,
    .zone_cooling_start = 1500,
    .zone_cooling_end = 1800,
};

/* Device info */
char device_id[32] = "oven-01";
char firmware_version[] = "v1.2.0";

/**
 * @brief Initialize NVS flash storage
 */
static esp_err_t init_nvs(void) {
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    return ret;
}

/**
 * @brief WiFi event handler
 */
static void wifi_event_handler(void* arg, esp_event_base_t event_base,
                                int32_t event_id, void* event_data) {
    if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_START) {
        esp_wifi_connect();
    } else if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_DISCONNECTED) {
        ESP_LOGI(TAG, "WiFi disconnected, reconnecting...");
        xEventGroupClearBits(system_events, WIFI_CONNECTED_BIT | MQTT_CONNECTED_BIT);
        esp_wifi_connect();
    } else if (event_base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t* event = (ip_event_got_ip_t*) event_data;
        ESP_LOGI(TAG, "Got IP: " IPSTR, IP2STR(&event->ip_info.ip));
        xEventGroupSetBits(system_events, WIFI_CONNECTED_BIT);
    }
}

/**
 * @brief Initialize WiFi in station mode
 */
static void init_wifi(void) {
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_sta();

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));

    esp_event_handler_instance_t instance_any_id;
    esp_event_handler_instance_t instance_got_ip;
    ESP_ERROR_CHECK(esp_event_handler_instance_register(WIFI_EVENT,
                                                        ESP_EVENT_ANY_ID,
                                                        &wifi_event_handler,
                                                        NULL,
                                                        &instance_any_id));
    ESP_ERROR_CHECK(esp_event_handler_instance_register(IP_EVENT,
                                                        IP_EVENT_STA_GOT_IP,
                                                        &wifi_event_handler,
                                                        NULL,
                                                        &instance_got_ip));

    wifi_config_t wifi_config = {
        .sta = {
            .ssid = CONFIG_WIFI_SSID,
            .password = CONFIG_WIFI_PASSWORD,
            .threshold.authmode = WIFI_AUTH_WPA2_PSK,
        },
    };
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wifi_config));
    ESP_ERROR_CHECK(esp_wifi_start());

    ESP_LOGI(TAG, "WiFi initialization complete");
}

/**
 * @brief Load device configuration from NVS
 */
static void load_config_from_nvs(void) {
    nvs_handle_t nvs_handle;
    esp_err_t err = nvs_open("storage", NVS_READONLY, &nvs_handle);
    if (err == ESP_OK) {
        size_t len = sizeof(device_id);
        nvs_get_str(nvs_handle, "device_id", device_id, &len);
        
        nvs_get_u32(nvs_handle, "telemetry_int", &device_config.telemetry_interval_ms);
        
        int32_t speed_limit_int;
        if (nvs_get_i32(nvs_handle, "speed_limit", &speed_limit_int) == ESP_OK) {
            device_config.conveyor_speed_limit = (float)speed_limit_int / 100.0f;
        }
        
        nvs_close(nvs_handle);
        ESP_LOGI(TAG, "Config loaded from NVS: device_id=%s", device_id);
    } else {
        ESP_LOGI(TAG, "Using default config");
    }
}

/**
 * @brief Main application entry point
 */
void app_main(void) {
    ESP_LOGI(TAG, "=== ESP32-S3 Conveyorized Oven Firmware %s ===", firmware_version);
    
    /* Initialize NVS */
    ESP_ERROR_CHECK(init_nvs());
    
    /* Load configuration */
    load_config_from_nvs();
    
    /* Create synchronization primitives */
    sensor_queue = xQueueCreate(20, sizeof(sensor_data_t));
    telemetry_queue = xQueueCreate(10, sizeof(telemetry_message_t));
    command_queue = xQueueCreate(5, sizeof(command_message_t));
    config_mutex = xSemaphoreCreateMutex();
    system_events = xEventGroupCreate();
    
    if (!sensor_queue || !telemetry_queue || !command_queue || !config_mutex || !system_events) {
        ESP_LOGE(TAG, "Failed to create FreeRTOS primitives");
        esp_restart();
    }
    
    /* Initialize WiFi */
    init_wifi();
    
    /* Wait for WiFi connection */
    xEventGroupWaitBits(system_events, WIFI_CONNECTED_BIT, false, true, portMAX_DELAY);
    
    /* Initialize components */
    ESP_ERROR_CHECK(sensor_manager_init());
    ESP_ERROR_CHECK(conveyor_manager_init());
    ESP_ERROR_CHECK(safety_manager_init(system_events));
    ESP_ERROR_CHECK(storage_manager_init());
    ESP_ERROR_CHECK(watchdog_init());
    ESP_ERROR_CHECK(mqtt_aws_init(system_events, device_id));
    ESP_ERROR_CHECK(ota_manager_init(system_events));
    ESP_ERROR_CHECK(telemetry_formatter_init());
    ESP_ERROR_CHECK(ble_admin_init());
    
    /* Create FreeRTOS tasks with explicit priorities and core affinity */
    
    /* Task: Sensor Read (High Priority, Core 0) */
    xTaskCreatePinnedToCore(
        task_sensor_read,           // Task function
        "task_sensor",              // Name
        TASK_SENSOR_STACK_SIZE,     // Stack size (8KB)
        NULL,                       // Parameters
        TASK_SENSOR_PRIORITY,       // Priority (5 - High)
        NULL,                       // Task handle
        0                           // Core 0
    );
    
    /* Task: Safety (Highest Priority, Core 0) */
    xTaskCreatePinnedToCore(
        task_safety,
        "task_safety",
        TASK_SAFETY_STACK_SIZE,     // 6KB
        NULL,
        TASK_SAFETY_PRIORITY,       // Priority (6 - Highest)
        NULL,
        0                           // Core 0 - same as sensors for low latency
    );
    
    /* Task: Processing (Medium Priority, Core 1) */
    xTaskCreatePinnedToCore(
        task_processing,
        "task_processing",
        TASK_PROCESSING_STACK_SIZE, // 10KB
        NULL,
        TASK_PROCESSING_PRIORITY,   // Priority (4 - Medium)
        NULL,
        1                           // Core 1
    );
    
    /* Task: Communication (Medium-Low Priority, Core 1) */
    xTaskCreatePinnedToCore(
        task_comm,
        "task_comm",
        TASK_COMM_STACK_SIZE,       // 12KB
        NULL,
        TASK_COMM_PRIORITY,         // Priority (3 - Medium-Low)
        NULL,
        1                           // Core 1
    );
    
    /* Task: OTA (Low Priority, Core 1) */
    xTaskCreatePinnedToCore(
        task_ota,
        "task_ota",
        TASK_OTA_STACK_SIZE,        // 8KB
        NULL,
        TASK_OTA_PRIORITY,          // Priority (2 - Low)
        NULL,
        1                           // Core 1
    );
    
    /* Task: BLE Admin (Idle Priority, Core 0) */
    xTaskCreatePinnedToCore(
        task_ble_admin,
        "task_ble",
        TASK_BLE_STACK_SIZE,        // 6KB
        NULL,
        TASK_BLE_PRIORITY,          // Priority (1 - Idle)
        NULL,
        0                           // Core 0
    );
    
    ESP_LOGI(TAG, "All tasks created successfully");
    
    /* Main loop - monitor system health */
    while (1) {
        vTaskDelay(pdMS_TO_TICKS(10000));
        
        /* Log system status */
        EventBits_t bits = xEventGroupGetBits(system_events);
        ESP_LOGI(TAG, "System status: WiFi=%d MQTT=%d OTA=%d Safety=%d",
                 (bits & WIFI_CONNECTED_BIT) != 0,
                 (bits & MQTT_CONNECTED_BIT) != 0,
                 (bits & OTA_IN_PROGRESS_BIT) != 0,
                 (bits & SAFETY_LOCKOUT_BIT) != 0);
        
        /* Log memory status */
        ESP_LOGI(TAG, "Free heap: %d bytes, Min free: %d bytes",
                 esp_get_free_heap_size(),
                 esp_get_minimum_free_heap_size());
    }
}
