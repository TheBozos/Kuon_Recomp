cmake_minimum_required(VERSION 3.21)
project(Kuon_Recomp LANGUAGES CXX)

# Kuon (NTSC-U, SLUS-21007) on BozoEngine: the game's EE code recompiled by bozo-recomp, every library and kernel
# call answered natively by the engine's runtime. No PS2 hardware model.
# The ELF comes from the player's own disc (scripts/extract_iso.sh puts it in game/).
#
# Targets: kuon-headless (no window, no sound device) and, with KUON_WINDOW=ON, kuon (SDL3, OpenGL 3.3).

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
option(KUON_WINDOW "Build the game in a window (SDL3, OpenGL 3.3)" ON)
option(KUON_GUI_SUBSYSTEM "kuon.exe without a console window (the release's build, tools/kuon_build.py)" OFF)
set(KUON_ISO "${CMAKE_SOURCE_DIR}/kuon.iso" CACHE FILEPATH "The disc image a development build runs from (--iso overrides it)")
set(BOZO_APP ${KUON_WINDOW} CACHE BOOL "" FORCE)
set(BOZO_BUILD_TOOLS OFF CACHE BOOL "" FORCE)
set(BOZO_REQUIRE_FFMPEG ON CACHE BOOL "The movies need native decoding")
set(BOZO_INVITES OFF CACHE BOOL "" FORCE) # the invite codes of online play, which this game does not have
# The movies' decoder: a minimal static FFmpeg (MPEG-2 video only; the build kit's, or scripts/build_ffmpeg.sh's). Not
# there, or empty: the system's through pkg-config (on Windows MSYS2's, whose DLLs the post-link step below copies).
set(KUON_FFMPEG_ROOT "${CMAKE_SOURCE_DIR}/build/ffmpeg" CACHE PATH "Minimal static FFmpeg (scripts/build_ffmpeg.sh)")
if(KUON_FFMPEG_ROOT AND EXISTS "${KUON_FFMPEG_ROOT}/lib/libavcodec.a")
  set(BOZO_FFMPEG_ROOT "${KUON_FFMPEG_ROOT}" CACHE PATH "FFmpeg folder (include/, lib/) for libmpeg's decoder" FORCE)
  message(STATUS "Kuon: the movies' FFmpeg from ${KUON_FFMPEG_ROOT} (static, MPEG-2 only)")
else()
  set(BOZO_FFMPEG_ROOT "" CACHE PATH "FFmpeg folder (include/, lib/) for libmpeg's decoder" FORCE)
endif()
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

# Library and kernel functions named by the symbol map become stubs the runtime answers; every address the port registers
# (tools/kuon_overrides_list.py scans runtime/) becomes an override.
file(GLOB kuon_port_sources CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/runtime/kuon_*.cpp)
set(kuon_externals ${kuon_prep}/kuon_externals.txt)
add_custom_command(OUTPUT ${kuon_externals}
  COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_SOURCE_DIR}/tools/kuon_overrides_list.py ${CMAKE_SOURCE_DIR}/runtime ${kuon_prep}/kuon_overrides.txt
  COMMAND bozo-externals ${kuon_image} ${kuon_externals} --symbols ${kuon_symbols} --overrides ${kuon_prep}/kuon_overrides.txt
  DEPENDS bozo-externals ${kuon_image} ${kuon_symbols} ${CMAKE_SOURCE_DIR}/tools/kuon_overrides_list.py ${kuon_port_sources}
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

# The IOP sound modules, statically compiled from the player's disc (tools/kuon_bozo_audio.py).
set(kuon_audio_gen ${CMAKE_BINARY_DIR}/kuon_audio_gen)
set(kuon_audio_outputs ${kuon_audio_gen}/kuon_audio_modules.h)
set(kuon_audio_inputs)
set(kuon_audio_code)
foreach(module LIBSD SDRDRV MODMIDI MODHSYN MODSEIN FSSD FSSDSYTH FSSDIVAG FSMFSTRM)
  string(TOLOWER "${module}" lower)
  list(APPEND kuon_audio_code ${kuon_audio_gen}/${lower}_iop.cpp)
  list(APPEND kuon_audio_inputs ${KUON_GAME_DIR}/IOP/${module}.IRX)
endforeach()
add_custom_command(OUTPUT ${kuon_audio_outputs} ${kuon_audio_code}
  COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_SOURCE_DIR}/tools/kuon_bozo_audio.py ${KUON_GAME_DIR} ${kuon_audio_gen} ${BOZO_ENGINE_DIR}
  DEPENDS ${kuon_audio_inputs} ${CMAKE_SOURCE_DIR}/tools/kuon_bozo_audio.py
          ${BOZO_ENGINE_DIR}/tools/native_irx/relocate.py ${BOZO_ENGINE_DIR}/tools/native_irx/recompile.py
  COMMENT "Statically recompiling the IOP sound modules")
