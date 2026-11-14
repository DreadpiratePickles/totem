#include "core/drivers/axp2101.hpp"
#include "core/drivers/rv3028.hpp"
#include "core/drivers/tca6408.hpp"
#include "core/drivers/tmp117.hpp"
#include "core/drivers/veml6035.hpp"
#include "core/features/audit_features.hpp"
#include "core/hal/rev_c_pins.hpp"
#include "i2c_bus.hpp"

#include "driver/gpio.h"
#include "driver/i2c.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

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

    totem::drivers::Rv3028 rtc(bus);
    totem::drivers::RtcTime now;
    if (rtc.readTime(now)) {
        ESP_LOGI("totem", "rtc %04d-%02d-%02d %02d:%02d:%02d", now.year, now.month, now.day, now.hour, now.minute, now.second);
    } else {
        ESP_LOGW("totem", "rtc read failed");
    }
    totem::drivers::Tca6408 io(bus);
    if (!io.configureOutputs()) ESP_LOGE("totem", "io expander configure failed");
    totem::drivers::Veml6035 light(bus);
    uint16_t counts = 0;
    if (!light.begin()) {
        ESP_LOGW("totem", "als begin failed");
    } else {
        vTaskDelay(pdMS_TO_TICKS(totem::drivers::Veml6035::kIntegrationMs + 10));
        if (light.readAls(counts)) {
            const int level = totem::features::brightnessFromLux(totem::drivers::Veml6035::luxFromCounts(counts));
            ESP_LOGI("totem", "als %u counts, brightness %d", counts, level);
        } else {
            ESP_LOGW("totem", "als read failed");
        }
    }
    totem::drivers::Tmp117 skin(bus, totem::drivers::Tmp117::kAddrSkin);
    float celsius = 0;
    if (skin.readCelsius(celsius)) {
        ESP_LOGI("totem", "skin %.2f C", celsius);
    } else {
        ESP_LOGW("totem", "skin temperature read failed");
    }

    totem::features::BleSleep ble;
    ble.clock32k = true;
    ESP_LOGI("totem", "BLE light sleep target %.3f mA with the 32 kHz clock", ble.connectedMa());
}
