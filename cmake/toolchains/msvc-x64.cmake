# MSVC cl.exe (x64) with a single-config generator (Ninja/Makefiles).
#
# The normal MSVC route needs NO toolchain file: the Visual Studio
# generator finds the compiler itself (presets windows-msvc-x64*).
# This file exists only for the Ninja route:
#
#   :: from a "x64 Native Tools Command Prompt for VS 2022"
#   :: (or Developer PowerShell), so cl.exe, INCLUDE and LIB are set
#   cmake --preset windows-msvc-ninja
#   cmake --build --preset windows-msvc-ninja
#
# UNTESTED on real Windows (session 6, no Windows machine available).
# It deliberately does not try to locate Visual Studio itself:
# hard-coding VS install paths is brittle; vcvarsall.bat (which the
# Developer prompt runs) is the supported way to set the environment.

set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR AMD64)

find_program(CMAKE_C_COMPILER   NAMES cl REQUIRED)
find_program(CMAKE_CXX_COMPILER NAMES cl REQUIRED)
find_program(CMAKE_RC_COMPILER  NAMES rc)

# MSVC does not use a sysroot-style find root; leave find modes at
# their defaults so vcpkg / CMAKE_PREFIX_PATH package lookup works.
add_compile_definitions(_WIN32_WINNT=0x0A00 WINVER=0x0A00)
