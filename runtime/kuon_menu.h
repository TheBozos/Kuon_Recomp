// The port's options in the game's own menus (runtime/kuon_menu.cpp): video, cheats, closing the game.
#pragma once
#include <cstdint>
#include <functional>

namespace bozo::libs { struct PadState; class PadInput; }

namespace kuon::menu
{
    struct Host
    {
        bool video = false;         // the window's settings are there (the window build with its window)
        std::function<void()> quit; // ends the game, as closing its window does
    };
    void install(Host host);
    // The pad the game reads, watched for the pages' buttons (kept from the game while a page is open).
    bozo::libs::PadInput *wrap(bozo::libs::PadInput *inner);
    // At each frame's end, on the game's thread, before the frame is taken: the pages drawn over it.
    void frame(uint8_t *ram);
} // namespace kuon::menu
