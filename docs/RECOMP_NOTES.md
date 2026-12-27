# Kuon_Recomp: notes

How the port of *Kuon* (NTSC-U, `SLUS-21007`) is made, stage by stage, and what each stage found. Written as the work goes.
Addresses are EE addresses in `SLUS_210.07` unless a module is named. "Read" means read in the code; nothing has been run yet.

## The disc (2026-12-27)

`SYSTEM.CNF`: `BOOT2 = cdrom0:\SLUS_210.07;1`, `VER = 1.02`, `VMODE = NTSC`. 28 files, no other executable.

| File | |
|---|---|
| `SLUS_210.07` | 1,409,200 bytes, SHA-1 `daaee74780e8294dd27f06c8649a1d08a141734b` |
| `ALL.BND` | 854,373,376 bytes, every asset but the movies: "The archive" |
| 9 `.PSS` | the movies: "Movies" |
| `IOP/` | `IOPRP280.IMG` and 14 modules: "IOP modules" |
| `DUMMY2.OUT` | 512 MiB, named by nothing: 64 KiB read at seven places from start to end, all zeros. Never extracted |

`scripts/extract_iso.sh` takes `SYSTEM.CNF`, the executable and `IOP/` only (2.1 MB); the rest is read from the image.

## The executable

- CodeWarrior (`.comment`: "MW MIPS C Compiler (2.4.1.01)", PlayStation2), as Onimusha's; the FS* IOP modules too. SDK
  2.8 libraries (`PsIIlib* 2800`). No symbols. `gp` = 0x25faf0.
- One executable section, 0x100000-0x257e80, holds everything. **EE code: 0x100000-0x21c900** (the last function is
  0x21c7f8); then 22 VIF `MPG` packets (VU1 microprograms, 0x21c900-0x2249a0), then data. `tools/kuon_prepare.py`
  cuts the section at 0x21c900; without that bozo-recomp reads 9,328 words of data as unknown instructions.
- bozo-recomp (engine 0.7.106): **3,852 functions, 291,392 words, 183 distinct operations, 0 unknown, 0 untranslated**;
  144 jump tables. Five `jr` through a loaded pointer, all tail calls through tables (0x156d90, 0x159420, 0x162da0,
  0x1648e0, 0x1ba848): dispatched at run time.
- The recompiled code compiles (`kuon_game`, 34 files, about a minute with 6 jobs).
- **No second executable, no EE code overlay found.** `LoadExecPS2`, `sceSifLoadElf` and `sceSifLoadElfPart` have no
  outside caller; `ExecPS2`'s only call is in libkernel's 0x116f90, which nothing calls or refers to. No entry type of
  `ALL.BND` holds EE code that was recognised (`.scb` is a script byte code). To confirm when it runs.
- A small IOP module ("ck01", imports `cdvdman` only) is embedded at 0x250880-0x250bd9. 0x21c7f8 copies it to the IOP
  heap and loads it from there, once, at boot (0x13abf0): `sceSifLoadModuleBuffer`, which the engine only counts.
- Symbol map: `scripts/symbols.sh` with Dark Cloud's, Twisted Metal: Black's and Onimusha's executables: 330 names, 145
  of the 278 the engine answers. Still to name by hand: most of `libmc`, `libmpeg` and `libcdvd` (the calls' RPC
  numbers are the way: servers 0x80000400, 0x80000593, 0x80000595, 0x80000597), `sceSifInitRpc` (probably 0x1103c0).

## Memory

