# Notice

This is a **modified version** of the source code of Command & Conquer Generals and Command & Conquer Generals
Zero Hour that Electronic Arts Inc. released under the GNU General Public License, version 3, with additional
terms (see [LICENSE.md](LICENSE.md)). It is not the original program, and it is not affiliated with, endorsed by
or sponsored by Electronic Arts Inc.

## Where the code comes from

| Part | Who | Licence |
|:--|:--|:--|
| The released source code (commit `49843ea4`, 2025-02-27) | Electronic Arts Inc. | GPL-3.0-or-later, with EA's additional terms |
| The upstream fork, CnCGeneralsZH-Reforged (2026) | Olcay Seygan | GPL-3.0-or-later, as a modification of EA's release |
| The macOS and Linux port on this branch (2026) | İlyas Akın | GPL-3.0-or-later, as a modification of the above |
| Zero Hour Classic +, all changes since version 4.0.0 of that fork (November and December 2026) | Criteria with Claude (AI by Anthropic) | GPL-3.0-or-later, as a modification of all the above |

The additional terms in LICENSE.md apply to the whole program, including every modification.

## How files are marked

- **A file Electronic Arts released that this port changed** keeps EA's copyright header exactly as released, and
  carries a line directly under it: `Modified 2026 by İlyas Akın for the macOS/Linux port`. The changes
  themselves, with dates, are in the git history.
- **A file this port added** carries `Copyright 2026 İlyas Akın` and the GPL-3.0-or-later notice.
- **A file this port added that holds code taken from an Electronic Arts file** keeps EA's header and names the
  EA file it came from.
- **A file this port added that adapts code from the upstream fork** credits the upstream file and its author.
- A few legacy files that are not UTF-8 spell the name `Ilyas Akin`.
- `GeneralsMD/Code/Tools/license-headers.py --check` verifies all of the above.
- **A file that Zero Hour Classic + changed** carries one line under all these notes: `Modified for Zero Hour Classic +, December 2026, by Criteria with Claude (AI by Anthropic)`.
- **A file that Zero Hour Classic + added** carries the same line with the word `Added`, and the GPL-3.0-or-later notice. Some of
  them also have Electronic Arts' header, like the files around them.
- **Changed files that cannot hold a line of text** (the game or the build reads them as they are): `BuildFingerprint.manifest`, `Data/Install_Final.bmp`, `Data/Window/ControlBar.wnd`, `Data/Window/Menus/LanGameOptionsMenu.wnd`, `Data/Window/Menus/MainMenu.wnd`, `Data/Window/Menus/OptionsMenuClassic.wnd`, `Data/Window/Menus/SkirmishGameOptionsMenu.wnd`, `Data/Window/Menus/SkirmishMapSelectMenu.wnd`, `Data/Window/Menus/VoiceControlsMenu.wnd`, `Data/dx11shaders.shipped`, `Main/ClassicPlus.ico`, `pgo-mode.txt`.
- The words "see the git history" in older notes mean the history of the fork we started from:
  <https://github.com/olcayseygan/CnCGeneralsZH-Reforged>. `CHANGELOG.md`, `PORTING.md` and the folder `docs` come from there too
  and describe the program as it was before our changes. Ours are in [CHANGES.md](CHANGES.md).

Files that upstream added or changed carry upstream's own notices, which this port does not alter.

## Trademarks

"Command & Conquer" and every other Electronic Arts trademark belong to Electronic Arts Inc. The licence grants no
right to use them (LICENSE.md, additional terms). They appear here only to say where the code comes from.

## Third-party components

- **Not in this repository.** Third-party libraries are fetched at pinned versions by `GeneralsMD/Code/Tools/vendor.sh`
  (and `vendor.ps1` on Windows), and each stays under its own licence.
- **In the macOS app.** The app bundle carries those licences in `Contents/Resources/Licenses`.
- **Marked changes.** The port's patches to third-party code are in `GeneralsMD/Code/Libraries/Source/*.patch`, and
  their added lines are marked, and hunks backported from upstream SDL are named in each patch's header.
- **FreeType** is used under the GNU GPL (version 2 or later) option of its dual licence.
- **FFmpeg** is built under LGPL-2.1-or-later only: its build scripts refuse GPL or non-free configurations.
- **In this repository** (paths under `GeneralsMD/Code`), each under its own licence, which lies beside it or stands in the file:
  FFmpeg 8.1.2, its headers and built libraries (`Libraries/Source/FFmpeg/dist`, `dist-arm64`: LGPL 2.1 or later);
  LZ4 1.10.0 by Yann Collet (`Libraries/Source/Compression/LZ4`: BSD, 2 clauses);
  Zstandard 1.5.7 by Meta Platforms, Inc. and affiliates (`Libraries/Source/Compression/Zstd`: BSD, 3 clauses), without its threads;
  JSON for Modern C++ by Niels Lohmann (`GameEngine/Include/GameNetwork/GeneralsOnline/json.hpp`: MIT);
  a part of d3d8to9 by Patrick Mours (in `Libraries/Source/WWVegas/WW3D2/d3d8shadertranslate.cpp`: BSD, 2 clauses).
- **The client for an online lobby** in `GameNetwork/GeneralsOnline` came with the fork too. The names in it are those of the
  GeneralsOnline project (<https://www.playgenerals.online>). It is not part of our programs, and we took out the key of its
  crash service.

## Game data

No game assets are in this repository. Running the game needs an installed, legitimately obtained copy of
Command & Conquer Generals Zero Hour.

The folder `GeneralsMD/Code/Data` holds settings, window layouts, texts and scripts of the mod. Some of them are changed copies of
Electronic Arts' own. What is EA's in them stays EA's.
