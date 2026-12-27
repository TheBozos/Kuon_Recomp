// Kuon's native port boundary. No hardware execution or interpreter fallback.
//
// Each registerFunction(0x...) below is listed for bozo-externals by tools/kuon_overrides_list.py, so a direct call
// reaches the port's function.
#include "kuon_port.h"
#include "kuon_functions.h"
#include "kuon_gs.h"
#include "kuon_vu1.h"

#include <cstdint>
#include <cstring>

namespace kuon
{
    namespace
    {
        void returnValue(R5900Context *ctx, int64_t v)
        {
            ctx->r[2].ud[0] = static_cast<uint64_t>(v);
            ctx->pc = ctx->r[31].uw[0];
        }

        // libcdvd 2.8 has two disc-ready calls: sceCdDiskReady (0x11b670, answered by BozoEngine) and the new one
        // (0x11b868, "NEW DiskReady Call", server 0x8000059c) the stream code calls. Always ready (2, SCECdComplete).
        void cdDiskReadyNew(uint8_t *, R5900Context *ctx, Runtime *) { returnValue(ctx, 2); }

        // libdev's resets and control bits of VIF0, VIF1, VU0 and VU1 (the boot, 0x13ab40 and 0x141e00): there is no VIF
        // FIFO and no vector unit to reset. The programs of VU1 run as translated C++ (runtime/kuon_vu1.cpp).
        void nothingToReset(uint8_t *, R5900Context *ctx, Runtime *) { returnValue(ctx, 0); }

        // sceGsSyncV (0x1010b8): the wait for the next vblank (Libraries::syncVWaitsForVblank). The main loop's
        // (0x137870 waits, then swaps the buffers) is the end of a game frame: what was drawn so far is the frame. The
        // movie player's waits (0x197250, 0x198628, 0x199410) end none.
        void gsSyncV(uint8_t *, R5900Context *ctx, Runtime *rt)
        {
            const bool mainLoop = ctx->r[31].uw[0] == 0x137880u;
            if (mainLoop)
            {
                static uint64_t frames = 0;
                movieOver();
                drainDrawing();
                gs::nextFrame();
                gs::report(++frames);
                vu1::report(frames);
            }
            bozo::port::callLibrary(rt, ctx, 0x1010b8);
            if (mainLoop)
            {
                const uint64_t field = ctx->r[2].ud[0];
                bozo::port::frameEnd(rt, ctx);
                ctx->r[2].ud[0] = field;
            }
        }

        // sceGsPutDrawEnv(env) (0x100cd8): the drawing environment (FRAME, ZBUF, XYOFFSET, SCISSOR, TEST, the clear), a
        // GIF tag and its NLOOP qwords sent through PATH3 (sceGsSwapDBuff, after each frame).
        void gsPutDrawEnv(uint8_t *ram, R5900Context *ctx, Runtime *)
        {
            const uint32_t env = ctx->r[4].uw[0];
            uint32_t tag;
            std::memcpy(&tag, ram + (env & 0x1fffff0u), 4);
            sendGif(env, 1u + (tag & 0x7fffu));
            returnValue(ctx, 0);
        }

        // sceGsExecLoadImage(packet, pixels) (0x101790): the transfer's registers and its IMAGE tag (6 qwords, the tag's
        // NLOOP at +0x50), then the pixels, both through PATH3.
        void gsExecLoadImage(uint8_t *ram, R5900Context *ctx, Runtime *)
        {
            const uint32_t packet = ctx->r[4].uw[0], pixels = ctx->r[5].uw[0];
            uint32_t tag;
            std::memcpy(&tag, ram + ((packet + 0x50u) & 0x1fffff0u), 4);
            sendGif(packet, 6u);
            sendGif(pixels, tag & 0x7fffu);
            returnValue(ctx, 0);
        }

        // sceDmaSend(channel, tag) (0x102428). The frame's lists start their channel's registers and reach the drawing
        // that way; 0x141d20 sends VU1's eight resident programs with this call (at the boot and after each movie), which
        // the engine's own answers without drawing. The movie player's go to the GIF: its picture, shown by kuon_movie.cpp.
        void dmaSend(uint8_t *, R5900Context *ctx, Runtime *rt)
        {
            if ((ctx->r[4].uw[0] & 0x1fffffffu) == 0x10009000u)
                sendVif1(ctx->r[5].uw[0]);
            bozo::port::callLibrary(rt, ctx, 0x102428);
        }
    } // namespace

    void install(Runtime &, bozo::port::Registry &r, bozo::libs::Libraries &libraries)
    {
        libraries.syncVWaitsForVblank = true;
        // libmpeg as the SDK lays it out and runs it: the player is Sony's sample (kuon_movie.cpp), whose callbacks take
        // the locks its other threads hold. The engine's default is another game's layout, which writes each callback's
        // record where that game's heap is: here over the loaded font map (letters missing from every menu).
        libraries.mpegOptions = {.referenceLayout = false, .paced = false, .sdkNodata = true, .picturesAhead = 32,
                                 .sdkDemux = true, .callbacksOnCaller = true};
        installMovie(r);
        installModuleLoads(r);
        installSif(r);
        r.registerFunction(0x11b868, cdDiskReadyNew); // libcdvd's new sceCdDiskReady
        r.registerFunction(0x102d40, nothingToReset); // sceDevVif0Reset (VIF0_FBRST = 1, VIF0_ERR = 6)
        r.registerFunction(0x103070, nothingToReset); // sceDevVif1Reset (VIF1_FBRST = 1, VIF1_ERR = 6)
        r.registerFunction(0x1028a0, nothingToReset); // sceDevVu1Reset (FBRST |= 0x200)
        r.registerFunction(0x102998, nothingToReset); // sceDevVu1PutTBit (FBRST bit 0x800)
        r.registerFunction(0x104e20, nothingToReset); // sceVpu0Reset (VIF0 and VU0 reset, two qwords to VIF0's FIFO)
        r.registerFunction(0x100cd8, gsPutDrawEnv);   // sceGsPutDrawEnv
        r.registerFunction(0x101790, gsExecLoadImage); // sceGsExecLoadImage
        r.registerFunction(0x102428, dmaSend);        // sceDmaSend
        r.registerFunction(0x1010b8, gsSyncV);        // sceGsSyncV: the frame's end
    }
} // namespace kuon
