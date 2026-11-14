idf_component_register(
    SRCS "main.cpp" "i2c_bus.cpp"
         "../../core/drivers/axp2101.cpp"
         "../../core/drivers/rv3028.cpp"
         "../../core/drivers/veml6035.cpp"
         "../../core/drivers/tmp117.cpp"
         "../../core/drivers/tca6408.cpp"
    INCLUDE_DIRS "." "../.."
    REQUIRES driver
)
