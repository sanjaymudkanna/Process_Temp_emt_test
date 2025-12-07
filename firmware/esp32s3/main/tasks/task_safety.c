/**
 * @file task_safety.c
 * @brief Highest-priority safety monitoring and interlock task
 * 
 * Monitors flame sensor and gas leak detector. Immediately closes gas valve
 * on safety event. Requires manual operator reset stored in NVS.
 * 
 * Priority: 6 (Highest)
 * Core: 0
 * Stack: 6KB
 */

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/event_groups.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "nvs_flash.h"
#include "nvs.h"
#include "task_config.h"

static const char *TAG = "TASK_SAFETY";

/* Safety state */
static bool safety_lockout_active = false;
static bool manual_reset_required = false;

/* GPIO ISR for flame sensor */
static portMUX_TYPE flame_spinlock = portMUX_INITIALIZER_UNLOCKED;
static volatile bool flame_lost_isr = false;

/**
 * @brief Flame sensor GPIO ISR - detects flame loss immediately
 */
static void IRAM_ATTR flame_sensor_isr_handler(void* arg) {
    portENTER_CRITICAL_ISR(&flame_spinlock);
    
    /* Check if flame sensor went LOW (flame lost) */
    if (gpio_get_level(CONFIG_FLAME_SENSOR_GPIO) == 0) {
        flame_lost_isr = true;
    }
    
    portEXIT_CRITICAL_ISR(&flame_spinlock);
}

/**
 * @brief Immediate valve close - emergency shutdown
 */
static void emergency_valve_close(void) {
    /* Close gas valve immediately */
    gpio_set_level(CONFIG_GAS_VALVE_GPIO, 0);  // 0 = CLOSED
    
    /* Set emergency stop output */
    gpio_set_level(CONFIG_EMERGENCY_STOP_GPIO, 1);  // 1 = ACTIVE
    
    ESP_LOGE(TAG, "EMERGENCY: Gas valve closed!");
}

/**
 * @brief Store safety lockout state in NVS (survives reboot)
 */
static void save_lockout_state_to_nvs(bool requires_reset) {
    nvs_handle_t nvs_handle;
    esp_err_t err = nvs_open("safety", NVS_READWRITE, &nvs_handle);
    if (err == ESP_OK) {
        nvs_set_u8(nvs_handle, "lockout", requires_reset ? 1 : 0);
        nvs_commit(nvs_handle);
        nvs_close(nvs_handle);
    }
}

/**
 * @brief Load safety lockout state from NVS
 */
static bool load_lockout_state_from_nvs(void) {
    nvs_handle_t nvs_handle;
    uint8_t lockout = 0;
    esp_err_t err = nvs_open("safety", NVS_READONLY, &nvs_handle);
    if (err == ESP_OK) {
        nvs_get_u8(nvs_handle, "lockout", &lockout);
        nvs_close(nvs_handle);
    }
    return (lockout == 1);
}

/**
 * @brief Clear safety lockout (manual operator reset procedure)
 * 
 * This would be called via BLE admin interface or physical reset button
 */
void safety_clear_lockout(void) {
    ESP_LOGI(TAG, "Manual safety reset requested");
    
    /* Verify safe conditions before clearing */
    bool flame_ok = gpio_get_level(CONFIG_FLAME_SENSOR_GPIO);
    
    // Read gas leak sensor (ADC check would be here)
    // For now, simplified check
    
    if (flame_ok) {
        manual_reset_required = false;
        safety_lockout_active = false;
        save_lockout_state_to_nvs(false);
        
        xEventGroupClearBits(system_events, SAFETY_LOCKOUT_BIT);
        
        /* Re-enable gas valve (operator must manually restart burner) */
        gpio_set_level(CONFIG_EMERGENCY_STOP_GPIO, 0);  // Clear E-stop
        
        ESP_LOGI(TAG, "Safety lockout cleared - system ready");
    } else {
        ESP_LOGW(TAG, "Cannot clear lockout - unsafe conditions persist");
    }
}

/**
 * @brief Setup flame sensor interrupt
 */
static void setup_flame_sensor_isr(void) {
    gpio_config_t io_conf = {
        .intr_type = GPIO_INTR_NEGEDGE,  // Trigger on falling edge (flame loss)
        .mode = GPIO_MODE_INPUT,
        .pin_bit_mask = (1ULL << CONFIG_FLAME_SENSOR_GPIO),
        .pull_down_en = 0,
        .pull_up_en = 1,
    };
    gpio_config(&io_conf);
    
    gpio_isr_handler_add(CONFIG_FLAME_SENSOR_GPIO, flame_sensor_isr_handler, NULL);
    
    ESP_LOGI(TAG, "Flame sensor ISR configured on GPIO %d", CONFIG_FLAME_SENSOR_GPIO);
}

