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
};

struct SensorSample {
    SensorChannel channel;
    int32_t value;
    uint64_t t_ms;
};

}  // namespace totem::wellness
