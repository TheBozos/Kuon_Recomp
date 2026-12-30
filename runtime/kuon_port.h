// Kuon's native port boundary.
#pragma once
#include "bozo/libs/libraries.h"
#include "bozo/port.h"
#include "bozo/state.h"
#include <cstdint>
#include <vector>

namespace kuon
{
    // The port's overrides (runtime/kuon_port.cpp).
    void install(Runtime &rt, bozo::port::Registry &registry, bozo::libs::Libraries &libraries);
    // The IOP modules (runtime/kuon_audio.cpp): module loads, SIF transfers, the game's sound modules.
    void installAudio(bozo::libs::Libraries &libraries);
    // The embedded module's load (sceSifLoadModuleBuffer).
    void installModuleLoads(bozo::port::Registry &registry);
    // The game's EE RPC servers the IOP modules call (runtime/kuon_sif.cpp).
    constexpr uint32_t kNoReply = 0xffffffc0u; // the IOP address of a reply nobody waits for (its transfer is dropped)
    void installSif(bozo::port::Registry &registry);
    void serializeSif(bozo::state::Archive &a, bozo::libs::Libraries &libraries);
    // The game's VIF1 / GIF transfers fed to the native GS reader (runtime/kuon_dma.cpp).
    void installDrawing(bozo::libs::Libraries &libraries, uint8_t *ram);
    // GIF packets the library would send with a GIF DMA of its own (libgraph's environments and images).
    void sendGif(uint32_t address, uint32_t qwords);
    // A source chain to VIF1 from its first tag (the tags' VIF codes included).
    void sendVif1(uint32_t tag);
    // Waits until the drawing thread has read every transfer started so far: before the frame is taken, a save state,
    // or a read of the GS's memory.
    void drainDrawing();
    // VU1's packets on their way to the GS reader (kuon_vu1.cpp's kicks): room for one, then its bytes; and VIF1's MARK.
    constexpr size_t kPacketRoom = 16384;
    uint8_t *gsRoom();
    void gsSend(size_t size);
    void gsMark(uint16_t object);
    // The transfers started from now on are this part of the afterimage effect (kuon_gs.h, setTrail; 0: none).
    void setTrail(uint8_t part);
    // A movie's pictures are being uploaded (kept out of the texture tools).
    bool moviePlaying();
    // A GIF chain sent while a movie plays: its subtitles, taken here instead of by the GS reader (kuon_movie.cpp).
    bool movieSubtitles(uint32_t chain, const std::vector<uint32_t> &words);
    // The movie player's display (runtime/kuon_movie.cpp); the main loop runs again: the movie is over.
    void installMovie(bozo::port::Registry &registry);
    void movieOver();
    // The port's save-state section.
    void installState(bozo::state::Sections &sections);
} // namespace kuon
