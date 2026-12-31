# SimLife — native port

A native port of *SimLife: The Genetic Playground* (Maxis, 1992)
for 64-bit Windows 11 and modern Linux, reconstructed in C17 from
the Windows 3.x build (`SIMLIFEW.EXE`, Ver 1.00z, 1993).

**Bring your own data:** this project contains no game data. You
need your own copy of SimLife for Windows — any Windows version
runs with ease, no extraction needed.

## How to run

- Drag your disc image, folder, `SIMLIFEW.EXE`, or a `.LIF` world
  onto the program, or pass it as a bare argument:
  `simlife.exe "C:\Games\SimLife.iso" --window`
- Or use `--data PATH` with the same forms.
- Or put the data beside the program / in the current folder and
  run with no arguments; it is found automatically.

Accepted data forms: disc images (`.iso`/`.bin`/`.cue`, read
directly), floppy images (`.img`/`.ima`, a single image or a
folder of them merged), installed/extracted folders in any layout
(nested, flat, lowercase), `SIMLIFEW.EXE`, and `.LIF` world files.
The game root is auto-detected inside folders and images, and
SZDD-compressed installer discs are decompressed transparently.
Default world: BREMSBIZ.

Includes Build World terrain generation with the original
World Building Options panel and build confirm dialogs, the
original popup menus and string tables from your data,
Climate Lab seasonal graphs, all eight scenarios, and a
viewer for the SIMLIFE.MVB manual with contents, index,
search and chapter navigation
(`--help-file .../SIMLIFE.MVB --help-contents`). Every
interface surface has been rendered and inspected with real
data and with no data; without data, panels explain what
is missing instead of opening invisibly.

Music timbre: `--music-timbre gm` (default, wavetable-style) |
`fm` (OPL-style Sound Blaster/AdLib) | `all` (legacy doubled).

## Settings and map style

Press **F9** in game for Settings: fullscreen, window scale
(Auto/1x-4x), master volume, map style, and music timbre.
**F11** or **Alt+Enter** toggles borderless fullscreen;
**Ctrl+Plus/Minus** adjusts volume. Choices persist in a
per-user `settings.ini` (window size, scale, volume, timbre,
map style, game speed); `--settings PATH` / `--no-settings`,
`--fullscreen` / `--windowed`, `--scale 1-4`, and
`--volume 0-100` override it.

The world map defaults to a readable style — terrain first in
muted colours, plants and animals as markers over it, with a
legend under the map. The classic original rendering is one
toggle away: **Ctrl+M**, `--map-style classic`, or
`map_style=classic` in settings. Without game data, a welcome
panel explains what to supply instead of a dead-end screen.

## Windows versions

Every known Windows release of SimLife, and how each runs:

| Release | Media | How to run |
|---|---|---|
| Original Windows 3.x (1992/93) | 3×720K floppies | folder of `.img`/`.ima` images, a single floppy image, the installed folder, or `SIMLIFEW.EXE` |
| SimClassics Volume 1 / Maxis Collections 1 (1993/94) | compilation | disc image or folder; SimLife root auto-detected |
| Rerelease hybrid installer CD (1997-08-19) | SZDD-compressed CD | disc image or folder; decompressed transparently |
| Scholastic CD (1997-10-14, incl. Scholastic Clubs and Fairs) | CD | disc image or folder |
| CD-ROM Classics (USA/Australia), Electronic Arts Top Ten Family Fun Pack, 10 Sims for $20, Rerelease (Silver Border) (1997) | CD | disc image or folder |
| Sim 3-Pack: Life, Town, Ant (1998) | compilation CD | disc image or folder; root auto-detected |
| German ReCreation (1997), Green Pepper (1999), Dice, French/European reissues | CD | disc image or folder |

The Scholastic and SZDD installer discs, CD-ROM Classics
(USA/Australia), the real 1993 Windows 3.1 floppy set, and
every data layout above were tested directly; the remaining
pressings run through the same auto-detection and formats
(inferred).

## Build

Linux: `cmake -S . -B build -DCMAKE_BUILD_TYPE=Release &&
cmake --build build -j4 && ctest --test-dir build`
Windows: CMakePresets.json (MSVC / mingw presets).
