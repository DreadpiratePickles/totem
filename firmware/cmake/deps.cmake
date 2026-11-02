# Third-party dependencies (all permissive: SDL2 zlib, GoogleTest BSD-3, LVGL MIT).
include(FetchContent)

# --- SDL2: system install (Homebrew `brew install sdl2`, apt `libsdl2-dev`) -----------
# find_package against the system SDL2 is more reliable than building SDL from source.
find_package(SDL2 REQUIRED CONFIG)
if(NOT TARGET SDL2::SDL2 AND TARGET SDL2::SDL2-static)
    add_library(SDL2::SDL2 ALIAS SDL2::SDL2-static)
endif()

# --- LVGL v9.6.0 ------------------------------------------------------------------
# Fetched now so later tasks link it; Task 1 does not render with it. Uses the minimal
# cmake/lv_conf.h in this tree.
set(LV_BUILD_CONF_PATH "${CMAKE_CURRENT_LIST_DIR}/lv_conf.h" CACHE STRING "" FORCE)
set(LV_BUILD_INSTALL OFF CACHE BOOL "" FORCE)
set(CONFIG_LV_USE_THORVG OFF CACHE BOOL "" FORCE)
set(CONFIG_LV_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(CONFIG_LV_BUILD_DEMOS OFF CACHE BOOL "" FORCE)
FetchContent_Declare(lvgl
    GIT_REPOSITORY https://github.com/lvgl/lvgl.git
    GIT_TAG        v9.6.0
    GIT_SHALLOW    TRUE)
FetchContent_MakeAvailable(lvgl)
if(NOT TARGET lvgl::lvgl)
    add_library(lvgl::lvgl ALIAS lvgl)
endif()

# --- GoogleTest v1.15.2 (only when tests are requested) ---------------------------
if(TOTEM_TESTS)
    set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
    set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
    FetchContent_Declare(googletest
        GIT_REPOSITORY https://github.com/google/googletest.git
        GIT_TAG        v1.15.2
        GIT_SHALLOW    TRUE)
    FetchContent_MakeAvailable(googletest)
endif()