- **0x257e80-0xa63980 (8.4 MB) is .bss**, not the heap: the start code (0x10011c) zeroes it and the code reaches it by
  fixed addresses. It is the game's static arrays. Biggest gaps between referenced addresses, so upper bounds of a size:
  0x810200 (0xea360, from 0x1488b0), 0x262070 (0xc0400, from 0x132740..0x133b10), 0x425c50 (0xb8df0), 0x525210
  (0x8b830), 0x325bb0 (0x80860), 0x6f5ca0 (0x80000), 0x8fc8c0 (0x6d600: the archive's file table, below).
- `SetupHeap(0xa63980, 0x149c680)`: the C heap runs to 0x1f00000. `SetupThread`: 1 MB main stack, 0x1f00000-0x2000000.
- **The game's own heap is on top**: 0x14b040 takes one block of 0x1487670 bytes (20.5 MB) from the C heap at boot. Its
  block table is at 0x7851c0 (0xe000 bytes). 0x14afb0 `(size, align, tag, ...)` allocates, 0x14af80 frees; the calls
  carry name strings (`SetAllBindInfo`, `RtaMemAlloc`, `MsgMng_Alloc`...), good anchors.
- So the game uses the whole 32 MB, and nothing outside it: the engine's usual memory map covers it.

## The archive: `.BND`

`tools/kuon_bnd.py` lists, surveys and extracts, from the disc image. Little endian, nothing compressed:

```
0x00 "BND\0"   0x04 u32 version 0xCA   0x08 u32 archive size   0x0c u32 count (3,114)
0x10 entries, 16 bytes: i32 id, u32 offset (2048-aligned), u32 size, u32 name offset
```

- **Inside `ALL.BND`** the BNDs (155 at the top level, 1,729 deeper) have the same header (0xCA, one 0xC8) but
  **12-byte entries without a size**: id, offset, name offset; an entry ends where the next begins. Some carry a few bytes of padding.
- `sq%04d.bnd` (44) share the magic only: u32 size, count 3, then offset/size pairs of a Sony sound bank (`IECS`
  `Head`...) and its sequence (`IECS` `Sequ`).
- **Names**: `ALL.BND` holds bare file names. The game asks by path (`map\s0001.bnd`), and 0x15e480 (boot) reads the
  table (0x18000 bytes; at most 3,200 entries) into 0x8fc8c0, 0x8c bytes each: name, start sector (0x80), size (0x84),
  hash (0x88). The lookup (0x15e320) compares **hashes only**: the sum over the name of `char * A[i] * B[i]`, A at
  0x228bc0 and B at 0x228c40 (32 entries, primes; names under 32 characters). No two of the 3,114 names collide. How the folder is
  dropped before the hash is not read yet.
- `eneparam.bnd` and `sfx_data.bnd` are entries; `Sfx.bnd` and `Ptcl.bnd` are inside `sfx_data.bnd`. `All.bnd` is the disc file.

| Type | Count | MB | What |
|---|---:|---:|---|
| `adx` | 2,194 | 435 | **not CRI ADX**: Sony ADS (`SShd`/`SSbd`), PS2 ADPCM, 48 kHz, interleave 0x400, 2,092 mono (voices) and 102 stereo |
| `bnd` | 155 | 212 | maps, characters, enemies, menus, the board game |
| `drm` | 83 | 135 | in-engine cutscenes (they name `.cam` source files) |
| `sec` | 234 | 53 | sound effect banks (Sony `IECS` header + body); an `e` suffix for the English set |
| `tex`, `tm2` | 35 | 16 | textures (`tex` holds `.t32` / TIM2 pictures) |
| `scb`, `dsv`, `fmg`, `mso`, others | 412 | 1 | scripts, unknown, messages, movie subtitles |

Inside the BNDs: `mdl` 1,784, `hdl` 660, `tex` 611, `bin` 544, `anm` 451, `dss` 350, `prm` 213, and a few smaller types.

## IOP modules

Load order (0x13a510, after `IOPRP280.IMG`): `sio2man`, `padman`, `libsd`, `sdrdrv`, `cdvdstm`, `modmidi`, `modhsyn`, `mcman`,
`mcserv`, `modsein`, `fssd`, `fssdsyth`, `fsmfstrm`, `fssdivag` (by the strings' order).

| Module | What it is | Uses |
|---|---|---|
| `FSSD` | the sound core: **RPC server 0x101a**; calls the EE's server 0x102a | libsd init, modhsyn |
| `FSSDSYTH` | the synthesizer: sequences and effects on Sony's `modhsyn`, `modmidi`, `modsein` | libsd, timer, fssd |
| `FSMFSTRM` | multi-file streams from the disc: **RPC server 0x4010**; calls the EE's server 0x4020 | cdvdman, timer |
| `FSSDIVAG` | ADPCM stream player on `FSMFSTRM`'s buffers | libsd voice transfers, fssd |

- **None touches the hardware**: no address load of 0xbfxx in the four, nor in `MODHSYN`, `MODMIDI`, `MODSEIN`. Every SPU2
  access is a libsd call, so the engine's native libsd and mixer sit under them as they are.
- All nine (`LIBSD`, `SDRDRV`, `MODMIDI`, `MODHSYN`, `MODSEIN` and the four) go through the engine's `tools/native_irx`:
  655 functions, **0 rejected**; the images take 0x3d800 bytes.
- Every libsd export they import is in the engine. Checked import by import against 0.7.106, one that is used is missing:
  **`thbase` 18, `ReleaseWaitThread`**, called twice in `FSMFSTRM` (its stream state machine; with the module at 0xb8000:
  0xbe564 and 0xbe728). `thbase` 45 and `sysclib` 42 are in `FSSDIVAG`'s import table but nothing calls them.
- **Both ways**: `FSSD` and `FSMFSTRM` call servers the game registers on the EE, from two threads (0x148410: service
  0x102a, handler 0x1482e0, buffer 0x783140; 0x19ead0: service 0x4020, handler 0x19ea70, buffer 0xa36a40). The engine has
  no EE `sceSifRegisterRpc`; `sif.eeServers` takes a C++ handler. Call_Of_Duty_World_At_War_Recomp's
  `runtime/cod5_sif.cpp` runs the game's recompiled handler that way: the scheme to copy.
- The EE side of 0x101a is 0x1479e0-0x1482e0 (`<CallRpcSyncWait>` waits for the last call), of 0x4010 0x19e5b0-0x19ea70.
- The IOP modules advance with the engine's audio provider, which `--mute` does not call: do not use `--mute`.

## Movies

`opening`, `mid`, `ending00/01/02` and the `e` versions of the last four (the `e` files differ from their pair in part). MPEG-2
640x448, 29.97 fps (`MID` 30), and one private stream (0xbd, id `ff a0 00 00`) with an ADS header: **PCM 16-bit little
endian, 48 kHz, stereo**, interleave 512. That is the layout the engine's libmpeg knows. How the game feeds them (libcdvd
streaming, `CDVDSTM`) and how the PCM reaches the speakers (libsdr, `SDRDRV`) is to be read. `mso/us/*.mso` are their subtitles.

## Picture, pad, memory card

- One `sceGsSyncV(0)` and one `sceGsSwapDBuff` per turn of the main loop (0x139374 -> 0x137870): made for 60 fps. To confirm by running.
- Pad (0x146ba0): analog, `scePadSetActAlign` (vibration), and it enters pressure mode where the pad has it.
  Whether the game reads the pressures is not known.
- Memory card: directory `BASLUS-21007-KUON`, with `BASLUS-21007-KUON`, `BASLUS-21007-KUON%02d`, `icon.sys`, `view.ico`.

## What is missing, in order

1. Names for the rest of `libmc`, `libmpeg`, `libcdvd` and `libsif` (the symbol map).
2. `runtime/`: `kuon-headless`, then the nine compiled modules with the EE servers 0x102a and 0x4020.
3. `ReleaseWaitThread` in the engine's module host (for the engine's maintainers).
4. First boot to a stable idle; then the picture (VU1: 22 programs), sound, movies, pad, memory cards.
5. The headless route bot: opening movie, title, first stage.

Apart from 3, no engine gap was found so far; that is from import tables and strings, not from a run.
