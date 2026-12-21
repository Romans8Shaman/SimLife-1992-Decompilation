# Cross-compile to 32-bit Windows from Linux with mingw-w64.
# Not needed for the Windows 11 x64 goal (Windows 11 runs x64
# binaries natively); kept for completeness / closer-to-original
# 32-bit testing.  Debian/Ubuntu: g++-mingw-w64-i686.
#
#   cmake -S . -B build/mingw-cross-x86 \
#     -DCMAKE_TOOLCHAIN_FILE=cmake/toolchains/mingw-w64-i686.cmake \
#     -DCMAKE_BUILD_TYPE=Release
#
# UNTESTED (session 6).  See mingw-w64-x86_64.cmake for notes that
# apply equally here.

set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR x86)

set(SIMLIFE_MINGW_TRIPLE "i686-w64-mingw32" CACHE STRING
    "mingw-w64 compiler triple prefix")

find_program(CMAKE_C_COMPILER   NAMES ${SIMLIFE_MINGW_TRIPLE}-gcc
             REQUIRED)
find_program(CMAKE_CXX_COMPILER NAMES ${SIMLIFE_MINGW_TRIPLE}-g++
             REQUIRED)
find_program(CMAKE_RC_COMPILER  NAMES ${SIMLIFE_MINGW_TRIPLE}-windres)
find_program(CMAKE_AR           NAMES ${SIMLIFE_MINGW_TRIPLE}-ar)
find_program(CMAKE_RANLIB       NAMES ${SIMLIFE_MINGW_TRIPLE}-ranlib)
find_program(CMAKE_STRIP        NAMES ${SIMLIFE_MINGW_TRIPLE}-strip)

set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)

add_compile_definitions(_WIN32_WINNT=0x0A00 WINVER=0x0A00)
