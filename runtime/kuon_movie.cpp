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
        constexpr uint32_t kSceGsSyncPath = 0x101150, kHandlerField = 0x19732c;
        std::mutex g_mutex;
        std::shared_ptr<const bozo::render::Texture> g_picture;
        uint64_t g_version = 0, g_fields = 0;
        std::atomic<bool> g_playing{false};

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
        void showPicture()
        {
            drainDrawing();
            std::shared_ptr<const bozo::render::Texture> picture;
            {
                std::lock_guard<std::mutex> lock(g_mutex);
                picture = g_picture;
            }
            auto &renderer = bozo::render::Renderer::instance();
            bozo::render::Screen screen;
            screen.originX = 0;
            screen.originY = 0;
            screen.width = 640;
            screen.height = 448;
            gs::shown(0.0f); // (movies are 4:3)
            renderer.beginFrame(screen);
            if (picture)
                renderer.setBackdrop(picture, screen, 0, 0, 640, 448);
            renderer.publishOverlay(screen);
            renderer.endFrame();
            ++g_fields;
            static const bool trace = std::getenv("KUON_TRACE_MOVIES") != nullptr;
            if (trace && g_fields % 60 == 1)
                std::printf("[kuon:movie] field %llu, picture %llu (%ux%u)\n", static_cast<unsigned long long>(g_fields),
                            static_cast<unsigned long long>(g_version), picture ? picture->width : 0u, picture ? picture->height : 0u);
        }

        // sceGsSyncPath(mode, timeout).
        void syncPath(uint8_t *, R5900Context *ctx, Runtime *rt)
        {
            const uint32_t caller = ctx->r[31].uw[0];
            bozo::port::callLibrary(rt, ctx, kSceGsSyncPath);
            if (caller != kHandlerField)
                return;
            g_playing = true;
            showPicture();
            const uint64_t result = ctx->r[2].ud[0];
            bozo::port::frameEnd(rt, ctx);
            ctx->r[2].ud[0] = result;
        }
    } // namespace

    bool moviePlaying() { return g_playing; }

    void movieOver()
    {
        if (!g_playing.exchange(false))
            return;
        std::lock_guard<std::mutex> lock(g_mutex);
        g_picture.reset();
    }

    void installMovie(bozo::port::Registry &registry)
    {
        bozo::render::setMoviePictureHook(onPicture);
        registry.registerFunction(0x101150, syncPath); // sceGsSyncPath (kSceGsSyncPath)
    }
} // namespace kuon
