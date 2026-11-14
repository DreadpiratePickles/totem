#pragma once

// Rev C GPIO contract for the bare ESP32-S3R8. The numbers are the datasheet GPIOs,
// which the KiCad symbol exposes under different pad names (XTAL_32K_P is GPIO15,
// MTMS is GPIO42, and so on). Firmware that later binds these pins should include
// this header rather than invent a second map.
//
// Strap pins: GPIO45 and GPIO46 must not have an external pull-up. GPIO45 high
// selects the 1.8 V flash rail. GPIO46 high while GPIO0 is low is an invalid boot.
// GPIO3 is also a strap, but only if EFUSE_STRAP_JTAG_SEL is burned. That eFuse
// stays unburned. The ST25R3916 IRQ on GPIO3 is push-pull and idles low, and a
// 10 k pull-down holds the pin low while the NFC rail is off, so a normal boot
// still samples GPIO3 as 0.
//
// Deep sleep can wake only from RTC GPIOs 0 through 21. SHARED_INT and the motion
// interrupt are on that range. SD card select and NFC select are not.

#include <cstdint>

namespace totem::hal::revc {

inline constexpr int kGpioSda = 8;
inline constexpr int kGpioScl = 9;
inline constexpr int kGpioBoot = 0;            // strap, external pull-up, button to ground
inline constexpr int kGpioNfcIrq = 3;          // strap only if the JTAG eFuse is burned; pull-down
inline constexpr int kGpioRtcClock = 15;       // RV-3028 CLKOUT, 32.768 kHz, XTAL_32K_P
inline constexpr int kGpioLoraBusy = 16;       // was the LoRa reset; reset moved to the expander
inline constexpr int kGpioSharedInt = 17;      // open-drain wire-OR: RTC, PMIC, PPG, ALS. RTC-capable.
inline constexpr int kGpioImuInt = 21;         // level-shifted BHI260AP interrupt. RTC-capable.
inline constexpr int kGpioNfcCs = 39;          // not an RTC pin; the NFC rail is switched
inline constexpr int kGpioTouchInt = 40;
inline constexpr int kGpioPpgMiso = 41;        // level-shifted MAX86141 SDO, not the shared SPI bus
inline constexpr int kGpioSdCs = 42;           // not an RTC pin; the NAND rail is switched
inline constexpr int kGpioMicClk = 43;
inline constexpr int kGpioMicData = 44;
inline constexpr int kGpioStrapVddSpi = 45;    // pull-down only, keeps VDD_SPI at 3.3 V
inline constexpr int kGpioStrapBoot = 46;      // pull-down only
inline constexpr int kGpioDispTe = 47;         // panel tearing. Reset is on the I2C expander.
inline constexpr int kGpioPpgCs = 48;

// GPIOs that the in-package octal PSRAM owns. Do not route them.
inline constexpr int kPsramGpios[] = {33, 34, 35, 36, 37};

// Strapping pins that must not see an external pull-up.
inline constexpr int kNoPullupGpios[] = {kGpioNfcIrq, kGpioStrapVddSpi, kGpioStrapBoot};

// Pins that must be able to wake the chip from deep sleep.
inline constexpr int kWakeGpios[] = {kGpioBoot, kGpioSharedInt, kGpioImuInt, kGpioNfcIrq};

inline constexpr bool isNoPullup(int gpio) {
    for (int g : kNoPullupGpios) {
        if (g == gpio) return true;
    }
    return false;
}

inline constexpr bool canWakeFromDeepSleep(int gpio) {
    return gpio >= 0 && gpio <= 21;
}

}  // namespace totem::hal::revc