add_custom_target(kuon_native_audio DEPENDS ${kuon_audio_outputs} ${kuon_audio_code})
add_library(kuon_audio_code OBJECT ${kuon_audio_code})
target_link_libraries(kuon_audio_code PRIVATE bozo_runtime_headers)
target_compile_options(kuon_audio_code PRIVATE -O1 -w)

# The VU1 microprograms between the code and the data as C++ (tools/kuon_vu1_gen.py; runtime/kuon_vu1.cpp runs them).
set(kuon_vu1_cpp ${CMAKE_BINARY_DIR}/kuon_vu1_gen/kuon_vu1_programs.cpp)
add_custom_command(OUTPUT ${kuon_vu1_cpp}
  COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_BINARY_DIR}/kuon_vu1_gen
  COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_SOURCE_DIR}/tools/kuon_vu1_gen.py ${kuon_elf} ${kuon_vu1_cpp}
  DEPENDS ${kuon_elf} ${CMAKE_SOURCE_DIR}/tools/kuon_vu1_gen.py ${CMAKE_SOURCE_DIR}/tools/kuon_vu0_pairs.py
  COMMENT "Translating the VU1 microprograms")
add_library(kuon_vu1_code OBJECT ${kuon_vu1_cpp})
target_link_libraries(kuon_vu1_code PRIVATE bozo_runtime_headers)
target_include_directories(kuon_vu1_code PRIVATE ${CMAKE_SOURCE_DIR}/runtime)
target_compile_options(kuon_vu1_code PRIVATE -O2 -march=x86-64-v3 -w -ffp-contract=off)

# (The drawing threads' hot parts: the same instructions as the programs, the same results as without them.)
set_source_files_properties(${CMAKE_SOURCE_DIR}/runtime/kuon_vu1.cpp ${CMAKE_SOURCE_DIR}/runtime/kuon_gs.cpp
  PROPERTIES COMPILE_OPTIONS "-march=x86-64-v3;-ffp-contract=off")
set(kuon_runtime_sources ${kuon_port_sources} $<TARGET_OBJECTS:kuon_audio_code> $<TARGET_OBJECTS:kuon_vu1_code>)
set(kuon_defs KUON_DEFAULT_ELF="${kuon_image}" KUON_DEFAULT_ISO="${KUON_ISO}" KUON_SYMBOL_MAP="${kuon_symbols}")

add_executable(kuon-headless ${kuon_runtime_sources})
target_link_libraries(kuon-headless PRIVATE kuon_game bozo_host bozo_profiler $<$<PLATFORM_ID:Windows>:winmm>)
target_include_directories(kuon-headless PRIVATE ${CMAKE_SOURCE_DIR}/runtime ${kuon_audio_gen})
add_dependencies(kuon-headless kuon_native_audio)
target_compile_definitions(kuon-headless PRIVATE ${kuon_defs})
if(MINGW)
  target_link_options(kuon-headless PRIVATE -static)
endif()

if(KUON_WINDOW)
  add_executable(kuon ${kuon_runtime_sources} runtime/app/kuon_cheats_ui.cpp)
  target_link_libraries(kuon PRIVATE kuon_game bozo_host bozo_app $<$<PLATFORM_ID:Windows>:winmm>)
  target_include_directories(kuon PRIVATE ${CMAKE_SOURCE_DIR}/runtime ${kuon_audio_gen})
  add_dependencies(kuon kuon_native_audio)
  target_compile_definitions(kuon PRIVATE KUON_WITH_WINDOW ${kuon_defs})
  if(WIN32)
    enable_language(RC)
    set_source_files_properties(runtime/app/kuon.rc PROPERTIES OBJECT_DEPENDS
      "${CMAKE_SOURCE_DIR}/runtime/app/kuon.ico;${CMAKE_SOURCE_DIR}/runtime/app/kuon.manifest")
    target_sources(kuon PRIVATE runtime/app/kuon.rc)
    if(KUON_GUI_SUBSYSTEM)
      set_target_properties(kuon PROPERTIES WIN32_EXECUTABLE TRUE)
    endif()
  endif()
  if(MINGW)
    target_link_options(kuon PRIVATE -static)
    get_filename_component(kuon_toolchain_bin "${CMAKE_CXX_COMPILER}" DIRECTORY)
    add_custom_command(TARGET kuon POST_BUILD
      COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:kuon> -DSEARCH=${kuon_toolchain_bin}
              -P ${CMAKE_SOURCE_DIR}/cmake/copy_runtime_dlls.cmake)
  endif()
endif()
