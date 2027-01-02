// Kuon's native port boundary. No hardware execution or interpreter fallback.
//
// Each registerFunction(0x...) below is listed for bozo-externals by tools/kuon_overrides_list.py, so a direct call
// reaches the port's function.
#include "kuon_port.h"
#include "kuon_menu.h"
#include "kuon_cheats.h"
#include "kuon_functions.h"
#include "kuon_gs.h"
#include "kuon_vu1.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace kuon
{
    namespace
    {
        void returnValue(R5900Context *ctx, int64_t v)
        {
            ctx->r[2].ud[0] = static_cast<uint64_t>(v);
            ctx->pc = ctx->r[31].uw[0];
        }

        // Whether a generated function called by an override came back finished. The game's threads switch inside functions:
        // a switched one returns at once, with its place in ctx, and goes on later from there without the override, so
        // nothing of the context is the override's to read or write then.
        bool finished(const R5900Context *ctx, uint32_t caller) { return ctx->pc == caller && !ctx->leaving; }

        // libcdvd 2.8 has two disc-ready calls: sceCdDiskReady (0x11b670, answered by BozoEngine) and the new one
        // (0x11b868, "NEW DiskReady Call", server 0x8000059c) the stream code calls. Always ready (2, SCECdComplete).
        void cdDiskReadyNew(uint8_t *, R5900Context *ctx, Runtime *) { returnValue(ctx, 2); }

        // libdev's resets and control bits of VIF0, VIF1, VU0 and VU1 (the boot, 0x13ab40 and 0x141e00): there is no VIF
        // FIFO and no vector unit to reset. The programs of VU1 run as translated C++ (runtime/kuon_vu1.cpp).
        void nothingToReset(uint8_t *, R5900Context *ctx, Runtime *) { returnValue(ctx, 0); }

        bozo::libs::Libraries *g_libraries = nullptr;

        // sceMcGetDir (0x11d108): a name without a wildcard that is not in its folder is 0 entries; -4 is for a folder
        // that is not there. BozoEngine 0.7.106 answers -4 to both, and the game's save and load screens take any
        // negative result for a bad card ("Check failed!", 0x145d90), so a card without a save was refused.
        void mcGetDir(uint8_t *ram, R5900Context *ctx, Runtime *rt)
        {
            std::string name;
            for (uint32_t a = ctx->r[6].uw[0] & 0x1FFFFFFu; ram[a] && name.size() < 256; ++a)
                name.push_back(static_cast<char>(ram[a]));
            const uint32_t port = ctx->r[4].uw[0];
            bozo::port::callLibrary(rt, ctx, 0x11d108);
            if (!g_libraries || port > 1 || !g_libraries->mc.pending || g_libraries->mc.result != -4)
                return;
            const size_t start = name.find_first_not_of('/'), slash = name.rfind('/');
            const bool inRoot = slash == std::string::npos || slash < start;
            if (inRoot || g_libraries->mc.card(static_cast<int>(port)).exists(name.substr(start, slash - start)))
                g_libraries->mc.result = 0;
        }

        // sceGsSyncV (0x1010b8): the wait for the next vblank (Libraries::syncVWaitsForVblank). The main loop's
        // (0x137870 waits, then swaps the buffers) is the end of a game frame: what was drawn so far is the frame. The
        // movie player's waits (0x197250, 0x198628, 0x199410) end none.
        void gsSyncV(uint8_t *ram, R5900Context *ctx, Runtime *rt)
        {
            const bool mainLoop = ctx->r[31].uw[0] == 0x137880u;
            if (mainLoop)
            {
                static uint64_t frames = 0;
                movieOver();
                drainDrawing();
                menu::frame(ram);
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
                if (const int puzzle = cheats::takePuzzle()) // (the script command 0x15e's start, 0x1a4ea0)
                {
                    const R5900Context kept = *ctx;
                    ctx->r[4].ud[0] = static_cast<uint64_t>(puzzle);
                    ctx->r[31].ud[0] = kept.pc;
                    func_0x1a4ea0(ram, ctx, rt);
                    if (finished(ctx, kept.pc))
                        *ctx = kept;
                }
            }
        }

        // equip(character, hand, kind, id) (0x152020): a card put in a hand, 0 or 1. A pick-up of the Kuon phase (room 2's
        // event 64: script command 0x4a with 2, 1, 7) names a hand 2: the card's model would be loaded past the two hands'
        // buffers, over the table of what is held (0x8fa560) and all that follows. Not equipped; the card is in the bag.
        void equip(uint8_t *ram, R5900Context *ctx, Runtime *rt)
        {
            if (ctx->r[5].uw[0] > 1u)
                return returnValue(ctx, 0);
            func_0x152020(ram, ctx, rt);
        }

        // The sound core's calls (0x147f90): command 0x900 (sceSdVoiceTrans) answers the bytes sent, which the disc's libsd
        // rounds up to its blocks of 64 and the engine's does not. A bank's loader (0x149a80) compares the answer with the
        // rounded size: the last block of a sample file never matched, and the bank was given up before it was bound.
        // Asked in whole blocks, as the hardware sends them, the answer is the same (the call may switch threads, so its
        // answer is not the override's to change).
        void soundCall(uint8_t *ram, R5900Context *ctx, Runtime *rt)
        {
            if (ctx->r[6].uw[0] == 0x900u)
                ctx->r[11].ud[0] = (ctx->r[11].uw[0] + 63u) & ~63u;
            func_0x147f90(ram, ctx, rt);
        }

        // load(...) (0x138b80, which jumps to 0x181d80): a file read at once. It uses stream 0, as the queue of files read
        // during play does (0x1818e0; the one being read is [0x257b68], step 5 at +0x124). A door used while the room's sound
        // bank is still being read, in its first quarter of a second, pauses that stream, finds it in use and tries again
        // for ever. The queue's read is let finish first, with the game's own step. That step may switch threads, so its
        // return address is a function of its own (kLoadGoesOn: an sprintf of the C library nothing calls), and what the
        // load was asked is kept on the game's stack.
        constexpr uint32_t kLoadGoesOn = 0x1296e8u, kLoadKept = 0x90u;
        constexpr int kLoadRegisters[] = {4, 5, 6, 7, 8, 9, 10, 31};

        bool queueReads(const uint8_t *ram)
        {
            uint32_t entry, step;
            std::memcpy(&entry, ram + 0x257b68, 4);
            if (!entry)
                return false;
            std::memcpy(&step, ram + ((entry + 0x124u) & 0x1ffffffu), 4);
            return step == 5u;
        }

        void loadGoesOn(uint8_t *ram, R5900Context *ctx, Runtime *rt)
        {
            while (queueReads(ram))
            {
                ctx->r[31].ud[0] = kLoadGoesOn;
                func_0x1818e0(ram, ctx, rt);
                if (!finished(ctx, kLoadGoesOn))
                    return;
            }
            uint32_t at = ctx->r[29].uw[0] & 0x1ffffffu;
            for (const int r : kLoadRegisters)
                std::memcpy(&ctx->r[r], ram + at, 16), at += 16;
            ctx->r[29].ud[0] = static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(ctx->r[29].uw[0] + kLoadKept)));
            func_0x181d80(ram, ctx, rt);
        }

        void loadNow(uint8_t *ram, R5900Context *ctx, Runtime *rt)
        {
            if (!queueReads(ram))
                return func_0x181d80(ram, ctx, rt);
            ctx->r[29].ud[0] = static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(ctx->r[29].uw[0] - kLoadKept)));
            uint32_t at = ctx->r[29].uw[0] & 0x1ffffffu;
            for (const int r : kLoadRegisters)
                std::memcpy(ram + at, &ctx->r[r], 16), at += 16;
            loadGoesOn(ram, ctx, rt);
        }

        // The cutscenes' afterimage (0x185000), each frame: 0x184cf0 draws the screen small (128 x 112, block 0x2a00), the
        // game reads it back to one of two buffers (0xa16c90, by [0x257fec] in turn), sends the other, the last frame's,
        // to the same block, and 0x184a00 blends it over the screen. The two are images of the renderer's instead.
        void afterimage(uint8_t *ram, R5900Context *ctx, Runtime *rt)
        {
            const R5900Context kept = *ctx;
            uint32_t turn;
            std::memcpy(&turn, ram + 0x257fec, 4);
            turn &= 1u;
            const auto part = [&](void (*draw)(uint8_t *, R5900Context *, Runtime *), uint8_t trail)
            {
                ctx->r[31] = kept.r[31];
                setTrail(trail);
                draw(ram, ctx, rt);
                setTrail(0);
                return finished(ctx, kept.r[31].uw[0]);
            };
            if (!part(func_0x184cf0, static_cast<uint8_t>(1u + turn)))
                return;
            const uint32_t next = 1u - turn;
            std::memcpy(ram + 0x257fec, &next, 4);
            part(func_0x184a00, static_cast<uint8_t>(3u + next));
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

        // The camera (0x325640, [0x257b00]): +0x270 the projection to the GS's pixels, +0x330 the one to the clip space
        // (its x and y have one limit: equal in the game's own), +0x3b0 from there to the pixels. 0x138110 builds them,
        // 0x137a60 multiplies them by the view each frame.
        constexpr uint32_t kCamera = 0x325640u;

        // The menus' 3D (0x1d42f0, the title's and the Select menu's) is their backdrop, cloths hung across the 4:3 screen:
        // its view is left as it is, and stretched over the whole picture with the borders. The phase and difficulty screens
        // (0x187720) show the characters before a cloth.
        gs::View g_view = gs::View::Room;

        // Widescreen: the two projections' x narrowed to the picture's shape, whatever they were at. Untouched in 4:3.
        void widenCamera(uint8_t *ram)
        {
            const float aspect = gs::widescreenAspect();
            const float want = aspect > 0.0f && g_view != gs::View::Menu ? (4.0f / 3.0f) / aspect : 1.0f;
            gs::noteView(aspect, g_view);
            const auto at = [&](uint32_t offset) { return reinterpret_cast<float *>(ram + kCamera + offset); };
            float *const pixels = at(0x270), *const clip = at(0x330), *const toPixels = at(0x3b0);
            if (clip[5] == 0.0f || clip[0] == clip[5] * want)
                return;
            clip[0] = clip[5] * want;
            pixels[0] = clip[0] * toPixels[0];
        }

        void buildProjection(uint8_t *ram, R5900Context *ctx, Runtime *rt)
        {
            const bool camera = (ctx->r[4].uw[0] & 0x1fffffffu) == kCamera + 0x270u;
            const uint32_t caller = ctx->r[31].uw[0];
            func_0x138110(ram, ctx, rt);
            if (camera && finished(ctx, caller)) // (else the next view does it)
                widenCamera(ram);
        }

        void buildView(uint8_t *ram, R5900Context *ctx, Runtime *rt)
        {
            const uint32_t caller = ctx->r[31].uw[0];
            static const bool trace = std::getenv("KUON_TRACE_VIEW") != nullptr; // the kinds of view built, as they change
            static uint32_t last = 0;
            if (trace && caller != last)
                std::printf("[kuon:view] frame %llu: from %x\n", static_cast<unsigned long long>(gs::frame()), last = caller);
            g_view = caller >= 0x1d42f0u && caller < 0x1d4e60u   ? gs::View::Menu
                     : caller >= 0x187720u && caller < 0x187a00u ? gs::View::Figures
                     : ram[0xa38620] >= 3 && ram[0xa38624] == 3   ? gs::View::Puzzle
                                                                 : gs::View::Room;
            // For a player's log: where the game is, and the picture's shape.
            static int room = -1;
            static float shape = -1.0f;
            if (const float now = gs::widescreenAspect(); ram[0x3a6419] != room || now != shape)
            {
                room = ram[0x3a6419], shape = now;
                std::printf("[kuon] room %d, phase %d, widescreen %s%.3f, frame %llu\n", room, int(ram[0x3a6424]), shape > 0.0f ? "" : "off ",
                            double(shape), static_cast<unsigned long long>(gs::frame()));
            }
            widenCamera(ram); // (the option or the kind of view changed since the projection was built)
            func_0x137a60(ram, ctx, rt);
        }

        // Widescreen: what the camera leaves out. Each fixed camera has a list of the room's objects it does not draw
        // (0x133b10). In a wide picture the ones outside the 4:3 part are missing at the sides: they are drawn with the rest,
        // between two VIF MARK codes (which do nothing on the console), and kuon_gs.cpp keeps those the 4:3 part does not show.
        constexpr uint32_t kObjects = 0x6a1450u, kObjectStride = 0x1c0u, kObjectCount = 768u;
        bool g_leftOut[kObjectCount] = {};

        uint32_t objectNumber(uint32_t object) { return ((object & 0x1ffffffu) - kObjects) / kObjectStride; }

        // 0x135350(object): whether it is drawn. Asked by the frame's list of objects (0x185da0): the camera's own reason not
        // to draw it set aside. The others (removed, faded out, behind the camera, another room's) stand.
        void isDrawn(uint8_t *ram, R5900Context *ctx, Runtime *rt)
        {
            const uint32_t object = ctx->r[4].uw[0] & 0x1ffffffu;
            const uint32_t number = objectNumber(object), caller = ctx->r[31].uw[0];
            const bool listed = caller == 0x185dc4u && object >= kObjects && number < kObjectCount;
            if (listed)
                g_leftOut[number] = false;
            func_0x135350(ram, ctx, rt);
            if (!listed || !finished(ctx, caller))
                return;
            if (ctx->r[2].uw[0] || gs::widescreenAspect() <= 0.0f || ram[object + 2] || ram[0x3a6415] == 4)
                return;
            uint32_t model, solid;
            std::memcpy(&solid, ram + object + 0x10cu, 4);
            std::memcpy(&model, ram + object + 0x0cu, 4);
            uint16_t kind;
            std::memcpy(&kind, ram + ((model + 0xau) & 0x1ffffffu), 2);
            // Scenery (3) and what opens between two parts of it (4 and 10: 0x13c3f0 hides them when both are).
            if (!(solid & 0x7fffffffu) || (kind != 3 && kind != 4 && kind != 10))
                return;
            g_leftOut[number] = true;
            ctx->r[2].ud[0] = 1;
        }

        // 0x133b10(object number): whether the camera draws it. Asked for the flames and other effects tied to an object
        // (0x14c950): shown with the object at the sides of a wide picture. And for the part of the room an enemy stands on
        // (0x15f580), without which it is neither drawn nor hit: a wide picture shows it, so the enemy is there too.
        void cameraDraws(uint8_t *ram, R5900Context *ctx, Runtime *rt)
        {
            const uint32_t number = ctx->r[4].uw[0];
            const uint32_t caller = ctx->r[31].uw[0];
            const bool follows = caller == 0x14c9b0u || caller == 0x15f618u;
            func_0x133b10(ram, ctx, rt);
            if (follows && finished(ctx, caller) && !ctx->r[2].uw[0] && gs::widescreenAspect() > 0.0f && number < kObjectCount &&
                gs::hiddenShown(static_cast<uint16_t>(number + 1)))
                ctx->r[2].ud[0] = 1;
        }

        // 0x137540(object): its packets, written from [0x257eb0] on. An object's closing mark is written after it, or before
        // the next one when the game's thread was switched inside it.
        void drawObject(uint8_t *ram, R5900Context *ctx, Runtime *rt)
        {
            static bool open = false;
            const uint32_t number = objectNumber(ctx->r[4].uw[0]), caller = ctx->r[31].uw[0];
            const bool leftOut = number < kObjectCount && g_leftOut[number];
            const auto mark = [ram](uint32_t code)
            {
                uint32_t at;
                std::memcpy(&at, ram + 0x257eb0u, 4);
                const uint32_t tag[4] = {0x10000000u, 0, 0x07000000u | code, 0}; // a DMA cnt of no data, its VIF codes
                std::memcpy(ram + (at & 0x1fffff0u), tag, 16);
                at += 16;
                std::memcpy(ram + 0x257eb0u, &at, 4);
            };
            if (leftOut || open)
                mark(leftOut ? number + 1 : 0);
            open = leftOut;
            func_0x137540(ram, ctx, rt);
            if (leftOut && finished(ctx, caller))
            {
                mark(0);
                open = false;
            }
        }
    } // namespace

    void install(Runtime &, bozo::port::Registry &r, bozo::libs::Libraries &libraries)
    {
        g_libraries = &libraries;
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
        r.registerFunction(0x11d108, mcGetDir);       // sceMcGetDir: 0 for a name that is not there
        r.registerFunction(0x102d40, nothingToReset); // sceDevVif0Reset (VIF0_FBRST = 1, VIF0_ERR = 6)
        r.registerFunction(0x103070, nothingToReset); // sceDevVif1Reset (VIF1_FBRST = 1, VIF1_ERR = 6)
        r.registerFunction(0x1028a0, nothingToReset); // sceDevVu1Reset (FBRST |= 0x200)
        r.registerFunction(0x102998, nothingToReset); // sceDevVu1PutTBit (FBRST bit 0x800)
        r.registerFunction(0x104e20, nothingToReset); // sceVpu0Reset (VIF0 and VU0 reset, two qwords to VIF0's FIFO)
        r.registerFunction(0x100cd8, gsPutDrawEnv);   // sceGsPutDrawEnv
        r.registerFunction(0x101790, gsExecLoadImage); // sceGsExecLoadImage
        r.registerFunction(0x102428, dmaSend);        // sceDmaSend
        r.registerFunction(0x152020, equip);          // a card in a hand that is not there
        r.registerFunction(0x138b80, loadNow);        // a file read at once, after the one being read
        r.registerFunction(0x1296e8, loadGoesOn);     // (its place to go on from)
        r.registerFunction(0x147f90, soundCall);      // sceSdVoiceTrans in whole blocks
        r.registerFunction(0x185000, afterimage);      // the cutscenes' afterimage
        r.registerFunction(0x138110, buildProjection); // the camera's projection (widescreen)
        r.registerFunction(0x135350, isDrawn);         // the camera's hidden scenery (widescreen)
        r.registerFunction(0x137540, drawObject);
        r.registerFunction(0x133b10, cameraDraws);
        r.registerFunction(0x137a60, buildView);       // the camera's matrices, each frame (widescreen)
        r.registerFunction(0x1010b8, gsSyncV);        // sceGsSyncV: the frame's end
    }
} // namespace kuon