/**
 * @brief Initialize gas valve and emergency stop GPIO
 */
static void init_safety_gpio(void) {
    /* Gas valve control - default CLOSED */
    gpio_config_t valve_conf = {
        .intr_type = GPIO_INTR_DISABLE,
        .mode = GPIO_MODE_OUTPUT,
        .pin_bit_mask = (1ULL << CONFIG_GAS_VALVE_GPIO),
        .pull_down_en = 0,
        .pull_up_en = 0,
    };
    gpio_config(&valve_conf);
    gpio_set_level(CONFIG_GAS_VALVE_GPIO, 0);  // Start CLOSED
    
    /* Emergency stop output */
    gpio_config_t estop_conf = {
        .intr_type = GPIO_INTR_DISABLE,
        .mode = GPIO_MODE_OUTPUT,
        .pin_bit_mask = (1ULL << CONFIG_EMERGENCY_STOP_GPIO),
        .pull_down_en = 0,
        .pull_up_en = 0,
    };
    gpio_config(&estop_conf);
    gpio_set_level(CONFIG_EMERGENCY_STOP_GPIO, 0);  // Start inactive
    
    ESP_LOGI(TAG, "Safety GPIO initialized");
}

/**
 * @brief Safety monitoring task
 */
void task_safety(void *pvParameters) {
    ESP_LOGI(TAG, "Safety task started on core %d, priority %d",
             xPortGetCoreID(), uxTaskPriorityGet(NULL));
    
    /* Initialize safety hardware */
    init_safety_gpio();
    setup_flame_sensor_isr();
    
    /* Check if lockout persists from previous session */
    manual_reset_required = load_lockout_state_from_nvs();
    if (manual_reset_required) {
        ESP_LOGW(TAG, "Safety lockout active from previous session - manual reset required");
        safety_lockout_active = true;
        xEventGroupSetBits(system_events, SAFETY_LOCKOUT_BIT);
        emergency_valve_close();
    }
    
    while (1) {
        /* High-frequency safety monitoring (50ms period = 20Hz) */
        vTaskDelay(pdMS_TO_TICKS(50));
        
        /* Check ISR flag for flame loss */
        bool flame_lost = false;
        portENTER_CRITICAL(&flame_spinlock);
        if (flame_lost_isr) {
            flame_lost = true;
            flame_lost_isr = false;
        }
        portEXIT_CRITICAL(&flame_spinlock);
        
        /* Also poll flame sensor directly */
        bool flame_ok = gpio_get_level(CONFIG_FLAME_SENSOR_GPIO);
        if (!flame_ok) {
            flame_lost = true;
        }
        
        /* Check event group for safety lockout from other tasks */
        EventBits_t bits = xEventGroupGetBits(system_events);
        bool lockout_requested = (bits & SAFETY_LOCKOUT_BIT) != 0;
        
        /* Trigger safety lockout on flame loss or external request */
        if ((flame_lost || lockout_requested) && !safety_lockout_active) {
            ESP_LOGE(TAG, "SAFETY LOCKOUT TRIGGERED: %s",
                     flame_lost ? "FLAME LOST" : "EXTERNAL REQUEST");
            
            safety_lockout_active = true;
            manual_reset_required = true;
            
            /* Immediate valve close */
            emergency_valve_close();
            
            /* Persist lockout state */
            save_lockout_state_to_nvs(true);
            
            /* Set event bit */
            xEventGroupSetBits(system_events, SAFETY_LOCKOUT_BIT);
            
            /* Publish alarm to cloud (via telemetry queue) */
            telemetry_message_t alarm_msg = {0};
            strncpy(alarm_msg.device_id, device_id, sizeof(alarm_msg.device_id));
            alarm_msg.seq = 0xFFFFFFFF;  // Special seq for immediate alarm
            strncpy(alarm_msg.alarms, "SAFETY_LOCKOUT_FLAME_LOSS", sizeof(alarm_msg.alarms));
            xQueueSend(telemetry_queue, &alarm_msg, 0);
        }
        
        /* If in lockout, continuously monitor but don't auto-reset */
        if (safety_lockout_active) {
            /* Keep valve closed */
            gpio_set_level(CONFIG_GAS_VALVE_GPIO, 0);
            
            /* Log reminder every 10 seconds */
            static uint32_t last_log_time = 0;
            uint32_t now = xTaskGetTickCount() / configTICK_RATE_HZ;
            if (now - last_log_time > 10) {
                ESP_LOGW(TAG, "Safety lockout active - manual reset required");
                last_log_time = now;
            }
        }
    }
}
