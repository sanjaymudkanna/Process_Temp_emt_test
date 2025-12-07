#ifndef STORAGE_MANAGER_H
#define STORAGE_MANAGER_H
#include "esp_err.h"
#include "task_config.h"
esp_err_t storage_manager_init(void);
esp_err_t storage_save_telemetry(const telemetry_message_t *msg);
#endif
