// The headless runner driven by another program (--console): one command a line on the standard input, read at the end of a
// game frame while no frame is asked for; the answers start with "> ". tools/kuon_play.py plays the game with it.
//   run <n>                    n frames more, then "> frame <number>"
//   runto <n> <addr> <mask> <value>  the same, ended early when the byte at addr, masked, is the value ("> frame N hit")
//   pad <buttons> <lx> <ly>    player 1's buttons (hexadecimal, the pad's bits) and left stick (0-255), until changed
//   read <addr> <count>        bytes of the game's RAM, in hexadecimal
//   write <addr> <bytes>       bytes into it
//   warp <map> <entry>, cheat <0-3> <0|1>, give <item>     kuon_cheats.h
//   puzzle <1-3>               opens the rings, the dolls or the zodiac
//   save <file>, load <file>   a save state, made or taken at the next frame
//   shot                       a picture of the frame shown ("> shot <file>"; the window's runs, with --capture-dir)
//   quit
// The numbers of addresses are hexadecimal, the others decimal.
#pragma once
#include "bozo/libs/pad.h"
#include <cstdint>
#include <functional>
#include <string>

namespace kuon::console
{
    struct Host
    {
        std::function<void(const std::string &)> save, load;
        std::function<void()> stop;
        std::function<std::string()> shot; // a picture of the frame shown (a hidden window's run): its file, "" without one
    };
    // The controller the console holds.
    bozo::libs::PadInput *pad();
    // At each frame's end, on the game's thread: returns when a frame is to run.
    void frame(uint64_t frame, uint8_t *ram, const Host &host);
} // namespace kuon::console
