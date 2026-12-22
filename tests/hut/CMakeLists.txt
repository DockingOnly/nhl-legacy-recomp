# hut-tests: the HUT server's host-only tests (src/hut, plain C++ with no SDK). The game's build adds
# this folder. It also builds on its own, in seconds and with neither the SDK nor the game:
#
#   cmake -S tests/hut -B out/hut-tests -G Ninja -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_BUILD_TYPE=RelWithDebInfo
#   cmake --build out/hut-tests && ctest --test-dir out/hut-tests --output-on-failure
#
# New .cpp files in src/hut and tests/hut are picked up by themselves. The golden sessions in
# tests/hut/golden come from tests/hut/make_golden.py.

cmake_minimum_required(VERSION 3.25)
if (CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  project(hut-tests LANGUAGES CXX)
  set(CMAKE_CXX_STANDARD 23)
  set(CMAKE_CXX_STANDARD_REQUIRED ON)
  enable_testing()
endif ()

set(HUT_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../..")
file(GLOB HUT_SOURCES CONFIGURE_DEPENDS "${HUT_ROOT}/src/hut/*.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/*.cpp")
add_executable(hut-tests ${HUT_SOURCES})
target_include_directories(hut-tests PRIVATE "${HUT_ROOT}/src/hut" "${CMAKE_CURRENT_SOURCE_DIR}")
# Tests that read a file of the repo (the recipe) find it from here.
target_compile_definitions(hut-tests PRIVATE HUT_REPO_ROOT="${HUT_ROOT}")
if (WIN32)
  target_compile_definitions(hut-tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
  target_link_libraries(hut-tests PRIVATE ws2_32)
endif ()
add_test(NAME hut-unit COMMAND hut-tests)
add_test(NAME hut-golden COMMAND hut-tests --golden "${CMAKE_CURRENT_SOURCE_DIR}/golden")
