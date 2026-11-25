#pragma once

// ArmoryService: assembles the seven passive detector submodes into one running detector.
//
// Owns the seven submode engines, the ScanScheduler, the enabled set, and the per-addr
// buzz-throttle set. Holds references to the scan source, signature DB and watchlist
// (all must outlive the service). Task 11 adds the bus COMMAND surface on top: it calls
// enable/disable/enableAll/disableAll/foxhunterLock, which are therefore public.
//
// Invariant: a received observation produces ONLY bus events + haptics, never a bus
// dispatch (the Armory is listen-only).
//
// tick(now_ms) pipeline:
//   1. needed = union of bands() of the ENABLED submodes -> scheduler.setNeededBands(needed)
//   2. scheduler.step(now_ms); scan.setActiveBands(scheduler.activeMask())
//      (activeMask() is 0 while idle, so a fully-disabled Armory tunes the radio to nothing)
//   3. scan.poll(buf); each observation goes to every ENABLED submode whose
//      bands() & obs.band is nonzero (Wi-Fi obs never reach BLE-only submodes, and vice versa)
//   4. every enabled submode gets tick(now_ms, *this) (expiry housekeeping)
//
// Bus events (ferrum::Value::Map; ints are int64; a Mac is a 6-byte Value::Bytes):
//   armory.detection {band:int, addr:Bytes[6], rssi:int, label:str, submode:int, hits:int, category:int,
//                     cotravel:bool (TrackerWatch only: the tracker has been travelling with the wearer)}
//   armory.proximity {addr:Bytes[6], rssi:int, closeness:int, submode:int}
//   armory.submode   {submode:int, enabled:bool}
// band = armory::Band value (Ble=1, Wifi24=2); submode = armory::Submode value;
// category = armory::Category value.
//
// Bus commands (registered in start(); args are a Value::Map; submode = int, Mac = Bytes[6]):
//   armory.enable / armory.disable {submode:int}   T1  -> 0, or kBadArgs (400) on bad/out-of-range submode
//   armory.enable_all / armory.disable_all {}      T1  -> 0
//   armory.watchlist.add {oui?:Bytes[3], mac?:Bytes[6], name?:str, uuid?:int, companyId?:int, tag?:str}
//                                                  T1  -> 0, or 400 if any present key is malformed or
//                                                         none of oui/mac/name/uuid/companyId is given
//   armory.foxhunter.lock {addr:Bytes[6]}          T1  -> 0, or 400
//   armory.self_test {...}                         T3  -> 202 from the bus gate; handler body is inert
// Security: nothing in the tick/observation path calls bus.dispatch; a received observation
// only ever yields events + haptics. External sources can never run >= T2 (bus gate).
//
// Haptics (IHaptics::buzz(uint8_t effect) is the only haptic API, so cadence is encoded in
// the effect byte). Effect ids are disjoint from MeshService's (1, 2):
//   kHapticDetect = 0x10   one confirm buzz, only the FIRST time a given addr is detected
//                          (a flood from one device buzzes once; the set is cleared once it
//                          reaches kMaxBuzzedAddrs so memory stays bounded).
//   kHapticCoTravel = 0x11 one buzz when a tracker becomes co-travelling (again only after the
//                          escalation has ended).
//   Foxhunter proximity   = kHapticFoxBase    + (closeness >> 3)  -> 0x40..0x5F
//   Sentinel  proximity   = kHapticSentryBase + (closeness >> 3)  -> 0x80..0x9F
// Higher effect value within a range = nearer target = faster Geiger tick. Every proximity
// observation buzzes (the observation rate is itself the cadence); the two ranges never
// overlap, so Sentinel (AXEOFF) is always distinguishable from Foxhunter.

#include <cstddef>
#include <cstdint>
#include <memory>
#include <set>
#include <vector>

#include "core/armory/detection.hpp"
#include "core/armory/scan_scheduler.hpp"
#include "core/armory/scan_source.hpp"
#include "core/armory/signature_db.hpp"
#include "core/armory/submode.hpp"
#include "core/armory/submodes/foxhunter_submode.hpp"
#include "core/armory/submodes/trackerwatch_submode.hpp"
#include "core/armory/watchlist.hpp"
#include "core/hal/motion_hub.hpp"
#include "core/services/service.hpp"

namespace totem {

class ArmoryService final : public Service, public armory::DetectSink {
public:
    static constexpr uint8_t kHapticDetect = 0x10;
    static constexpr uint8_t kHapticCoTravel = 0x11;
    static constexpr uint8_t kHapticFoxBase = 0x40;
    static constexpr uint8_t kHapticSentryBase = 0x80;
    static constexpr size_t kMaxBuzzedAddrs = 512;
    // Command result for malformed/missing/out-of-range args (nothing is changed).
    static constexpr int kBadArgs = 400;
    static constexpr int kWatchlistFull = 507;
    // armory.self_test is T3: the bus answers 202 before the (inert) handler could run.
    static constexpr int kSelfTestChallenge = 202;

    ArmoryService(armory::IScanSource& scan, armory::SignatureDb& db, armory::Watchlist& wl);

    const char* name() override { return "armory"; }
    // Stores bus + board, builds the seven engines (none enabled). Registers the armory.* command handlers.
    void start(ServiceContext& ctx) override;

    // Toggles. Each call publishes one armory.submode event (also when already in that state).
    // No-ops before start().
    void enable(armory::Submode m);
    void disable(armory::Submode m);
    void enableAll();
    void disableAll();
    bool enabled(armory::Submode m) const { return (enabledMask_ & bit_(m)) != 0; }
    // Lock the Foxhunter on one BLE target (does not enable the submode).
    void foxhunterLock(const armory::Mac& target);

    // Drive scheduling, polling, routing and expiry from the injected clock.
    void tick(uint64_t now_ms);

    // One motion-hub event, for TrackerWatch's co-travel check. A push, not a poll: IMotionHub::poll()
    // drains the hub, so its single owner polls it and passes each event to every consumer. No-op before
    // start().
    void onMotion(const hal::MotionEvent& e);

    // armory::DetectSink
    void onDetection(const armory::Detection& d) override;
    void onProximity(const armory::Proximity& p) override;

private:
    static constexpr uint32_t bit_(armory::Submode m) { return 1u << static_cast<uint8_t>(m); }
    armory::IDetectorSubmode* engine_(armory::Submode m) const;
    void setEnabled_(armory::Submode m, bool on);
    void publish_(const char* topic, ferrum::Value::Map data);

    armory::IScanSource& scan_;
    armory::SignatureDb& db_;
    armory::Watchlist& wl_;
    armory::ScanScheduler scheduler_;
    ferrum::Bus* bus_ = nullptr;
    hal::IHaptics* haptics_ = nullptr;
    std::vector<std::unique_ptr<armory::IDetectorSubmode>> engines_;
    armory::FoxhunterSubmode* fox_ = nullptr;         // non-owning view into engines_
    armory::TrackerWatchSubmode* tracker_ = nullptr;  // non-owning view into engines_
    uint32_t enabledMask_ = 0;
    std::set<armory::Mac> buzzed_;
    std::set<armory::Mac> coTravelBuzzed_;  // trackers whose current escalation already buzzed
    std::vector<armory::Observation> buf_;
};

}  // namespace totem
