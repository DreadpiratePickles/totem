#include "core/armory/signature_db.hpp"

#include <utility>

#include "core/armory/match_fields.hpp"

namespace totem::armory {

namespace {

// The identifying fields of one observation, borrowed. Both match() overloads reduce
// their input to a Probe so a SINGLE helper (findMatch) holds all matching logic.
// Fields a given band does not carry are left empty and skipped safely.
struct Probe {
    std::vector<Mac> macs;                         // tried in order (Wi-Fi: addr2, addr1)
    std::optional<uint16_t> companyId;             // BLE only
    const std::vector<uint16_t>* uuids{nullptr};   // BLE only
    const std::string* name{nullptr};              // BLE only
};

std::optional<Match> hit(const Signature& s) { return Match{s.vendor, s.category}; }

std::optional<Match> findMatch(const std::vector<Signature>& sigs, const Probe& p) {
    // Field priority is global: every signature's OUIs are tried before any companyId, etc.
    for (const Mac& mac : p.macs)
        for (const Signature& s : sigs)
            for (const auto& oui : s.ouiPrefixes)
                if (ouiHits(mac, oui)) return hit(s);

    if (p.companyId)
        for (const Signature& s : sigs)
            for (uint16_t id : s.companyIds)
                if (companyHits(p.companyId, id)) return hit(s);

    if (p.uuids)
        for (const Signature& s : sigs)
            for (uint16_t u : s.serviceUuids)
                if (uuidHits(*p.uuids, u)) return hit(s);

    if (p.name)
        for (const Signature& s : sigs)
            for (const std::string& needle : s.nameSubstrings)
                if (nameHits(*p.name, needle)) return hit(s);

    return std::nullopt;
}

}  // namespace

void SignatureDb::add(Signature s) { sigs_.push_back(std::move(s)); }

std::optional<Match> SignatureDb::match(const BleAdv& adv) const {
    Probe p;
    // An OUI only identifies a PUBLIC address. A random/private address (the default for phones,
    // trackers and most modern peripherals) randomizes the top address bits, so an OUI "hit" there
    // is a false positive -- skip the OUI path for it. The payload fields (companyId / serviceUuid /
    // name) are address-independent and matched regardless of address type.
    if (adv.addrType == BleAddrType::Public) p.macs = {adv.addr};
    p.companyId = adv.companyId;
    p.uuids = &adv.serviceUuids;
    p.name = &adv.name;
    return findMatch(sigs_, p);
}

std::optional<Match> SignatureDb::match(const WifiFrame& frame) const {
    Probe p;
    p.macs = {frame.addr2, frame.addr1};
    return findMatch(sigs_, p);
}

// Seed database, mirroring OUI-Spy's "UNIFIED BLUE" list. Real, researched identifiers:
//   DJI OUIs 60:60:1F and 34:D2:62; Axon OUI 00:25:DF, company id 0x034D,
//   service UUIDs 0xFC81/0xFE6B/0xFE6C; Meta company ids 0x01AB/0x058E, UUID 0xFD5F.
// Plausible/best-effort (not authoritative; refine against OUI-Spy): Ring, Parrot and
// Skydio OUIs, and all name substrings. Flock Safety has no OUI here (name-only).
SignatureDb SignatureDb::seeded() {
    SignatureDb db;

    {
        Signature s;
        s.vendor = "Ring";
        s.category = Category::Camera;
        s.ouiPrefixes = {{0x18, 0x7F, 0x88}, {0x34, 0x3E, 0xA4}, {0x90, 0x48, 0x6C}};
        s.nameSubstrings = {"ring doorbell", "ring cam", "ring-"};
        db.add(std::move(s));
    }
    {
        Signature s;
        s.vendor = "Axon";
        s.category = Category::Bodycam;
        s.ouiPrefixes = {{0x00, 0x25, 0xDF}};
        s.companyIds = {0x034D};
        s.serviceUuids = {0xFC81, 0xFE6B, 0xFE6C};
        s.nameSubstrings = {"axon"};
        db.add(std::move(s));
    }
    {
        Signature s;
        s.vendor = "Flock Safety";
        s.category = Category::Camera;
        s.nameSubstrings = {"flock", "penguin"};
        db.add(std::move(s));
    }
    {
        Signature s;
        s.vendor = "DJI";
        s.category = Category::Drone;
        s.ouiPrefixes = {{0x60, 0x60, 0x1F}, {0x34, 0xD2, 0x62}};
        s.nameSubstrings = {"dji", "mavic"};
        db.add(std::move(s));
    }
    {
        Signature s;
        s.vendor = "Parrot";
        s.category = Category::Drone;
        s.ouiPrefixes = {{0x90, 0x03, 0xB7}, {0xA0, 0x14, 0x3D}, {0x00, 0x12, 0x1C}};
        s.nameSubstrings = {"parrot", "anafi"};
        db.add(std::move(s));
    }
    {
        Signature s;
        s.vendor = "Skydio";
        s.category = Category::Drone;
        s.ouiPrefixes = {{0x38, 0x1D, 0x14}};
        s.nameSubstrings = {"skydio"};
        db.add(std::move(s));
    }
    {
        Signature s;
        s.vendor = "Meta";
        s.category = Category::Glasses;
        s.companyIds = {0x01AB, 0x058E};
        s.serviceUuids = {0xFD5F};
        s.nameSubstrings = {"ray-ban", "meta glasses"};
        db.add(std::move(s));
    }
    return db;
}

}  // namespace totem::armory
