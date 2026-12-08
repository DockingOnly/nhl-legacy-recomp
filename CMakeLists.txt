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
set(NHLLEGACY_HOST_SOURCES src/nhllegacy_autoplay.cpp src/nhllegacy_hooks.cpp src/nhllegacy_settings.cpp
    src/nhllegacy_vp6.cpp)

# OBJECT and never STATIC, an archive drops the REX_EXPORT symbols.
add_library(nhllegacy_common OBJECT ${NHLLEGACY_HOST_SOURCES})
rexglue_setup_host_library(nhllegacy_common)

if (WIN32)
  add_executable(nhllegacy WIN32 src/main.cpp)
else ()
  add_executable(nhllegacy src/main.cpp)
endif ()

rexglue_setup_target(nhllegacy)
target_link_libraries(nhllegacy PRIVATE nhllegacy_common)
