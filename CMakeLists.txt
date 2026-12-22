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
set(NHLLEGACY_HOST_SOURCES src/nhllegacy_artbuild.cpp src/nhllegacy_aspect.cpp src/nhllegacy_autoplay.cpp src/nhllegacy_bootart.cpp src/nhllegacy_bypass.cpp src/nhllegacy_crash.cpp src/nhllegacy_display.cpp src/nhllegacy_exitmenu.cpp
    src/nhllegacy_menu.cpp src/nhllegacy_mixer.cpp src/nhllegacy_mods.cpp src/nhllegacy_online.cpp src/nhllegacy_online_gate.cpp src/nhllegacy_perf.cpp src/nhllegacy_prompts.cpp src/nhllegacy_screenshot.cpp src/nhllegacy_saveimport.cpp src/nhllegacy_saveimport_menu.cpp src/nhllegacy_frametime.cpp src/nhllegacy_hooks.cpp src/nhllegacy_hut.cpp src/nhllegacy_image.cpp
    src/nhllegacy_promptbuild.cpp src/nhllegacy_motion.cpp src/nhllegacy_wcshield.cpp src/nhllegacy_sampler.cpp
    src/nhllegacy_settings.cpp src/nhllegacy_shaderfix.cpp src/nhllegacy_shaders.cpp src/nhllegacy_tweaks.cpp src/nhllegacy_vblank.cpp src/nhllegacy_vp6.cpp)

