# Changelog

All notable changes for players. The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/), and versions follow [Semantic Versioning](https://semver.org/).

## [0.1.4] - 2027-01-02

### Changed
- The log names each room as it is entered and the widescreen shape in use, so that a picture's fault can be found from a report.

### Fixed
- In widescreen and ultrawide, the two cards no longer jump toward the middle of the screen while a help text shows.

## [0.1.3] - 2027-01-01

### Added
- An AppImage for the Steam Deck and other Linux systems, `Kuon_Recomp-<version>-x86_64.AppImage`: the Linux version with the compiler and everything else the build needs inside, so nothing has to be installed. It unpacks beside itself once, then opens the launcher; with `--play` it starts the game, for Steam's Gaming Mode ([#3](https://github.com/TheBozos/Kuon_Recomp/issues/3)).

### Fixed
- The Linux launcher did not start on systems with a glibc older than 2.43, which is most of them: it now needs 2.35 (Ubuntu 22.04 or newer).
- On a Steam Deck, the plain Linux archive now says to use the AppImage, instead of naming packages SteamOS cannot install.
- On Linux, preparing the game runs no more compilers at once than the free memory holds.

## [0.1.2] - 2026-12-30

### Fixed
- The eyes of the women on the title screen's paintings are in their place in widescreen and ultrawide ([#2](https://github.com/TheBozos/Kuon_Recomp/issues/2)).

## [0.1.1] - 2026-12-30

### Fixed
- Slow play and broken sound on slower processors ([#1](https://github.com/TheBozos/Kuon_Recomp/issues/1)): preparing the picture takes a third of the time or less. The pictures are the same.

## [0.1.0] - 2026-12-28

The first version. Built on your PC from your own copy of the North American disc (SLUS-21007).

### Added
- The game runs as a native program: menus, films, all the rooms of the Yin, Yang and Kuon Phases, the endings, Sugoroku, saving and loading on memory cards kept on disk.
- PC Options (Triangle on the title screen, in the Select menu, in Settings and in the pause), in the game's own menus and in the settings window (F2): window or full screen, resolution, render scale, anti-aliasing, texture smoothing and a frame rate above the game's.
- Widescreen: 16:9, 16:10, 21:9, 32:9 and 48:9. You see more of the rooms at the sides, and the menus and the HUD follow the shape.
- Cheats, off by default, in the same places.
- Close Game (Square, in the same menus): closes the game after a confirmation.
- Windows and Linux.

### Known
- Nobody has played the game from start to end yet, and its sound has not been compared with a console's. Please report what you find.
- The opening film stays 4:3.
- The Linux version was tested in WSL (Ubuntu 26.04) only, with no window on a screen and no sound.
