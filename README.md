<img src="docs/branding/kuon_banner.png" alt="Kuon, native PC port by The Bozos" width="100%">

<div align="center">

# Kuon_Recomp

**A native PC port of *Kuon* (NTSC-U, `SLUS-21007`), made by statically recompiling the game's PlayStation 2 code to C++. Windows first; Linux later.**<br>
Built on [BozoEngine](https://github.com/TheBozos/BozoEngine), The Bozos' own toolchain: the game's EE code recompiled to C++, every library and kernel call it makes answered by native code. No PS2 hardware model at any level: no GS, VU, VIF/GIF, DMA, IOP or SPU2.

![Platform](https://img.shields.io/badge/platform-Windows%20(Linux%20later)-1b8cff)
![Compiler](https://img.shields.io/badge/compiler-GCC%20%7C%20Clang-1b8cff)
![Based on](https://img.shields.io/badge/based%20on-BozoEngine-17a35b)
![Status](https://img.shields.io/badge/status-starting-e0a100)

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

**Not playable: work started on 2026-12-27.** The disc is mapped and the game's code translates to C++; nothing has been
run yet.

| Milestone | |
|---|:---:|
| Disc layout, executable, archive format (`.BND`) and IOP modules mapped | ✅ |
| Whole program translated by bozo-recomp: 3,852 functions, no untranslated instruction (not run yet) | 🧪 |
| The nine IOP sound and stream modules translated to C++ (not run yet) | 🧪 |
| Library symbol map for the stripped executable (330 names; some library calls still unnamed) | 🔧 |
| Port build (`kuon-headless`, `kuon`) linked against BozoEngine | ⏳ |
| Boot, memory-card check, logos | ⏳ |
| Title screen and menus | ⏳ |
| Gameplay | ⏳ |
| Save states, memory-card saves | ⏳ |
| Movies | ⏳ |
| Linux build | ⏳ |

✅ works · 🧪 done, not tested in the game · 🔧 in progress · ⏳ not reached yet

## Building

You need your own disc image. On Windows, from an MSYS2 UCRT64 shell with GCC, CMake and Ninja:

```bash
git clone https://github.com/TheBozos/Kuon_Recomp.git
cd Kuon_Recomp
scripts/extract_iso.sh "/path/to/your/disc.iso"   # the executable and IOP modules into game/ (checks the SHA-1)
scripts/build_runtime.sh                           # so far: recompiles the game's code and compiles it
```

There is no program to run yet. The first configure downloads the BozoEngine release that
[cmake/bozo_engine.json](cmake/bozo_engine.json) pins (SHA-256 checked).

See [docs/RECOMP_NOTES.md](docs/RECOMP_NOTES.md) for how the port is made and what each stage found.

## Credits

Made by The Bozos (boubou666, Arzaroth) on [BozoEngine](https://github.com/TheBozos/BozoEngine). *Kuon* belongs to its
publisher and developer; this project contains none of their files.

## License

MIT, for the files in this repository (see [LICENSE](LICENSE)). The game is not included.