# The local HUT server (src/hut): plain C++, no SDK headers. src/nhllegacy_hut.cpp joins it to the game.
file(GLOB NHLLEGACY_HUT_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/hut/*.cpp")
list(APPEND NHLLEGACY_HOST_SOURCES ${NHLLEGACY_HUT_SOURCES})

# OBJECT and never STATIC, an archive drops the REX_EXPORT symbols.
add_library(nhllegacy_common OBJECT ${NHLLEGACY_HOST_SOURCES})
rexglue_setup_host_library(nhllegacy_common)
# Dock UI (thirdparty/dock-ui, a submodule): the shared liquid-glass look. Its core (ImGui
# drawing, theme, fonts, the settings sheet) and its SDK 0.13 layer (dock::rex13::App, toasts, the
# achievements panel, key rows, the F9 performance overlay); its ReX layer is for SDK 0.10.
add_subdirectory(thirdparty/dock-ui)
target_link_libraries(nhllegacy_common PRIVATE dock_ui dock_ui_rex13)
if (WIN32)
  target_link_libraries(nhllegacy_common PRIVATE ws2_32)  # src/hut/server.cpp
endif ()
# stb_image (thirdparty/stb, the copy the SDK ships): decodes the splash.
target_include_directories(nhllegacy_common PRIVATE thirdparty/stb)

if (WIN32)
  add_executable(nhllegacy WIN32 src/main.cpp)
else ()
  add_executable(nhllegacy src/main.cpp)
endif ()

rexglue_setup_target(nhllegacy)
target_link_libraries(nhllegacy PRIVATE nhllegacy_common)
# main.cpp derives from dock::rex13::App: Dock UI's headers only, its code is in nhllegacy_common.
target_include_directories(nhllegacy PRIVATE thirdparty/dock-ui/include)
# Inter, for systems without Segoe UI (dock-fonts next to the exe).
dock_ui_copy_fonts(nhllegacy)

# Boot art (src/nhllegacy_bootart.cpp): the splash, the language select's background, and the
# new logo for the press start screen, the main menu and the rest of the game, built by
# scripts/make-boot-art.py from the user's art alone (assets/boot/), go into the exe as resources.
# What holds the game's own pixels (the intro's model, the logo where it sits on the game's art)
# is never in the exe: setup.ps1 builds it from your disc into game\boot-art, and the game reads
# it from there at boot.
if (WIN32)
  set(NHLLEGACY_BOOT_ART_NAMES NHLLEGACY_SPLASH NHLLEGACY_LANGUAGE_BG NHLLEGACY_TITLE_LOGO
      NHLLEGACY_MENU_LOGO NHLLEGACY_SCENARIO_LOGO NHLLEGACY_MESSAGE_LOGO NHLLEGACY_COACH_LOGO
      NHLLEGACY_REEBOK_LOGO NHLLEGACY_SIM_LOGO)
  # One file per name above, in the same order.
  set(NHLLEGACY_BOOT_ART "")
  foreach (file splash.jpg bootflow-clouds.xpr title-logo.xpr menu-logo.xpr scenario-logo.xpr
           message-logo.xpr coach-logo.xpr reebok-logo.xpr sim-logo.xpr)
    list(APPEND NHLLEGACY_BOOT_ART "${CMAKE_CURRENT_SOURCE_DIR}/assets/boot/${file}")
  endforeach ()
  set(NHLLEGACY_BOOT_ART_RC "")
  foreach (name file IN ZIP_LISTS NHLLEGACY_BOOT_ART_NAMES NHLLEGACY_BOOT_ART)
    string(APPEND NHLLEGACY_BOOT_ART_RC "${name} RCDATA \"${file}\"\n")
  endforeach ()
  # The new logo as the game's own pictures show it (scripts/art-recipe.py): the user's art alone,
  # drawn over those pictures when the game builds its boot art (src/nhllegacy_artbuild.cpp).
  file(GLOB NHLLEGACY_LAYERS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/assets/boot/layers/*.png")
  foreach (layer IN LISTS NHLLEGACY_LAYERS)
    get_filename_component(layer_name "${layer}" NAME_WE)
    string(TOUPPER "${layer_name}" layer_name)
    string(REPLACE "-" "_" layer_name "${layer_name}")
    string(APPEND NHLLEGACY_BOOT_ART_RC "NHLLEGACY_LAYER_${layer_name} RCDATA \"${layer}\"\n")
    list(APPEND NHLLEGACY_BOOT_ART "${layer}")
  endforeach ()
  # The shader list (src/nhllegacy_shaders.cpp): where each shader of the cache is on the disc,
  # and the pipelines made from them; no microcode. The game builds its shader cache from it.
  set(NHLLEGACY_SHADER_LIST "${CMAKE_CURRENT_SOURCE_DIR}/assets/shaders/454109EC.shaders")
  string(APPEND NHLLEGACY_BOOT_ART_RC "NHLLEGACY_SHADER_LIST RCDATA \"${NHLLEGACY_SHADER_LIST}\"\n")
  list(APPEND NHLLEGACY_BOOT_ART "${NHLLEGACY_SHADER_LIST}")
  # HUT's economy (assets/hut/recipe/*.toml, src/hut/recipe.h): our own numbers, NHLLEGACY_HUT_<NAME>.
  file(GLOB NHLLEGACY_HUT_RECIPE CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/assets/hut/recipe/*.toml")
  foreach (recipe IN LISTS NHLLEGACY_HUT_RECIPE)
    get_filename_component(recipe_name "${recipe}" NAME_WE)
    string(TOUPPER "${recipe_name}" recipe_name)
    string(APPEND NHLLEGACY_BOOT_ART_RC "NHLLEGACY_HUT_${recipe_name} RCDATA \"${recipe}\"\n")
    list(APPEND NHLLEGACY_BOOT_ART "${recipe}")
  endforeach ()
  file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/nhllegacy_bootart.rc" CONTENT
       "${NHLLEGACY_BOOT_ART_RC}" @ONLY)
  target_sources(nhllegacy PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/nhllegacy_bootart.rc")
  # A configure from a shell without rc on PATH but with llvm-rc on it (Git Bash with LLVM
  # installed) makes CMake feed clang's preprocessed output and depfile flags to the cached
  # rc.exe, which reads neither. rc.exe preprocesses for itself.
  if (CMAKE_RC_COMPILE_OBJECT MATCHES "cmake_llvm_rc" AND NOT CMAKE_RC_COMPILER MATCHES "llvm-rc")
    set(CMAKE_RC_COMPILE_OBJECT "<CMAKE_RC_COMPILER> <DEFINES> <INCLUDES> <FLAGS> /fo <OBJECT> <SOURCE>")
    unset(CMAKE_DEPFILE_FLAGS_RC)
    unset(CMAKE_NINJA_DEP_TYPE_RC)
    set(CMAKE_NINJA_CMCLDEPS_RC 0)
  endif ()
  set_source_files_properties("${CMAKE_CURRENT_BINARY_DIR}/nhllegacy_bootart.rc" PROPERTIES
                              OBJECT_DEPENDS "${NHLLEGACY_BOOT_ART}")
endif ()

# Runs the movie interpolator on a .y4m dump (tools/movie-interp-test.cpp). Not part of the game.
add_executable(movie-interp-test tools/movie-interp-test.cpp src/nhllegacy_motion.cpp)
target_compile_definitions(movie-interp-test PRIVATE _CRT_SECURE_NO_WARNINGS)

# Imports Xbox 360 saves (STFS packages, a USB drive's Content folder) into the game's save folder
# (tools/save-import.cpp, src/nhllegacy_saveimport.cpp). Ships beside the game; no SDK.
add_executable(nhllegacy-import tools/save-import.cpp src/nhllegacy_saveimport.cpp)
target_compile_definitions(nhllegacy-import PRIVATE _CRT_SECURE_NO_WARNINGS)
if (WIN32)
  target_link_libraries(nhllegacy-import PRIVATE shell32 ole32)
endif ()

# The local HUT server's host-only tests (tests/hut, which also builds on its own).
#   cmake --build out/build --target hut-tests --config Release && ctest --test-dir out/build -C Release
# A release's build kit doesn't hold them (scripts/make-release.ps1).
if (EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/hut/CMakeLists.txt")
  enable_testing()
  add_subdirectory(tests/hut)
endif ()
