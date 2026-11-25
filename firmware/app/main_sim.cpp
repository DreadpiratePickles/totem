// totem_sim: the rendered watch-face simulator.
//
// Wiring: ferrum::Bus + SimBoard + ServiceContainer{PowerService, InputService}, a 1 Hz
// "time.tick" publisher, an SDL event loop that feeds mouse/keyboard into the board's
// crown + touch, a WatchFace bound to the bus, and ShellLvgl rendering it each frame via
// LVGL. LVGL draws RGB565 -> SimBoard framebuffer -> an SDL texture presented each frame.
//
// Keybindings: see firmware/README.md.
#include <SDL.h>
#include <lvgl.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <memory>
#include <string>

#include <vector>

#include "boards/sim/host_entropy.hpp"
#include "boards/sim/sim_board.hpp"
#include "core/armory/observation.hpp"
#include "core/armory/signature_db.hpp"
#include "core/armory/sim_scan_source.hpp"
#include "core/armory/submode.hpp"
#include "core/armory/watchlist.hpp"
#include "core/bus/bus.hpp"
#include "core/capture/captured_frame.hpp"
#include "core/capture/sim_capture_source.hpp"
#include "core/hal/input_source.hpp"
#include "core/mesh/contact_card.hpp"
#include "core/mesh/identity.hpp"
#include "core/mesh/mem_contact_store.hpp"
#include "core/mesh/mem_conversation_store.hpp"
#include "core/mesh/radio_arbiter.hpp"
#include "core/mesh/sim_mesh_adapter.hpp"
#include "core/mesh/wire.hpp"
#include "core/services/armory_service.hpp"
#include "core/services/capture_service.hpp"
#include "core/services/container.hpp"
#include "core/services/input_service.hpp"
#include "core/services/mesh_service.hpp"
#include "core/services/power_service.hpp"
#include "core/services/security_service.hpp"
#include "core/services/service.hpp"
#include "core/services/wellness_service.hpp"
#include "core/ui/armory_screen_lvgl.hpp"
#include "core/ui/armory_screen_model.hpp"
#include "core/ui/capture_screen_lvgl.hpp"
#include "core/ui/capture_screen_model.hpp"
#include "core/ui/mesh_screen_lvgl.hpp"
#include "core/ui/mesh_screen_model.hpp"
#include "core/ui/security_screen_lvgl.hpp"
#include "core/ui/security_screen_model.hpp"
#include "core/ui/shell_lvgl.hpp"
#include "core/ui/watch_face.hpp"
#include "core/ui/wellness_screen_lvgl.hpp"
#include "core/ui/wellness_screen_model.hpp"
#include "core/wellness/sim_sensor_source.hpp"
#include "core/wellness/wellness_demo.hpp"
#include "fixtures/seeded_entropy.hpp"

namespace {

// Nominal pack capacity used only to turn the active profile's draw into an hours-left
// readout for the face (Phase 0 has no fuel gauge).
constexpr float kBatteryMah = 300.0f;
constexpr int kBatteryPct = 100;

// RGB565 framebuffer to a binary PPM so a headless run can be diffed without libpng.
void saveFramebuffer(const std::string& path, const std::vector<uint16_t>& fb, int w, int h) {
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return;
    std::fprintf(f, "P6\n%d %d\n255\n", w, h);
    for (uint16_t p : fb) {
        const uint8_t r = static_cast<uint8_t>(((p >> 11) & 31) * 255 / 31);
        const uint8_t g = static_cast<uint8_t>(((p >> 5) & 63) * 255 / 63);
        const uint8_t b = static_cast<uint8_t>((p & 31) * 255 / 31);
        std::fputc(r, f);
        std::fputc(g, f);
        std::fputc(b, f);
    }
    std::fclose(f);
}

std::string clockHHMM() {
    std::time_t t = std::time(nullptr);
    std::tm tm{};
#if defined(_WIN32)
    localtime_s(&tm, &t);
#else
    localtime_r(&t, &tm);
#endif
    char buf[6];
    std::snprintf(buf, sizeof(buf), "%02d:%02d", tm.tm_hour, tm.tm_min);
    return std::string(buf);
}

}  // namespace

