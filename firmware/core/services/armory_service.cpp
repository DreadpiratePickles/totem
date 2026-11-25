#include "core/services/armory_service.hpp"

#include <algorithm>
#include <array>
#include <optional>
#include <string>
#include <utility>

#include "core/armory/submodes/blesurvey_submode.hpp"
#include "core/armory/submodes/dronewatch_submode.hpp"
#include "core/armory/submodes/flockwatch_submode.hpp"
#include "core/armory/submodes/sentinel_submode.hpp"
#include "core/armory/submodes/trackerwatch_submode.hpp"
#include "core/armory/submodes/watchlist_submode.hpp"

namespace totem {

using armory::Submode;

namespace {

ferrum::Value macValue(const armory::Mac& m) {
    return ferrum::Value(ferrum::Value::Bytes(m.begin(), m.end()));
}

// Defensive arg decoders: nullopt/false on a missing key, wrong type, wrong size or out-of-range value.
std::optional<Submode> decodeSubmode(const ferrum::Value& args) {
    const ferrum::Value* v = args.get("submode");
    if (!v || !v->is<int64_t>()) return std::nullopt;
    const int64_t n = v->as<int64_t>();
    if (n < 0 || n > static_cast<int64_t>(Submode::TrackerWatch)) return std::nullopt;
    return static_cast<Submode>(n);
}

template <size_t N>
bool decodeBytes(const ferrum::Value& args, const char* key, std::array<uint8_t, N>& out) {
    const ferrum::Value* v = args.get(key);
    if (!v || !v->is<ferrum::Value::Bytes>()) return false;
    const auto& b = v->as<ferrum::Value::Bytes>();
    if (b.size() != N) return false;
    std::copy(b.begin(), b.end(), out.begin());
    return true;
}

bool decodeU16(const ferrum::Value& args, const char* key, uint16_t& out) {
    const ferrum::Value* v = args.get(key);
    if (!v || !v->is<int64_t>()) return false;
    const int64_t n = v->as<int64_t>();
    if (n < 0 || n > 0xFFFF) return false;
    out = static_cast<uint16_t>(n);
    return true;
}

constexpr Submode kAll[] = {Submode::Watchlist, Submode::Foxhunter,  Submode::FlockWatch,
                            Submode::DroneWatch, Submode::BleSurvey,  Submode::Sentinel,
                            Submode::TrackerWatch};

}  // namespace

ArmoryService::ArmoryService(armory::IScanSource& scan, armory::SignatureDb& db, armory::Watchlist& wl)
    : scan_(scan), db_(db), wl_(wl) {}

void ArmoryService::start(ServiceContext& ctx) {
    bus_ = &ctx.bus;
    haptics_ = &ctx.board.haptics();

    engines_.clear();
    enabledMask_ = 0;
    engines_.push_back(std::make_unique<armory::WatchlistSubmode>(db_, wl_));
    auto fox = std::make_unique<armory::FoxhunterSubmode>();
    fox_ = fox.get();
    engines_.push_back(std::move(fox));
    engines_.push_back(std::make_unique<armory::FlockWatchSubmode>(db_));
    engines_.push_back(std::make_unique<armory::DroneWatchSubmode>());
    engines_.push_back(std::make_unique<armory::BleSurveySubmode>(db_));
    engines_.push_back(std::make_unique<armory::SentinelSubmode>(db_));
    auto tracker = std::make_unique<armory::TrackerWatchSubmode>();
    tracker_ = tracker.get();
    engines_.push_back(std::move(tracker));

    // Enabling / configuring the passive detector is an ordinary user action: T1. Dispatch's
    // effective tier is max(cmd.tier, registered), so a caller cannot lower these.
    // Every handler decodes defensively: a bad arg returns {kBadArgs, null} and changes nothing.
    bus_->registerHandler("armory.enable", ferrum::Tier::T1, [this](const ferrum::Command& cmd) {
        auto m = decodeSubmode(cmd.args);
        if (!m) return ferrum::CommandResult{kBadArgs, {}};
        enable(*m);
        return ferrum::CommandResult{0, {}};
    });
    bus_->registerHandler("armory.disable", ferrum::Tier::T1, [this](const ferrum::Command& cmd) {
        auto m = decodeSubmode(cmd.args);
        if (!m) return ferrum::CommandResult{kBadArgs, {}};
        disable(*m);
        return ferrum::CommandResult{0, {}};
    });
    bus_->registerHandler("armory.enable_all", ferrum::Tier::T1, [this](const ferrum::Command&) {
        enableAll();
        return ferrum::CommandResult{0, {}};
    });
    bus_->registerHandler("armory.disable_all", ferrum::Tier::T1, [this](const ferrum::Command&) {
        disableAll();
        return ferrum::CommandResult{0, {}};
    });
    bus_->registerHandler("armory.watchlist.add", ferrum::Tier::T1, [this](const ferrum::Command& cmd) {
        armory::WatchEntry e;
        // A present key must be well-formed (else kBadArgs); at least one match field is required.
        if (cmd.args.get("oui")) {
            std::array<uint8_t, 3> oui{};
            if (!decodeBytes(cmd.args, "oui", oui)) return ferrum::CommandResult{kBadArgs, {}};
            e.oui = oui;
        }
        if (cmd.args.get("mac")) {
            armory::Mac mac{};
            if (!decodeBytes(cmd.args, "mac", mac)) return ferrum::CommandResult{kBadArgs, {}};
            e.mac = mac;
        }
        if (const ferrum::Value* n = cmd.args.get("name")) {
            // Reject an empty name: nameHits() never matches "", so it would add a dead entry.
            if (!n->is<std::string>() || n->as<std::string>().empty())
                return ferrum::CommandResult{kBadArgs, {}};
            if (n->as<std::string>().size() > armory::Watchlist::kMaxText) return ferrum::CommandResult{kBadArgs, {}};
            e.name = n->as<std::string>();
        }
        if (cmd.args.get("uuid")) {
            uint16_t u = 0;
            if (!decodeU16(cmd.args, "uuid", u)) return ferrum::CommandResult{kBadArgs, {}};
            e.uuid = u;
        }
        if (cmd.args.get("companyId")) {
            uint16_t c = 0;
            if (!decodeU16(cmd.args, "companyId", c)) return ferrum::CommandResult{kBadArgs, {}};
            e.companyId = c;
        }
        if (const ferrum::Value* t = cmd.args.get("tag")) {
            if (!t->is<std::string>()) return ferrum::CommandResult{kBadArgs, {}};
            if (t->as<std::string>().size() > armory::Watchlist::kMaxText) return ferrum::CommandResult{kBadArgs, {}};
            e.tag = t->as<std::string>();
        }
        if (!e.oui && !e.mac && !e.name && !e.uuid && !e.companyId)
            return ferrum::CommandResult{kBadArgs, {}};
        if (!wl_.add(std::move(e))) return ferrum::CommandResult{kWatchlistFull, {}};
        return ferrum::CommandResult{0, {}};
    });
    bus_->registerHandler("armory.foxhunter.lock", ferrum::Tier::T1, [this](const ferrum::Command& cmd) {
        armory::Mac addr{};
        if (!decodeBytes(cmd.args, "addr", addr)) return ferrum::CommandResult{kBadArgs, {}};
        foxhunterLock(addr);
        return ferrum::CommandResult{0, {}};
    });

    // T3: never invoked by Bus::dispatch (it answers 202 first). Inert on purpose: the Armory
    // has no transmit path at all, so even a future confirmation path reaching this handler
    // has nothing to execute. Mirrors mesh.identity.reset.
    bus_->registerHandler("armory.self_test", ferrum::Tier::T3,
                          [](const ferrum::Command&) { return ferrum::CommandResult{kSelfTestChallenge, {}}; });
}

armory::IDetectorSubmode* ArmoryService::engine_(Submode m) const {
    for (const auto& e : engines_)
        if (e->id() == m) return e.get();
    return nullptr;
}

void ArmoryService::setEnabled_(Submode m, bool on) {
    if (!engine_(m)) return;  // not started
    if (on)
        enabledMask_ |= bit_(m);
    else
        enabledMask_ &= ~bit_(m);
    publish_("armory.submode", {{"submode", ferrum::Value(static_cast<int64_t>(m))}, {"enabled", ferrum::Value(on)}});
}

void ArmoryService::enable(Submode m) { setEnabled_(m, true); }
void ArmoryService::disable(Submode m) { setEnabled_(m, false); }

void ArmoryService::enableAll() {
    for (Submode m : kAll) setEnabled_(m, true);
}

void ArmoryService::disableAll() {
    for (Submode m : kAll) setEnabled_(m, false);
}

void ArmoryService::foxhunterLock(const armory::Mac& target) {
    if (fox_) fox_->lock(target);
}

void ArmoryService::tick(uint64_t now_ms) {
    if (engines_.empty()) return;

    uint8_t needed = 0;
    for (const auto& e : engines_)
        if (enabledMask_ & bit_(e->id())) needed |= e->bands();
    scheduler_.setNeededBands(needed);
    scheduler_.step(now_ms);
    scan_.setActiveBands(scheduler_.activeMask());

    buf_.clear();
    scan_.poll(buf_);
    for (const armory::Observation& obs : buf_) {
        for (const auto& e : engines_) {
            if (!(enabledMask_ & bit_(e->id()))) continue;
            if (!(e->bands() & static_cast<uint8_t>(obs.band))) continue;
            e->onObservation(obs, *this);
        }
    }
    for (const auto& e : engines_)
        if (enabledMask_ & bit_(e->id())) e->tick(now_ms, *this);
}

void ArmoryService::onDetection(const armory::Detection& d) {
    publish_("armory.detection", {{"band", ferrum::Value(static_cast<int64_t>(d.band))},
                                  {"addr", macValue(d.addr)},
                                  {"rssi", ferrum::Value(static_cast<int64_t>(d.rssi))},
                                  {"label", ferrum::Value(d.label)},
                                  {"submode", ferrum::Value(static_cast<int64_t>(d.source))},
                                  {"hits", ferrum::Value(static_cast<int64_t>(d.hits))},
                                  {"category", ferrum::Value(static_cast<int64_t>(d.category))},
                                  {"cotravel", ferrum::Value(d.coTravel)}});
    // BleSurvey logs *every* nearby device, so a confirm buzz per new survey row would be a
    // haptic storm in any crowded area. Buzz only for targeted detections (watchlist / signature /
    // Flock / drone / Sentinel), never for the passive survey feed.
    if (d.source != Submode::BleSurvey) {
        if (buzzed_.size() >= kMaxBuzzedAddrs) buzzed_.clear();
        if (buzzed_.insert(d.addr).second && haptics_) haptics_->buzz(kHapticDetect);
    }
    if (d.source == Submode::TrackerWatch) {
        if (!d.coTravel) {
            coTravelBuzzed_.erase(d.addr);
        } else {
            if (coTravelBuzzed_.size() >= kMaxBuzzedAddrs) coTravelBuzzed_.clear();
            if (coTravelBuzzed_.insert(d.addr).second && haptics_) haptics_->buzz(kHapticCoTravel);
        }
    }
}

void ArmoryService::onMotion(const hal::MotionEvent& e) {
    if (tracker_) tracker_->onMotion(e);
}

void ArmoryService::onProximity(const armory::Proximity& p) {
    publish_("armory.proximity", {{"addr", macValue(p.addr)},
                                  {"rssi", ferrum::Value(static_cast<int64_t>(p.rssi))},
                                  {"closeness", ferrum::Value(static_cast<int64_t>(p.closeness))},
                                  {"submode", ferrum::Value(static_cast<int64_t>(p.source))}});
    if (!haptics_) return;
    const uint8_t base = p.source == Submode::Sentinel ? kHapticSentryBase : kHapticFoxBase;
    haptics_->buzz(static_cast<uint8_t>(base + (p.closeness >> 3)));
}

void ArmoryService::publish_(const char* topic, ferrum::Value::Map data) {
    if (bus_) bus_->publish(ferrum::Event{topic, ferrum::Value(std::move(data))});
}

}  // namespace totem
