/**
 * @file task_comm.c
 * @brief Communication task - AWS IoT MQTT publishing and subscription
 * 
 * Publishes telemetry to AWS IoT Core, subscribes to Device Shadow and IoT Jobs
 * 
 * Priority: 3 (Medium-Low)
 * Core: 1
 * Stack: 12KB
 */

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "freertos/event_groups.h"
#include "esp_log.h"
#include "mqtt_client.h"
#include "cJSON.h"
#include "task_config.h"
#include "storage_manager.h"

static const char *TAG = "TASK_COMM";

static esp_mqtt_client_handle_t mqtt_client = NULL;

/* MQTT topics */
#define TOPIC_TELEMETRY "dt/oven/%s/telemetry"
#define TOPIC_SHADOW_UPDATE "$aws/things/%s/shadow/update"
#define TOPIC_SHADOW_UPDATE_DELTA "$aws/things/%s/shadow/update/delta"
#define TOPIC_SHADOW_GET "$aws/things/%s/shadow/get"
#define TOPIC_JOBS_NOTIFY "$aws/things/%s/jobs/notify-next"
#define TOPIC_JOBS_GET "$aws/things/%s/jobs/$next/get"

extern const uint8_t aws_root_ca_pem_start[] asm("_binary_aws_root_ca_pem_start");
extern const uint8_t device_cert_pem_start[] asm("_binary_device_cert_pem_start");
extern const uint8_t device_private_key_pem_start[] asm("_binary_device_private_key_pem_start");

/**
 * @brief MQTT event handler
 */
static void mqtt_event_handler(void *handler_args, esp_event_base_t base,
                                int32_t event_id, void *event_data) {
    esp_mqtt_event_handle_t event = event_data;
    
    switch ((esp_mqtt_event_id_t)event_id) {
        case MQTT_EVENT_CONNECTED:
            ESP_LOGI(TAG, "MQTT connected to AWS IoT Core");
            xEventGroupSetBits(system_events, MQTT_CONNECTED_BIT);
            
            /* Subscribe to Device Shadow delta */
            char shadow_delta_topic[128];
            snprintf(shadow_delta_topic, sizeof(shadow_delta_topic),
                     TOPIC_SHADOW_UPDATE_DELTA, device_id);
            esp_mqtt_client_subscribe(mqtt_client, shadow_delta_topic, 1);
            
            /* Subscribe to IoT Jobs notifications */
            char jobs_notify_topic[128];
            snprintf(jobs_notify_topic, sizeof(jobs_notify_topic),
                     TOPIC_JOBS_NOTIFY, device_id);
            esp_mqtt_client_subscribe(mqtt_client, jobs_notify_topic, 1);
            
            /* Request current shadow */
            char shadow_get_topic[128];
            snprintf(shadow_get_topic, sizeof(shadow_get_topic),
                     TOPIC_SHADOW_GET, device_id);
            esp_mqtt_client_publish(mqtt_client, shadow_get_topic, "{}", 2, 1, 0);
            
            break;
            
        case MQTT_EVENT_DISCONNECTED:
            ESP_LOGW(TAG, "MQTT disconnected");
            xEventGroupClearBits(system_events, MQTT_CONNECTED_BIT);
            break;
            
        case MQTT_EVENT_DATA:
            ESP_LOGI(TAG, "MQTT data received on topic: %.*s",
                     event->topic_len, event->topic);
            
            /* Handle Device Shadow delta (desired vs reported) */
            if (strstr(event->topic, "/shadow/update/delta") != NULL) {
                cJSON *root = cJSON_ParseWithLength(event->data, event->data_len);
                if (root) {
                    cJSON *state = cJSON_GetObjectItem(root, "state");
                    if (state) {
                        /* Update telemetry interval */
                        cJSON *interval = cJSON_GetObjectItem(state, "telemetryInterval");
                        if (interval && cJSON_IsNumber(interval)) {
                            xSemaphoreTake(config_mutex, portMAX_DELAY);
                            device_config.telemetry_interval_ms = interval->valueint;
                            xSemaphoreGive(config_mutex);
                            ESP_LOGI(TAG, "Updated telemetry interval: %d ms", interval->valueint);
                        }
                        
                        /* Update conveyor speed limit */
                        cJSON *speed_limit = cJSON_GetObjectItem(state, "conveyorSpeedLimit");
                        if (speed_limit && cJSON_IsNumber(speed_limit)) {
                            xSemaphoreTake(config_mutex, portMAX_DELAY);
                            device_config.conveyor_speed_limit = speed_limit->valuedouble;
                            xSemaphoreGive(config_mutex);
                            ESP_LOGI(TAG, "Updated speed limit: %.1f cm/min", speed_limit->valuedouble);
                        }
                    }
                    cJSON_Delete(root);
                }
            }
            
            /* Handle IoT Jobs notifications */
            if (strstr(event->topic, "/jobs/notify-next") != NULL) {
                ESP_LOGI(TAG, "IoT Job notification received");
                /* Forward to OTA task */
                xEventGroupSetBits(system_events, OTA_IN_PROGRESS_BIT);
            }
            
            break;
            
        case MQTT_EVENT_ERROR:
            ESP_LOGE(TAG, "MQTT error");
            if (event->error_handle->error_type == MQTT_ERROR_TYPE_TCP_TRANSPORT) {
                ESP_LOGE(TAG, "Last errno: %d", event->error_handle->esp_transport_sock_errno);
            }
            break;
            
        default:
            break;
    }
}

