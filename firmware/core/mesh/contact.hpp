#pragma once

// totem::mesh contact model - a known peer, plus how far we trust its key binding.

#include <string>

#include "core/mesh/identity.hpp"

namespace totem::mesh {

// Unverified: seen over the air (trust-on-first-use). Verified: explicitly confirmed by the user.
enum class Trust { Unverified, Verified };

struct Contact {
    PublicKey pub{};
    PeerId id{};
    std::string name;
    Trust trust = Trust::Unverified;
};

}  // namespace totem::mesh
