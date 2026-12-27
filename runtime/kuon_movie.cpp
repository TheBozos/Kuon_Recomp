// The movies: Sony's sample player (0x197df0, started by 0x195760) decoding with BozoEngine's native libmpeg, its
// pictures shown by the port, its sound through the game's own stream driver.
//
// The player's vblank handler (0x1972d0, INTC 2) runs once the display is on (0x197240: gp - 0x7aac): sceGsSyncPath
// (0x197324) every field, and on an even field with a picture ready the flip (sceGsSwapDBuff, 0x197394) and the
// picture's GIF DMA, whose end interrupt (0x197290) gives its buffer back. The main thread's loop only rotates the ready
// queue, so no frame ends there. There is no GS: libmpeg's decoded pictures come here
// (bozo::render::setMoviePictureHook), and the handler's sceGsSyncPath publishes the latest one over the whole screen
// and ends the host frame, a frame a field, as sceGsSyncV does outside the movies (runtime/kuon_port.cpp).
// KUON_TRACE_MOVIES=1 prints the fields shown. From the Duelists of the Roses port's.
#include "kuon_gs.h"
#include "kuon_functions.h"
#include "kuon_port.h"
#include "bozo/port.h"
#include "bozo/render/movie.h"
#include "bozo/render/renderer.h"
#include "bozo/render/texture.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <mutex>

namespace kuon
{
    namespace
    {
        constexpr uint32_t kSceGsSyncPath = 0x101150, kHandlerField = 0x19732c, kSubtitleChain = 0xa5b910;
        std::mutex g_mutex;
        std::shared_ptr<const bozo::render::Texture> g_picture;
        uint64_t g_version = 0, g_fields = 0;
        std::atomic<bool> g_playing{false};
        std::vector<uint32_t> g_subtitles, g_nextSubtitles; // GIF packets: the lines shown, and the ones being drawn

        void onPicture(uint32_t, uint32_t width, uint32_t height, const uint8_t *rgba)
        {
            auto t = std::make_shared<bozo::render::Texture>();
            t->width = width;
            t->height = height;
            t->rgba.resize(static_cast<size_t>(width) * height);
            std::memcpy(t->rgba.data(), rgba, t->rgba.size() * 4);
            for (uint32_t &p : t->rgba)
                p |= 0xFF000000u; // the movie is opaque
            t->key = 0x6b756f6e6d6f7600ull; // "kuonmov"
            std::lock_guard<std::mutex> lock(g_mutex);
            t->version = ++g_version;
            g_picture = std::move(t);
        }

        // The latest picture over the whole 640 x 448 screen, as the frame.
        void showPicture(bool film)
        {
            drainDrawing();
            std::shared_ptr<const bozo::render::Texture> picture;
            {
                std::lock_guard<std::mutex> lock(g_mutex);
                picture = g_picture;
            }
            gs::movieFrame(picture, film, g_subtitles);
            ++g_fields;
            static const bool trace = std::getenv("KUON_TRACE_MOVIES") != nullptr;
            if (trace && g_fields % 60 == 1)
                std::printf("[kuon:movie] field %llu, picture %llu (%ux%u)\n", static_cast<unsigned long long>(g_fields),
                            static_cast<unsigned long long>(g_version), picture ? picture->width : 0u, picture ? picture->height : 0u);
        }

        // The player's call for each picture decoded (0x195710, given to 0x19b970): the mso file's lines due by now, drawn
        // with the message library's own GIF chain (0xa5b910) into the buffer to be shown. They are kept here and drawn over
        // the picture each field; no line: no chain. The last call's lines are complete when the next one begins.
        void subtitles(uint8_t *ram, R5900Context *ctx, Runtime *rt)
        {
            g_subtitles.swap(g_nextSubtitles);
            g_nextSubtitles.clear();
            func_0x195710(ram, ctx, rt);
        }

        // sceGsSyncPath(mode, timeout).
        void syncPath(uint8_t *ram, R5900Context *ctx, Runtime *rt)
        {
            const uint32_t caller = ctx->r[31].uw[0];
            bozo::port::callLibrary(rt, ctx, kSceGsSyncPath);
            if (caller != kHandlerField)
                return;
            g_playing = true;
            uint32_t lines; // the movie's subtitle file: the opening, the only one without the black bars, has none
            std::memcpy(&lines, ram + 0x25803c, 4);
            showPicture(lines != 0);
            const uint64_t result = ctx->r[2].ud[0];
            bozo::port::frameEnd(rt, ctx);
            ctx->r[2].ud[0] = result;
        }
    } // namespace

    bool moviePlaying() { return g_playing; }

    bool movieSubtitles(uint32_t chain, const std::vector<uint32_t> &words)
    {
        if (!g_playing || chain != kSubtitleChain)
            return false;
        g_nextSubtitles.insert(g_nextSubtitles.end(), words.begin(), words.end());
        return true;
    }

    void movieOver()
    {
        g_subtitles.clear();
        g_nextSubtitles.clear();
        if (!g_playing.exchange(false))
            return;
        std::lock_guard<std::mutex> lock(g_mutex);
        g_picture.reset();
    }

    void installMovie(bozo::port::Registry &registry)
    {
        bozo::render::setMoviePictureHook(onPicture);
        registry.registerFunction(0x195710, subtitles);
        registry.registerFunction(0x101150, syncPath); // sceGsSyncPath (kSceGsSyncPath)
    }
} // namespace kuon
