cmake_minimum_required(VERSION 3.20)
project(simlife_port C)

# SimLife native port (bring-your-own-data: no original assets/code
# are bundled; the user supplies data files from their own copy).
# Portable by construction: the core library is plain C17 with no
# POSIX/Win32/SDL calls; OS-shaped code lives in simlife_platform
# (src/platform.c), whose SDL and Win32 backends are compiled only
# when available.  The headless software-framebuffer backend is
# always available.  Build entry points: CMakePresets.json
# (linux-*, mingw-cross-x64, windows-msvc-*, msys2-ucrt64) and
# cmake/toolchains/*.cmake; exact commands and tested/untested
# status are in notes/windows_build.md (session 6).

set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

# Strict C17 hides POSIX declarations (lstat, readlink, ...) on
# glibc; implicit declarations are errors on GCC 14+.  Define the
# feature macros for every non-Windows target (RC1 fix; c_util.h
# also defines them when included first).
if(NOT WIN32)
  add_compile_definitions(_POSIX_C_SOURCE=200809L _DEFAULT_SOURCE)
endif()

option(SIMLIFE_ENABLE_SDL
       "Use SDL2/SDL3 window backend if found (headless always works)" ON)
option(SIMLIFE_WIN32_SUBSYSTEM
       "Build simlife_port as a Windows GUI-subsystem app (WinMain, no console)"
       OFF)
option(SIMLIFE_STATIC_RUNTIME
       "Static C runtime: MSVC /MT, mingw -static-libgcc"
       OFF)
# User-supplied disc extraction for the data-dependent tests.  Cache
# variable (not just $ENV) so it can be set from a preset or with
# -DSIMLIFE_DISC_DIR=... in PowerShell/MSYS2 without env juggling;
# initialised from the environment for compatibility.
set(SIMLIFE_DISC_DIR "$ENV{SIMLIFE_DISC_DIR}" CACHE PATH
    "Path to user-supplied SimLife disc extraction (tests only)")

