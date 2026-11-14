#include "core/drivers/axp2101.hpp"
#include "core/features/audit_features.hpp"
#include "core/hal/rev_c_pins.hpp"
#include "i2c_bus.hpp"

#include "driver/gpio.h"
#include "driver/i2c.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"

namespace {

constexpr i2c_port_t kPort = I2C_NUM_0;
constexpr int kSda = totem::hal::revc::kGpioSda;
constexpr int kScl = totem::hal::revc::kGpioScl;

}  // namespace

extern "C" void app_main(void) {
    i2c_config_t cfg = {};
    cfg.mode = I2C_MODE_MASTER;
    cfg.sda_io_num = kSda;
    cfg.scl_io_num = kScl;
    cfg.sda_pullup_en = GPIO_PULLUP_ENABLE;
    cfg.scl_pullup_en = GPIO_PULLUP_ENABLE;
    cfg.master.clk_speed = 400000;
    ESP_ERROR_CHECK(i2c_param_config(kPort, &cfg));
    ESP_ERROR_CHECK(i2c_driver_install(kPort, I2C_MODE_MASTER, 0, 0, 0));

    totem::device::IdfI2cBus bus(kPort);
    totem::drivers::Axp2101 pmic(bus);
    if (!pmic.bringUpRails()) {
        ESP_LOGE("totem", "AXP2101 rail setup failed");
    }
    uint8_t percent = 0;
    if (pmic.batteryPercent(percent)) {
        totem::features::FuelGauge gauge;
        gauge.fullMah = 300.f;
        gauge.remainingMah = 300.f * percent / 100.f;
        gauge.drawMa = 6.2f;
        ESP_LOGI("totem", "battery %u percent, about %.1f h", percent, gauge.hoursLeft());
    }

    totem::features::BleSleep ble;
    ble.clock32k = true;
    ESP_LOGI("totem", "BLE light sleep target %.3f mA with the 32 kHz clock", ble.connectedMa());
}
