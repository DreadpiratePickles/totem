# TOTEM Firmware — Phase 0 (Simulator + OS Skeleton) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** A desktop-runnable TOTEM OS skeleton — the Ferrum bus, the HAL interfaces, a simulated board, the service container, the power/profile manager, input fusion, and one rendered watch face — that builds and passes tests on macOS/Linux with no hardware.

**Architecture:** Three layers (HAL interfaces / services on the Ferrum bus / LVGL UI shell), compiled against a `sim` board whose fake HAL replays synthetic data. The same service and bus code will later compile against the `twatch_ultra` and `totem_revc` boards unchanged. Host unit tests cover every non-visual unit; the rendered face is verified by running the simulator.

**Tech Stack:** C++20, CMake, GoogleTest (host unit tests via FetchContent), LVGL 9.6 + SDL2 (simulator display/input), nlohmann/json only inside tests for fixtures. No ESP-IDF in Phase 0 — the sim is a host build.

**Spec:** `docs/firmware-os-architecture-spec.md`

## Global Constraints

- Language: **C++20** (`-std=c++20`, no compiler extensions relied on). Applies to every task.
- Simulator is a **host build** (macOS/Linux); no ESP-IDF, no Espressif headers in Phase 0 code.
- Dependencies must be **permissive-licensed** (MIT/Apache/BSD/zlib): LVGL 9.6 (MIT), SDL2 (zlib), GoogleTest (BSD). No GPL code enters the firmware tree.
- The service bus is named **Ferrum**; its namespace is `ferrum`. The OS namespace is `totem`.
- **EMG is out of scope.** Input is extensible via `IInputSource`, but no EMG source is written.
- No service calls another service directly — only via `ferrum::Bus` events/commands. Applies to every task.
- Capability tiers are `ferrum::Tier::{T0,T1,T2,T3}`; **T3 never auto-executes** (returns challenge).
- Build/test entry: `cmake -B build -DTOTEM_TESTS=ON && cmake --build build && ctest --test-dir build --output-on-failure`.

## Review Focus

- **Publish to a topic with no subscribers** (Task 3): `Bus::publish` must be a safe no-op, not a crash or UB.
- **Dispatch an unknown action** (Task 4): `Bus::dispatch` must return `CommandResult{code=404}`, never invoke a missing handler.
- **A Tier-3 command over the bus** (Task 4): must return `CommandResult{code=202}` (challenge) and **not** run the handler, even when a handler is registered.
- **`predictedHoursLeft` with zero draw or zero/negative battery** (Task 7): must return a defined sentinel (`-1.0` = unknown), never divide-by-zero or `inf`.
- **Simultaneous crown + touch in one tick** (Task 8): `InputService` must emit both as ordered `UiEvent`s (crown before touch), dropping neither.

---

### Task 1: Build scaffold + simulator window

**Files:**
- Create: `firmware/CMakeLists.txt`
- Create: `firmware/cmake/deps.cmake` (FetchContent: GoogleTest, LVGL, SDL2)
- Create: `firmware/app/main_sim.cpp`
- Create: `firmware/tests/CMakeLists.txt`
- Create: `firmware/tests/test_smoke.cpp`
- Create: `firmware/.clang-format`, `firmware/README.md`

**Interfaces:**
- Consumes: nothing.
- Produces: CMake targets `totem_sim` (executable) and `totem_tests` (ctest); `TOTEM_TESTS` option (default OFF).

- [ ] **Step 1: Write the failing test** in `firmware/tests/test_smoke.cpp`:

```cpp
TEST(Smoke, VersionStringIsSet) {
    EXPECT_STREQ(totem::kVersion, "0.0.0-phase0");
}
```

- [ ] **Step 2: Configure and build; verify it fails** — Run: `cmake -B build -DTOTEM_TESTS=ON && cmake --build build`. Expected: FAIL (`totem::kVersion` undefined).
- [ ] **Step 3: Add `firmware/core/version.hpp`** defining `namespace totem { inline constexpr const char* kVersion = "0.0.0-phase0"; }`. Wire `deps.cmake`, both `CMakeLists.txt`, and a `main_sim.cpp` that opens an 800×480 SDL window titled "TOTEM sim" and exits cleanly on close.
- [ ] **Step 4: Build and run tests** — Run: `cmake --build build && ctest --test-dir build --output-on-failure`. Expected: PASS. Then `./build/totem_sim` opens a window and closes.
- [ ] **Step 5: Commit** — `git add firmware && git commit -m "feat(firmware): phase0 build scaffold + sim window"`

