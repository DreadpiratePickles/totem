idf_component_register(
    SRCS "main.cpp" "i2c_bus.cpp" "../../core/drivers/axp2101.cpp"
    INCLUDE_DIRS "." "../.."
    REQUIRES esp_driver_i2c
)

# PRIVATE covers only this component: when core becomes its own component, define it there as well.
# Release flash encryption is what marks a release image (firmware/security/sdkconfig.release).
if(CONFIG_SECURE_FLASH_ENCRYPTION_MODE_RELEASE)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE TOTEM_RELEASE)
endif()
