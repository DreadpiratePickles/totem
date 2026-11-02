#pragma once

#include <optional>
#include <vector>

#include "core/armory/observation.hpp"
#include "core/armory/signature.hpp"

namespace totem::armory {

// Compiled-in vendor signature database plus the matcher every detection submode uses.
// Match order (first hit wins): OUI prefix -> companyId -> serviceUuid -> name substring.
// Within one field, signatures are tried in the order they were added.
class SignatureDb {
public:
    void add(Signature s);
    std::optional<Match> match(const BleAdv& adv) const;
    std::optional<Match> match(const WifiFrame& frame) const;  // OUI on addr2, then addr1

    // The seed database mirroring OUI-Spy's "UNIFIED BLUE" vendor list.
    static SignatureDb seeded();

    size_t size() const { return sigs_.size(); }

private:
    std::vector<Signature> sigs_;
};

}  // namespace totem::armory
