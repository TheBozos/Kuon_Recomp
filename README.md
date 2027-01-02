<img src="docs/branding/kuon_banner.png" alt="Kuon, native PC port by The Bozos" width="100%">

<div align="center">

# Kuon_Recomp

**A native PC port of *Kuon* (NTSC-U, `SLUS-21007`), made by statically recompiling the game's PlayStation 2 code to C++. For Windows and Linux.**<br>
Built on [BozoEngine](https://github.com/TheBozos/BozoEngine), The Bozos' own toolchain: the game's EE code recompiled to C++, every library and kernel call it makes answered by native code. No PS2 hardware model at any level: no GS, VU, VIF/GIF, DMA, IOP or SPU2.

![Platform](https://img.shields.io/badge/platform-Windows%20%7C%20Linux-1b8cff)
![Compiler](https://img.shields.io/badge/compiler-GCC%20%7C%20Clang-1b8cff)
![Based on](https://img.shields.io/badge/based%20on-BozoEngine-17a35b)
![Status](https://img.shields.io/badge/status-every%20room%20runs-e0a100)

</div>

> [!IMPORTANT]
> No game files are included: no ELF, IRX modules, archives, audio streams, or code generated from them.
> You need **your own copy** of the North American release, PS2 ID **`SLUS-21007`**. The port is built against that
> disc's executable:
>
> | File | SHA-1 |
> |---|---|
> | `SLUS_210.07` | `daaee74780e8294dd27f06c8649a1d08a141734b` |

## Status

**All of the game's rooms, scenes, films and endings run, in the three phases; it has not been played from start to end by a
person.** What is checked is checked by scripts, in hidden runs: a bot walks the rooms, examines, takes, fights and solves the
riddles, and the longest jumps between places are done with the cheats. Nobody has yet played it in a window with a real pad,
or listened to its sound.

| Milestone | |
|---|:---:|
| Disc layout, executable, archive format (`.BND`) and IOP modules mapped | ✅ |
| Whole program translated by bozo-recomp: 3,852 functions, no untranslated instruction | ✅ |
| Boot, logos, title screen, Settings, phase and difficulty selection | ✅ |
| All 45 rooms load and draw, in the Yin, Yang and Kuon Phases | ✅ |
| The scenes between play (about 99), with their subtitles | ✅ |
| Items, cards, writings, maps, the in-game menu | ✅ |
| Fights: most groups won by the bot, a few not; the bosses not looked at one by one | 🔧 |
| The three riddles, solved in play | ✅ |
| Films, the three endings and their subtitles | ✅ |
| Memory-card saves and Load | ✅ |
| Sugoroku: match after match played by the bot, its tables and menus | ✅ |
| Widescreen and ultrawide: the view, what is drawn at the sides, menus and HUD | ✅ (a few rooms' scenery was modelled for 4:3 only and ends before the sides: black there) |
| Options, cheats and Close Game in the game's own menus and in the F2 window | ✅ |
| The IOP sound and stream modules translated to C++ and running; every room's sound banks load; not listened to | 🧪 |
| Keyboard and gamepad in a window | 🧪 |
| One play-through from Begin to the last ending, without cheats | ⏳ |
| Player zip and launcher: 0.1.3 released; built, updated and checked from the zip alone, the launcher's window not yet used by hand on Windows | 🧪 |
| Linux build: every room, the first stage and a save give the same game state as on Windows; run under WSL only, not on a Linux PC | 🧪 |

✅ works · 🧪 done, not tested in the game · 🔧 in progress · ⏳ not reached yet

## Options, cheats and closing the game

On the title screen, in the Select menu, in Settings and Quit, and in the pause, **Triangle** opens *PC Options* and
**Square** *Close Game* (it asks first). They are drawn with the game's own font, at the picture's shape:

- **Video**: the picture's shape (4:3, 16:9, 16:10, 21:9, 32:9, 48:9), where the menus and the HUD stand when it is
  ultrawide, resolution, window or full screen, render scale, anti-aliasing, texture smoothing and upscaling, frame rate.
- **Cheats**: four switches, *Get Item* and *Go to Room*.

**F2** opens the engine's window with the same options.

## Playing

**[Download the latest release](https://github.com/TheBozos/Kuon_Recomp/releases/latest)**: `Kuon_Recomp-<version>-bozo.zip` for
Windows 10 / 11, `Kuon_Recomp-<version>-linux.tar.gz` for Linux. Unzip it, open the launcher, choose your disc image, **Prepare the
game**, then **Play**.

**Steam Deck, or Linux without installing packages.** Download `Kuon_Recomp-<version>-x86_64.AppImage` instead: the same Linux
version with the compiler and everything else the build needs inside. Put it in a folder with about 10 GB free (on a Steam Deck,
in Desktop Mode), make it executable (`chmod +x`, or its Properties) and open it: it unpacks `Kuon_Recomp_Bozo/` beside itself,
once, and starts the launcher. For Gaming Mode, add the AppImage to Steam as a non-Steam game with `--play` as its launch
options. It has not been tried on a real Steam Deck yet.

The download holds a launcher and a build kit, and nothing of the game: the launcher checks your
disc image (`.iso`, or `.bin` with its `.cue`), builds the game from it on your PC, offline, and starts it. On Linux the
launcher uses the AppImage's compiler, or the system's, and names the packages to install when one is missing. Saves and settings are in
`%APPDATA%\Kuon_Recomp`, or `~/.local/share/kuon-recomp`.

## Building

You need your own disc image, GCC (C++20), CMake, Ninja and Python 3. On Windows, use an MSYS2 UCRT64 shell. On Linux, also
install `bsdtar` (Debian and Ubuntu: `libarchive-tools`) and the development packages of FFmpeg (`libavcodec`, `libavutil`),
OpenGL, X11, Wayland and the sound system (ALSA, PulseAudio or PipeWire).

```bash
git clone https://github.com/TheBozos/Kuon_Recomp.git
cd Kuon_Recomp
scripts/extract_iso.sh "/path/to/your/disc.iso"   # the executable and IOP modules into game/ (checks the SHA-1)
scripts/build_runtime.sh                           # recompiles the game's code and builds kuon-headless and kuon
build/bozo/kuon --iso "/path/to/your/disc.iso"
```

The first configure downloads the BozoEngine release that
[cmake/bozo_engine.json](cmake/bozo_engine.json) pins (SHA-256 checked).

See [docs/RECOMP_NOTES.md](docs/RECOMP_NOTES.md) for how the port is made and what each stage found.

## Credits

Made by The Bozos (boubou666, Arzaroth) on [BozoEngine](https://github.com/TheBozos/BozoEngine). *Kuon* belongs to its
publisher and developer; this project contains none of their files.

## License

MIT, for the files in this repository (see [LICENSE](LICENSE)). The game is not included.
