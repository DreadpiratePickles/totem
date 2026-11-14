#pragma once

// Rev C GPIO contract for the bare ESP32-S3R8. The numbers are the datasheet GPIOs,
// which the KiCad symbol exposes under different pad names (XTAL_32K_P is GPIO15,
// MTMS is GPIO42, and so on). Firmware that later binds these pins should include
// this header rather than invent a second map.
//
// Hard rule, from the ESP32-S3 strapping table: GPIO3, GPIO45 and GPIO46 must not
// have an external pull-up. GPIO45 high selects the 1.8 V flash rail. GPIO46 high
// while GPIO0 is low is the invalid boot combination. GPIO3 has no internal resistor
// and selects the JTAG source, so the board holds it down and uses it for nothing else.

#include <cstdint>

namespace totem::hal::revc {

inline constexpr int kGpioBoot = 0;           // strap, external pull-up, button to ground
inline constexpr int kGpioStrapJtag = 3;      // pull-down only
inline constexpr int kGpioLoraBusy = 15;
inline constexpr int kGpioLoraReset = 16;
inline constexpr int kGpioImuInt = 39;
inline constexpr int kGpioTouchInt = 40;
inline constexpr int kGpioPpgMiso = 41;       // level-shifted MAX86141 SDO, not the shared SPI bus
inline constexpr int kGpioSharedInt = 42;     // open-drain wire-OR: RTC, PMIC, PPG
inline constexpr int kGpioMicClk = 43;
inline constexpr int kGpioMicData = 44;
inline constexpr int kGpioStrapVddSpi = 45;   // pull-down only, keeps VDD_SPI at 3.3 V
inline constexpr int kGpioStrapBoot = 46;     // pull-down only
inline constexpr int kGpioDispRst = 47;       // panel reset and touch reset share this pin
inline constexpr int kGpioPpgCs = 48;

// GPIOs that the in-package octal PSRAM owns. Do not route them.
inline constexpr int kPsramGpios[] = {33, 34, 35, 36, 37};

// Strapping pins that must not see an external pull-up.
inline constexpr int kNoPullupGpios[] = {kGpioStrapJtag, kGpioStrapVddSpi, kGpioStrapBoot};

inline constexpr bool isNoPullup(int gpio) {
    for (int g : kNoPullupGpios) {
        if (g == gpio) return true;
    }
    return false;
}

}  // namespace totem::hal::revc
