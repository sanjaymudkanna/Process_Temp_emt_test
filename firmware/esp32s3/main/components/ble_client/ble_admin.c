#include "esp_err.h"
#include "esp_log.h"
esp_err_t ble_admin_init(void) {
    ESP_LOGI("BLE", "BLE admin initialized");
    return ESP_OK;
}