/**
 * @brief Initialize MQTT client with AWS IoT credentials
 */
static esp_err_t init_mqtt_client(void) {
    esp_mqtt_client_config_t mqtt_cfg = {
        .broker = {
            .address = {
                .uri = CONFIG_AWS_IOT_ENDPOINT,  // "mqtts://xxxxx.iot.region.amazonaws.com:8883"
            },
            .verification = {
                .certificate = (const char *)aws_root_ca_pem_start,
                .skip_cert_common_name_check = false,
            },
        },
        .credentials = {
            .authentication = {
                .certificate = (const char *)device_cert_pem_start,
                .key = (const char *)device_private_key_pem_start,
            },
            .client_id = device_id,
        },
        .session = {
            .keepalive = 60,
            .disable_clean_session = false,
        },
    };
    
    mqtt_client = esp_mqtt_client_init(&mqtt_cfg);
    if (!mqtt_client) {
        ESP_LOGE(TAG, "Failed to initialize MQTT client");
        return ESP_FAIL;
    }
    
    esp_mqtt_client_register_event(mqtt_client, ESP_EVENT_ANY_ID, mqtt_event_handler, NULL);
    esp_mqtt_client_start(mqtt_client);
    
    return ESP_OK;
}

/**
 * @brief Format telemetry as JSON
 */
static char* format_telemetry_json(const telemetry_message_t *msg) {
    cJSON *root = cJSON_CreateObject();
    
    cJSON_AddStringToObject(root, "device_id", msg->device_id);
    cJSON_AddStringToObject(root, "timestamp", msg->timestamp_iso);
    cJSON_AddNumberToObject(root, "seq", msg->seq);
    cJSON_AddStringToObject(root, "firmware", msg->firmware);
    cJSON_AddNumberToObject(root, "conveyor_speed_cm_per_min", msg->conveyor_speed_cm_per_min);
    
    cJSON *zones = cJSON_CreateObject();
    
    cJSON *preheat = cJSON_CreateObject();
    cJSON_AddNumberToObject(preheat, "start_pos_cm", msg->zone_preheat.start_pos_cm);
    cJSON_AddNumberToObject(preheat, "end_pos_cm", msg->zone_preheat.end_pos_cm);
    cJSON_AddNumberToObject(preheat, "avg_metal_temp_c", msg->zone_preheat.avg_metal_temp_c);
    cJSON_AddNumberToObject(preheat, "ir_surface_c", msg->zone_preheat.ir_surface_c);
    cJSON_AddItemToObject(zones, "preheat", preheat);
    
    cJSON *main_zone = cJSON_CreateObject();
    cJSON_AddNumberToObject(main_zone, "start_pos_cm", msg->zone_main.start_pos_cm);
    cJSON_AddNumberToObject(main_zone, "end_pos_cm", msg->zone_main.end_pos_cm);
    cJSON_AddNumberToObject(main_zone, "avg_metal_temp_c", msg->zone_main.avg_metal_temp_c);
    cJSON_AddNumberToObject(main_zone, "ir_surface_c", msg->zone_main.ir_surface_c);
    cJSON_AddItemToObject(zones, "main", main_zone);
    
    cJSON *cooling = cJSON_CreateObject();
    cJSON_AddNumberToObject(cooling, "start_pos_cm", msg->zone_cooling.start_pos_cm);
    cJSON_AddNumberToObject(cooling, "end_pos_cm", msg->zone_cooling.end_pos_cm);
    cJSON_AddNumberToObject(cooling, "avg_metal_temp_c", msg->zone_cooling.avg_metal_temp_c);
    cJSON_AddNumberToObject(cooling, "ir_surface_c", msg->zone_cooling.ir_surface_c);
    cJSON_AddItemToObject(zones, "cooling", cooling);
    
    cJSON_AddItemToObject(root, "zones", zones);
    
    cJSON_AddNumberToObject(root, "gas_flow_lpm", msg->gas_flow_lpm);
    cJSON_AddStringToObject(root, "burner_status", msg->burner_status);
    cJSON_AddBoolToObject(root, "flame_ok", msg->flame_ok);
    
    cJSON *alarms_array = cJSON_CreateArray();
    if (strlen(msg->alarms) > 0) {
        char *alarm_copy = strdup(msg->alarms);
        char *token = strtok(alarm_copy, ";");
        while (token) {
            cJSON_AddItemToArray(alarms_array, cJSON_CreateString(token));
            token = strtok(NULL, ";");
        }
        free(alarm_copy);
    }
    cJSON_AddItemToObject(root, "alarms", alarms_array);
    
    cJSON_AddStringToObject(root, "schema_version", msg->schema_version);
    
    char *json_str = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    
    return json_str;
}

