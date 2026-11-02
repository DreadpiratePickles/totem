cmake_minimum_required(VERSION 3.24)
project(totem_firmware VERSION 0.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(TOTEM_TESTS "Build the totem_tests unit-test target" OFF)

include(cmake/deps.cmake)

# totem_core: the OS skeleton. Nearly empty in Task 1 (header-only); later tasks add
# core/bus, core/hal, core/services, core/ui sources via target_sources() here.
# Both totem_sim and totem_tests link it.
add_library(totem_core INTERFACE)
target_include_directories(totem_core INTERFACE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_features(totem_core INTERFACE cxx_std_20)
target_link_libraries(totem_core INTERFACE lvgl::lvgl)
# Sources compiled into every consumer of totem_core (absolute paths: required for
# INTERFACE target_sources).
target_sources(totem_core INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}/core/bus/value.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/bus/bus.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/services/container.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/services/power_service.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/services/input_service.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/boards/sim/sim_board.cpp
)

add_executable(totem_sim app/main_sim.cpp)
target_link_libraries(totem_sim PRIVATE totem_core SDL2::SDL2)

if(TOTEM_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