---

### Task 2: Ferrum value type

**Files:**
- Create: `firmware/core/bus/value.hpp`, `firmware/core/bus/value.cpp`
- Test: `firmware/tests/bus/test_value.cpp`

**Interfaces:**
- Produces: `ferrum::Value` — a variant over `{std::monostate, bool, int64_t, double, std::string, std::vector<uint8_t>, std::map<std::string,Value>, std::vector<Value>}`, with typed accessors `is<T>()`, `as<T>()`, `get(key)` for maps (returns `const Value*` or nullptr), and value-equality `operator==`. This is the CBOR/JSON-compatible payload type the whole bus uses.

- [ ] **Step 1: Write the failing test**:

```cpp
TEST(Value, HoldsAndComparesScalarsAndMaps) {
    ferrum::Value v = int64_t{42};
    EXPECT_TRUE(v.is<int64_t>());
    EXPECT_EQ(v.as<int64_t>(), 42);
    ferrum::Value m = ferrum::Value::Map{{"hr", int64_t{72}}};
    EXPECT_EQ(m.get("hr")->as<int64_t>(), 72);
    EXPECT_EQ(m.get("missing"), nullptr);
    EXPECT_EQ(m, (ferrum::Value::Map{{"hr", int64_t{72}}}));
}
```

- [ ] **Step 2: Run; verify it fails** — Run: `ctest --test-dir build -R Value`. Expected: FAIL (type undefined).
- [ ] **Step 3: Implement `ferrum::Value`** in `value.hpp/.cpp` with the variant, accessors, `get`, and `operator==`. `as<T>()` on a wrong type throws `std::bad_variant_access`.
- [ ] **Step 4: Run; verify it passes** — Run: `ctest --test-dir build -R Value`. Expected: PASS.
- [ ] **Step 5: Commit** — `git commit -am "feat(ferrum): Value payload type"`

---

### Task 3: Ferrum bus — events (pub/sub)

**Files:**
- Create: `firmware/core/bus/event.hpp`, `firmware/core/bus/bus.hpp`, `firmware/core/bus/bus.cpp`
- Test: `firmware/tests/bus/test_bus_events.cpp`

**Interfaces:**
- Consumes: `ferrum::Value` (Task 2).
- Produces: `struct ferrum::Event { std::string topic; Value data; }`; `ferrum::Bus` with `SubscriptionId subscribe(std::string topic, std::function<void(const Event&)> cb)`, `void unsubscribe(SubscriptionId)`, `void publish(const Event&)`. `SubscriptionId` is a `uint64_t`. Delivery is synchronous, in subscription order.

- [ ] **Step 1: Write the failing tests** (covers Review Focus — no-subscriber publish):

```cpp
TEST(BusEvents, DeliversToMatchingSubscribers) {
    ferrum::Bus bus; int calls = 0; ferrum::Value seen;
    bus.subscribe("hr", [&](const ferrum::Event& e){ calls++; seen = e.data; });
    bus.publish({"hr", int64_t{72}});
    EXPECT_EQ(calls, 1);
    EXPECT_EQ(seen.as<int64_t>(), 72);
}
TEST(BusEvents, PublishWithNoSubscribersIsNoOp) {
    ferrum::Bus bus;
    EXPECT_NO_THROW(bus.publish({"nobody", std::monostate{}}));
}
TEST(BusEvents, UnsubscribeStopsDelivery) {
    ferrum::Bus bus; int calls = 0;
    auto id = bus.subscribe("t", [&](auto&){ calls++; });
    bus.unsubscribe(id);
    bus.publish({"t", std::monostate{}});
    EXPECT_EQ(calls, 0);
}
```

- [ ] **Step 2: Run; verify they fail** — Run: `ctest --test-dir build -R BusEvents`. Expected: FAIL.
- [ ] **Step 3: Implement `Bus` pub/sub** keyed by topic in `bus.cpp`. Store callbacks per topic with their `SubscriptionId`; `publish` iterates a copy so a callback may subscribe/unsubscribe during delivery.
- [ ] **Step 4: Run; verify they pass** — Run: `ctest --test-dir build -R BusEvents`. Expected: PASS.
- [ ] **Step 5: Commit** — `git commit -am "feat(ferrum): event pub/sub bus"`

