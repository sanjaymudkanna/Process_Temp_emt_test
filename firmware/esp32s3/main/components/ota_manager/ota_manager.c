#include "esp_err.h"
#include "esp_log.h"
#include "freertos/event_groups.h"
esp_err_t ota_manager_init(EventGroupHandle_t events) {
    ESP_LOGI("OTA_MGR", "OTA manager initialized");
    return ESP_OK;
}
