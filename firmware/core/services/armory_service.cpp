#include "core/services/armory_service.hpp"

#include <utility>

#include "core/armory/submodes/blesurvey_submode.hpp"
#include "core/armory/submodes/dronewatch_submode.hpp"
#include "core/armory/submodes/flockwatch_submode.hpp"
#include "core/armory/submodes/sentinel_submode.hpp"
#include "core/armory/submodes/watchlist_submode.hpp"

namespace totem {

using armory::Submode;

namespace {

ferrum::Value macValue(const armory::Mac& m) {
    return ferrum::Value(ferrum::Value::Bytes(m.begin(), m.end()));
}

constexpr Submode kAll[] = {Submode::Watchlist, Submode::Foxhunter, Submode::FlockWatch,
                            Submode::DroneWatch, Submode::BleSurvey, Submode::Sentinel};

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
    // Task 11: register armory.* bus command handlers here.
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
                                  {"category", ferrum::Value(static_cast<int64_t>(d.category))}});
    if (buzzed_.size() >= kMaxBuzzedAddrs) buzzed_.clear();
    if (buzzed_.insert(d.addr).second && haptics_) haptics_->buzz(kHapticDetect);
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
