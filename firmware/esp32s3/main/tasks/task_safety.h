/**
 * @file task_safety.h
 * @brief Safety task public interface
 */

#ifndef TASK_SAFETY_H
#define TASK_SAFETY_H

#include <stdbool.h>

/* GPIO pin definitions (these would come from menuconfig in real project) */
#define CONFIG_FLAME_SENSOR_GPIO 4
#define CONFIG_GAS_VALVE_GPIO 5
#define CONFIG_EMERGENCY_STOP_GPIO 6
#define CONFIG_CONVEYOR_ENCODER_GPIO 7
#define CONFIG_BURNER_STATUS_GPIO 8

/**
 * @brief Clear safety lockout (manual operator reset)
 * 
 * This function verifies safe conditions and clears the lockout state.
 * Should only be called after operator verification that conditions are safe.
 */
void safety_clear_lockout(void);

#endif // TASK_SAFETY_H
