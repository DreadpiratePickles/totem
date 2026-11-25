cmake_minimum_required(VERSION 3.24)
project(totem_firmware VERSION 0.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(TOTEM_TESTS "Build the totem_tests unit-test target" OFF)
option(TOTEM_RELEASE "Release image: no SimSealer, mesh link key required" OFF)

include(cmake/deps.cmake)

# totem_core: the OS skeleton. Header-only interface library plus pure .cpp sources.
# Deliberately has NO LVGL dependency: core/ui/watch_face is a plain data model, so
# totem_tests links it WITHOUT needing a display or the LVGL UI code. All LVGL rendering
# lives in totem_ui below. Both totem_sim and totem_tests link totem_core.
add_library(totem_core INTERFACE)
if(TOTEM_RELEASE)
    target_compile_definitions(totem_core INTERFACE TOTEM_RELEASE)
endif()
target_include_directories(totem_core INTERFACE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_features(totem_core INTERFACE cxx_std_20)
# Sources compiled into every consumer of totem_core (absolute paths: required for
# INTERFACE target_sources).
target_sources(totem_core INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}/core/bus/value.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/bus/wire_codec.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/crypto/primitives.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/crypto/xwing.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/crypto/noise.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/bus/bus.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/services/container.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/services/power_service.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/services/input_service.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/services/mesh_service.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/services/armory_service.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/services/capture_service.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/services/wellness_service.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/ui/watch_face.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/ui/mesh_screen_model.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/ui/armory_screen_model.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/ui/wellness_screen_model.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/ui/security_screen_model.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/ui/capture_screen_model.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/ui/format.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/ui/layout.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/mesh/identity.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/mesh/mem_contact_store.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/mesh/mem_conversation_store.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/mesh/contact_card.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/mesh/wire.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/mesh/session.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/mesh/sim_mesh_adapter.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/mesh/radio_arbiter.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/armory/sim_scan_source.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/capture/sim_capture_source.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/capture/pcap_writer.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/capture/pcapng_writer.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/capture/transmitter.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/capture/radiotap.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/capture/ble_ll_phdr.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/capture/capture_buffer.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/armory/signature_db.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/armory/watchlist.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/armory/submodes/watchlist_submode.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/armory/submodes/blesurvey_submode.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/armory/submodes/flockwatch_submode.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/armory/flock_signatures.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/armory/ble_fingerprint.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/armory/odid.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/armory/submodes/dronewatch_submode.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/armory/submodes/foxhunter_submode.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/armory/submodes/sentinel_submode.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/armory/submodes/trackerwatch_submode.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/armory/tracker.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/armory/co_travel.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/armory/scan_scheduler.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/wellness/sim_sensor_source.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/hal/sim_motion_hub.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/wellness/rr_artifacts.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/wellness/vitals_window.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/wellness/baseline.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/wellness/illness_radar.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/wellness/thermal_strain.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/wellness/readiness.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/wellness/fall_gait.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/security/trust_machine.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/security/confirmation.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/security/config_lock.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/security/real_sealer.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/security/xwing_sealer.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/security/device_policy.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/drivers/axp2101.cpp
    $<$<NOT:$<BOOL:${TOTEM_RELEASE}>>:${CMAKE_CURRENT_SOURCE_DIR}/core/security/sim_sealer.cpp>
    ${CMAKE_CURRENT_SOURCE_DIR}/core/security/sealed_log.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/services/security_service.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/boards/sim/sim_board.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/boards/sim/host_entropy.cpp
)
target_link_libraries(totem_core INTERFACE monocypher mlkem768)

# totem_ui: the ONLY target that depends on LVGL. Holds the LVGL rendering of the face.
# Keeping lvgl::lvgl here (instead of on totem_core, as Task 1 left it) is the deferred
# Task-1 cleanup: the test target no longer drags in LVGL.
add_library(totem_ui STATIC core/ui/shell_lvgl.cpp core/ui/mesh_screen_lvgl.cpp
    core/ui/armory_screen_lvgl.cpp core/ui/wellness_screen_lvgl.cpp
    core/ui/security_screen_lvgl.cpp core/ui/capture_screen_lvgl.cpp
    core/ui/components.cpp)
target_link_libraries(totem_ui PUBLIC totem_core lvgl::lvgl)

# The desktop sim is a demo: fixture identities, plaintext mesh. It is never a release image.
if(NOT TOTEM_RELEASE)
    add_executable(totem_sim app/main_sim.cpp)
    target_link_libraries(totem_sim PRIVATE totem_ui SDL2::SDL2)
endif()

# Golden-vector exporter for the web companion (R8a). Built on demand; links only totem_core
# (no LVGL/SDL), so it builds without the display stack. See tools/export_web_fixtures.cpp.
add_executable(export_web_fixtures tools/export_web_fixtures.cpp)
target_link_libraries(export_web_fixtures PRIVATE totem_core mlkem768_owner)

if(TOTEM_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
