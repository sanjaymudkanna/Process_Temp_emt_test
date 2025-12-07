#include "esp_err.h"
#include "esp_log.h"
#include <time.h>
#include <stdio.h>
esp_err_t telemetry_formatter_init(void) {
    ESP_LOGI("TELEMETRY", "Telemetry formatter initialized");
    return ESP_OK;
}
void format_iso8601_timestamp(uint64_t timestamp_us, char *buf, size_t len) {
    time_t sec = timestamp_us / 1000000;
    struct tm timeinfo;
    gmtime_r(&sec, &timeinfo);
    strftime(buf, len, "%Y-%m-%dT%H:%M:%SZ", &timeinfo);
}
