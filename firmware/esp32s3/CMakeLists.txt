# CMakeLists.txt for ESP32-S3 Conveyorized Oven Firmware
cmake_minimum_required(VERSION 3.5)

set(EXTRA_COMPONENT_DIRS
    "main/components/sensor_manager"
    "main/components/ble_client"
    "main/components/conveyor_manager"
    "main/components/safety_manager"
    "main/components/mqtt_client"
    "main/components/ota_manager"
    "main/components/storage"
    "main/components/watchdog"
    "main/components/telemetry_formatter"
    "main/utils"
)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(oven_firmware)