# Static runtime must be selected before any target is created.
if(SIMLIFE_STATIC_RUNTIME)
  if(MSVC)
    # CMP0091 is NEW via cmake_minimum_required(3.20).
    set(CMAKE_MSVC_RUNTIME_LIBRARY
        "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  elseif(WIN32 AND CMAKE_C_COMPILER_ID STREQUAL "GNU")
    # mingw: removes libgcc DLL dependency.  libwinpthread may
    # still be a DLL dependency; fully static
    # (-static) is left to the packager, it interacts badly with
    # SDL DLLs.  See notes/windows_build.md.
    add_link_options(-static-libgcc)
  endif()
endif()

# /W4 on MSVC, -Wall -Wextra elsewhere (GCC/Clang/mingw).  Applied
# per-target so a future vendored target can opt out.
function(simlife_warnings target)
  if(MSVC)
    # /utf-8: some headers contain non-ASCII comments; without it
    # MSVC assumes the system code page and may warn/misparse.
    target_compile_options(${target} PRIVATE /W4 /permissive- /utf-8)
    # The shim intentionally implements strcpy/vsprintf-shaped Win16
    # APIs; silence C4996 deprecation noise for those, not real bugs.
    # NOMINMAX/WIN32_LEAN_AND_MEAN: sources also guard these, defining
    # them here covers any future windows.h includer.
    target_compile_definitions(${target} PRIVATE
        _CRT_SECURE_NO_WARNINGS NOMINMAX WIN32_LEAN_AND_MEAN)
  else()
    target_compile_options(${target} PRIVATE
        -Wall -Wextra -Wpedantic)
    # Session 47: -Wshadow on the shipped code (gcc/clang/mingw
    # all support it; src is clean after the session-46 triage
    # renames).  Test targets keep the base set only: shim_test
    # alone has 16 pre-existing shadow locals, and renaming test
    # locals was out of scope.  -Wduplicated-branches is
    # GNU-only (gcc/mingw); clang does not know the option, so
    # gate it by compiler id rather than emitting
    # unknown-warning noise there.
    if(NOT target MATCHES "test")
      target_compile_options(${target} PRIVATE -Wshadow)
      if(CMAKE_C_COMPILER_ID STREQUAL "GNU")
        target_compile_options(${target} PRIVATE
            -Wduplicated-branches)
      endif()
    endif()
  endif()
endfunction()

# --- Lifted simulation core: portable, no OS headers ----------------
add_library(simlife_core
    src/rng.c
    src/sim_init.c
    src/engine.c
    src/file_io.c
    src/data_files.c
    src/game_state_io.c
    src/sim_one.c
    src/sim_two.c
    src/lifemap.c
    src/world.c
    src/daily.c
    src/genome.c
    src/engine_loops.c
    src/dump.c
    src/orig_strings.c
    src/iso9660.c)
target_include_directories(simlife_core PUBLIC src)
simlife_warnings(simlife_core)
if(NOT MSVC)
  target_link_libraries(simlife_core PUBLIC m)
endif()

add_library(win16_shim src/shim/win16_shim.c src/sound.c
    src/midi.c src/synth.c src/menu_model.c src/menu_ui.c src/lifetutor.c
    src/input_handlers.c src/main_loop.c src/ui_windows.c
    src/ui_draw.c src/ui_panels.c src/tile_set.c
    src/census_graph.c src/sound_main.c src/help_viewer.c)
target_include_directories(win16_shim PUBLIC src)
simlife_warnings(win16_shim)

# --- Platform + software renderer -----------------------------------
add_library(simlife_platform
    src/platform.c
    src/player_settings.c
    src/settings_panel.c
    src/first_run.c
    src/render.c
    src/font.c
    src/audio_sdl.c)
target_include_directories(simlife_platform PUBLIC src)
simlife_warnings(simlife_platform)
# platform.c uses c_util path helpers, which route virtual
# disc-image paths (sliso:) to the ISO9660 reader in core.
target_link_libraries(simlife_platform PUBLIC simlife_core)
# Shim UI code uses platform fonts/framebuffer and core data types.
target_link_libraries(win16_shim PUBLIC simlife_platform simlife_core)

# Optional SDL: SDL3 preferred, SDL2 accepted.  QUIET detection only;
# absence is not an error (headless + native Win32 backends remain).
# We link only the SDL library itself, never SDL2main/SDL3main:
# platform.c defines SDL_MAIN_HANDLED and calls SDL_SetMainReady(),
# so our own main()/WinMain stays the entry point on every platform.
if(SIMLIFE_ENABLE_SDL)
  find_package(SDL3 QUIET)
  if(SDL3_FOUND AND TARGET SDL3::SDL3)
    target_link_libraries(simlife_platform PRIVATE SDL3::SDL3)
    target_compile_definitions(simlife_platform
        PRIVATE SIMLIFE_HAVE_SDL=1 SIMLIFE_SDL_MAJOR=3)
    message(STATUS "simlife: SDL3 found, SDL window backend enabled")
  else()
    find_package(SDL2 QUIET)
    if(SDL2_FOUND AND TARGET SDL2::SDL2)
      target_link_libraries(simlife_platform PRIVATE SDL2::SDL2)
      target_compile_definitions(simlife_platform
          PRIVATE SIMLIFE_HAVE_SDL=1 SIMLIFE_SDL_MAJOR=2)
      message(STATUS "simlife: SDL2 found, SDL window backend enabled")
    elseif(SDL2_FOUND AND SDL2_LIBRARIES)
      # Older SDL2 CMake configs export variables, not the
      # SDL2::SDL2 imported target.  platform.c includes <SDL.h>,
      # so the include dirs must point at .../include/SDL2.
      target_include_directories(simlife_platform
          PRIVATE ${SDL2_INCLUDE_DIRS})
      target_link_libraries(simlife_platform PRIVATE ${SDL2_LIBRARIES})
      target_compile_definitions(simlife_platform
          PRIVATE SIMLIFE_HAVE_SDL=1 SIMLIFE_SDL_MAJOR=2)
      message(STATUS
        "simlife: SDL2 found (variable-style config), SDL backend on")
    elseif(NOT CMAKE_CROSSCOMPILING)
      # Last resort: pkg-config (some distro SDL2 installs).
      # Never when cross-compiling: pkg-config happily reports the
      # HOST SDL2 (/usr/include, host .so/.a), which breaks the
      # target build with host-header errors (verified session 6
      # mingw cross build).  Cross SDL must come via a target
      # CMAKE_PREFIX_PATH + find_package above.
      find_package(PkgConfig QUIET)
      if(PkgConfig_FOUND)
        pkg_check_modules(SIMLIFE_SDL2 QUIET IMPORTED_TARGET sdl2)
      endif()
      if(TARGET PkgConfig::SIMLIFE_SDL2)
        target_link_libraries(simlife_platform
            PRIVATE PkgConfig::SIMLIFE_SDL2)
        target_compile_definitions(simlife_platform
            PRIVATE SIMLIFE_HAVE_SDL=1 SIMLIFE_SDL_MAJOR=2)
        message(STATUS
          "simlife: SDL2 found via pkg-config, SDL backend on")
      else()
        message(STATUS
          "simlife: no SDL2/SDL3 found, headless backend only "
          "(native Win32 backend still applies on Windows)")
      endif()
    else()
      message(STATUS
        "simlife: cross-compiling, no target SDL2/SDL3 found, "
        "headless + native Win32 backends only")
    endif()
  endif()
endif()

# sleep (platform.c): on mingw this needs
# winpthread, which CMake's Threads module wires up; on MSVC/glibc
# it is effectively a no-op.  Without this, mingw links can fail
# with undefined pthread references depending on the GCC build.
find_package(Threads REQUIRED)
target_link_libraries(simlife_platform PRIVATE Threads::Threads)

# Native Win32 backend (src/platform.c, _WIN32-guarded) needs
# user32 (window/message loop) and gdi32 (DIB/StretchBlt present).
# UNICODE/_UNICODE: the backend uses explicit W APIs and wide
# strings; without these, resource macros like IDC_ARROW expand to
# LPSTR and LoadCursorW fails to compile (found by the session-6
# mingw cross build, platform.c:419; MSVC/CMake does not define
# UNICODE by default either, unlike the VS project template).
if(WIN32)
  target_link_libraries(simlife_platform PRIVATE user32 gdi32)
  target_compile_definitions(simlife_platform PRIVATE UNICODE _UNICODE)
endif()

# --- Executable ------------------------------------------------------
# Console subsystem by default even on Windows, so --help and
# --headless-smoke print somewhere; SIMLIFE_WIN32_SUBSYSTEM=ON
# switches to a GUI-subsystem WinMain entry (src/main.c).
if(WIN32 AND SIMLIFE_WIN32_SUBSYSTEM)
  add_executable(simlife_port WIN32 src/main.c)
  target_compile_definitions(simlife_port PRIVATE SIMLIFE_WIN32_SUBSYSTEM=1)
else()
  add_executable(simlife_port src/main.c)
endif()
target_link_libraries(simlife_port PRIVATE simlife_core simlife_platform win16_shim)
if(WIN32)
  # CommandLineToArgvW for UTF-8 argv conversion in main.c (RC1).
  target_link_libraries(simlife_port PRIVATE shell32)
endif()
simlife_warnings(simlife_port)

if(WIN32 AND NOT CMAKE_CROSSCOMPILING
   AND CMAKE_VERSION VERSION_GREATER_EQUAL 3.21)
  # Also copy non-system runtime DLLs (SDL2/SDL3, mingw runtime if
  # not statically linked) next to the exe on install.  System DLLs
  # (user32/gdi32/kernel32/...) are excluded by the regexes; the
  # MSVC runtime is handled by the redistributable or /MT instead.
  install(TARGETS simlife_port
      RUNTIME_DEPENDENCIES
        PRE_EXCLUDE_REGEXES "api-ms-.*" "ext-ms-.*"
        POST_EXCLUDE_REGEXES ".*[\\\\/][Ww]indows[\\\\/].*"
      RUNTIME DESTINATION bin)
else()
  install(TARGETS simlife_port RUNTIME DESTINATION bin)
endif()

# --- Tests -----------------------------------------------------------
include(CTest)
if(BUILD_TESTING)
  add_executable(simlife_tests tests/test_main.c)
  target_link_libraries(simlife_tests PRIVATE simlife_core)
  simlife_warnings(simlife_tests)
  add_test(NAME simlife_tests COMMAND simlife_tests)

  add_executable(engine_test tests/engine_test.c)
  target_link_libraries(engine_test PRIVATE simlife_core)
  simlife_warnings(engine_test)
  add_test(NAME engine_test COMMAND engine_test)

  add_executable(shim_test tests/shim_test.c)
  target_link_libraries(shim_test PRIVATE win16_shim)
  simlife_warnings(shim_test)
  add_test(NAME shim_test COMMAND shim_test)

  add_executable(engine_loops_test tests/engine_loops_test.c)
  target_link_libraries(engine_loops_test PRIVATE simlife_core)
  simlife_warnings(engine_loops_test)
  add_test(NAME engine_loops_test COMMAND engine_loops_test)

  add_executable(world_test tests/world_test.c)
  target_link_libraries(world_test PRIVATE simlife_core)
  simlife_warnings(world_test)
  if(SIMLIFE_DISC_DIR)
    add_test(NAME world_test COMMAND world_test ${SIMLIFE_DISC_DIR})
  else()
    add_test(NAME world_test COMMAND world_test)
  endif()

  add_executable(platform_test tests/platform_test.c)
  target_link_libraries(platform_test PRIVATE simlife_platform simlife_core)
  simlife_warnings(platform_test)
  add_test(NAME platform_test COMMAND platform_test)

  # data_files_test needs a user-supplied disc extraction path; build it
  # with the other tests, register with CTest only when SIMLIFE_DISC_DIR
  # (cache var or env at first configure) is provided.
  add_executable(data_files_test tests/data_files_test.c)
  target_link_libraries(data_files_test PRIVATE simlife_core)
  simlife_warnings(data_files_test)
  if(SIMLIFE_DISC_DIR)
    add_test(NAME data_files_test COMMAND data_files_test ${SIMLIFE_DISC_DIR})
  endif()

  # Session-7 expansion: SDL audio sink, MIDI parse, menu model,
  # LIFETUTOR state machine.  Optional argv = disc SIMLIFE dir
  # (WINGALF + SOUND) for user-data validation, like world_test.
  add_executable(expansion_test tests/expansion_test.c)
  target_link_libraries(expansion_test
      PRIVATE simlife_platform win16_shim simlife_core)
  simlife_warnings(expansion_test)
  if(SIMLIFE_DISC_DIR)
    add_test(NAME expansion_test
             COMMAND expansion_test ${SIMLIFE_DISC_DIR})
  else()
    add_test(NAME expansion_test COMMAND expansion_test)
  endif()

  # Session-9 slice D: BioLab/SpeciesLab/census panels, graphs,
  # edit tiles/tools.  Optional argv = disc SIMLIFE dir.
  add_executable(ui_panels_test tests/ui_panels_test.c)
  target_link_libraries(ui_panels_test
      PRIVATE win16_shim simlife_platform)
  simlife_warnings(ui_panels_test)
  if(SIMLIFE_DISC_DIR)
    add_test(NAME ui_panels_test COMMAND ui_panels_test ${SIMLIFE_DISC_DIR})
  else()
    add_test(NAME ui_panels_test COMMAND ui_panels_test)
  endif()

  add_executable(save_test tests/save_test.c)
  target_link_libraries(save_test PRIVATE simlife_core)
  simlife_warnings(save_test)
  if(SIMLIFE_DISC_DIR)
    add_test(NAME save_test COMMAND save_test ${SIMLIFE_DISC_DIR})
  else()
    add_test(NAME save_test COMMAND save_test)
  endif()
endif()

# Session-8 slice C: menus/tutor/audio wired into the main loop
# (src/main_loop.h) + MIDI note-event PCM rendering.  Optional
# argv = disc SIMLIFE dir, like expansion_test.  Quarantined
# 2026-12-13 (segfault), reinstated session 9 in C17; root causes
# and test fixes in notes/session9_quarantine.md.
if(BUILD_TESTING)
  add_executable(mainloop8_test tests/mainloop8_test.c)
  target_link_libraries(mainloop8_test
      PRIVATE win16_shim simlife_platform simlife_core)
  simlife_warnings(mainloop8_test)
  if(SIMLIFE_DISC_DIR)
    add_test(NAME mainloop8_test
             COMMAND mainloop8_test ${SIMLIFE_DISC_DIR})
  else()
    add_test(NAME mainloop8_test COMMAND mainloop8_test)
  endif()
endif()

# Session-8 slice D: UI drawing layer (src/ui_draw.h).  Optional
# argv = disc SIMLIFE dir for user-data validation.  Quarantined
# 2026-12-13, reinstated session 9 in C17 (see above).
if(BUILD_TESTING)
  add_executable(ui8_test tests/ui8_test.c)
  target_link_libraries(ui8_test
      PRIVATE win16_shim simlife_platform simlife_core)
  simlife_warnings(ui8_test)
  if(SIMLIFE_DISC_DIR)
    add_test(NAME ui8_test COMMAND ui8_test ${SIMLIFE_DISC_DIR})
  else()
    add_test(NAME ui8_test COMMAND ui8_test)
  endif()
endif()

# Session-9 slice C: crater/menu disaster bodies, autospeciated
# save append, menu/tutor/audio main-loop checks.
if(BUILD_TESTING)
  add_executable(session9c_test tests/session9c_test.c)
  target_link_libraries(session9c_test
      PRIVATE win16_shim simlife_platform simlife_core)
  simlife_warnings(session9c_test)
  if(SIMLIFE_DISC_DIR)
    add_test(NAME session9c_test
             COMMAND session9c_test ${SIMLIFE_DISC_DIR})
  else()
    add_test(NAME session9c_test COMMAND session9c_test)
  endif()
endif()

# Session 10: tile-set decode, census overlays/graphs, daily hooks,
# panel wiring into main.  Optional argv = disc dir where noted.
if(BUILD_TESTING)
  add_executable(tile_set_test tests/tile_set_test.c)
  target_link_libraries(tile_set_test
      PRIVATE win16_shim simlife_platform simlife_core)
  simlife_warnings(tile_set_test)
  if(SIMLIFE_DISC_DIR)
    add_test(NAME tile_set_test COMMAND tile_set_test ${SIMLIFE_DISC_DIR})
  else()
    add_test(NAME tile_set_test COMMAND tile_set_test)
  endif()

  add_executable(census_graph_test tests/census_graph_test.c)
  target_link_libraries(census_graph_test
      PRIVATE win16_shim simlife_platform)
  simlife_warnings(census_graph_test)
  if(SIMLIFE_DISC_DIR)
    add_test(NAME census_graph_test
             COMMAND census_graph_test ${SIMLIFE_DISC_DIR})
  else()
    add_test(NAME census_graph_test COMMAND census_graph_test)
  endif()

  add_executable(session10_daily_test tests/session10_daily_test.c)
  target_link_libraries(session10_daily_test PRIVATE simlife_core)
  simlife_warnings(session10_daily_test)
  if(SIMLIFE_DISC_DIR)
    add_test(NAME session10_daily_test
             COMMAND session10_daily_test ${SIMLIFE_DISC_DIR})
  else()
    add_test(NAME session10_daily_test COMMAND session10_daily_test)
  endif()

  add_executable(session10_main_test tests/session10_main_test.c)
  target_link_libraries(session10_main_test
      PRIVATE win16_shim simlife_platform simlife_core)
  simlife_warnings(session10_main_test)
  if(SIMLIFE_DISC_DIR)
    add_test(NAME session10_main_test
             COMMAND session10_main_test ${SIMLIFE_DISC_DIR})
  else()
    add_test(NAME session10_main_test COMMAND session10_main_test)
  endif()
endif()

# Session 11 slice C: deterministic GM-family MIDI synth + SFX
# playback path (src/synth.*, src/sound.*).  Optional argv = disc
# dir for rendering the 8 SOUND/*.MID + WINGALF SFX ids.
if(BUILD_TESTING)
  add_executable(synth_test tests/synth_test.c)
  target_link_libraries(synth_test
      PRIVATE win16_shim simlife_platform simlife_core)
  simlife_warnings(synth_test)
  if(SIMLIFE_DISC_DIR)
    add_test(NAME synth_test COMMAND synth_test ${SIMLIFE_DISC_DIR})
  else()
    add_test(NAME synth_test COMMAND synth_test)
  endif()
endif()

# Headless sound dump CLI (session 11): render a user-supplied .MID
# or WINGALF SFX id to a WAV file + print stats/checksums.  Writes
# only where the user points it; no audio data in the repo.
add_executable(sound_dump tools/sound_dump.c)
target_link_libraries(sound_dump
    PRIVATE win16_shim simlife_platform simlife_core)
simlife_warnings(sound_dump)

# Session 11 slice A: census live slots + _Proc* + biomass.
if(BUILD_TESTING)
  add_executable(session11_census_test tests/session11_census_test.c)
  target_link_libraries(session11_census_test
      PRIVATE win16_shim simlife_platform simlife_core)
  simlife_warnings(session11_census_test)
  if(SIMLIFE_DISC_DIR)
    add_test(NAME session11_census_test
             COMMAND session11_census_test ${SIMLIFE_DISC_DIR})
  else()
    add_test(NAME session11_census_test COMMAND session11_census_test)
  endif()
endif()

# Session 11 slice B: BioLab genome editing + daily owner hooks.
if(BUILD_TESTING)
  add_executable(session11_biolab_test tests/session11_biolab_test.c)
  target_link_libraries(session11_biolab_test
      PRIVATE win16_shim simlife_platform simlife_core)
  simlife_warnings(session11_biolab_test)
  if(SIMLIFE_DISC_DIR)
    add_test(NAME session11_biolab_test
             COMMAND session11_biolab_test ${SIMLIFE_DISC_DIR})
  else()
    add_test(NAME session11_biolab_test COMMAND session11_biolab_test)
  endif()
endif()

# Session 11 slice D: expansion (perf fast paths, save round-trip
# fixes, panel layout).  Optional argv = disc SIMLIFE dir.
if(BUILD_TESTING)
  add_executable(session11_expansion_test
      tests/session11_expansion_test.c)
  target_link_libraries(session11_expansion_test
      PRIVATE win16_shim simlife_platform simlife_core)
  simlife_warnings(session11_expansion_test)
  if(SIMLIFE_DISC_DIR)
    add_test(NAME session11_expansion_test
             COMMAND session11_expansion_test ${SIMLIFE_DISC_DIR})
  else()
    add_test(NAME session11_expansion_test
             COMMAND session11_expansion_test)
  endif()
endif()

# Session 12 tests (census wiring, world initialize, data-log
# dump format, sound main-loop adoption).
if(BUILD_TESTING)
  foreach(t session12_census_test session12_dump_test
            session12_sound_test)
    add_executable(${t} tests/${t}.c)
    target_link_libraries(${t}
        PRIVATE win16_shim simlife_platform simlife_core)
    simlife_warnings(${t})
    if(SIMLIFE_DISC_DIR)
      add_test(NAME ${t} COMMAND ${t} ${SIMLIFE_DISC_DIR})
    else()
      add_test(NAME ${t} COMMAND ${t})
    endif()
  endforeach()
  add_executable(session12_world_test tests/session12_world_test.c)
  target_link_libraries(session12_world_test PRIVATE simlife_core)
  simlife_warnings(session12_world_test)
  if(SIMLIFE_DISC_DIR)
    add_test(NAME session12_world_test
             COMMAND session12_world_test ${SIMLIFE_DISC_DIR})
  else()
    add_test(NAME session12_world_test
             COMMAND session12_world_test)
  endif()
endif()

# Session-15: WinHelp |TOPIC body grammar (argv[1] = disc dir).
if(BUILD_TESTING)
  add_executable(session15_help_test tests/session15_help_test.c)
  target_link_libraries(session15_help_test PRIVATE win16_shim)
  simlife_warnings(session15_help_test)
  if(SIMLIFE_DISC_DIR)
    add_test(NAME session15_help_test
             COMMAND session15_help_test ${SIMLIFE_DISC_DIR})
  else()
    add_test(NAME session15_help_test COMMAND session15_help_test)
  endif()
endif()

# Session-16 bughunts: regression tests (synthetic fixtures only).
if(BUILD_TESTING)
  add_executable(session16_bughunt_test tests/session16_bughunt_test.c)
  target_link_libraries(session16_bughunt_test
      PRIVATE win16_shim simlife_platform simlife_core)
  simlife_warnings(session16_bughunt_test)
  add_test(NAME session16_bughunt_test COMMAND session16_bughunt_test)
endif()

# Session-17 bughunts: regression tests (synthetic fixtures only).
if(BUILD_TESTING)
  add_executable(session17_bughunt_test tests/session17_bughunt_test.c)
  target_link_libraries(session17_bughunt_test
      PRIVATE win16_shim simlife_platform simlife_core)
  simlife_warnings(session17_bughunt_test)
  add_test(NAME session17_bughunt_test COMMAND session17_bughunt_test)
endif()

# Session 18: menu-bar UI / accelerators (+ later items).
if(BUILD_TESTING)
  add_executable(session18_test tests/session18_test.c)
  target_link_libraries(session18_test
      PRIVATE win16_shim simlife_platform simlife_core)
  simlife_warnings(session18_test)
  if(SIMLIFE_DISC_DIR)
    add_test(NAME session18_test COMMAND session18_test ${SIMLIFE_DISC_DIR})
  else()
    add_test(NAME session18_test COMMAND session18_test)
  endif()
endif()

# ISO9660/BIN-CUE disc-image reader (RC1 follow-up): synthetic
# images only, no disc data needed.
if(BUILD_TESTING)
  add_executable(iso9660_test tests/iso9660_test.c)
  target_link_libraries(iso9660_test PRIVATE simlife_core)
  simlife_warnings(iso9660_test)
  add_test(NAME iso9660_test COMMAND iso9660_test)
endif()

# Session-19 bughunt 1: long-run soak invariants.  ctest mode is
# short (256 ticks/world); the 100k-tick soak is gated behind
# SIMLIFE_SOAK_* environment variables (see the test header).
if(BUILD_TESTING)
  add_executable(session19_soak_test tests/session19_soak_test.c)
  target_link_libraries(session19_soak_test PRIVATE simlife_core)
  simlife_warnings(session19_soak_test)
  if(SIMLIFE_DISC_DIR)
    add_test(NAME session19_soak_test
             COMMAND session19_soak_test ${SIMLIFE_DISC_DIR})
  else()
    add_test(NAME session19_soak_test COMMAND session19_soak_test)
  endif()
endif()

# Session-19 bughunt 2: save/load trajectory identity.  ctest mode
# is short; the full hunt is gated behind SIMLIFE_SAVELOAD_LONG.
if(BUILD_TESTING)
  add_executable(session19_saveload_test tests/session19_saveload_test.c)
  target_link_libraries(session19_saveload_test PRIVATE simlife_core)
  simlife_warnings(session19_saveload_test)
  if(SIMLIFE_DISC_DIR)
    add_test(NAME session19_saveload_test
             COMMAND session19_saveload_test ${SIMLIFE_DISC_DIR})
  else()
    add_test(NAME session19_saveload_test COMMAND session19_saveload_test)
  endif()
endif()

# Session-19 bughunt 3: seeded random UI state-machine fuzzing.
# ctest mode is short (3 seeds x 4000 events); the long hunt is
# gated behind SIMLIFE_UI_FUZZ_* environment variables.
if(BUILD_TESTING)
  add_executable(session19_uifuzz_test tests/session19_uifuzz_test.c)
  target_link_libraries(session19_uifuzz_test
      PRIVATE win16_shim simlife_platform simlife_core)
  simlife_warnings(session19_uifuzz_test)
  if(SIMLIFE_DISC_DIR)
    add_test(NAME session19_uifuzz_test
             COMMAND session19_uifuzz_test ${SIMLIFE_DISC_DIR})
  else()
    add_test(NAME session19_uifuzz_test COMMAND session19_uifuzz_test)
  endif()
endif()

# Session-19 bughunt 5: audio path (SMF/synth mutations, WINGALF
# SFX decode, gate/limiter/cycle/config/player).  ctest mode is
# short; the long hunt is gated behind SIMLIFE_AUDIO_LONG.
if(BUILD_TESTING)
  add_executable(session19_audio_test tests/session19_audio_test.c)
  target_link_libraries(session19_audio_test
      PRIVATE win16_shim simlife_platform simlife_core)
  simlife_warnings(session19_audio_test)
  if(SIMLIFE_DISC_DIR)
    add_test(NAME session19_audio_test
             COMMAND session19_audio_test ${SIMLIFE_DISC_DIR})
  else()
    add_test(NAME session19_audio_test COMMAND session19_audio_test)
  endif()
  set_tests_properties(session19_audio_test PROPERTIES TIMEOUT 300)
  add_executable(session19_bughunt6_test tests/session19_bughunt6_test.c)
  target_link_libraries(session19_bughunt6_test
      PRIVATE win16_shim simlife_platform simlife_core)
  simlife_warnings(session19_bughunt6_test)
  add_test(NAME session19_bughunt6_test COMMAND session19_bughunt6_test)
endif()

# Session-21 sweep 1: behavioural/property (metamorphic) sweep.
# ctest mode is short; SIMLIFE_SWEEP1_LONG=1 raises counts.
if(BUILD_TESTING)
  add_executable(session21_sweep1_test tests/session21_sweep1_test.c)
  target_link_libraries(session21_sweep1_test
      PRIVATE win16_shim simlife_platform simlife_core)
  simlife_warnings(session21_sweep1_test)
  if(SIMLIFE_DISC_DIR)
    add_test(NAME session21_sweep1_test
             COMMAND session21_sweep1_test ${SIMLIFE_DISC_DIR})
  else()
    add_test(NAME session21_sweep1_test COMMAND session21_sweep1_test)
  endif()
  set_tests_properties(session21_sweep1_test PROPERTIES TIMEOUT 300)
  add_executable(session21_sweep2_test tests/session21_sweep2_test.c)
  target_link_libraries(session21_sweep2_test
      PRIVATE win16_shim simlife_platform simlife_core)
  simlife_warnings(session21_sweep2_test)
  if(SIMLIFE_DISC_DIR)
    add_test(NAME session21_sweep2_test
             COMMAND session21_sweep2_test ${SIMLIFE_DISC_DIR})
  else()
    add_test(NAME session21_sweep2_test COMMAND session21_sweep2_test)
  endif()
  set_tests_properties(session21_sweep2_test PROPERTIES TIMEOUT 300)
  add_executable(session21_sweep3_test tests/session21_sweep3_test.c)
  target_link_libraries(session21_sweep3_test
      PRIVATE win16_shim simlife_platform simlife_core)
  simlife_warnings(session21_sweep3_test)
  if(SIMLIFE_DISC_DIR)
    add_test(NAME session21_sweep3_test
             COMMAND session21_sweep3_test ${SIMLIFE_DISC_DIR})
  else()
    add_test(NAME session21_sweep3_test COMMAND session21_sweep3_test)
  endif()
  set_tests_properties(session21_sweep3_test PROPERTIES TIMEOUT 300)
  add_executable(session21_sweep4_test tests/session21_sweep4_test.c)
  target_link_libraries(session21_sweep4_test
      PRIVATE win16_shim simlife_platform simlife_core)
  simlife_warnings(session21_sweep4_test)
  if(SIMLIFE_DISC_DIR)
    add_test(NAME session21_sweep4_test
             COMMAND session21_sweep4_test ${SIMLIFE_DISC_DIR})
  else()
    add_test(NAME session21_sweep4_test COMMAND session21_sweep4_test)
  endif()
  set_tests_properties(session21_sweep4_test PROPERTIES TIMEOUT 300)
  add_executable(session21_sweep5_test tests/session21_sweep5_test.c)
  target_link_libraries(session21_sweep5_test
      PRIVATE win16_shim simlife_platform simlife_core)
  simlife_warnings(session21_sweep5_test)
  if(SIMLIFE_DISC_DIR)
    add_test(NAME session21_sweep5_test
             COMMAND session21_sweep5_test ${SIMLIFE_DISC_DIR})
  else()
    add_test(NAME session21_sweep5_test COMMAND session21_sweep5_test)
  endif()
  set_tests_properties(session21_sweep5_test PROPERTIES TIMEOUT 300)
  add_executable(session22_save_interchange_test
      tests/session22_save_interchange_test.c)
  target_link_libraries(session22_save_interchange_test
      PRIVATE simlife_core)
  simlife_warnings(session22_save_interchange_test)
  if(SIMLIFE_DISC_DIR)
    add_test(NAME session22_save_interchange_test
             COMMAND session22_save_interchange_test ${SIMLIFE_DISC_DIR})
  else()
    add_test(NAME session22_save_interchange_test
             COMMAND session22_save_interchange_test)
  endif()
  set_tests_properties(session22_save_interchange_test
      PROPERTIES TIMEOUT 300)
  add_executable(session22_szdd_test tests/session22_szdd_test.c)
  target_link_libraries(session22_szdd_test PRIVATE simlife_core)
  simlife_warnings(session22_szdd_test)
  add_test(NAME session22_szdd_test COMMAND session22_szdd_test)
  set_tests_properties(session22_szdd_test PROPERTIES TIMEOUT 60)
endif()

# Session-23 item 4: structure-aware/stateful fuzzing (synthetic
# extreme worlds/species via port writers + long MainLoop event
# sequences with save/load probes).  ctest mode is short; the long
# campaign is gated behind SIMLIFE_S23_* environment variables.
if(BUILD_TESTING)
  add_executable(session23_item4_fuzz_test
      tests/session23_item4_fuzz_test.c)
  target_link_libraries(session23_item4_fuzz_test
      PRIVATE win16_shim simlife_platform simlife_core)
  simlife_warnings(session23_item4_fuzz_test)
  add_test(NAME session23_item4_fuzz_test
           COMMAND session23_item4_fuzz_test)
  set_tests_properties(session23_item4_fuzz_test PROPERTIES TIMEOUT 300)
endif()

# Session-23 item 5: whole-body lift audit remainder
# (SpeciesLab/BiologyLab procs, gene mapping, kill/free,
# sound trigger table).  Disc checks run when available.
if(BUILD_TESTING)
  add_executable(session23_item5_audit_test
      tests/session23_item5_audit_test.c)
  target_link_libraries(session23_item5_audit_test
      PRIVATE win16_shim simlife_platform simlife_core)
  simlife_warnings(session23_item5_audit_test)
  if(SIMLIFE_DISC_DIR)
    add_test(NAME session23_item5_audit_test
             COMMAND session23_item5_audit_test ${SIMLIFE_DISC_DIR})
  else()
    add_test(NAME session23_item5_audit_test
             COMMAND session23_item5_audit_test)
  endif()
  set_tests_properties(session23_item5_audit_test
      PROPERTIES TIMEOUT 300)
endif()

# Session-23 item 6: cross-version + edited/created-species soaks.
# Synthetic by default; disc checks when available; the long
# 100k-tick campaign is env-gated (SIMLIFE_S23I6_TICKS) and takes an
# optional second argument: a cross-version data root (DOS pressing
# extracted locally, verification only, never committed).
if(BUILD_TESTING)
  add_executable(session23_item6_soak_test
      tests/session23_item6_soak_test.c)
  target_link_libraries(session23_item6_soak_test
      PRIVATE simlife_core)
  simlife_warnings(session23_item6_soak_test)
  if(SIMLIFE_DISC_DIR)
    add_test(NAME session23_item6_soak_test
             COMMAND session23_item6_soak_test ${SIMLIFE_DISC_DIR})
  else()
    add_test(NAME session23_item6_soak_test
             COMMAND session23_item6_soak_test)
  endif()
  set_tests_properties(session23_item6_soak_test
      PROPERTIES TIMEOUT 300)
endif()

# Session-23 item 7: fault injection (disk-full, read-only and
# vanishing save folders, /dev/full, truncated ISO/FAT/SZDD).
# Synthetic only, no disc data.
if(BUILD_TESTING)
  add_executable(session23_item7_faults_test
      tests/session23_item7_faults_test.c)
  target_link_libraries(session23_item7_faults_test
      PRIVATE win16_shim simlife_platform simlife_core)
  simlife_warnings(session23_item7_faults_test)
  add_test(NAME session23_item7_faults_test
           COMMAND session23_item7_faults_test)
  set_tests_properties(session23_item7_faults_test
      PROPERTIES TIMEOUT 120)
endif()

# Session-23 item 8: tooling sweep (valgrind/cppcheck/CodeQL/
# clang analyzer/32-bit/locale+timezone matrix).  Synthetic
# regressions for the two bugs it proved: locale-dependent
# ctype case folding and uninitialised GameInputHandler fields.
if(BUILD_TESTING)
  add_executable(session23_item8_tooling_test
      tests/session23_item8_tooling_test.c)
  target_link_libraries(session23_item8_tooling_test
      PRIVATE win16_shim simlife_platform simlife_core)
  simlife_warnings(session23_item8_tooling_test)
  add_test(NAME session23_item8_tooling_test
           COMMAND session23_item8_tooling_test)
  set_tests_properties(session23_item8_tooling_test
      PROPERTIES TIMEOUT 60)
endif()

# Session 24: readable-text regressions (embedded fallback font,
# modal title/body/button labels, shim mixed-case glyphs).
if(BUILD_TESTING)
  add_executable(session24_readable_test
      tests/session24_readable_test.c)
  target_link_libraries(session24_readable_test
      PRIVATE win16_shim simlife_platform simlife_core)
  simlife_warnings(session24_readable_test)
  add_test(NAME session24_readable_test
           COMMAND session24_readable_test)
  set_tests_properties(session24_readable_test
      PROPERTIES TIMEOUT 60)
endif()

# Session 25: main-screen visual regressions (always-visible menu
# bar, composite offset, terrain palette, map-cell bounds).
if(BUILD_TESTING)
  add_executable(session25_main_screen_test
      tests/session25_main_screen_test.c)
  target_link_libraries(session25_main_screen_test
      PRIVATE win16_shim simlife_platform simlife_core)
  simlife_warnings(session25_main_screen_test)
  add_test(NAME session25_main_screen_test
           COMMAND session25_main_screen_test)
  set_tests_properties(session25_main_screen_test
      PROPERTIES TIMEOUT 60)
endif()

# Session 26: interface audit regressions (bitmap pair order,
# override plumbing).
if(BUILD_TESTING)
  add_executable(session26_interface_test
      tests/session26_interface_test.c)
  target_link_libraries(session26_interface_test
      PRIVATE win16_shim simlife_platform simlife_core)
  simlife_warnings(session26_interface_test)
  add_test(NAME session26_interface_test
           COMMAND session26_interface_test)
  set_tests_properties(session26_interface_test
      PROPERTIES TIMEOUT 60)
endif()

# Session 27: bug-hunt regressions (clusters A-G).
if(BUILD_TESTING)
  add_executable(session27_bughunt_test
      tests/session27_bughunt_test.c)
  target_link_libraries(session27_bughunt_test
      PRIVATE win16_shim simlife_platform simlife_core)
  simlife_warnings(session27_bughunt_test)
  add_test(NAME session27_bughunt_test
           COMMAND session27_bughunt_test)
  set_tests_properties(session27_bughunt_test
      PROPERTIES TIMEOUT 60)
endif()

# Session 28 item 1: GUI journey fuzzing (world-backed random
# click/key sequences across all GUI surfaces; ctest mode short,
# long campaign env-gated SIMLIFE_S28_*; disc arg rotates the six
# shipped GAMES worlds and enables real save/reload probes).
if(BUILD_TESTING)
  add_executable(session28_journey_test
      tests/session28_journey_test.c)
  target_link_libraries(session28_journey_test
      PRIVATE win16_shim simlife_platform simlife_core)
  simlife_warnings(session28_journey_test)
  if(SIMLIFE_DISC_DIR)
    add_test(NAME session28_journey_test
             COMMAND session28_journey_test ${SIMLIFE_DISC_DIR})
  else()
    add_test(NAME session28_journey_test
             COMMAND session28_journey_test)
  endif()
  set_tests_properties(session28_journey_test PROPERTIES TIMEOUT 300)
endif()

# Session 28 item 2: deferred features (Data Log dialog,
# BioLab load/save/delete, Save As editor logic, edit
# scroll/center/follow, EXE cursors, hold-repeat, GenePool).
if(BUILD_TESTING)
  add_executable(session28_item2_test
      tests/session28_item2_test.c)
  target_link_libraries(session28_item2_test
      PRIVATE win16_shim simlife_platform simlife_core)
  simlife_warnings(session28_item2_test)
  if(SIMLIFE_DISC_DIR)
    add_test(NAME session28_item2_test
             COMMAND session28_item2_test ${SIMLIFE_DISC_DIR})
  else()
    add_test(NAME session28_item2_test
             COMMAND session28_item2_test)
  endif()
  set_tests_properties(session28_item2_test PROPERTIES TIMEOUT 120)
endif()

# Session 28 item 3: metamorphic testing (same world via
# different paths must agree: GUI vs direct vs file/record,
# populate/kill vs load, climate/physics, SpeciesLab/genome/
# BioLab, rename/save-as/load, Data Log options, edit paint,
# disasters, speed/timer, SZDD/folder/ISO/floppy edited saves).
if(BUILD_TESTING)
  add_executable(session28_item3_test
      tests/session28_item3_test.c)
  target_link_libraries(session28_item3_test
      PRIVATE win16_shim simlife_platform simlife_core)
  simlife_warnings(session28_item3_test)
  if(SIMLIFE_DISC_DIR)
    add_test(NAME session28_item3_test
             COMMAND session28_item3_test ${SIMLIFE_DISC_DIR})
  else()
    add_test(NAME session28_item3_test
             COMMAND session28_item3_test)
  endif()
  set_tests_properties(session28_item3_test PROPERTIES TIMEOUT 300)
endif()

# Session 28 item 4: original-evidence sweep regressions
# (gDefs, scenario resources, help-text popup, part pictures,
# NE icon decode).
if(BUILD_TESTING)
  add_executable(session28_item4_test
      tests/session28_item4_test.c)
  target_link_libraries(session28_item4_test
      PRIVATE win16_shim simlife_platform simlife_core)
  simlife_warnings(session28_item4_test)
  if(SIMLIFE_DISC_DIR)
    add_test(NAME session28_item4_test
             COMMAND session28_item4_test ${SIMLIFE_DISC_DIR})
  else()
    add_test(NAME session28_item4_test
             COMMAND session28_item4_test)
  endif()
  set_tests_properties(session28_item4_test PROPERTIES TIMEOUT 300)
endif()

# Session 28 item 5: adversarial save/edit round-trips (all six
# disc worlds x every species, cancel/switch/save-fail/overwrite/
# backup/corruption arms).
if(BUILD_TESTING)
  add_executable(session28_item5_test
      tests/session28_item5_test.c)
  target_link_libraries(session28_item5_test
      PRIVATE win16_shim simlife_platform simlife_core)
  simlife_warnings(session28_item5_test)
  if(SIMLIFE_DISC_DIR)
    add_test(NAME session28_item5_test
             COMMAND session28_item5_test ${SIMLIFE_DISC_DIR})
  else()
    add_test(NAME session28_item5_test
             COMMAND session28_item5_test)
  endif()
  set_tests_properties(session28_item5_test PROPERTIES TIMEOUT 600)
endif()

# Session 28 item 6: performance/interaction (frame pacing,
# render cost, input latency proxies, large population,
# resize/letterbox scaling, timer coalescing/starvation,
# present dirty-skip; printed benches + loose budgets).
if(BUILD_TESTING)
  add_executable(session28_item6_test
      tests/session28_item6_test.c)
  target_link_libraries(session28_item6_test
      PRIVATE win16_shim simlife_platform simlife_core)
  simlife_warnings(session28_item6_test)
  if(SIMLIFE_DISC_DIR)
    add_test(NAME session28_item6_test
             COMMAND session28_item6_test ${SIMLIFE_DISC_DIR})
  else()
    add_test(NAME session28_item6_test
             COMMAND session28_item6_test)
  endif()
  set_tests_properties(session28_item6_test PROPERTIES TIMEOUT 300)
endif()

# Session 29 item 4: Build World terrain generation
# (_BuildAWorld chain determinism/params/phases/dialog/save).
if(BUILD_TESTING)
  add_executable(session29_item4_test
      tests/session29_item4_test.c)
  target_link_libraries(session29_item4_test
      PRIVATE win16_shim simlife_platform simlife_core)
  simlife_warnings(session29_item4_test)
  if(SIMLIFE_DISC_DIR)
    add_test(NAME session29_item4_test
             COMMAND session29_item4_test ${SIMLIFE_DISC_DIR})
  else()
    add_test(NAME session29_item4_test
             COMMAND session29_item4_test)
  endif()
  set_tests_properties(session29_item4_test PROPERTIES TIMEOUT 300)
endif()

# Session 29 item 5: evidence remainder wiring (orig strings
# registry, value popups, bitmap overrides, disc counts).
if(BUILD_TESTING)
  add_executable(session29_item5_test
      tests/session29_item5_test.c)
  target_link_libraries(session29_item5_test
      PRIVATE win16_shim simlife_platform simlife_core)
  simlife_warnings(session29_item5_test)
  if(SIMLIFE_DISC_DIR)
    add_test(NAME session29_item5_test
             COMMAND session29_item5_test ${SIMLIFE_DISC_DIR})
  else()
    add_test(NAME session29_item5_test
             COMMAND session29_item5_test)
  endif()
  set_tests_properties(session29_item5_test PROPERTIES TIMEOUT 300)
endif()

# Session 29 item 6: MVB grammar/viewer + Climate layout.
if(BUILD_TESTING)
  add_executable(session29_item6_test
      tests/session29_item6_test.c)
  target_link_libraries(session29_item6_test
      PRIVATE win16_shim simlife_platform simlife_core)
  simlife_warnings(session29_item6_test)
  if(SIMLIFE_DISC_DIR)
    add_test(NAME session29_item6_test
             COMMAND session29_item6_test ${SIMLIFE_DISC_DIR})
  else()
    add_test(NAME session29_item6_test
             COMMAND session29_item6_test)
  endif()
  set_tests_properties(session29_item6_test PROPERTIES TIMEOUT 300)
endif()

# Session 29 item 7: intelligent hunt at session 28-29 seams
# (popup x hold-repeat/snapshot, build fuzz, species file ops,
# GenePool, orig strings, climate pattern, MVB viewer, cursors).
if(BUILD_TESTING)
  add_executable(session29_item7_test
      tests/session29_item7_test.c)
  target_link_libraries(session29_item7_test
      PRIVATE win16_shim simlife_platform simlife_core)
  simlife_warnings(session29_item7_test)
  if(SIMLIFE_DISC_DIR)
    add_test(NAME session29_item7_test
             COMMAND session29_item7_test ${SIMLIFE_DISC_DIR})
  else()
    add_test(NAME session29_item7_test
             COMMAND session29_item7_test)
  endif()
  set_tests_properties(session29_item7_test PROPERTIES TIMEOUT 300)
endif()

# Session 30 item 1: World Building Options panel, Build
# World confirm dialogs, scenario 5 fill-up.
if(BUILD_TESTING)
  add_executable(session30_item1_test
      tests/session30_item1_test.c)
  target_link_libraries(session30_item1_test
      PRIVATE win16_shim simlife_platform simlife_core)
  simlife_warnings(session30_item1_test)
  if(SIMLIFE_DISC_DIR)
    add_test(NAME session30_item1_test
             COMMAND session30_item1_test ${SIMLIFE_DISC_DIR})
  else()
    add_test(NAME session30_item1_test
             COMMAND session30_item1_test)
  endif()
  set_tests_properties(session30_item1_test PROPERTIES TIMEOUT 300)
endif()

# Session 30 item 2: string-triage wiring (rating bands, modal
# text source, wired ptr resolution, checksum).
if(BUILD_TESTING)
  add_executable(session30_item2_test
      tests/session30_item2_test.c)
  target_link_libraries(session30_item2_test
      PRIVATE win16_shim simlife_platform simlife_core)
  simlife_warnings(session30_item2_test)
  if(SIMLIFE_DISC_DIR)
    add_test(NAME session30_item2_test
             COMMAND session30_item2_test ${SIMLIFE_DISC_DIR})
  else()
    add_test(NAME session30_item2_test
             COMMAND session30_item2_test)
  endif()
  set_tests_properties(session30_item2_test PROPERTIES TIMEOUT 300)
endif()

# Session 30 item 3: MVB completion (|MVINDEX directory,
# |CATALOG, |TTLBTREE TOC, macros, MediaView chrome,
# malformed/fuzz, checksum).
if(BUILD_TESTING)
  add_executable(session30_item3_test
      tests/session30_item3_test.c)
  target_link_libraries(session30_item3_test
      PRIVATE win16_shim simlife_platform simlife_core)
  simlife_warnings(session30_item3_test)
  if(SIMLIFE_DISC_DIR)
    add_test(NAME session30_item3_test
             COMMAND session30_item3_test ${SIMLIFE_DISC_DIR})
  else()
    add_test(NAME session30_item3_test
             COMMAND session30_item3_test)
  endif()
  set_tests_properties(session30_item3_test PROPERTIES TIMEOUT 300)
endif()

# Session 30 item 4: intelligent hunt at session 29/30 seams
# (build matrix/cancel/corrupt, modal queue, Climate graph,
# MVB navigation loops, journey fuzz, checksum).
if(BUILD_TESTING)
  add_executable(session30_item4_test
      tests/session30_item4_test.c)
  target_link_libraries(session30_item4_test
      PRIVATE win16_shim simlife_platform simlife_core)
  simlife_warnings(session30_item4_test)
  if(SIMLIFE_DISC_DIR)
    add_test(NAME session30_item4_test
             COMMAND session30_item4_test ${SIMLIFE_DISC_DIR})
  else()
    add_test(NAME session30_item4_test
             COMMAND session30_item4_test)
  endif()
  set_tests_properties(session30_item4_test PROPERTIES TIMEOUT 300)
endif()

# Session 30 item 5: chrome/contact-sheet audit regressions
# (canvas magenta key, no-data panel fallback visibility,
# mortality axis under grid, cursor decode, MVB footer fit).
if(BUILD_TESTING)
  add_executable(session30_item5_test
      tests/session30_item5_test.c)
  target_link_libraries(session30_item5_test
      PRIVATE win16_shim simlife_platform simlife_core)
  simlife_warnings(session30_item5_test)
  if(SIMLIFE_DISC_DIR)
    add_test(NAME session30_item5_test
             COMMAND session30_item5_test ${SIMLIFE_DISC_DIR})
  else()
    add_test(NAME session30_item5_test
             COMMAND session30_item5_test)
  endif()
  set_tests_properties(session30_item5_test PROPERTIES TIMEOUT 300)
endif()

# Session 31: release-readiness regressions.
if(BUILD_TESTING)
  add_executable(session31_release_test
      tests/session31_release_test.c)
  target_link_libraries(session31_release_test
      PRIVATE win16_shim simlife_platform simlife_core)
  simlife_warnings(session31_release_test)
  add_test(NAME session31_release_test
           COMMAND session31_release_test)
  set_tests_properties(session31_release_test PROPERTIES TIMEOUT 300)
endif()

# Session 32: player settings (window size/fullscreen/volume/
# timbre persistence, initial-size precedence, headless
# fullscreen toggle, letterbox at 2x default).
if(BUILD_TESTING)
  add_executable(session32_settings_test
      tests/session32_settings_test.c)
  target_link_libraries(session32_settings_test
      PRIVATE win16_shim simlife_platform simlife_core)
  simlife_warnings(session32_settings_test)
  add_test(NAME session32_settings_test
           COMMAND session32_settings_test)
  set_tests_properties(session32_settings_test PROPERTIES TIMEOUT 300)
endif()

# Session 33: readable map style (terrain-first markers,
# legend, persisted classic/readable choice).
if(BUILD_TESTING)
  add_executable(session33_map_readable_test
      tests/session33_map_readable_test.c)
  target_link_libraries(session33_map_readable_test
      PRIVATE win16_shim simlife_platform simlife_core)
  simlife_warnings(session33_map_readable_test)
  add_test(NAME session33_map_readable_test
           COMMAND session33_map_readable_test)
  set_tests_properties(session33_map_readable_test PROPERTIES TIMEOUT 300)
endif()

# Session 34: in-game Settings panel (F9 discoverable surface
# for the session-32/33 settings).
if(BUILD_TESTING)
  add_executable(session34_settings_panel_test
      tests/session34_settings_panel_test.c)
  target_link_libraries(session34_settings_panel_test
      PRIVATE win16_shim simlife_platform simlife_core)
  simlife_warnings(session34_settings_panel_test)
  add_test(NAME session34_settings_panel_test
           COMMAND session34_settings_panel_test)
  set_tests_properties(session34_settings_panel_test PROPERTIES TIMEOUT 300)
endif()

# Session 35: first-run / no-data onboarding panel + tutor wrap.
if(BUILD_TESTING)
  add_executable(session35_first_run_test
      tests/session35_first_run_test.c)
  target_link_libraries(session35_first_run_test
      PRIVATE win16_shim simlife_platform simlife_core)
  simlife_warnings(session35_first_run_test)
  add_test(NAME session35_first_run_test
           COMMAND session35_first_run_test)
  set_tests_properties(session35_first_run_test PROPERTIES TIMEOUT 300)
endif()

# Session 36: menu-open dropdown + edit-window graphical
# rotation (headless hooks, draw==hit, navy highlight, blue
# edit water).
if(BUILD_TESTING)
  add_executable(session36_menu_edit_test
      tests/session36_menu_edit_test.c)
  target_link_libraries(session36_menu_edit_test
      PRIVATE win16_shim simlife_platform simlife_core)
  simlife_warnings(session36_menu_edit_test)
  add_test(NAME session36_menu_edit_test
           COMMAND session36_menu_edit_test)
  set_tests_properties(session36_menu_edit_test PROPERTIES TIMEOUT 300)
endif()

# Session 37: partial-data notice + edit-window title/legend.
if(BUILD_TESTING)
  add_executable(session37_partial_edit_test
      tests/session37_partial_edit_test.c)
  target_link_libraries(session37_partial_edit_test
      PRIVATE win16_shim simlife_platform simlife_core)
  simlife_warnings(session37_partial_edit_test)
  add_test(NAME session37_partial_edit_test
           COMMAND session37_partial_edit_test)
  set_tests_properties(session37_partial_edit_test PROPERTIES TIMEOUT 300)
endif()

# Session 38: window-scale Settings row + Platform set-size.
if(BUILD_TESTING)
  add_executable(session38_window_scale_test
      tests/session38_window_scale_test.c)
  target_link_libraries(session38_window_scale_test
      PRIVATE win16_shim simlife_platform simlife_core)
  simlife_warnings(session38_window_scale_test)
  add_test(NAME session38_window_scale_test
           COMMAND session38_window_scale_test)
  set_tests_properties(session38_window_scale_test PROPERTIES TIMEOUT 300)
endif()

# Session 39: census-family graphical rotation (panel background
# offset, graph axis labels, Evaluation outlines).
if(BUILD_TESTING)
  add_executable(session39_census_test
      tests/session39_census_test.c)
  target_link_libraries(session39_census_test
      PRIVATE win16_shim simlife_platform simlife_core)
  simlife_warnings(session39_census_test)
  add_test(NAME session39_census_test
           COMMAND session39_census_test)
  set_tests_properties(session39_census_test PROPERTIES TIMEOUT 300)
endif()

# Session 40: Gene Pool trait/species/allele string sources.
if(BUILD_TESTING)
  add_executable(session40_genepool_test
      tests/session40_genepool_test.c)
  target_link_libraries(session40_genepool_test
      PRIVATE win16_shim simlife_platform simlife_core)
  simlife_warnings(session40_genepool_test)
  add_test(NAME session40_genepool_test
           COMMAND session40_genepool_test)
  set_tests_properties(session40_genepool_test PROPERTIES TIMEOUT 300)
endif()

# Session 41: Gene Pool continuous-gene slice graphs.
if(BUILD_TESTING)
  add_executable(session41_genepool_slices_test
      tests/session41_genepool_slices_test.c)
  target_link_libraries(session41_genepool_slices_test
      PRIVATE win16_shim simlife_platform simlife_core)
  simlife_warnings(session41_genepool_slices_test)
  add_test(NAME session41_genepool_slices_test
           COMMAND session41_genepool_slices_test)
  set_tests_properties(session41_genepool_slices_test
      PROPERTIES TIMEOUT 300)
endif()

# Session 42: Attractor population-ring polyline lift.
if(BUILD_TESTING)
  add_executable(session42_attractor_test
      tests/session42_attractor_test.c)
  target_link_libraries(session42_attractor_test
      PRIVATE win16_shim simlife_platform simlife_core)
  simlife_warnings(session42_attractor_test)
  add_test(NAME session42_attractor_test
           COMMAND session42_attractor_test)
  set_tests_properties(session42_attractor_test
      PROPERTIES TIMEOUT 300)
endif()

# Session 43: Mortality/Population grid + All Deaths chart lift.
if(BUILD_TESTING)
  add_executable(session43_mortality_population_test
      tests/session43_mortality_population_test.c)
  target_link_libraries(session43_mortality_population_test
      PRIVATE win16_shim simlife_platform simlife_core)
  simlife_warnings(session43_mortality_population_test)
  add_test(NAME session43_mortality_population_test
           COMMAND session43_mortality_population_test)
  set_tests_properties(session43_mortality_population_test
      PROPERTIES TIMEOUT 300)
endif()

# Session 44: census controls end-to-end; popup/menu/group-5 fixes.
if(BUILD_TESTING)
  add_executable(session44_census_controls_test
      tests/session44_census_controls_test.c)
  target_link_libraries(session44_census_controls_test
      PRIVATE win16_shim simlife_platform simlife_core)
  simlife_warnings(session44_census_controls_test)
  add_test(NAME session44_census_controls_test
           COMMAND session44_census_controls_test)
  set_tests_properties(session44_census_controls_test
      PROPERTIES TIMEOUT 300)
endif()

# Session 45: lab controls end-to-end; value-popup completion,
# icon-select popup draw fixes.
if(BUILD_TESTING)
  add_executable(session45_lab_controls_test
      tests/session45_lab_controls_test.c)
  target_link_libraries(session45_lab_controls_test
      PRIVATE win16_shim simlife_platform simlife_core)
  simlife_warnings(session45_lab_controls_test)
  add_test(NAME session45_lab_controls_test
           COMMAND session45_lab_controls_test)
  set_tests_properties(session45_lab_controls_test
      PROPERTIES TIMEOUT 300)
endif()

# Session 47: static-analysis true-positive regressions
# (container overflow abort, atoi clamp, shim string bounds,
# profile-save failure reporting, tile NULL guards).
if(BUILD_TESTING)
  add_executable(session47_static_test
      tests/session47_static_test.c)
  target_link_libraries(session47_static_test
      PRIVATE win16_shim simlife_platform simlife_core)
  simlife_warnings(session47_static_test)
  add_test(NAME session47_static_test
           COMMAND session47_static_test)
  set_tests_properties(session47_static_test
      PROPERTIES TIMEOUT 300)
endif()

# Session 48: Populate/World Design/Plant Genome dialog
# regressions (genome field selections, panel-background
# fallthrough, gauge label redraw, help text draw).
if(BUILD_TESTING)
  add_executable(session48_dialog_test
      tests/session48_dialog_test.c)
  target_link_libraries(session48_dialog_test
      PRIVATE win16_shim simlife_platform simlife_core)
  simlife_warnings(session48_dialog_test)
  add_test(NAME session48_dialog_test
           COMMAND session48_dialog_test)
  set_tests_properties(session48_dialog_test
      PROPERTIES TIMEOUT 300)
endif()

# Session 49: edit-window/map tools + ribbon layers regressions
# (drawn==hit origins, foreground pair, custom-drawn objects,
# tool deselect/caption columns, readable climate ramp,
# painted-edit save/reload).
if(BUILD_TESTING)
  add_executable(session49_map_edit_test
      tests/session49_map_edit_test.c)
  target_link_libraries(session49_map_edit_test
      PRIVATE win16_shim simlife_platform simlife_core)
  simlife_warnings(session49_map_edit_test)
  if(SIMLIFE_DISC_DIR)
    add_test(NAME session49_map_edit_test
             COMMAND session49_map_edit_test ${SIMLIFE_DISC_DIR})
  else()
    add_test(NAME session49_map_edit_test
             COMMAND session49_map_edit_test)
  endif()
  set_tests_properties(session49_map_edit_test
      PROPERTIES TIMEOUT 300)
endif()

# Session 50: disasters menu + evaluation picture regressions
# (disaster/news picture modal geometry + drawn==hit OK,
# body below picture, evaluation _ShowMessage wiring,
# MacRoman punctuation through the Gaia FON).
if(BUILD_TESTING)
  add_executable(session50_disaster_test
      tests/session50_disaster_test.c)
  target_link_libraries(session50_disaster_test
      PRIVATE win16_shim simlife_platform simlife_core)
  simlife_warnings(session50_disaster_test)
  add_test(NAME session50_disaster_test
           COMMAND session50_disaster_test)
  set_tests_properties(session50_disaster_test
      PROPERTIES TIMEOUT 300)
endif()

# Session 51: Evaluation picture group-count producer
# (10:0xea1e) lifted; picture clicks report real counts.
if(BUILD_TESTING)
  add_executable(session51_eval_counts_test
      tests/session51_eval_counts_test.c)
  target_link_libraries(session51_eval_counts_test
      PRIVATE win16_shim simlife_platform simlife_core)
  simlife_warnings(session51_eval_counts_test)
  add_test(NAME session51_eval_counts_test
           COMMAND session51_eval_counts_test)
  set_tests_properties(session51_eval_counts_test
      PROPERTIES TIMEOUT 300)
endif()

# Session 52: --key injection hook + key-name parser, so
# keyboard journeys are fuzzable like mouse journeys.
if(BUILD_TESTING)
  add_executable(session52_key_test tests/session52_key_test.c)
  target_link_libraries(session52_key_test
      PRIVATE win16_shim simlife_platform simlife_core)
  simlife_warnings(session52_key_test)
  add_test(NAME session52_key_test COMMAND session52_key_test)
  set_tests_properties(session52_key_test PROPERTIES TIMEOUT 300)
endif()

# Session 53: --key-down/--key-up holds (bare modifiers) +
# Evaluation selectable==visible gating (10:0xdb9a..).
if(BUILD_TESTING)
  add_executable(session53_hold_eval_test
      tests/session53_hold_eval_test.c)
  target_link_libraries(session53_hold_eval_test
      PRIVATE win16_shim simlife_platform simlife_core)
  simlife_warnings(session53_hold_eval_test)
  add_test(NAME session53_hold_eval_test
      COMMAND session53_hold_eval_test)
  set_tests_properties(session53_hold_eval_test
      PROPERTIES TIMEOUT 300)
endif()

# Session 54: Evaluation draw helper 10:0xef70 + rating bands
# (10:0xf2c6) + Graphs numeric axis order (_DrawLabels).
if(BUILD_TESTING)
  add_executable(session54_eval_test tests/session54_eval_test.c)
  target_link_libraries(session54_eval_test
      PRIVATE win16_shim simlife_platform simlife_core)
  simlife_warnings(session54_eval_test)
  add_test(NAME session54_eval_test COMMAND session54_eval_test)
  set_tests_properties(session54_eval_test PROPERTIES TIMEOUT 300)
endif()

# Session 55: Evaluation status producer (10:0xe1be) + click
# message ptrs (10:0xe197).
if(BUILD_TESTING)
  add_executable(session55_eval_status_test
      tests/session55_eval_status_test.c)
  target_link_libraries(session55_eval_status_test
      PRIVATE win16_shim simlife_platform simlife_core)
  simlife_warnings(session55_eval_status_test)
  add_test(NAME session55_eval_status_test
      COMMAND session55_eval_status_test)
  set_tests_properties(session55_eval_status_test
      PROPERTIES TIMEOUT 300)
endif()

# Session 56: Populate placement seeding, World Design name
# edit field, fallback label/background/name-field fixes.
if(BUILD_TESTING)
  add_executable(session56_dialog_test
      tests/session56_dialog_test.c)
  target_link_libraries(session56_dialog_test
      PRIVATE win16_shim simlife_platform simlife_core)
  simlife_warnings(session56_dialog_test)
  add_test(NAME session56_dialog_test
      COMMAND session56_dialog_test)
  set_tests_properties(session56_dialog_test
      PROPERTIES TIMEOUT 300)
endif()

# Session 57: genome panel kind adoption / index fallback.
if(BUILD_TESTING)
  add_executable(session57_genome_test
      tests/session57_genome_test.c)
  target_link_libraries(session57_genome_test
      PRIVATE win16_shim simlife_platform simlife_core)
  simlife_warnings(session57_genome_test)
  add_test(NAME session57_genome_test
      COMMAND session57_genome_test)
  set_tests_properties(session57_genome_test
      PROPERTIES TIMEOUT 300)
endif()

# Session 58: phenotype/variables/gene-order/physics accept.
if(BUILD_TESTING)
  add_executable(session58_panels_test
      tests/session58_panels_test.c)
  target_link_libraries(session58_panels_test
      PRIVATE win16_shim simlife_platform simlife_core)
  simlife_warnings(session58_panels_test)
  add_test(NAME session58_panels_test
      COMMAND session58_panels_test)
  set_tests_properties(session58_panels_test
      PROPERTIES TIMEOUT 300)
endif()

# Session 59: preference tile popup, gauge colours, gap slice.
if(BUILD_TESTING)
  add_executable(session59_panels_test
      tests/session59_panels_test.c)
  target_link_libraries(session59_panels_test
      PRIVATE win16_shim simlife_platform simlife_core)
  simlife_warnings(session59_panels_test)
  add_test(NAME session59_panels_test
      COMMAND session59_panels_test)
  set_tests_properties(session59_panels_test
      PROPERTIES TIMEOUT 300)
endif()

# Session 60: edit-window tile art.
if(BUILD_TESTING)
  add_executable(session60_lifeops_test
      tests/session60_lifeops_test.c)
  target_link_libraries(session60_lifeops_test
      PRIVATE win16_shim simlife_platform simlife_core)
  simlife_warnings(session60_lifeops_test)
  add_test(NAME session60_lifeops_test
      COMMAND session60_lifeops_test)
  set_tests_properties(session60_lifeops_test
      PROPERTIES TIMEOUT 300)
  add_executable(session60_edit_tiles_test
      tests/session60_edit_tiles_test.c)
  target_link_libraries(session60_edit_tiles_test
      PRIVATE win16_shim simlife_platform simlife_core)
  simlife_warnings(session60_edit_tiles_test)
  add_test(NAME session60_edit_tiles_test
      COMMAND session60_edit_tiles_test)
  set_tests_properties(session60_edit_tiles_test
      PROPERTIES TIMEOUT 300)
endif()

# Session 61: Carrot/Speciate/Fund/Rodney.
if(BUILD_TESTING)
  add_executable(session61_dialogs_test
      tests/session61_dialogs_test.c)
  target_link_libraries(session61_dialogs_test
      PRIVATE win16_shim simlife_platform simlife_core)
  simlife_warnings(session61_dialogs_test)
  add_test(NAME session61_dialogs_test
      COMMAND session61_dialogs_test)
  set_tests_properties(session61_dialogs_test
      PROPERTIES TIMEOUT 300)
  add_executable(session61_test tests/session61_test.c)
  target_link_libraries(session61_test
      PRIVATE win16_shim simlife_platform simlife_core)
  simlife_warnings(session61_test)
  add_test(NAME session61_test COMMAND session61_test)
  set_tests_properties(session61_test PROPERTIES TIMEOUT 300)
endif()
