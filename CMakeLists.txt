# nhllegacy - ReXGlue Recompiled Project
#
# The SDK package provides rexglue_project and the rexglue_setup_* functions.

cmake_minimum_required(VERSION 3.25)
project(nhllegacy LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if (REXSDK_DIR)
  add_subdirectory("${REXSDK_DIR}" rexglue-sdk)
else ()
  find_package(rexglue 0.13.0 REQUIRED CONFIG)
endif ()
rexglue_project(nhllegacy OUTPUT_DIR generated/default)

# Host sources. src/main.cpp stays on the executable.
set(NHLLEGACY_HOST_SOURCES src/nhllegacy_autoplay.cpp src/nhllegacy_display.cpp src/nhllegacy_exitmenu.cpp
    src/nhllegacy_menu.cpp src/nhllegacy_frametime.cpp src/nhllegacy_hooks.cpp src/nhllegacy_motion.cpp src/nhllegacy_sampler.cpp
    src/nhllegacy_settings.cpp src/nhllegacy_vblank.cpp src/nhllegacy_vp6.cpp)

# OBJECT and never STATIC, an archive drops the REX_EXPORT symbols.
add_library(nhllegacy_common OBJECT ${NHLLEGACY_HOST_SOURCES})
rexglue_setup_host_library(nhllegacy_common)
# Dock UI (thirdparty/dock-ui, a submodule): the shared liquid-glass look. Only its core (ImGui
# drawing, theme, fonts) is used: its ReX layer is written for an older SDK's dialog API.
add_subdirectory(thirdparty/dock-ui)
target_link_libraries(nhllegacy_common PRIVATE dock_ui)

if (WIN32)
  add_executable(nhllegacy WIN32 src/main.cpp)
else ()
  add_executable(nhllegacy src/main.cpp)
endif ()

rexglue_setup_target(nhllegacy)
target_link_libraries(nhllegacy PRIVATE nhllegacy_common)

# Runs the movie interpolator on a .y4m dump (tools/movie-interp-test.cpp). Not part of the game.
add_executable(movie-interp-test tools/movie-interp-test.cpp src/nhllegacy_motion.cpp)
target_compile_definitions(movie-interp-test PRIVATE _CRT_SECURE_NO_WARNINGS)
