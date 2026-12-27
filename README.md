<img src="docs/branding/kuon_banner.png" alt="Kuon, native PC port by The Bozos" width="100%">

<div align="center">

# Kuon_Recomp

**A native PC port of *Kuon* (NTSC-U, `SLUS-21007`), made by statically recompiling the game's PlayStation 2 code to C++. Windows first; Linux later.**<br>
Built on [BozoEngine](https://github.com/TheBozos/BozoEngine), The Bozos' own toolchain: the game's EE code recompiled to C++, every library and kernel call it makes answered by native code. No PS2 hardware model at any level: no GS, VU, VIF/GIF, DMA, IOP or SPU2.

![Platform](https://img.shields.io/badge/platform-Windows%20(Linux%20later)-1b8cff)
![Compiler](https://img.shields.io/badge/compiler-GCC%20%7C%20Clang-1b8cff)
![Based on](https://img.shields.io/badge/based%20on-BozoEngine-17a35b)
![Status](https://img.shields.io/badge/status-boots%20to%20the%20main%20menu-e0a100)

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

**Not playable: it boots to the main menu.** The logos, the opening movie, the title screen, the main menu and the Settings
screen draw. Begin leads to the phase selection, whose picture is still missing; nothing past it has been tried. Checked
with scripted, hidden runs only: nobody has played it in a window, with a real pad or listened to its sound yet.

| Milestone | |
|---|:---:|
| Disc layout, executable, archive format (`.BND`) and IOP modules mapped | ✅ |
| Whole program translated by bozo-recomp: 3,852 functions, no untranslated instruction | ✅ |
| The nine IOP sound and stream modules translated to C++ and running; the movie's and title's sound not listened to | 🧪 |
| Library symbol map for the stripped executable (405 names) | 🔧 |
| Port build (`kuon-headless`, `kuon`) linked against BozoEngine | ✅ |
| Boot, logos | ✅ |
| Title screen, main menu, Settings screen | ✅ |
| Phase selection (text only, its picture is missing) | 🔧 |
| Keyboard and gamepad in a window | 🧪 |
| Gameplay | ⏳ |
| Save states, memory-card saves | ⏳ |
| Opening movie (its subtitles are not drawn) | 🔧 |
| Other movies | ⏳ |
| Linux build | ⏳ |

✅ works · 🧪 done, not tested in the game · 🔧 in progress · ⏳ not reached yet

## Building

You need your own disc image. On Windows, from an MSYS2 UCRT64 shell with GCC, CMake and Ninja:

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
