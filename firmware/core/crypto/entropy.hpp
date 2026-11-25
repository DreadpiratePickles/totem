#pragma once

// Source of unpredictable bytes. Keys, ephemeral secrets and nonces come only from here, so a
// reboot cannot replay them. The device implements it with the hardware TRNG (esp_fill_random with
// the RF or bootloader entropy source on), the desktop sim with the OS generator. Seeded generators
// exist only under firmware/fixtures and are never included by core.

#include <cstddef>
#include <cstdint>

namespace totem::crypto {

struct IEntropy {
    virtual ~IEntropy() = default;
    // Fills exactly n bytes, or returns false. On false the buffer must not be used.
    [[nodiscard]] virtual bool fill(uint8_t* out, std::size_t n) = 0;
};

}  // namespace totem::crypto
