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
#include <ctime>
#include <memory>
#include <string>

#include "boards/sim/sim_board.hpp"
#include "core/bus/bus.hpp"
#include "core/hal/input_source.hpp"
#include "core/services/container.hpp"
#include "core/services/input_service.hpp"
#include "core/services/power_service.hpp"
#include "core/services/service.hpp"
#include "core/ui/shell_lvgl.hpp"
#include "core/ui/watch_face.hpp"

namespace {

// Nominal pack capacity used only to turn the active profile's draw into an hours-left
// readout for the face (Phase 0 has no fuel gauge).
constexpr float kBatteryMah = 300.0f;
constexpr int kBatteryPct = 100;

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

    totem::ServiceContainer services;
    services.add(std::move(power));
    services.add(std::move(input));
    services.startAll(ctx);

    totem::ui::WatchFace face;
    bus.subscribe("time.tick", [&](const ferrum::Event& e) { face.onEvent(e); });
    bus.subscribe("power.profile", [&](const ferrum::Event& e) { face.onEvent(e); });
    bus.subscribe("power.hours", [&](const ferrum::Event& e) { face.onEvent(e); });
    bus.subscribe("power.battery", [&](const ferrum::Event& e) { face.onEvent(e); });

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
        lv_tick_inc(now - lastTick);
        lastTick = now;

        // 1 Hz time tick.
        if (now - lastSecond >= 1000) {
            lastSecond = now;
            bus.publish({"time.tick", clockHHMM()});
        }

        // Draw the face, then let LVGL flush into the board framebuffer.
        shell.render(face.model(), scrollY);
        lv_timer_handler();

        // Present the RGB565 framebuffer through SDL.
        SDL_UpdateTexture(texture, nullptr, board.framebuffer().data(), W * 2);
        SDL_RenderClear(renderer);
        SDL_RenderCopy(renderer, texture, nullptr, nullptr);
        SDL_RenderPresent(renderer);

        SDL_Delay(16);
    }

    SDL_DestroyTexture(texture);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