/**
 * @brief Communication task
 */
void task_comm(void *pvParameters) {
    ESP_LOGI(TAG, "Communication task started on core %d, priority %d",
             xPortGetCoreID(), uxTaskPriorityGet(NULL));
    
    /* Wait for WiFi connection */
    xEventGroupWaitBits(system_events, WIFI_CONNECTED_BIT, false, true, portMAX_DELAY);
    
    /* Initialize MQTT client */
    ESP_ERROR_CHECK(init_mqtt_client());
    
    /* Wait for MQTT connection */
    xEventGroupWaitBits(system_events, MQTT_CONNECTED_BIT, false, true, portMAX_DELAY);
    
    char telemetry_topic[128];
    snprintf(telemetry_topic, sizeof(telemetry_topic), TOPIC_TELEMETRY, device_id);
    
    telemetry_message_t telemetry;
    
    while (1) {
        /* Wait for telemetry message */
        if (xQueueReceive(telemetry_queue, &telemetry, portMAX_DELAY) != pdTRUE) {
            continue;
        }
        
        /* Check if OTA in progress - pause publishing */
        EventBits_t bits = xEventGroupGetBits(system_events);
        if (bits & OTA_IN_PROGRESS_BIT) {
            ESP_LOGI(TAG, "OTA in progress, pausing telemetry");
            vTaskDelay(pdMS_TO_TICKS(1000));
            continue;
        }
        
        /* Check MQTT connection */
        if (!(bits & MQTT_CONNECTED_BIT)) {
            ESP_LOGW(TAG, "MQTT not connected, storing telemetry offline");
            /* Store in LittleFS for later replay */
            storage_save_telemetry(&telemetry);
            continue;
        }
        
        /* Format telemetry as JSON */
        char *json_payload = format_telemetry_json(&telemetry);
        if (!json_payload) {
            ESP_LOGE(TAG, "Failed to format telemetry JSON");
            continue;
        }
        
        ESP_LOGI(TAG, "Publishing telemetry seq=%u", telemetry.seq);
        
        /* Publish to AWS IoT Core with QoS=1 (at-least-once) */
        int msg_id = esp_mqtt_client_publish(mqtt_client, telemetry_topic,
                                              json_payload, 0, 1, 0);
        
        if (msg_id < 0) {
            ESP_LOGE(TAG, "Failed to publish telemetry");
            /* Store offline for replay */
            storage_save_telemetry(&telemetry);
        } else {
            ESP_LOGI(TAG, "Telemetry published successfully, msg_id=%d", msg_id);
        }
        
        free(json_payload);
        
        /* Update Device Shadow reported state periodically */
        static uint32_t last_shadow_update = 0;
        uint32_t now = xTaskGetTickCount() / configTICK_RATE_HZ;
        if (now - last_shadow_update > 60) {  // Update every 60 seconds
            char shadow_topic[128];
            snprintf(shadow_topic, sizeof(shadow_topic), TOPIC_SHADOW_UPDATE, device_id);
            
            cJSON *shadow = cJSON_CreateObject();
            cJSON *state = cJSON_CreateObject();
            cJSON *reported = cJSON_CreateObject();
            
            xSemaphoreTake(config_mutex, portMAX_DELAY);
            cJSON_AddNumberToObject(reported, "telemetryInterval", device_config.telemetry_interval_ms);
            cJSON_AddNumberToObject(reported, "conveyorSpeedLimit", device_config.conveyor_speed_limit);
            xSemaphoreGive(config_mutex);
            
            cJSON_AddStringToObject(reported, "firmware", firmware_version);
            cJSON_AddBoolToObject(reported, "safetyLockout", (bits & SAFETY_LOCKOUT_BIT) != 0);
            
            cJSON_AddItemToObject(state, "reported", reported);
            cJSON_AddItemToObject(shadow, "state", state);
            
            char *shadow_json = cJSON_PrintUnformatted(shadow);
            esp_mqtt_client_publish(mqtt_client, shadow_topic, shadow_json, 0, 1, 0);
            free(shadow_json);
            cJSON_Delete(shadow);
            
            last_shadow_update = now;
        }
    }
}
