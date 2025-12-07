idf_component_register(
    SRCS "sensor_manager.c"
    INCLUDE_DIRS "."
    REQUIRES driver spi_flash
)
