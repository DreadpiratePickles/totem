#pragma once

// Wellness sensor sample vocabulary: one integer reading on one channel at a timestamp.

#include <cstdint>

namespace totem::wellness {

enum class SensorChannel : uint8_t {
    HeartRate,       // bpm
    RrInterval,      // ms between beats (for HRV)
    Spo2,            // percent
    Respiration,     // breaths/min
    SkinTempC,       // degrees C * 100 (centi-degrees), integer
    AmbientTempC,    // degrees C * 100
    AccelMagMilliG,  // |accel| in milli-g (1000 = 1 g)
    // --- R2 seam-widening additions (consumers ignore unknown channels today) ---
    AccelX,             // per-axis acceleration, milli-g
    AccelY,
    AccelZ,
    GyroX,              // angular rate, milli-deg/s
    GyroY,
    GyroZ,
    HeatFluxWm2,        // skin heat flux, mW/m^2 (gSKIN XM)
    Eda,                // electrodermal activity, micro-siemens * 1000
    PpgPerfusionIndex,  // PPG perfusion index * 100 (signal strength / wear proxy)
    BaroPa,             // barometric pressure, Pa (vertical velocity for fall confirmation)
};

// Per-sample signal quality. Unknown is the default so existing 3-field call sites compile
// unchanged; R4 will reject Poor RR/HR and report valid-sample %.
enum class SampleQuality : uint8_t { Unknown = 0, Good, Fair, Poor };

struct SensorSample {
    SensorChannel channel;
    int32_t value;
    uint64_t t_ms;
    SampleQuality quality = SampleQuality::Unknown;
};

}  // namespace totem::wellness
