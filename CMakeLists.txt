cmake_minimum_required(VERSION 3.21)
project(Kuon_Recomp LANGUAGES CXX)

# Kuon (NTSC-U, SLUS-21007) on BozoEngine: the game's EE code recompiled by bozo-recomp, every library and kernel
# call answered natively by the engine's runtime. No PS2 hardware model.
# The ELF comes from the player's own disc (scripts/extract_iso.sh puts it in game/).
#
# So far: the engine, the prepared image, the externals list, bozo-recomp's translation and its library (kuon_game).
# Next: the IOP modules (docs/RECOMP_NOTES.md), the port's runtime and the executables kuon-headless and kuon.

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

set(KUON_GAME_DIR "${CMAKE_SOURCE_DIR}/game" CACHE PATH "User-owned extracted disc files")
# BozoEngine: the release cmake/bozo_engine.json pins, fetched into BozoEngine/ (cmake/bozo_engine_fetch.cmake), unless
# BOZO_ENGINE_DIR names another tree (development: a BozoEngine checkout).
set(BOZO_ENGINE_DIR "" CACHE PATH "BozoEngine's source tree (default: the release cmake/bozo_engine.json pins, in BozoEngine/)")
set(kuon_engine_pinned TRUE)
if(BOZO_ENGINE_DIR)
  file(REAL_PATH "${BOZO_ENGINE_DIR}" kuon_engine_given)
  file(REAL_PATH "${CMAKE_SOURCE_DIR}/BozoEngine" kuon_engine_here)
  if(WIN32)
    string(TOLOWER "${kuon_engine_given}" kuon_engine_given)
    string(TOLOWER "${kuon_engine_here}" kuon_engine_here)
  endif()
  if(NOT kuon_engine_given STREQUAL kuon_engine_here)
    set(kuon_engine_pinned FALSE)
  endif()
endif()
if(kuon_engine_pinned)
  include("${CMAKE_SOURCE_DIR}/cmake/bozo_engine_fetch.cmake")
  set(BOZO_ENGINE_DIR "${bozo_engine_tree}")
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/cmake/bozo_engine.json")
endif()
option(KUON_WINDOW "Build the engine's SDL3 window layer (off until the port has a window)" OFF)
set(BOZO_APP ${KUON_WINDOW} CACHE BOOL "" FORCE)
set(BOZO_BUILD_TOOLS OFF CACHE BOOL "" FORCE)
set(BOZO_REQUIRE_FFMPEG OFF CACHE BOOL "The movies need native decoding (not wired up yet)")
add_subdirectory("${BOZO_ENGINE_DIR}" BozoEngine)
find_package(Python3 REQUIRED COMPONENTS Interpreter)

set(kuon_elf ${KUON_GAME_DIR}/SLUS_210.07)
set(kuon_symbols ${CMAKE_SOURCE_DIR}/recomp/kuon_symbols.txt)
if(NOT EXISTS ${kuon_elf})
  message(FATAL_ERROR "${kuon_elf} not found: run scripts/extract_iso.sh <iso> first")
endif()
# kuon_prep: the inputs made before translation; kuon_gen: bozo-recomp's output only.
set(kuon_prep ${CMAKE_BINARY_DIR}/kuon_prep)
set(kuon_gen ${CMAKE_BINARY_DIR}/kuon_gen)
file(MAKE_DIRECTORY ${kuon_prep} ${kuon_gen})

# The executable with its code section cut where the code ends (tools/kuon_prepare.py).
set(kuon_image ${kuon_prep}/kuon.elf)
add_custom_command(OUTPUT ${kuon_image}
  COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_SOURCE_DIR}/tools/kuon_prepare.py ${kuon_elf} ${kuon_image}
  DEPENDS ${kuon_elf} ${CMAKE_SOURCE_DIR}/tools/kuon_prepare.py
  COMMENT "Preparing SLUS_210.07")

# Library and kernel functions named by the symbol map become stubs the runtime answers.
set(kuon_externals ${kuon_prep}/kuon_externals.txt)
add_custom_command(OUTPUT ${kuon_externals}
  COMMAND bozo-externals ${kuon_image} ${kuon_externals} --symbols ${kuon_symbols}
  DEPENDS bozo-externals ${kuon_image} ${kuon_symbols}
  COMMENT "Listing the externals of SLUS_210.07")

set(kuon_chunks 32)
set(kuon_sources ${kuon_gen}/kuon_functions.h ${kuon_gen}/kuon_table.cpp)
math(EXPR kuon_last "${kuon_chunks} - 1")
foreach(i RANGE ${kuon_last})
  if(i LESS 10)
    list(APPEND kuon_sources ${kuon_gen}/kuon_00${i}.cpp)
  else()
    list(APPEND kuon_sources ${kuon_gen}/kuon_0${i}.cpp)
  endif()
endforeach()
add_custom_command(OUTPUT ${kuon_sources}
  COMMAND bozo-recomp ${kuon_image} ${kuon_gen} --prefix kuon --files ${kuon_chunks} --no-comments
          --externals ${kuon_externals} --symbols ${kuon_symbols} --report ${kuon_prep}/kuon_report.txt
  DEPENDS bozo-recomp ${kuon_image} ${kuon_externals} ${kuon_symbols}
  COMMENT "Recompiling SLUS_210.07")
add_custom_target(kuon_generate DEPENDS ${kuon_sources})

add_library(kuon_game STATIC ${kuon_sources})
target_link_libraries(kuon_game PUBLIC bozo_runtime_headers)
target_include_directories(kuon_game PUBLIC ${kuon_gen})
target_compile_options(kuon_game PRIVATE -O1 -w -ffp-contract=off)
