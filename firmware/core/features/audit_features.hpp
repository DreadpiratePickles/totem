#pragma once

// Host models of the capabilities the Rev C parts already have. These are not
// ESP-IDF drivers. They are the decisions firmware will make, so the tests can
// pin them before a device build exists.

#include <cstdint>

namespace totem::features {

// MAX86141 proximity mode. The AFE drops to a slow sample rate off the skin.
// Two off-skin samples in a row mean the watch was removed. One on-skin sample
// means it is present again. The vault still requires re-auth after a removal.
struct WristDetector {
    static constexpr uint32_t kOnSkinMin = 800;
    bool present = false;
    int offStreak = 0;

    // Returns true when presence changed.
    bool sample(uint32_t proximity) {
        if (proximity >= kOnSkinMin) {
            offStreak = 0;
            if (present) return false;
            present = true;
            return true;
        }
        if (++offStreak < 2) return false;
        if (!present) return false;
        present = false;
        return true;
    }
};

enum class HubEvent : uint8_t { Step, Raise, Glance, Pickup, Rep, SwimLap, Pdr };

// What the BHI260AP virtual sensors contribute in a day. Raise, glance and
// pickup all count as a wake. Reps, laps and dead-reckoning distance accumulate.
struct HubDay {
    uint32_t steps = 0;
    uint32_t reps = 0;
    uint32_t swimLaps = 0;
    uint32_t pdrCm = 0;
    bool wake = false;

    void apply(HubEvent event, uint32_t n = 1) {
        switch (event) {
        case HubEvent::Step: steps += n; break;
        case HubEvent::Raise:
        case HubEvent::Glance:
        case HubEvent::Pickup: wake = true; break;
        case HubEvent::Rep: reps += n; break;
        case HubEvent::SwimLap: swimLaps += n; break;
        case HubEvent::Pdr: pdrCm += n; break;
        }
    }
};

// SX1262. Continuous receive is 4.6 mA. A short duty cycle plus channel-activity
// detection before transmit is what makes the daily mesh budget small.
struct LoraListen {
    static constexpr float kRxMa = 4.6f;
    static constexpr float kSleepUa = 0.6f;  // warm sleep, microamps, stored as mA below
    float duty = 0.02f;
    bool cadBeforeTx = true;

    float averageMa() const { return duty * kRxMa + (1.f - duty) * (kSleepUa / 1000.f); }
};

// BLE light sleep. Without the 32.768 kHz clock the radio stays on the main
// crystal and the connected sleep current is about 3.3 mA. With the RV-3028
// clock it is about 230 uA.
struct BleSleep {
    bool clock32k = false;
    float connectedMa() const { return clock32k ? 0.230f : 3.3f; }
};

struct FuelGauge {
    float fullMah = 300.f;
    float remainingMah = 300.f;
    float drawMa = 6.f;

    int percent() const {
        if (fullMah <= 0.f) return 0;
        float p = 100.f * remainingMah / fullMah;
        if (p < 0.f) p = 0.f;
        if (p > 100.f) p = 100.f;
        return static_cast<int>(p + 0.5f);
    }

    float hoursLeft() const {
        if (drawMa <= 0.f || remainingMah < 0.f) return -1.f;
        return remainingMah / drawMa;
    }
};

// VEML6035 lux to a 0..255 panel brightness. Night stays readable, sun does not clip early.
inline int brightnessFromLux(float lux) {
    if (lux < 1.f) return 8;
    if (lux < 20.f) return 24;
    if (lux < 200.f) return 80;
    if (lux < 2000.f) return 160;
    return 255;
}

// DRV2605L effect ids. Standby is always requested after the effect, because the
// part draws about 0.5 mA if it is left in the active state.
enum class HapticId : uint8_t { Tap = 1, Message = 10, Sos = 47, Turn = 58, BatteryLow = 12 };

struct HapticPlay {
    HapticId id;
    bool standbyAfter = true;
};

inline HapticPlay playHaptic(HapticId id) { return HapticPlay{id, true}; }

enum class GnssMode : uint8_t { Off, Backup, Cyclic, Tracking };

// Backup is the 28 uA hot-start supply. Cyclic is used for a fix while still.
// Tracking is the full multi-constellation current.
inline GnssMode gnssMode(bool needFix, bool backupValid, bool moving) {
    if (!needFix) return backupValid ? GnssMode::Backup : GnssMode::Off;
    return moving ? GnssMode::Tracking : GnssMode::Cyclic;
}

inline float gnssMa(GnssMode mode) {
    switch (mode) {
    case GnssMode::Off: return 0.f;
    case GnssMode::Backup: return 0.028f;
    case GnssMode::Cyclic: return 1.5f;
    case GnssMode::Tracking: return 12.2f;
    }
    return 0.f;
}

}  // namespace totem::features