---

### Task 4: Ferrum bus — commands, tiers, arbiter

**Files:**
- Create: `firmware/core/bus/command.hpp`
- Modify: `firmware/core/bus/bus.hpp`, `firmware/core/bus/bus.cpp`
- Test: `firmware/tests/bus/test_bus_commands.cpp`

**Interfaces:**
- Consumes: `ferrum::Value`, `ferrum::Bus` (Tasks 2–3).
- Produces: `enum class ferrum::Tier { T0, T1, T2, T3 }`; `struct ferrum::Command { std::string action; Value args; Tier tier; uint32_t nonce; }`; `struct ferrum::CommandResult { int code; Value data; }` (codes: `0` ok, `202` challenge-required, `404` unknown action, `429` rate-limited); `Bus::registerHandler(std::string action, Tier required, std::function<CommandResult(const Command&)>)` and `CommandResult Bus::dispatch(const Command&)`. The dispatch arbiter: unknown action → 404; `cmd.tier == T3` → 202 without running the handler; otherwise run the handler.

- [ ] **Step 1: Write the failing tests** (covers Review Focus — unknown action, T3 challenge):

```cpp
TEST(BusCommands, DispatchesRegisteredHandler) {
    ferrum::Bus bus; bool ran=false;
    bus.registerHandler("ui.select", ferrum::Tier::T0,
        [&](const ferrum::Command&){ ran=true; return ferrum::CommandResult{0, std::monostate{}}; });
    auto r = bus.dispatch({"ui.select", std::monostate{}, ferrum::Tier::T0, 1});
    EXPECT_EQ(r.code, 0); EXPECT_TRUE(ran);
}
TEST(BusCommands, UnknownActionReturns404) {
    ferrum::Bus bus;
    EXPECT_EQ(bus.dispatch({"nope", std::monostate{}, ferrum::Tier::T0, 1}).code, 404);
}
TEST(BusCommands, Tier3ReturnsChallengeAndDoesNotRun) {
    ferrum::Bus bus; bool ran=false;
    bus.registerHandler("sec.wipe", ferrum::Tier::T3,
        [&](const ferrum::Command&){ ran=true; return ferrum::CommandResult{0, std::monostate{}}; });
    auto r = bus.dispatch({"sec.wipe", std::monostate{}, ferrum::Tier::T3, 1});
    EXPECT_EQ(r.code, 202); EXPECT_FALSE(ran);
}
```

- [ ] **Step 2: Run; verify they fail** — Run: `ctest --test-dir build -R BusCommands`. Expected: FAIL.
- [ ] **Step 3: Implement** command types and the arbiter in `dispatch`. (Rate-limiting/HMAC/nonce enforcement are later-phase; leave `429`/auth unused but defined.)
- [ ] **Step 4: Run; verify they pass** — Run: `ctest --test-dir build -R BusCommands`. Expected: PASS.
- [ ] **Step 5: Commit** — `git commit -am "feat(ferrum): command dispatch, tiers, T3 challenge arbiter"`

---

### Task 5: HAL interfaces + simulated board

**Files:**
- Create: `firmware/core/hal/hal.hpp` (`IClock`, `IDisplay`, `ITouch`, `ICrown`, `IHaptics`, `IBoard`)
- Create: `firmware/boards/sim/sim_board.hpp`, `firmware/boards/sim/sim_board.cpp`
- Test: `firmware/tests/hal/test_sim_board.cpp`

**Interfaces:**
- Consumes: nothing from earlier tasks (pure interfaces).
- Produces: `totem::hal::IClock { uint64_t now_ms() = 0; }`; `IDisplay { int width(); int height(); void flush(const uint16_t* px, int x,int y,int w,int h); }`; `ITouch { std::optional<Point> poll(); }`; `ICrown { int takeDelta(); bool takePressed(); }`; `IHaptics { void buzz(uint8_t effect); }`; `IBoard` returning references to each. `totem::boards::SimBoard` implements `IBoard`; its touch/crown are **driver-injectable** via `SimBoard::injectCrownDelta(int)` and `SimBoard::injectTouch(Point)` so tests and the SDL loop feed input.

- [ ] **Step 1: Write the failing test**:

```cpp
TEST(SimBoard, InjectedInputIsReadableOnceAndClock) {
    totem::boards::SimBoard b;
    b.injectCrownDelta(3);
    EXPECT_EQ(b.crown().takeDelta(), 3);
    EXPECT_EQ(b.crown().takeDelta(), 0);           // consumed
    b.injectTouch({10,20});
    auto p = b.touch().poll();
    ASSERT_TRUE(p.has_value()); EXPECT_EQ(p->x, 10);
    EXPECT_GE(b.clock().now_ms(), 0u);
}
```

- [ ] **Step 2: Run; verify it fails** — Run: `ctest --test-dir build -R SimBoard`. Expected: FAIL.
- [ ] **Step 3: Implement** the interfaces and `SimBoard` (display backed by an in-RAM framebuffer for now; clock from `std::chrono` steady clock in ms).
- [ ] **Step 4: Run; verify it passes** — Run: `ctest --test-dir build -R SimBoard`. Expected: PASS.
- [ ] **Step 5: Commit** — `git commit -am "feat(hal): HAL interfaces + simulated board"`

---

### Task 6: Service base + container

**Files:**
- Create: `firmware/core/services/service.hpp`, `firmware/core/services/container.hpp`, `firmware/core/services/container.cpp`
- Test: `firmware/tests/services/test_container.cpp`

**Interfaces:**
- Consumes: `ferrum::Bus` (Tasks 3–4), `totem::hal::IBoard` (Task 5).
- Produces: `struct totem::ServiceContext { ferrum::Bus& bus; hal::IBoard& board; }`; `class totem::Service { virtual const char* name()=0; virtual void start(ServiceContext&)=0; virtual ~Service()=default; }`; `class totem::ServiceContainer { void add(std::unique_ptr<Service>); void startAll(ServiceContext&); size_t size() const; }`. `startAll` calls `start` in insertion order.

- [ ] **Step 1: Write the failing test**:

```cpp
TEST(Container, StartsServicesInOrder) {
    ferrum::Bus bus; totem::boards::SimBoard board;
    totem::ServiceContext ctx{bus, board};
    std::vector<std::string> order;
    totem::ServiceContainer c;
    c.add(std::make_unique<RecordingService>("a", order));
    c.add(std::make_unique<RecordingService>("b", order));
    c.startAll(ctx);
    EXPECT_EQ(order, (std::vector<std::string>{"a","b"}));
}
```
(`RecordingService` is a test double in the test file that pushes its name on `start`.)

- [ ] **Step 2: Run; verify it fails** — Run: `ctest --test-dir build -R Container`. Expected: FAIL.
- [ ] **Step 3: Implement** `Service`, `ServiceContext`, `ServiceContainer`.
- [ ] **Step 4: Run; verify it passes** — Run: `ctest --test-dir build -R Container`. Expected: PASS.
- [ ] **Step 5: Commit** — `git commit -am "feat(services): service base + container"`

---

### Task 7: Power & profile manager service

**Files:**
- Create: `firmware/core/services/power_service.hpp`, `firmware/core/services/power_service.cpp`
- Test: `firmware/tests/services/test_power_service.cpp`

**Interfaces:**
- Consumes: `ferrum::Bus`, `Service`/`ServiceContext` (Tasks 4,6).
- Produces: `enum class totem::Profile { Daily, Expedition, Sentinel, Sleep }`; `struct totem::PowerProfile { uint8_t aodBrightness; uint16_t aodRefreshMs; uint16_t sensorHz; bool meshCad; bool wifiAllowed; float estDrawMa; }`; `class totem::PowerService : public Service` with `void setProfile(Profile)`, `Profile current() const`, `const PowerProfile& profileConfig(Profile) const`, `float predictedHoursLeft(float batteryMah) const`. On `setProfile` it publishes a `power.profile` event carrying the profile name. `predictedHoursLeft` returns `batteryMah / estDraw`, or `-1.0f` when `estDraw <= 0` or `batteryMah <= 0`.

- [ ] **Step 1: Write the failing tests** (covers Review Focus — zero draw / zero battery):

