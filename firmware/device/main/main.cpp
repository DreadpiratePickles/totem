#include "core/drivers/axp2101.hpp"
#include "core/features/audit_features.hpp"
#include "core/hal/rev_c_pins.hpp"
#include "i2c_bus.hpp"

#include "esp_log.h"

namespace {

constexpr int kSda = totem::hal::revc::kGpioSda;
constexpr int kScl = totem::hal::revc::kGpioScl;

}  // namespace

extern "C" void app_main(void) {
    static totem::device::IdfI2cBus bus(kSda, kScl);
    if (!bus.ok()) return;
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
