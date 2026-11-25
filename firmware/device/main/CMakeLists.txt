idf_component_register(
    SRCS "main.cpp" "i2c_bus.cpp" "../../core/drivers/axp2101.cpp"
    INCLUDE_DIRS "." "../.."
    REQUIRES esp_driver_i2c
)
