#include "esp_err.h"
#include "esp_log.h"
esp_err_t watchdog_init(void) {
    ESP_LOGI("WATCHDOG", "Watchdog initialized");
    return ESP_OK;
}
