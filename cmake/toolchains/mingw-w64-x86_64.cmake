# Cross-compile to 64-bit Windows from Linux with mingw-w64.
#
#   cmake -S . -B build/mingw-cross-x64 \
#     -DCMAKE_TOOLCHAIN_FILE=cmake/toolchains/mingw-w64-x86_64.cmake \
#     -DCMAKE_BUILD_TYPE=Release
# (or: cmake --preset mingw-cross-x64)
#
# Debian/Ubuntu packages: gcc-mingw-w64-x86-64 g++-mingw-w64-x86-64
# (provides x86_64-w64-mingw32-gcc/g++/windres).  The resulting .exe
# files run on Windows 11 x64 (or under Wine); they do not run on the
# Linux build host, so ctest is not usable for this configuration
# without Wine as CMAKE_CROSSCOMPILING_EMULATOR.
#
# SDL: a Linux SDL install is NOT usable here (wrong ABI).  Point
# CMAKE_PREFIX_PATH at a mingw-built SDL2/SDL3 prefix, or leave SDL
# off -- the native Win32 backend is the default window path anyway.

set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR AMD64)

set(SIMLIFE_MINGW_TRIPLE "x86_64-w64-mingw32" CACHE STRING
    "mingw-w64 compiler triple prefix")

find_program(CMAKE_C_COMPILER   NAMES ${SIMLIFE_MINGW_TRIPLE}-gcc
             REQUIRED)
find_program(CMAKE_CXX_COMPILER NAMES ${SIMLIFE_MINGW_TRIPLE}-g++
             REQUIRED)
find_program(CMAKE_RC_COMPILER  NAMES ${SIMLIFE_MINGW_TRIPLE}-windres)
find_program(CMAKE_AR           NAMES ${SIMLIFE_MINGW_TRIPLE}-ar)
find_program(CMAKE_RANLIB       NAMES ${SIMLIFE_MINGW_TRIPLE}-ranlib)
find_program(CMAKE_STRIP        NAMES ${SIMLIFE_MINGW_TRIPLE}-strip)

# Search for libraries/headers/packages only in target prefixes, never
# in the host /usr (host SDL etc. would fail at link time, or worse,
# silently mix ABIs).  Programs (code generators) still come from host.
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)

# mingw-w64 defaults to the old MSVCRT runtime on Debian/Ubuntu
# packages; that is fine for this codebase (no UCRT-only APIs used).
# _WIN32_WINNT: target Windows 10/11-era APIs; the port's Win32
# backend uses only long-stable user32/gdi32 calls.
add_compile_definitions(_WIN32_WINNT=0x0A00 WINVER=0x0A00)
