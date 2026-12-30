// What the game sends to VIF1 and the GIF, read as it starts each transfer (the engine completes it at once): the GIF
// packets go to the native GS reader (runtime/kuon_gs.cpp) in the order the GS would take them. The game's drawing is
// PATH2 (VIF1 DIRECT) and PATH3 (the GIF's chains): no VU1 microprogram. The chains are walked as the DMAC walks a
// source chain (tags CNT / NEXT / REF / REFS / REFE / CALL / RET / END), VIF1's tags carrying two VIF codes when CHCR's
// TTE is set.
//
// KUON_TRACE_DMA=<n>: the first <n> transfers of each channel counted (VIF commands, GIF packets of each kind), from
// frame KUON_TRACE_DMA_FROM (default 0).
#include "bozo/app/profiler.h"
#include "kuon_port.h"
#include "kuon_gs.h"
#include "kuon_vu1.h"
#include "bozo/libs/libraries.h"
#include "bozo/port.h"
#include "bozo/render/renderer.h"

#include <algorithm>
#include <condition_variable>
#include <cstdio>
#include <deque>
#include <mutex>
#include <thread>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace kuon
{
    namespace
    {
        uint8_t *g_ram = nullptr;
        bool g_tagTrace = false; // (VIF0's chains: each tag printed)
        bool g_vifTrace = false; // (study: KUON_TRACE_TADR's transfer, each VIF command printed)
        unsigned g_limit = 0, g_seen[3] = {};
        uint64_t g_fromFrame = 0;
        uint64_t g_otherVif = 0; // VIF1 codes the drawing does not take (counted for the trace)

        const uint8_t *at(uint32_t address)
        {
            static uint8_t zero[16] = {};
            if (address & 0x80000000u)
                return zero; // the scratchpad: not traced
            return g_ram + (address & 0x1fffff0u);
        }

        // The data words of a source chain from `tadr`, in order (tags' VIF codes included when `tte`).
        void chainWords(std::vector<uint32_t> &out, uint32_t tadr, bool tte, unsigned &tags)
        {
            out.clear();
            uint32_t stack[2] = {}, depth = 0;
            for (tags = 0; tags < 100000; ++tags)
            {
                uint32_t t[4];
                std::memcpy(t, at(tadr), 16);
                const uint32_t qwc = t[0] & 0xffffu, id = (t[0] >> 28) & 7u, addr = t[1] & 0x7ffffff0u;
                if (g_tagTrace)
                    std::printf("[kuon:dma]   tag @%08x id %u qwc %u addr %08x vif %08x %08x\n", tadr, id, qwc, addr, t[2], t[3]);
                if (tte)
                {
                    // The tag's VIF codes are the upper half of its qword: two NOPs keep the stream's qword
                    // phase, which DIRECT's alignment counts on.
                    out.push_back(0);
                    out.push_back(0);
                    out.push_back(t[2]);
                    out.push_back(t[3]);
                }
                auto data = [&](uint32_t from) {
                    for (uint32_t q = 0; q < qwc; ++q)
                    {
                        uint32_t w[4];
                        std::memcpy(w, at(from + 16 * q), 16);
                        out.insert(out.end(), w, w + 4);
                    }
                };
                const uint32_t after = tadr + 16;
                switch (id)
                {
                case 0: data(addr); return;                       // REFE
                case 1: data(after); tadr = after + 16 * qwc; break;   // CNT
                case 2: data(after); tadr = addr; break;               // NEXT
                case 3: case 4: data(addr); tadr = after; break;       // REF, REFS
                case 5:                                                // CALL
                    data(after);
                    if (depth < 2) stack[depth++] = after + 16 * qwc;
                    tadr = addr;
                    break;
                case 6:                                                // RET
                    data(after);
                    if (!depth) return;
                    tadr = stack[--depth];
                    break;
                default: data(after); return;                      // END
                }
            }
            return;
        }

        void traceVif(const std::vector<uint32_t> &w)
        {
            std::map<std::string, unsigned> count;
            unsigned wl = 1, cl = 1, directQwords = 0, unpackWords = 0, mpgWords = 0;
            for (size_t i = 0; i < w.size();)
            {
                const uint32_t code = w[i++], cmd = (code >> 24) & 0x7fu, imm = code & 0xffffu, num = (code >> 16) & 0xffu;
                char name[32];
                if (cmd >= 0x60)
                {
                    const uint32_t vl = cmd & 3u, vn = (cmd >> 2) & 3u, n = num ? num : 256u;
                    const uint32_t reads = wl <= cl ? n : (n / wl) * cl + std::min(n % wl, cl);
                    const uint32_t words = (reads * (vn + 1) * (32u >> vl) + 31) / 32;
                    std::snprintf(name, sizeof name, "UNPACK %u-%u", vn + 1, 32u >> vl);
                    i += words;
                    unpackWords += words;
                }
                else
                    switch (cmd)
                    {
                    case 0x01: wl = (imm >> 8) & 0xff; cl = imm & 0xff; std::strcpy(name, "STCYCL"); break;
                    case 0x14: std::snprintf(name, sizeof name, "MSCAL %04x", imm * 8); break;
                    case 0x15: std::snprintf(name, sizeof name, "MSCALF %04x", imm * 8); break;
                    case 0x17: std::strcpy(name, "MSCNT"); break;
                    case 0x20: std::strcpy(name, "STMASK"); i += 1; break;
                    case 0x30: std::strcpy(name, "STROW"); i += 4; break;
                    case 0x31: std::strcpy(name, "STCOL"); i += 4; break;
                    case 0x4a: { const uint32_t n = num ? num : 256u; std::snprintf(name, sizeof name, "MPG @%04x", imm * 8); i += 2 * n; mpgWords += 2 * n; break; }
                    case 0x50: case 0x51: { const uint32_t q = imm ? imm : 65536u; std::strcpy(name, cmd == 0x50 ? "DIRECT" : "DIRECTHL"); i = (i + 3) & ~size_t(3); i += 4 * q; directQwords += q; break; }
                    default: std::snprintf(name, sizeof name, "%02x", cmd); break;
                    }
                ++count[name];
            }
            std::printf("[kuon:dma] VIF1 %zu words: DIRECT %u qwords, UNPACK %u words, MPG %u words;", w.size(), directQwords,
                        unpackWords, mpgWords);
            for (const auto &[name, n] : count)
                std::printf(" %s x%u", name.c_str(), n);
            std::printf("\n");
        }

        void traceGif(const std::vector<uint32_t> &w)
        {
            unsigned packed = 0, reglist = 0, image = 0, primitives = 0;
            for (size_t i = 0; i + 4 <= w.size();)
            {
                const uint64_t lo = w[i] | uint64_t(w[i + 1]) << 32, hi = w[i + 2] | uint64_t(w[i + 3]) << 32;
                i += 4;
                const uint32_t nloop = lo & 0x7fffu, flg = (lo >> 58) & 3u, nreg = ((lo >> 60) & 15u) ? (lo >> 60) & 15u : 16u;
                if ((lo >> 46) & 1u)
                    ++primitives;
                (void)hi;
                if (flg == 0) { ++packed; i += 4ull * nloop * nreg; }
                else if (flg == 1) { ++reglist; i += 2ull * ((nloop * nreg + 1) & ~1u); }
                else { ++image; i += 4ull * nloop; }
            }
            std::printf("[kuon:dma] GIF %zu qwords: %u PACKED, %u REGLIST, %u IMAGE tags (%u with PRIM)\n", w.size() / 4, packed,
                        reglist, image, primitives);
        }

        void gsDirect(const uint8_t *data, size_t size); // to the GS reader, or its thread

        // VIF1's DIRECT / DIRECTHL payloads, in order, to the GS reader; the other codes skipped by their sizes.
        // VIF1's stream: DIRECT / DIRECTHL payloads to the GS reader (PATH2), everything else to the VU1 path
        // (runtime/kuon_vu1.cpp: unpacks, MPG, MSCAL: the translated programs, whose kicks reach the reader as PATH1).
        void drawVif(const std::vector<uint32_t> &w)
        {
            for (size_t i = 0; i < w.size();)
            {
                const uint32_t code = w[i], cmd = (code >> 24) & 0x7fu, imm = code & 0xffffu;
                if (cmd == 0x50 || cmd == 0x51)
                {
                    const size_t q = imm ? imm : 65536u;
                    i = (i + 1 + 3) & ~size_t(3);
                    const size_t words = i < w.size() ? std::min(4 * q, w.size() - i) : 0;
                    if (words)
                        gsDirect(reinterpret_cast<const uint8_t *>(w.data() + i), words * 4);
                    i += 4 * q;
                    continue;
                }
                if (cmd >= 0x60 || cmd == 0x4a || cmd == 0x14 || cmd == 0x15 || cmd == 0x17)
                    ++g_otherVif;
                if (g_vifTrace)
                    std::printf("[kuon:vif] %5zu: %08x\n", i, code);
                i = kuon::vu1::command(w.data(), i, w.size());
            }
        }

        // The drawing threads. The transfers' words, copied from RAM as each one starts (the game thread's part), are read in
        // order beside the game, as the console's VIF1, VU1 and GS run beside the EE. Two threads, one after the other, as
        // the console's parts are: the first takes VIF1's codes and the VU1 programs they start, the second is the GS reader
        // with the renderer's draws, given in their order what the first passes on (Chunk). Nothing of it goes back to the
        // game (VU1 and the GS write no RAM here), so the game runs the same. The game thread waits for both at each frame's
        // end (the renderer's frame is taken then), before a save state or a reset, and before the GS's memory is read back.
        // KUON_DRAW_THREAD=1: both parts on one thread; =0: all on the game thread (comparison; so too while KUON_TRACE_DMA
        // or KUON_TRACE_TADR trace).
        void drawVif(const std::vector<uint32_t> &w);
        uint8_t g_trail = 0; // the part of the afterimage the transfers now belong to (kuon_gs.h, setTrail)
        const int g_drawThreads = [] { const char *e = std::getenv("KUON_DRAW_THREAD"); return e && *e >= '0' && *e <= '2' ? *e - '0' : 2; }();

        // What the GS reader is given: VU1's packets (their bytes here), DIRECT's (where they lie in the transfer's words)
        // and MARKs.
        struct Chunk
        {
            static constexpr size_t kBytes = 256 * 1024;
            struct Op
            {
                const uint8_t *data = nullptr; // null: a MARK
                uint32_t size = 0;             // (its number)
                kuon::gs::Path path = kuon::gs::Path::Direct;
            };
            std::unique_ptr<uint8_t[]> bytes;
            size_t used = 0, direct = 0;
            std::vector<Op> ops;
            bool movie = false; // a movie played when the transfer started (the game thread's, read as it was)
            uint8_t trail = 0;  // the afterimage's part it draws (setTrail)
            std::vector<uint32_t> words; // the transfer's, with its last chunk
        };

        // Jobs done in their order on a thread of its own.
        template <class Job>
        class Worker
        {
        public:
            Worker(const char *name, void (*run)(Job &)) : m_name(name), m_run(run) {}
            void push(Job &&job)
            {
                {
                    std::lock_guard<std::mutex> lock(m_mutex);
                    if (!m_started)
                    {
                        m_started = true;
                        std::thread([this] { loop(); }).detach();
                    }
                    m_jobs.push_back(std::move(job));
                }
                m_work.notify_one();
            }
            void drain()
            {
                std::unique_lock<std::mutex> lock(m_mutex);
                m_done.wait(lock, [this] { return m_jobs.empty() && !m_busy; });
            }

        private:
            void loop()
            {
                bozo::app::profiler::registerThread(m_name);
                std::unique_lock<std::mutex> lock(m_mutex);
                for (;;)
                {
                    m_work.wait(lock, [this] { return !m_jobs.empty(); });
                    Job job = std::move(m_jobs.front());
                    m_jobs.pop_front();
                    m_busy = true;
                    lock.unlock();
                    m_run(job);
                    lock.lock();
                    m_busy = false;
                    if (m_jobs.empty())
                        m_done.notify_all();
                }
            }
            const char *m_name;
            void (*m_run)(Job &);
            std::mutex m_mutex;
            std::condition_variable m_work, m_done;
            std::deque<Job> m_jobs;
            bool m_busy = false, m_started = false;
        };

        // Emptied buffers, kept for the next transfers.
        template <class T>
        class Spare
        {
        public:
            T take()
            {
                std::lock_guard<std::mutex> lock(m_mutex);
                if (m_kept.empty())
                    return {};
                T out = std::move(m_kept.back());
                m_kept.pop_back();
                return out;
            }
            void give(T &&x)
            {
                std::lock_guard<std::mutex> lock(m_mutex);
                if (m_kept.size() < 64)
                    m_kept.push_back(std::move(x));
            }

        private:
            std::mutex m_mutex;
            std::vector<T> m_kept;
        };

        struct DrawThread
        {
            struct Job
            {
                uint32_t channel = 0;
                bool movie = false;
                uint8_t trail = 0;
                std::vector<uint32_t> words;
            };
            Spare<std::vector<uint32_t>> buffers;
            Spare<Chunk> chunks;
            Worker<Job> vif{"drawing", [](Job &job) { drawThreadRun(job); }};
            Worker<Chunk> gs{"gs reader", [](Chunk &c) { drawThreadRead(c); }};
            Chunk chunk; // the one being filled (the first thread's)
            bool filling = false;

            static void drawThreadRun(Job &job);
            static void drawThreadRead(Chunk &c);

            void begin(const Job &job)
            {
                chunk = chunks.take();
                if (!chunk.bytes)
                    chunk.bytes.reset(new uint8_t[Chunk::kBytes]);
                chunk.used = chunk.direct = 0;
                chunk.ops.clear();
                chunk.movie = job.movie;
                chunk.trail = job.trail;
            }
            // Enough for the reader to go on with: passed on, the transfer continued in another.
            void more()
            {
                Job next;
                next.movie = chunk.movie;
                next.trail = chunk.trail;
                gs.push(std::move(chunk));
                begin(next);
            }
            void drain()
            {
                vif.drain();
                gs.drain();
            }
        };
        DrawThread &drawThread()
        {
            static DrawThread *s_thread = new DrawThread; // (never destroyed: its thread may still wait at exit)
            return *s_thread;
        }
        void DrawThread::drawThreadRun(Job &job)
        {
            DrawThread &d = drawThread();
            if (g_drawThreads == 1)
            {
                kuon::gs::setMovie(job.movie);
                kuon::gs::setTrail(job.trail);
                if (job.channel == 1u)
                    drawVif(job.words);
                else
                    kuon::gs::packets(reinterpret_cast<const uint8_t *>(job.words.data()), job.words.size() * 4);
                job.words.clear();
                d.buffers.give(std::move(job.words));
                return;
            }
            d.begin(job);
            d.filling = true;
            if (job.channel == 1u)
                drawVif(job.words);
            else
                gsDirect(reinterpret_cast<const uint8_t *>(job.words.data()), job.words.size() * 4);
            d.filling = false;
            d.chunk.words = std::move(job.words); // (its data stays where the packets point to)
            d.gs.push(std::move(d.chunk));
        }

        void DrawThread::drawThreadRead(Chunk &c)
        {
            kuon::gs::setMovie(c.movie);
            kuon::gs::setTrail(c.trail);
            for (const Chunk::Op &op : c.ops)
                if (op.data)
                    kuon::gs::packets(op.data, op.size, op.path);
                else
                    kuon::gs::setHidden(static_cast<uint16_t>(op.size));
            DrawThread &d = drawThread();
            if (c.words.capacity())
            {
                c.words.clear();
                d.buffers.give(std::move(c.words));
                c.words = {};
            }
            d.chunks.give(std::move(c));
        }

        void gsDirect(const uint8_t *data, size_t size)
        {
            if (g_drawThreads == 2 && drawThread().filling)
            {
                Chunk &c = drawThread().chunk;
                c.ops.push_back({data, static_cast<uint32_t>(size), kuon::gs::Path::Direct});
                if ((c.direct += size) >= Chunk::kBytes || c.ops.size() >= 512)
                    drawThread().more();
            }
            else
                kuon::gs::packets(data, size);
        }

        void dmaStarted(uint32_t channel, const bozo::libs::IoState::Channel &c)
        {
            if (channel == 0u && g_limit)
            {
                // VIF0 (VU0's microcode and data): each MPG's destination and the first words it loads (study).
                const bool chain = ((c.chcr >> 2) & 3u) == 1u, tte = (c.chcr >> 6) & 1u;
                unsigned tags = 0;
                std::vector<uint32_t> w;
                if (chain)
                {
                    g_tagTrace = true;
                    chainWords(w, c.tadr, tte, tags);
                    g_tagTrace = false;
                }
                else
                    for (uint32_t q = 0; q < c.qwc; ++q)
                    {
                        uint32_t x[4];
                        std::memcpy(x, at(c.madr + 16 * q), 16);
                        w.insert(w.end(), x, x + 4);
                    }
                std::printf("[kuon:dma] ch0 chcr %08x madr %08x qwc %u tadr %08x: %zu words\n", c.chcr, c.madr, c.qwc,
                            c.tadr, w.size());
                for (size_t i = 0; i < w.size(); ++i)
                    if (((w[i] >> 24) & 0x7fu) == 0x4au && i + 2 < w.size())
                        std::printf("[kuon:dma]   MPG @%04x %u pairs: %08x %08x\n", (w[i] & 0xffffu) * 8,
                                    ((w[i] >> 16) & 0xffu) ? (w[i] >> 16) & 0xffu : 256u, w[i + 1], w[i + 2]);
            }
            if (channel != 1u && channel != 2u)
                return;
            const bool trace = g_limit && kuon::gs::frame() >= g_fromFrame && g_seen[channel]++ < g_limit;
            const bool chain = ((c.chcr >> 2) & 3u) == 1u, tte = (c.chcr >> 6) & 1u;
            if (trace)
                std::printf("[kuon:dma] ch%u chcr %08x madr %08x qwc %u tadr %08x\n", channel, c.chcr, c.madr, c.qwc, c.tadr);
            std::vector<uint32_t> words;
            unsigned tags = 0;
            const bool threaded = g_drawThreads && !g_limit && !std::getenv("KUON_TRACE_TADR");
            if (threaded)
                words = drawThread().buffers.take();
            static const uint32_t traceTadr = [] { const char *e = std::getenv("KUON_TRACE_TADR"); return e ? static_cast<uint32_t>(std::strtoul(e, nullptr, 0)) : 0u; }();
            // KUON_TRACE_TADR=<address>: the first chain from that tag, its tags and VIF codes printed (study).
            if (chain && traceTadr && c.tadr == traceTadr)
            {
                static int shown = 0;
                g_tagTrace = shown++ < 1;
            }
            if (chain)
                chainWords(words, c.tadr, channel == 1u && tte, tags);
            else
                for (uint32_t q = 0; q < c.qwc; ++q)
                {
                    uint32_t w[4];
                    std::memcpy(w, at(c.madr + 16 * q), 16);
                    words.insert(words.end(), w, w + 4);
                }
            if (channel == 2u && chain && movieSubtitles(c.tadr, words))
                return;
            if (threaded)
            {
                drawThread().vif.push({channel, kuon::moviePlaying(), g_trail, std::move(words)});
                return;
            }
            g_vifTrace = g_tagTrace;
            if (traceTadr)
                g_tagTrace = false;
            kuon::gs::setMovie(kuon::moviePlaying());
            kuon::gs::setTrail(g_trail);
            if (channel == 1u)
                drawVif(words);
            else
                kuon::gs::packets(reinterpret_cast<const uint8_t *>(words.data()), words.size() * 4);
            g_vifTrace = false;
            if (!trace)
                return;
            if (channel == 1u)
                traceVif(words);
            else
                traceGif(words);
        }
    } // namespace

    void setTrail(uint8_t part) { g_trail = part; }

    uint8_t *gsRoom()
    {
        alignas(16) static uint8_t s_packet[kPacketRoom];
        if (g_drawThreads != 2 || !drawThread().filling)
            return s_packet;
        if (drawThread().chunk.used + kPacketRoom > Chunk::kBytes)
            drawThread().more();
        return drawThread().chunk.bytes.get() + drawThread().chunk.used;
    }

    void gsSend(size_t size)
    {
        uint8_t *const packet = gsRoom(); // (the same room: nothing was sent since)
        if (g_drawThreads != 2 || !drawThread().filling)
        {
            gs::packets(packet, size, gs::Path::Vu1);
            return;
        }
        Chunk &c = drawThread().chunk;
        c.ops.push_back({packet, static_cast<uint32_t>(size), gs::Path::Vu1});
        c.used += size;
    }

    void gsMark(uint16_t object)
    {
        if (g_drawThreads == 2 && drawThread().filling)
            drawThread().chunk.ops.push_back({nullptr, object, gs::Path::Direct});
        else
            gs::setHidden(object);
    }

    void drainDrawing()
    {
        if (g_drawThreads)
            drawThread().drain();
    }

    void sendGif(uint32_t address, uint32_t qwords)
    {
        bozo::libs::IoState::Channel c;
        c.chcr = 0x101; // normal mode, from memory
        c.madr = address;
        c.qwc = qwords;
        dmaStarted(2u, c);
    }

    void sendVif1(uint32_t tag)
    {
        bozo::libs::IoState::Channel c;
        c.chcr = 0x145; // chain mode, from memory, the tags sent
        c.tadr = tag;
        dmaStarted(1u, c);
    }

    void installDrawing(bozo::libs::Libraries &libraries, uint8_t *ram)
    {
        const char *e = std::getenv("KUON_TRACE_DMA");
        g_ram = ram;
        g_limit = e ? static_cast<unsigned>(std::strtoul(e, nullptr, 0)) : 0u;
        const char *from = std::getenv("KUON_TRACE_DMA_FROM");
        g_fromFrame = from ? std::strtoull(from, nullptr, 0) : 0u;
        libraries.dmaStarted = dmaStarted;
        // The renderer shows what the GS reader draws: on, and presenting alone (no frame of the engine's own).
        auto &renderer = bozo::render::Renderer::instance();
        renderer.setEnabled(true);
        renderer.setPresentsAlone(true);
    }
} // namespace kuon