```cpp
TEST(PowerService, SwitchingProfilePublishesEvent) {
    ferrum::Bus bus; totem::boards::SimBoard board; totem::ServiceContext ctx{bus, board};
    totem::PowerService ps; ps.start(ctx);
    std::string got; bus.subscribe("power.profile", [&](const ferrum::Event& e){ got = e.data.as<std::string>(); });
    ps.setProfile(totem::Profile::Expedition);
    EXPECT_EQ(ps.current(), totem::Profile::Expedition);
    EXPECT_EQ(got, "Expedition");
}
TEST(PowerService, PredictedHoursAndGuards) {
    totem::PowerService ps;                        // Daily estDrawMa must be > 0 in the table
    EXPECT_GT(ps.predictedHoursLeft(400.0f), 0.0f);
    EXPECT_FLOAT_EQ(ps.predictedHoursLeft(0.0f), -1.0f);
    EXPECT_FLOAT_EQ(ps.predictedHoursLeft(-5.0f), -1.0f);
}
```

- [ ] **Step 2: Run; verify they fail** — Run: `ctest --test-dir build -R PowerService`. Expected: FAIL.
- [ ] **Step 3: Implement** the four profiles as a static table (Daily the default; pick plausible `estDrawMa` values, Daily lowest among active-display modes), the event publish, and the guarded prediction.
- [ ] **Step 4: Run; verify they pass** — Run: `ctest --test-dir build -R PowerService`. Expected: PASS.
- [ ] **Step 5: Commit** — `git commit -am "feat(power): profile manager service + hours-left"`

---

### Task 8: Input service (crown + touch fusion)

**Files:**
- Create: `firmware/core/services/input_service.hpp`, `firmware/core/services/input_service.cpp`, `firmware/core/hal/input_source.hpp` (`IInputSource`)
- Test: `firmware/tests/services/test_input_service.cpp`

**Interfaces:**
- Consumes: `ferrum::Bus`, `Service`/`ServiceContext`, `hal::ICrown`/`hal::ITouch` (Tasks 4–6).
- Produces: `struct totem::UiEvent { enum Kind { CrownRotate, CrownPress, Touch } kind; int delta; Point at; }`; `struct totem::hal::IInputSource { virtual void poll(std::vector<UiEvent>& out) = 0; virtual ~IInputSource()=default; }` (the EMG/voice seam); `class totem::InputService : public Service` that wraps the board's crown+touch as the built-in source, holds a list of additional `IInputSource*`, and on `tick()` publishes each produced `UiEvent` as a `ui.input` bus event. **Ordering: crown events before touch events within one tick.**

- [ ] **Step 1: Write the failing test** (covers Review Focus — simultaneous crown + touch):

```cpp
TEST(InputService, CrownAndTouchInOneTickEmitOrdered) {
    ferrum::Bus bus; totem::boards::SimBoard board; totem::ServiceContext ctx{bus, board};
    totem::InputService in; in.start(ctx);
    std::vector<totem::UiEvent::Kind> kinds;
    bus.subscribe("ui.input", [&](const ferrum::Event& e){
        kinds.push_back(static_cast<totem::UiEvent::Kind>(e.data.get("kind")->as<int64_t>())); });
    board.injectCrownDelta(2);
    board.injectTouch({5,5});
    in.tick();
    ASSERT_EQ(kinds.size(), 2u);
    EXPECT_EQ(kinds[0], totem::UiEvent::CrownRotate);
    EXPECT_EQ(kinds[1], totem::UiEvent::Touch);
}
```

- [ ] **Step 2: Run; verify it fails** — Run: `ctest --test-dir build -R InputService`. Expected: FAIL.
- [ ] **Step 3: Implement** `IInputSource`, the built-in crown+touch source (crown drained before touch), `InputService::tick()` publishing `ui.input` events whose `data` is a map `{kind,delta,x,y}`, and `addSource(IInputSource*)`.
- [ ] **Step 4: Run; verify it passes** — Run: `ctest --test-dir build -R InputService`. Expected: PASS.
- [ ] **Step 5: Commit** — `git commit -am "feat(input): crown+touch fusion + IInputSource seam"`

---

### Task 9: Design tokens, watch-face model, and the rendered sim

**Files:**
- Create: `firmware/core/ui/tokens.hpp` (luxe-tactical theme values)
- Create: `firmware/core/ui/watch_face.hpp`, `firmware/core/ui/watch_face.cpp` (data model, no LVGL)
- Create: `firmware/core/ui/shell_lvgl.hpp`, `firmware/core/ui/shell_lvgl.cpp` (LVGL rendering of the face)
- Modify: `firmware/app/main_sim.cpp` (wire bus + services + shell into the SDL/LVGL loop)
- Test: `firmware/tests/ui/test_watch_face.cpp`

