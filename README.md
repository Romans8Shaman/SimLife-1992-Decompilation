# SimLife (1992) Decompilation

A decompilation of SimLife: The Genetic Playground (Maxis, 1992), reimplemented
in C17 as a native Windows 11 port that also compiles for Linux from the same
codebase.

Bring-your-own-data: no game assets are included. Point `--data` at your
original SimLife disc image (`.bin`/`.cue` or `.iso`), an extracted data
directory, or a `.LIF` world file.

## Build

Requires CMake and a C17 compiler. SDL2 is optional on Linux for the windowed
backend; Windows uses the native Win32 backend.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

## Run

```sh
./build/simlife_port --data /path/to/SimLife.bin
./build/simlife_port --data /path/to/SIMLIFE --music-timbre fm
```

`--music-timbre` selects the period music reconstruction: `gm` (default,
General MIDI style) or `fm` (Sound Blaster/AdLib FM style).

## Status

Release candidate 1 is available as a pre-release. The simulation, rendering,
save/load, census, editors, help viewer, and sound are implemented and tested
across Linux, mingw, and MSVC builds. Known limits: comparison against the
original binary running side-by-side is still pending, and music timbre is a
period reconstruction rather than the original sound card output.