int main(int /*argc*/, char** /*argv*/) {
    if (SDL_Init(SDL_INIT_VIDEO) != 0) {
        std::fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        return 1;
    }

    const int W = totem::boards::SimBoard::kWidth;
    const int H = totem::boards::SimBoard::kHeight;

    SDL_Window* window = SDL_CreateWindow("TOTEM sim", SDL_WINDOWPOS_CENTERED,
                                          SDL_WINDOWPOS_CENTERED, W, H, SDL_WINDOW_SHOWN);
    SDL_Renderer* renderer = window ? SDL_CreateRenderer(window, -1, 0)
                                    : nullptr;
    SDL_Texture* texture =
        renderer ? SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGB565,
                                     SDL_TEXTUREACCESS_STREAMING, W, H)
                 : nullptr;
    if (!window || !renderer || !texture) {
        std::fprintf(stderr, "SDL setup failed: %s\n", SDL_GetError());
        SDL_Quit();
        return 1;
    }

    // --- Core wiring ----------------------------------------------------------------
    ferrum::Bus bus;
    totem::boards::SimBoard board;
    totem::ServiceContext ctx{bus, board};

    auto power = std::make_unique<totem::PowerService>();
    totem::PowerService* powerPtr = power.get();
    auto input = std::make_unique<totem::InputService>();
    totem::InputService* inputPtr = input.get();

    // --- Mesh wiring ----------------------------------------------------------------
    // This node's identity + an in-memory radio/stores (the sim owns them; MeshService
    // holds them by reference). A second deterministic identity stands in for a remote
    // peer: its public key drives BOTH the injected inbound frames and the tapped NFC
    // card, so the "tap" verifies the very peer whose messages appear in the list.
    totem::mesh::Identity self = totem::fixtures::identity(1);
    totem::mesh::Identity peerIdent = totem::fixtures::identity(2);  // demo contact "Ada"
    totem::mesh::MemContactStore contactStore;
    totem::mesh::MemConversationStore convStore;
    totem::mesh::SimMeshAdapter adapter{self.id};
    totem::mesh::RadioArbiter radio;
    radio.setStack(&adapter);  // MeshService::start installs its receive cb on this stack

    auto meshSvc = std::make_unique<totem::MeshService>(self, contactStore, convStore, radio);
    totem::MeshService* meshPtr = meshSvc.get();

    // --- Armory wiring --------------------------------------------------------------
    // A radio-less scan source (demo keys inject advs/frames), the seeded vendor signature
    // DB and an empty watchlist. All three are owned here and outlive ArmoryService, which
    // holds them by reference. Declared before `services` so they are destroyed after it.
    totem::armory::SimScanSource armoryScan;
    totem::armory::SignatureDb armoryDb = totem::armory::SignatureDb::seeded();
    totem::armory::Watchlist armoryWatchlist;
    auto armorySvcOwned =
        std::make_unique<totem::ArmoryService>(armoryScan, armoryDb, armoryWatchlist);
    totem::ArmoryService* armorySvc = armorySvcOwned.get();

    // --- Wellness wiring ------------------------------------------------------------
    // A hardware-free sensor source fed by the WellnessDemo scenarios (demo keys). Both are
    // owned here and outlive WellnessService, which holds the source by reference. The demo
    // runs on its OWN virtual clock; WellnessService is ticked with that clock (not the board
    // clock) so sample time and tick time share one timebase.
    totem::wellness::SimSensorSource wellnessSensor;
    totem::wellness::WellnessDemo wellnessDemo{wellnessSensor};
    auto wellnessSvcOwned = std::make_unique<totem::WellnessService>(wellnessSensor);
    totem::WellnessService* wellnessSvc = wellnessSvcOwned.get();

    // --- Security wiring ------------------------------------------------------------
    // The Security-Vault service: wrist trust, the crown-hold challenge/confirm latch, the
    // one-way config seal and the sealed log. Ticked every frame below (tick expires an armed
    // challenge past its window).
    // The demo owner key is public knowledge: the sim holds no real records.
    totem::boards::HostEntropy entropy;
    auto securitySvcOwned =
        std::make_unique<totem::SecurityService>(entropy, totem::fixtures::ownerPublic());
    totem::SecurityService* securitySvc = securitySvcOwned.get();

    // --- Capture wiring -------------------------------------------------------------
    // A radio-less capture source (demo keys inject raw frames) feeding CaptureService, which
    // frames them (radiotap / BLE LL PHDR) into rolling 2 MB buffers. Owned here, outliving the
    // service (which holds the source by reference). Exporting the pcap is Tier-3: it runs only
    // through the Security-Vault latch (see the 'u' demo key).
    totem::capture::SimCaptureSource captureSource;
    auto captureSvcOwned = std::make_unique<totem::CaptureService>(captureSource);
    totem::CaptureService* captureSvc = captureSvcOwned.get();

    totem::ServiceContainer services;
    services.add(std::move(power));
    services.add(std::move(input));
    services.add(std::move(meshSvc));
    services.add(std::move(armorySvcOwned));
    services.add(std::move(wellnessSvcOwned));
    services.add(std::move(securitySvcOwned));
    services.add(std::move(captureSvcOwned));
    services.startAll(ctx);

    // A demo T3 action for the latch. Direct dispatch of a T3 gets 202 from the bus; it only
    // runs via the security.request -> Local security.confirm -> Source::Confirmed re-dispatch.
    bus.registerHandler("demo.export", ferrum::Tier::T3, [](const ferrum::Command& c) {
        std::printf("[security] demo.export EXECUTED (source=%s)\n",
                    c.source == ferrum::Source::Confirmed ? "Confirmed" : "other");
        return ferrum::CommandResult{0, {}};
    });

    totem::ui::WatchFace face;
    bus.subscribe("time.tick", [&](const ferrum::Event& e) { face.onEvent(e); });
    bus.subscribe("power.profile", [&](const ferrum::Event& e) { face.onEvent(e); });
    bus.subscribe("power.hours", [&](const ferrum::Event& e) { face.onEvent(e); });
    bus.subscribe("power.battery", [&](const ferrum::Event& e) { face.onEvent(e); });

    // The mesh conversation list folds mesh.contact + mesh.message into per-peer rows.
    totem::ui::MeshScreenModel meshModel;
    bus.subscribe("mesh.contact", [&](const ferrum::Event& e) { meshModel.onEvent(e); });
    bus.subscribe("mesh.message", [&](const ferrum::Event& e) { meshModel.onEvent(e); });

    // The Armory screen folds armory.submode (toggle strip) + armory.detection /
    // armory.proximity (feed) into tiles and rows.
    totem::ui::ArmoryScreenModel armoryModel;
    bus.subscribe("armory.submode", [&](const ferrum::Event& e) { armoryModel.onEvent(e); });
    bus.subscribe("armory.detection", [&](const ferrum::Event& e) { armoryModel.onEvent(e); });
    bus.subscribe("armory.proximity", [&](const ferrum::Event& e) { armoryModel.onEvent(e); });

    // The Wellness screen folds the five wellness.* topics into one WellnessView.
    totem::ui::WellnessScreenModel wellnessModel;
    for (const char* topic : {"wellness.vitals", "wellness.readiness", "wellness.illness",
                              "wellness.strain", "wellness.fall"})
        bus.subscribe(topic, [&](const ferrum::Event& e) { wellnessModel.onEvent(e); });

    // The Security screen folds the six security.* topics into one SecurityView.
    totem::ui::SecurityScreenModel securityModel;
    for (const char* topic : {"security.trust", "security.challenge", "security.committed",
                              "security.rejected", "security.config", "security.sealed"})
        bus.subscribe(topic, [&](const ferrum::Event& e) { securityModel.onEvent(e); });

    // The Capture screen folds capture.state (running/band/channel/frames/bytes) and
    // capture.exported (export happened + pcap size) into one CaptureView.
    totem::ui::CaptureScreenModel captureModel;
    for (const char* topic : {"capture.state", "capture.exported"})
        bus.subscribe(topic, [&](const ferrum::Event& e) { captureModel.onEvent(e); });
    // Print the exported pcap's size + magic so the vault-gated export is visible on stdout.
    bus.subscribe("capture.exported", [&](const ferrum::Event& e) {
        const ferrum::Value* b = e.data.get("bytes");
        const ferrum::Value* lt = e.data.get("linktype");
        std::printf("[capture] pcap EXPORTED via vault: %lld bytes, linktype %lld\n",
                    b && b->is<int64_t>() ? static_cast<long long>(b->as<int64_t>()) : -1LL,
                    lt && lt->is<int64_t>() ? static_cast<long long>(lt->as<int64_t>()) : -1LL);
    });

    // Dispatch a security command as a Source::Local sender (the sim's keys stand in for the
    // wrist sensor / physical crown-hold, the only things that are legitimately Local).
    uint32_t securityNonce = 1;
    auto secDispatch = [&](const char* action, ferrum::Value::Map args,
                           ferrum::Tier tier = ferrum::Tier::T1) {
        return bus.dispatch(ferrum::Command{action, ferrum::Value(std::move(args)), tier,
                                            securityNonce++, ferrum::Source::Local});
    };
    bool wristOn = false;           // 'w' toggles; starts off-wrist (Locked)
    uint32_t sealRecordSeq = 0;     // 'm' appends a distinct record each press

    // Capture demo state: the band of the last capture start ('o' Wi-Fi / 'b' BLE), which 'p'
    // injects frames for, plus a running microsecond timestamp for the injected frames.
    totem::armory::Band captureBand = totem::armory::Band::Wifi24;
    uint8_t captureChannel = 6;
    uint64_t captureT_us = 1000000;

    // Crown rotation -> vertical scroll of the face.
    int scrollY = 0;
    bus.subscribe("ui.input", [&](const ferrum::Event& e) {
        const ferrum::Value* kind = e.data.get("kind");
        const ferrum::Value* delta = e.data.get("delta");
        if (kind && delta && kind->is<int64_t>() &&
            delta->is<int64_t>() &&
            kind->as<int64_t>() == totem::UiEvent::CrownRotate) {
            scrollY += static_cast<int>(delta->as<int64_t>()) * 12;  // px per tick
        }
    });

    // Publish battery + hours-left for the current profile.
    auto publishPower = [&] {
        bus.publish({"power.battery", static_cast<int64_t>(kBatteryPct)});
        float hrs = powerPtr->predictedHoursLeft(kBatteryMah);
        int hoursLeft = hrs < 0.0f ? 0 : static_cast<int>(hrs + 0.5f);
        bus.publish({"power.hours", static_cast<int64_t>(hoursLeft)});
    };

    // Announce the starting profile + power readouts so the face is populated at t=0.
    powerPtr->setProfile(totem::Profile::Daily);
    publishPower();
    bus.publish({"time.tick", clockHHMM()});

    // --- LVGL shell -----------------------------------------------------------------
    totem::ui::ShellLvgl shell(board);
    // The mesh screen is an opaque layer over the face; starts hidden ('t' toggles it).
    totem::ui::MeshScreenLvgl meshScreen;
    // The Armory screen is another opaque layer (above mesh); 't' cycles face -> mesh -> armory.
    totem::ui::ArmoryScreenLvgl armoryScreen;
    // The Wellness screen is a fourth opaque layer; 't' cycles face -> mesh -> armory -> wellness.
    totem::ui::WellnessScreenLvgl wellnessScreen;
    // The Security screen is a fifth opaque layer; 't' cycles ... -> wellness -> security -> face.
    totem::ui::SecurityScreenLvgl securityScreen;
    // The Capture screen is a sixth opaque layer; 't' cycles ... -> security -> capture -> face.
    totem::ui::CaptureScreenLvgl captureScreen;
    enum class Screen { Face, Mesh, Armory, Wellness, Security, Capture };
    Screen screen = Screen::Face;
    auto applyScreen = [&] {
        meshScreen.setVisible(screen == Screen::Mesh);
        armoryScreen.setVisible(screen == Screen::Armory);
        wellnessScreen.setVisible(screen == Screen::Wellness);
        securityScreen.setVisible(screen == Screen::Security);
        captureScreen.setVisible(screen == Screen::Capture);
    };
    // Cursor for the 's' key: which submode it toggles next (advances after each press).
    size_t submodeCursor = 0;

    // Monotonic id for demo-injected inbound frames (a fresh id each tap avoids Rx dedup).
    uint64_t injectId = 1000;

    // TOTEM_SHOTS=/dir renders the face, a seeded mesh list, and a seeded Armory, writes
    // face.ppm / mesh.ppm / armory.ppm, then exits. Used for before/after layout captures.
    const char* shotDir = std::getenv("TOTEM_SHOTS");
    int shotFrame = 0;
    auto shotPath = [&](const char* name) {
        return std::string(shotDir) + "/" + name;
    };

    // --- Loop -----------------------------------------------------------------------
    bool running = true;
    uint32_t lastTick = SDL_GetTicks();
    uint32_t lastSecond = lastTick;

    while (running) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            switch (e.type) {
                case SDL_QUIT:
                    running = false;
                    break;
                case SDL_MOUSEBUTTONDOWN:
                    board.injectTouch(totem::Point{e.button.x, e.button.y});
                    break;
                case SDL_MOUSEWHEEL:
                    board.injectCrownDelta(e.wheel.y);
                    break;
                case SDL_KEYDOWN:
                    switch (e.key.keysym.sym) {
                        case SDLK_UP: board.injectCrownDelta(+1); break;
                        case SDLK_DOWN: board.injectCrownDelta(-1); break;
                        case SDLK_1: powerPtr->setProfile(totem::Profile::Daily); publishPower(); break;
                        case SDLK_2: powerPtr->setProfile(totem::Profile::Expedition); publishPower(); break;
                        case SDLK_3: powerPtr->setProfile(totem::Profile::Sentinel); publishPower(); break;
                        case SDLK_4: powerPtr->setProfile(totem::Profile::Sleep); publishPower(); break;
                        case SDLK_t:
                            // Cycle the visible screen:
                            // face -> mesh -> armory -> wellness -> security -> capture -> face.
                            screen = screen == Screen::Face       ? Screen::Mesh
                                     : screen == Screen::Mesh     ? Screen::Armory
                                     : screen == Screen::Armory   ? Screen::Wellness
                                     : screen == Screen::Wellness ? Screen::Security
                                     : screen == Screen::Security ? Screen::Capture
                                                                  : Screen::Face;
                            applyScreen();
                            break;
                        // Capture demo keys.
                        case SDLK_o:
                            // Start a Wi-Fi 2.4 GHz capture on channel 6.
                            captureBand = totem::armory::Band::Wifi24;
                            captureChannel = 6;
                            secDispatch("capture.start",
                                        {{"band", ferrum::Value(static_cast<int64_t>(captureBand))},
                                         {"channel", ferrum::Value(static_cast<int64_t>(captureChannel))}});
                            break;
                        case SDLK_b:
                            // Start a BLE advertising-channel capture (channel 37).
                            captureBand = totem::armory::Band::Ble;
                            captureChannel = 37;
                            secDispatch("capture.start",
                                        {{"band", ferrum::Value(static_cast<int64_t>(captureBand))},
                                         {"channel", ferrum::Value(static_cast<int64_t>(captureChannel))}});
                            break;
                        case SDLK_p: {
                            // Inject one raw frame for the band of the last capture start. It is
                            // buffered on the next CaptureService::tick (only while capturing).
                            totem::capture::CapturedFrame fr;
                            fr.band = captureBand;
                            fr.channel = captureChannel;
                            fr.rssi = -60;
                            fr.t_us = captureT_us;
                            captureT_us += 250000;
                            if (captureBand == totem::armory::Band::Wifi24) {
                                // Minimal 802.11 beacon-ish MPDU (24-byte header + 12 body bytes).
                                fr.bytes.assign(36, 0x00);
                                fr.bytes[0] = 0x80;
                                for (int i = 4; i < 10; ++i) fr.bytes[i] = 0xFF;
                            } else {
                                // BLE LL advertising PDU: header + 6-byte AdvA + a few AD bytes.
                                fr.bytes = {0x40, 0x0C, 0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0xFF,
                                            0x02, 0x01, 0x06, 0x03, 0x03, 0x0F, 0x18};
                            }
                            captureSource.inject(fr);
                            break;
                        }
                        case SDLK_u: {
                            // Export the active band's pcap THROUGH THE VAULT: arm the latch for
                            // armory.pcap.export, then confirm it as the Local crown-hold. A direct
                            // dispatch would be answered 202 and export nothing. Needs the watch
                            // Unlocked ('w' first); otherwise the request is rejected.
                            const auto r = secDispatch(
                                "security.request",
                                {{"action", ferrum::Value(std::string("armory.pcap.export"))}});
                            if (r.code == 0 && securityModel.view().challengeArmed &&
                                securityModel.view().challengeAction == "armory.pcap.export") {
                                secDispatch("security.confirm",
                                            {{"token", ferrum::Value(securityModel.view().challengeToken)}});
                            } else {
                                std::printf("[capture] export request refused (code %d) -- press 'w' to unlock\n",
                                            r.code);
                            }
                            break;
                        }
                        case SDLK_j:
                            // Clear both capture buffers.
                            secDispatch("capture.clear", {});
                            break;
                        // Security demo keys.
                        case SDLK_w:
                            // Toggle wrist present/absent: Unlocked <-> Locked (a lock also
                            // disarms any pending challenge).
                            wristOn = !wristOn;
                            secDispatch("security.wrist", {{"present", ferrum::Value(wristOn)}});
                            break;
                        case SDLK_k:
                            // Arm a T3 action. Needs the watch Unlocked ('w' first); otherwise the
                            // service answers with a Locked rejection.
                            secDispatch("security.request", {{"action", ferrum::Value(std::string("demo.export"))}});
                            break;
                        case SDLK_y:
                            // The crown-hold: confirm the armed challenge as Source::Local.
                            if (securityModel.view().challengeArmed)
                                secDispatch("security.confirm",
                                            {{"token", ferrum::Value(securityModel.view().challengeToken)}});
                            break;
                        case SDLK_z:
                            // One-way config seal (T2; no software unseal).
                            secDispatch("config.seal", {}, ferrum::Tier::T2);
                            break;
                        case SDLK_m: {
                            // Append a record to the sealed log.
                            const std::string rec = "demo-record-" + std::to_string(sealRecordSeq++);
                            secDispatch("security.seal_log",
                                        {{"data", ferrum::Value(ferrum::Value::Bytes(rec.begin(), rec.end()))}});
                            break;
                        }
                        case SDLK_d: {
                            // Inject a DJI drone BLE advertisement (seeded OUI 60:60:1F).
                            // Needs Watchlist enabled to produce a detection.
                            totem::armory::BleAdv adv;
                            adv.addr = {0x60, 0x60, 0x1F, 0xAA, 0xBB, 0xCC};
                            adv.rssi = -58;
                            adv.name = "DJI Mavic";
                            armoryScan.injectBle(adv, board.clock().now_ms());
                            break;
                        }
                        case SDLK_a: {
                            // Inject an Axon bodycam BLE advertisement (seeded OUI 00:25:DF).
                            totem::armory::BleAdv adv;
                            adv.addr = {0x00, 0x25, 0xDF, 0x01, 0x02, 0x03};
                            adv.rssi = -72;
                            adv.name = "Axon Body";
                            armoryScan.injectBle(adv, board.clock().now_ms());
                            break;
                        }
                        case SDLK_f: {
                            // Inject a Flock Wi-Fi probe request (SSID carries the "deflock"
                            // probe marker). Needs FlockWatch enabled.
                            totem::armory::WifiFrame fr;
                            fr.addr2 = {0x02, 0xF1, 0x0C, 0x00, 0x00, 0x01};
                            fr.rssi = -64;
                            fr.channel = 6;
                            fr.type = totem::armory::WifiType::ProbeReq;
                            const std::string ssid = "DeFlock-Joplin";
                            fr.ssid.assign(ssid.begin(), ssid.end());
                            armoryScan.injectWifi(fr, board.clock().now_ms());
                            break;
                        }
                        case SDLK_s: {
                            // Toggle one submode (tile turns brass when on), then advance the
                            // cursor to the next of the six.
                            const auto m = static_cast<totem::armory::Submode>(submodeCursor);
                            if (armorySvc->enabled(m))
                                armorySvc->disable(m);
                            else
                                armorySvc->enable(m);
                            submodeCursor = (submodeCursor + 1) % 6;
                            break;
                        }
                        // Wellness demo scenarios (queued; played one step per frame below).
                        case SDLK_h:
                            wellnessDemo.start(totem::wellness::DemoScenario::Healthy,
                                               wellnessSvc->baseline().ready());
                            break;
                        case SDLK_l:
                            wellnessDemo.start(totem::wellness::DemoScenario::Illness,
                                               wellnessSvc->baseline().ready());
                            break;
                        case SDLK_r:
                            wellnessDemo.start(totem::wellness::DemoScenario::Heat,
                                               wellnessSvc->baseline().ready());
                            break;
                        case SDLK_g:
                            wellnessDemo.start(totem::wellness::DemoScenario::Fall,
                                               wellnessSvc->baseline().ready());
                            break;
                        case SDLK_c: wellnessModel.clearFall(); break;
                        case SDLK_e: armorySvc->enableAll(); break;
                        case SDLK_x: armorySvc->disableAll(); break;
                        case SDLK_i: {
                            // Inject an inbound text from the demo peer. Encodes a real wire
                            // Frame and drops it into the sim radio; it is delivered on the
                            // next radio.pump() and flows through MeshService (contact +
                            // message events) exactly like an over-the-air frame.
                            std::string body = "ping " + std::to_string(injectId);
                            std::vector<uint8_t> frame = totem::mesh::encode(
                                {totem::mesh::kCurrentVersion, totem::mesh::FrameType::Text,
                                 injectId++, peerIdent.id, self.id, 0, body});
                            adapter.injectInbound(peerIdent.id, frame);
                            break;
                        }
                        case SDLK_n: {
                            // Simulate an NFC tap of the demo peer's contact card: builds a
                            // real card (pub / peerIdOf(pub) / name) and hands it to the
                            // service, which Verifies the contact (its row turns brass).
                            std::vector<uint8_t> card = totem::mesh::encodeCard(
                                peerIdent.pub, totem::mesh::peerIdOf(peerIdent.pub), "Ada");
                            meshPtr->onNfcCard(card);
                            break;
                        }
                        case SDLK_ESCAPE:
                        case SDLK_q: running = false; break;
                        default: break;
                    }
                    break;
                default:
                    break;
            }
        }

        // Fuse + publish input events (crown/touch) on the bus.
        inputPtr->tick();

        uint32_t now = SDL_GetTicks();

        // Drive the mesh every frame: pump() delivers queued inbound frames to the service,
        // and tick() runs the retransmit/failure clock (REQUIRED -- the retransmit path is
        // dead without tick()). Both are cheap no-ops when there is no traffic.
        radio.pump();
        // Use the board HAL clock -- the SAME time base MeshService::send() stamps
        // last_send_ms with -- NOT SDL_GetTicks(), which is a different epoch.
        meshPtr->tick(board.clock().now_ms());
        // Armory: schedules the radio bands, polls the sim scan source, routes observations
        // to the enabled submodes and publishes armory.* events. Same HAL clock as above.
        armorySvc->tick(board.clock().now_ms());
        // Wellness: play one queued demo step (if any) into the sensor source, then tick the
        // service on the demo's virtual clock so it polls, analyses and publishes wellness.*.
        wellnessDemo.step();
        wellnessSvc->tick(wellnessDemo.now());
        // Security: expires an armed challenge past its window (emits security.rejected{Expired}).
        // Same HAL clock the service stamps security.wrist / security.request with.
        securitySvc->tick(board.clock().now_ms());
        // Capture: drains the sim capture source, frames + buffers while capturing and publishes
        // capture.state on change.
        captureSvc->tick(board.clock().now_ms());

        lv_tick_inc(now - lastTick);
        lastTick = now;

        // 1 Hz time tick.
        if (now - lastSecond >= 1000) {
            lastSecond = now;
            bus.publish({"time.tick", clockHHMM()});
        }

        // Draw the active screen (the mesh list covers the face when visible), then let
        // LVGL flush into the board framebuffer. The crown scrollY drives whichever is up.
        shell.render(face.model(), scrollY);
        if (meshScreen.visible()) meshScreen.render(meshModel, scrollY);
        if (armoryScreen.visible()) armoryScreen.render(armoryModel, scrollY);
        if (wellnessScreen.visible()) wellnessScreen.render(wellnessModel, scrollY);
        if (securityScreen.visible()) securityScreen.render(securityModel, scrollY);
        if (captureScreen.visible()) captureScreen.render(captureModel, scrollY);
        lv_timer_handler();

        // Present the RGB565 framebuffer through SDL.
        SDL_UpdateTexture(texture, nullptr, board.framebuffer().data(), W * 2);
        SDL_RenderClear(renderer);
        SDL_RenderCopy(renderer, texture, nullptr, nullptr);
        SDL_RenderPresent(renderer);

        if (shotDir) {
            ++shotFrame;
            if (shotFrame == 3) {
                saveFramebuffer(shotPath("face.ppm"), board.framebuffer(), W, H);
                std::string body = "on the ridge";
                std::vector<uint8_t> frame = totem::mesh::encode(
                    {totem::mesh::kCurrentVersion, totem::mesh::FrameType::Text, injectId++,
                     peerIdent.id, self.id, 0, body});
                adapter.injectInbound(peerIdent.id, frame);
                std::vector<uint8_t> card = totem::mesh::encodeCard(
                    peerIdent.pub, totem::mesh::peerIdOf(peerIdent.pub), "Ada");
                meshPtr->onNfcCard(card);
                screen = Screen::Mesh;
                applyScreen();
            } else if (shotFrame == 8) {
                saveFramebuffer(shotPath("mesh.ppm"), board.framebuffer(), W, H);
                armorySvc->enable(totem::armory::Submode::Watchlist);
                totem::armory::BleAdv dji;
                dji.addr = {0x60, 0x60, 0x1F, 0xAA, 0xBB, 0xCC};
                dji.rssi = -58;
                dji.name = "DJI Mavic";
                armoryScan.injectBle(dji, board.clock().now_ms());
                totem::armory::BleAdv axon;
                axon.addr = {0x00, 0x25, 0xDF, 0x01, 0x02, 0x03};
                axon.rssi = -72;
                axon.name = "Axon Body";
                armoryScan.injectBle(axon, board.clock().now_ms());
                screen = Screen::Armory;
                applyScreen();
            } else if (shotFrame == 14) {
                saveFramebuffer(shotPath("armory.ppm"), board.framebuffer(), W, H);
                running = false;
            }
        }

        SDL_Delay(16);
    }

    SDL_DestroyTexture(texture);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
