# Kuon_Recomp: notes

How the port of *Kuon* (NTSC-U, `SLUS-21007`) is made, stage by stage, and what each stage found. Written as the work goes.
Addresses are EE addresses in `SLUS_210.07` unless a module is named. "Read" means read in the code, "seen" means seen in a run.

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
- Symbol map: `scripts/symbols.sh` with the reference executables its header lists, two of them stripped and named by
  `tools/symref.py` from their ports' maps: 405 names, 45 of them read by hand (`recomp/kuon_symbols_reviewed.txt`).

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
  0x102a, handler 0x1482e0, buffer 0x783140; 0x19ead0: service 0x4020, handler 0x19ea70, buffer 0xa36a40). How they are
  answered: "The run", SIF.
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

## The run (2026-12-27)

Boot to the main menu, seen: logos (frames 60-655), opening movie (from 656, about 2,660 pictures at two fields each), title
(6060), then the movie again after about 4,000 frames. 14,000 frames ran without a fault. `scripts/routes/main_menu.txt`
(`--pad-script`) skips the movie (Start at 700) and opens the menu (Start at 900): Settings, Begin, Load. Two identical
headless runs gave the same sound file and RAM.

**Frame ends.** The main loop's `sceGsSyncV` (return address 0x137880) ends a frame; the movie player's waits do not (0x197250,
0x198628, 0x199410). `Libraries::syncVWaitsForVblank` is on and the port calls `frameEnd` itself.

**SIF** (`runtime/kuon_sif.cpp`). The servers 0x102a and 0x4020 run on the game's own threads: `sceSifRegisterRpc` (0x110ff8)
notes the server and its thread, a call from a module is queued and wakes it, `sceSifGetNextRequest` (0x1111f0) hands it over.
Running the handler inside the module's call does not work: it waits (0x19ed94). Both servers are called no-wait.

**Module entries.** `tools/native_irx` misses entries that no direct call reaches; `tools/kuon_bozo_audio.py` names them:
`FSMFSTRM` 0x6b98 (a timer handler), `FSSDSYTH` 0x13fc (reached by a tail jump). `FSMFSTRM`'s `ReleaseWaitThread` (`thbase` 18,
not in the engine) is answered as `WakeupThread` (25) until the engine has it. `FSSDIVAG` + 0xf04 spins on a counter: bound to a
43 microsecond `DelayThread`.

**Movies** (`runtime/kuon_movie.cpp`). Sony's sample player (0x197df0, vblank handler 0x1972d0). Its `sceGsSyncPath` in the
vblank handler (return address 0x19732c) is where the port shows the latest decoded picture and ends the frame. **`mpegOptions` must be the
SDK's layout** (`referenceLayout = false`, `sdkDemux`, `callbacksOnCaller`, as the other ports of this player): the engine's default is
TMB's layout, which wrote the callbacks' records at 0xa63f8c, over the loaded `Font.ccm` (0xa639c0). Nothing failed; letters were
missing from every menu.

**Drawing** (`runtime/kuon_gs.cpp`, `kuon_dma.cpp`). CT24 screens, 512x448, at FBP 0 and 0x70; Z at 0xe0. The game calls
`sceGsPutDrawEnv` and `sceGsExecLoadImage`, which the reader is given too. An IMAGE tag and its data come in different
DIRECTs, so the count left is carried from packet to packet. The font (T4HH, TBP 0) lives in the first screen's alpha
byte: a texture in the alpha byte is never "the other screen's picture". Effect buffers at FBP 0x150 and 0x158 share their
memory with textures (block 0x2a00): a texture uploaded since the buffer's last draw is the texture, not the buffer's picture.

**VU1.** Eight of the 20 images stay resident: 0x141d20 sends them with `sceDmaSend` at boot (from 0x13ac3c) and after a movie
(0x195c60). The engine answers `sceDmaSend` (0x102428) without telling the port, so the port overrides it for channel 1; without
that the programs were started at empty addresses and the phase selection had no picture. The translator
(`tools/kuon_vu1_gen.py`) counts the cycles a pair waits for its operands: the shadow program (`vu1_222bdc`, 0x2868) reads Q six
pairs after its division and relies on one such wait. Without it each batch's first vertex took the Q before, and the shadow
drew black shapes across the picture. `KUON_VU1_CALLS=1` lists every program start.

**First stage.** `scripts/routes/first_stage.txt` begins the Yin Phase, skips the scenes and walks in "Garden: West" (control
from about frame 3800). Seen: phase and difficulty selection, the opening letter, loading screens, the scenes with their subtitles,
walking with the D-pad, collisions, a camera change, the button animations, the in-game menu (Select) and the pause (Start).
24,000 frames there without a fault. The loading titles are made of particles that gather into the words: not a fault. The
letter's sound is a loud low rumble on the disc too (stream at sector 0x79a10, `SShd` header, ADPCM, 48 kHz, interleave
0x400): the port's output is that stream decoded, sample for sample.

**Font.** `Font.ccm` at 0xa639c0: ranges at +0x20 (first, last, first glyph; 12 bytes), glyphs of 24 bytes; lookup 0x174400.

Known problems:

- A black shape at the right edge of the phase and difficulty screens: the game's own picture or a fault, not known.
- The pouch by the body in the first garden could not be picked up with Cross or Circle from where the test stood: the
  position, the button or a fault, not known.
- Drawing over a movie (the subtitles, callbacks at `gp` - 0x7a8c and - 0x7a90) is not shown.
- `sceGsExecStoreImage` (0x101910, called at 0x16918c and 0x185084) is not answered.
- Not tried: a window with sound, a real pad, the analog stick, memory cards, Load, a fight, the other rooms, the Yang Phase.

`KUON_TRACE_UPLOADS`, `KUON_TRACE_PRIMS` and `KUON_TRACE_DMA_FROM` count the reader's own frames, which run behind the
capture's by the movie's.

## What is missing, in order

1. Memory cards and Load; items and a fight; movie subtitles; the window with sound and a real pad.
2. The headless route bot: opening movie, title, first stage.
3. In the engine (for its maintainers): the native `sceDmaSend` not calling `dmaStarted`; `ReleaseWaitThread` in the module host; `recompile.py` finding entries reached
   only by a tail jump or following one.
