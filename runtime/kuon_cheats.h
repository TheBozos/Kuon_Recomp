// Kuon's cheats: the toggles, items and room warp of the window's Cheats tab (F2, runtime/app/kuon_cheats_ui.cpp) and, for
// runs without a window, the environment (KUON_CHEAT_HEALTH=1, KUON_CHEAT_ITEMS=1, KUON_CHEAT_KILLS=1,
// KUON_CHEAT_PHASES=1, KUON_WARP=<map>:<entry>). Applied on the game's thread at each frame's end (runtime/kuon_main.cpp).
//
// Tests only: KUON_POKE=<addr>=<value>[/<bytes>][@<first>[-<last>]],... writes into the game's RAM at each frame's end
// (hexadecimal address and value; 1, 2 or 4 bytes, 4 by default).
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace kuon::cheats
{
    enum class Cheat
    {
        InfiniteHealth, // the character's life kept full, the ailments with it
        InfiniteItems,  // cards, medicines and the like never run out
        OneHitKills,    // every enemy's life kept at 1
        AllPhases,      // the title's three phases counted as finished: the Kuon phase can be chosen
    };
    bool enabled(Cheat cheat);
    void setEnabled(Cheat cheat, bool on);

    // A door of the game's own: the room and the camera whose start position the game puts the character at there.
    struct Warp
    {
        uint8_t map;   // the room (s%04d on the disc)
        uint8_t entry; // the camera
        uint8_t from;  // the room this door is in
    };
    extern const Warp kWarps[];
    extern const size_t kWarpCount;
    // The room's name as the game shows it ("" when unknown).
    std::string roomName(int map);
    // A room change made at the next frame the character is under control (not in an event, a menu or a load).
    void requestPuzzle(int number); // the console's: opens puzzle 1 (rings), 2 (dolls) or 3 (zodiac) where the game is
    int takePuzzle();              // the one asked for, once (0: none)
    void requestWarp(int map, int entry);
    // The room the game is in; -1 outside of play.
    int room();

    // What the character can carry: read from the game's own item table once a game has loaded it.
    struct Item
    {
        uint16_t id;
        std::string name;
        uint8_t count;
    };
    std::vector<Item> items();
    // One more of an item (documents: read), at the next frame of play.
    void give(uint16_t id);

    // Once a frame, on the game's thread.
    void apply(uint64_t frame, uint8_t *ram);
    // The Cheats tab (window build only).
    void registerMenu();
} // namespace kuon::cheats
