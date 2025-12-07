#include "esp_err.h"
#include "esp_log.h"
#include "freertos/event_groups.h"
esp_err_t safety_manager_init(EventGroupHandle_t events) {
    ESP_LOGI("SAFETY_MGR", "Safety manager initialized");
    return ESP_OK;
}
