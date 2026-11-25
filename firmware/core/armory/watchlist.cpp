#include "core/armory/watchlist.hpp"

#include <utility>

#include "core/armory/match_fields.hpp"

namespace totem::armory {

namespace {

bool entryHits(const WatchEntry& e, const BleAdv& adv) {
    // An OUI target only applies to a PUBLIC address (a random/private address has no real OUI);
    // the full-MAC target is an exact value the user typed, so it matches any address type.
    if (e.oui && adv.addrType == BleAddrType::Public && ouiHits(adv.addr, *e.oui)) return true;
    if (e.mac && adv.addr == *e.mac) return true;  // no shared predicate for full MAC
    if (e.name && nameHits(adv.name, *e.name)) return true;
    if (e.uuid && uuidHits(adv.serviceUuids, *e.uuid)) return true;
    if (e.companyId && companyHits(adv.companyId, *e.companyId)) return true;
    return false;
}

}  // namespace

bool Watchlist::add(WatchEntry e) {
    if (entries_.size() >= kMaxEntries) return false;
    if (e.tag.size() > kMaxText || (e.name && e.name->size() > kMaxText)) return false;
    entries_.push_back(std::move(e));
    return true;
}

std::optional<std::string> Watchlist::matches(const BleAdv& adv) const {
    for (const WatchEntry& e : entries_)
        if (entryHits(e, adv)) return e.tag;
    return std::nullopt;
}

}  // namespace totem::armory
