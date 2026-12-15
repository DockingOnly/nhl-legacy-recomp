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
set(NHLLEGACY_HOST_SOURCES src/nhllegacy_autoplay.cpp src/nhllegacy_bootart.cpp src/nhllegacy_display.cpp src/nhllegacy_exitmenu.cpp
    src/nhllegacy_menu.cpp src/nhllegacy_mixer.cpp src/nhllegacy_online.cpp src/nhllegacy_perf.cpp src/nhllegacy_frametime.cpp src/nhllegacy_hooks.cpp src/nhllegacy_motion.cpp src/nhllegacy_sampler.cpp
    src/nhllegacy_settings.cpp src/nhllegacy_shaderfix.cpp src/nhllegacy_vblank.cpp src/nhllegacy_vp6.cpp)

# OBJECT and never STATIC, an archive drops the REX_EXPORT symbols.
add_library(nhllegacy_common OBJECT ${NHLLEGACY_HOST_SOURCES})
rexglue_setup_host_library(nhllegacy_common)
# Dock UI (thirdparty/dock-ui, a submodule): the shared liquid-glass look. Its core (ImGui
# drawing, theme, fonts) and its SDK 0.13 layer (the F9 performance overlay); its ReX layer is
# written for an older SDK's dialog API.
add_subdirectory(thirdparty/dock-ui)
target_link_libraries(nhllegacy_common PRIVATE dock_ui dock_ui_rex13)
# stb_image (thirdparty/stb, the copy the SDK ships): decodes the splash.
target_include_directories(nhllegacy_common PRIVATE thirdparty/stb)

if (WIN32)
  add_executable(nhllegacy WIN32 src/main.cpp)
else ()
  add_executable(nhllegacy src/main.cpp)
endif ()

rexglue_setup_target(nhllegacy)
target_link_libraries(nhllegacy PRIVATE nhllegacy_common)

# Boot art (src/nhllegacy_bootart.cpp): the splash, the language select's background, and the
# new logo for the press start screen, the main menu, the intro movie and the rest of the game,
# built by scripts/make-boot-art.py, go into the exe as resources. assets/boot/ holds what is
# built from the user's art alone (committed); generated/boot-art/ what also holds the game's own
# pixels, built from your copy of the game and never committed (the intro's model, and the
# textures where the logo sits on the game's art): each is embedded when it exists (rerun the
# configure after building them), and without it that place keeps the old logo.
if (WIN32)
  set(NHLLEGACY_BOOT_ART "${CMAKE_CURRENT_SOURCE_DIR}/assets/boot/splash.jpg"
      "${CMAKE_CURRENT_SOURCE_DIR}/assets/boot/bootflow-clouds.xpr"
      "${CMAKE_CURRENT_SOURCE_DIR}/assets/boot/title-logo.xpr"
      "${CMAKE_CURRENT_SOURCE_DIR}/assets/boot/menu-logo.xpr")
  # The resource names src/nhllegacy_bootart.cpp looks up, one per file above.
  set(NHLLEGACY_BOOT_ART_NAMES NHLLEGACY_SPLASH NHLLEGACY_LANGUAGE_BG NHLLEGACY_TITLE_LOGO
      NHLLEGACY_MENU_LOGO)
  set(NHLLEGACY_INTRO_LOGO "${CMAKE_CURRENT_SOURCE_DIR}/generated/boot-art/intro-logo.bin")
  if (EXISTS "${NHLLEGACY_INTRO_LOGO}")
    list(APPEND NHLLEGACY_BOOT_ART "${NHLLEGACY_INTRO_LOGO}")
    list(APPEND NHLLEGACY_BOOT_ART_NAMES NHLLEGACY_INTRO_LOGO)
  else ()
    message(STATUS "nhllegacy: no ${NHLLEGACY_INTRO_LOGO}: the intro keeps its own logo "
                   "(python scripts/make-boot-art.py builds it from your copy of the game)")
  endif ()
  # The old logo elsewhere in the game (the script's ELSEWHERE, same order): each resource's file
  # is its name in lower case (NHLLEGACY_SCENARIO_LOGO -> scenario-logo.xpr), in assets/boot/
  # when it is the user's art alone, else in generated/boot-art/. A missing one stays the game's.
  set(NHLLEGACY_ELSEWHERE NHLLEGACY_SCENARIO_LOGO NHLLEGACY_MESSAGE_LOGO NHLLEGACY_COACH_LOGO
      NHLLEGACY_REEBOK_LOGO NHLLEGACY_SIM_LOGO NHLLEGACY_HUT_TUTORIAL NHLLEGACY_HUT_TUTORIAL_FR
      NHLLEGACY_MANUAL_1 NHLLEGACY_MANUAL_2 NHLLEGACY_MANUAL_3 NHLLEGACY_MANUAL_4 NHLLEGACY_MANUAL_5
      NHLLEGACY_MANUAL_6 NHLLEGACY_MANUAL_7 NHLLEGACY_WORLD_MAP NHLLEGACY_PACK_CARD)
  set(NHLLEGACY_ELSEWHERE_MISSING "")
  foreach (name IN LISTS NHLLEGACY_ELSEWHERE)
    string(REPLACE "NHLLEGACY_" "" stem "${name}")
    string(TOLOWER "${stem}" stem)
    string(REPLACE "_" "-" stem "${stem}")
    foreach (dir assets/boot generated/boot-art)
      if (EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${dir}/${stem}.xpr")
        list(APPEND NHLLEGACY_BOOT_ART "${CMAKE_CURRENT_SOURCE_DIR}/${dir}/${stem}.xpr")
        list(APPEND NHLLEGACY_BOOT_ART_NAMES ${name})
        break ()
      endif ()
    endforeach ()
    if (NOT name IN_LIST NHLLEGACY_BOOT_ART_NAMES)
      list(APPEND NHLLEGACY_ELSEWHERE_MISSING ${stem})
    endif ()
  endforeach ()
  if (NHLLEGACY_ELSEWHERE_MISSING)
    list(JOIN NHLLEGACY_ELSEWHERE_MISSING ", " missing)
    message(STATUS "nhllegacy: these keep the old logo: ${missing} "
                   "(python scripts/make-boot-art.py builds them from your copy of the game)")
  endif ()
  set(NHLLEGACY_BOOT_ART_RC "")
  foreach (name file IN ZIP_LISTS NHLLEGACY_BOOT_ART_NAMES NHLLEGACY_BOOT_ART)
    string(APPEND NHLLEGACY_BOOT_ART_RC "${name} RCDATA \"${file}\"\n")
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