**Interfaces:**
- Consumes: `ferrum::Bus`, `PowerService`, `InputService`, tokens (Tasks 3–9).
- Produces: `namespace totem::ui::tokens { constexpr uint32_t kBg=0x000000; … accent, textHi, textLo, type ramp, spacing. }`; `struct totem::ui::FaceModel { std::string timeHHMM; int batteryPct; std::string profileName; int hoursLeft; }`; `class totem::ui::WatchFace` with `void onEvent(const ferrum::Event&)` that updates its `FaceModel` from `power.profile` and a `time.tick` event, and `const FaceModel& model() const`. `ShellLvgl` renders a `FaceModel` with LVGL; it is **not** unit-tested (verified by running the sim).

- [ ] **Step 1: Write the failing test** (model binding only, no pixels):

```cpp
TEST(WatchFace, UpdatesModelFromBusEvents) {
    ferrum::Bus bus; totem::ui::WatchFace face;
    bus.subscribe("power.profile", [&](const ferrum::Event& e){ face.onEvent(e); });
    bus.subscribe("time.tick",     [&](const ferrum::Event& e){ face.onEvent(e); });
    bus.publish({"time.tick", std::string("07:42")});
    bus.publish({"power.profile", std::string("Expedition")});
    EXPECT_EQ(face.model().timeHHMM, "07:42");
    EXPECT_EQ(face.model().profileName, "Expedition");
}
```

- [ ] **Step 2: Run; verify it fails** — Run: `ctest --test-dir build -R WatchFace`. Expected: FAIL.
- [ ] **Step 3: Implement** `tokens.hpp`, `FaceModel`, `WatchFace::onEvent` (map `time.tick` string → `timeHHMM`, `power.profile` string → `profileName`). Then implement `ShellLvgl` to draw the face using the tokens, and wire `main_sim.cpp`: construct `Bus`, `SimBoard`, `ServiceContainer` with `PowerService`+`InputService`, a 1 Hz `time.tick` publisher, feed SDL mouse→`injectTouch` and keyboard/scroll→`injectCrownDelta`, and render the `WatchFace` each frame.
- [ ] **Step 4: Run tests, then run the sim** — Run: `ctest --test-dir build -R WatchFace` (Expected: PASS), then `./build/totem_sim` and confirm the luxe-tactical face shows time, battery, profile, and hours-left, scrolls with the crown key, and updates the profile label when a `power.profile` event fires.
- [ ] **Step 5: Commit** — `git commit -am "feat(ui): design tokens, watch-face model, rendered sim shell"`

---

## Self-Review

**1. Spec coverage (Phase 0 scope only).** Simulator target → Tasks 1,5,9. HAL/board layer → Task 5. Ferrum bus (events, commands, tiers, T3 challenge) → Tasks 2–4. Service container → Task 6. Power/profile manager + hours-left + AOD knobs in the profile table → Task 7. Input fusion + `IInputSource` EMG/voice seam → Task 8. UI shell + design tokens + one watch face → Task 9. Mesh/wellness/Armory/security/OTA/companion are **later phases** by the spec's own structure and are intentionally absent. No Phase-0 requirement is unassigned.

**2. Step scan.** Each code step gives a signature + file and leaves the body to the implementer; code blocks are test assertions or the one map-shape (`{kind,delta,x,y}`) a test reads. No "handle edge cases" lines.

**3. Type consistency.** `ferrum::Value`/`Event`/`Command`/`CommandResult`/`Tier` are defined in Tasks 2–4 and used unchanged after; `IBoard`/`SimBoard` accessors (`crown()`,`touch()`,`clock()`,`injectCrownDelta`,`injectTouch`) match between Tasks 5, 8, 9; `ServiceContext{bus,board}` and `Service::start` match Tasks 6–9; `UiEvent::Kind` enumerators match Task 8 and the Task 9 render. `power.profile` carries a string in Tasks 7 and 9.

**4. Review Focus coverage.** No-subscriber publish → Task 3 test. Unknown action → Task 4 test. T3 challenge → Task 4 test. Zero/negative battery or draw → Task 7 test. Simultaneous crown+touch ordering → Task 8 test. All five pinned.

**5. Proportion.** Plan length is on the order of the Phase-0 slice of the spec; code blocks are tests and one data shape, not implementations. Acceptable.
