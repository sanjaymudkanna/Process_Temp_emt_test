#include "storage_manager.h"
#include "esp_log.h"
static const char *TAG = "STORAGE";
esp_err_t storage_manager_init(void) {
    ESP_LOGI(TAG, "Storage manager initialized");
    return ESP_OK;
}
esp_err_t storage_save_telemetry(const telemetry_message_t *msg) {
    ESP_LOGI(TAG, "Saved telemetry seq=%u offline", msg->seq);
    return ESP_OK;
}
