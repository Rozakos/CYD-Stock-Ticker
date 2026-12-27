cmake_minimum_required(VERSION 3.20)
project(cyd_sim LANGUAGES C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

set(PROJECT_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/..)
set(LIBDEPS      ${PROJECT_ROOT}/.pio/libdeps/cyd)

# Pull in LVGL from the PlatformIO library cache and use the project's lv_conf.h.
set(LV_BUILD_CONF_DIR ${PROJECT_ROOT}/include CACHE STRING "" FORCE)
add_subdirectory(${LIBDEPS}/lvgl ${CMAKE_BINARY_DIR}/lvgl EXCLUDE_FROM_ALL)

# -DSIM_HEADLESS=ON builds without SDL2: PNG output only, no window.
option(SIM_HEADLESS "Build without SDL2" OFF)
if(NOT SIM_HEADLESS)
find_package(PkgConfig REQUIRED)
# Use pkg-config for includes and libdir. Link SDL2 explicitly via linker flag
# (-lSDL2) so we use the import library (libSDL2.dll.a) and skip SDL2main,
# which on Windows hijacks main() via SDL_main.
pkg_check_modules(SDL2 REQUIRED sdl2)
endif()

# The firmware's screens with everything around them replaced (compat/).
add_library(screens OBJECT
    sim_lvgl_bridge.cpp
    fake_data.cpp
    arduino_compat.cpp
    wifi_mgr_stub.cpp
    ${PROJECT_ROOT}/src/util/interpolate.cpp
    ${PROJECT_ROOT}/src/net/quote_store.cpp
    ${PROJECT_ROOT}/src/net/icon_store.cpp
    ${PROJECT_ROOT}/src/settings/settings_store.cpp
    ${PROJECT_ROOT}/src/power/battery.cpp
    ${PROJECT_ROOT}/src/ui/draw.cpp
    ${PROJECT_ROOT}/src/ui/confirm.cpp
    ${PROJECT_ROOT}/src/ui/list_screen.cpp
    ${PROJECT_ROOT}/src/ui/detail_screen.cpp
    ${PROJECT_ROOT}/src/ui/settings_screen.cpp
    ${PROJECT_ROOT}/src/ui/wifi_setup_screen.cpp
)

target_compile_definitions(screens PUBLIC
    SIM_BUILD=1
    LV_CONF_INCLUDE_SIMPLE
    ARDUINOJSON_ENABLE_ARDUINO_STRING=1
    SDL_MAIN_HANDLED
)

# Order matters: the sim/compat/ shim headers must shadow Arduino-ESP32's.
target_include_directories(screens PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/compat
    ${PROJECT_ROOT}/include
    ${PROJECT_ROOT}/src
    ${LIBDEPS}/ArduinoJson/src
    ${LIBDEPS}/LovyanGFX/src
)

target_link_libraries(screens PUBLIC lvgl::lvgl)
if(SIM_HEADLESS)
  target_compile_definitions(screens PUBLIC SIM_HEADLESS)
else()
  target_include_directories(screens PUBLIC ${SDL2_INCLUDE_DIRS})
  target_link_directories(screens    PUBLIC ${SDL2_LIBRARY_DIRS})
  # Use the flag form so the linker resolves libSDL2.dll.a (not SDL2.lib).
  target_link_libraries(screens PUBLIC "-lSDL2")
endif()

add_executable(cyd_sim sim_main.cpp)
target_link_libraries(cyd_sim PRIVATE screens)

# Automatic checks: ui_check of all screens (Linux: it reads glibc's memory
# statistics), fetch_check of everything that comes from the price server.
add_executable(ui_check EXCLUDE_FROM_ALL ui_check.cpp)
target_link_libraries(ui_check PRIVATE screens)
add_executable(fetch_check EXCLUDE_FROM_ALL fetch_check.cpp ${PROJECT_ROOT}/src/net/quote_fetcher.cpp)
target_link_libraries(fetch_check PRIVATE screens)
