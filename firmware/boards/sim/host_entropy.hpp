#pragma once

#include "core/crypto/entropy.hpp"

namespace totem::boards {

// The operating system's generator, for the desktop sim and host tools.
class HostEntropy final : public crypto::IEntropy {
public:
    bool fill(uint8_t* out, std::size_t n) override;
};

}  // namespace totem::boards
