/**
 * @file test_dwell_time.c
 * @brief Unit tests for dwell time calculations
 */

#include "unity.h"
#include "task_config.h"
#include <math.h>

/**
 * @brief Compute dwell time for a zone
 */
static float compute_dwell_time(float conveyor_speed_cm_per_min, float zone_length_cm) {
    if (conveyor_speed_cm_per_min < 0.1f) {
        return 0.0f;
    }
    float dwell_time_min = zone_length_cm / conveyor_speed_cm_per_min;
    return dwell_time_min * 60.0f;  // Convert to seconds
}

void test_dwell_time_normal(void) {
    float dwell = compute_dwell_time(60.0f, 1200.0f);  // 60 cm/min, 1200cm zone
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 1200.0f, dwell);  // 20 minutes = 1200 seconds
}

void test_dwell_time_zero_speed(void) {
    float dwell = compute_dwell_time(0.0f, 1200.0f);
    TEST_ASSERT_EQUAL_FLOAT(0.0f, dwell);
}

void test_dwell_time_high_speed(void) {
    float dwell = compute_dwell_time(120.0f, 1200.0f);
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 600.0f, dwell);  // 10 minutes
}

void app_main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_dwell_time_normal);
    RUN_TEST(test_dwell_time_zero_speed);
    RUN_TEST(test_dwell_time_high_speed);
    UNITY_END();
}
