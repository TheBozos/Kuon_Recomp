// Kuon's EE RPC servers, which the compiled IOP modules call. The game registers two, each from a thread of its own
// (sceSifSetRpcQueue, sceSifRegisterRpc, sceSifRpcLoop): 0x102a (thread 0x148410, handler 0x1482e0) for FSSD and 0x4020
// (thread 0x19ead0, handler 0x19ea70) for FSMFSTRM.
//
// The modules call them without waiting (SIF_RPC_M_NOWAIT) and never read the answer; the handlers take a semaphore the
// game's other threads hold while they talk to the modules themselves. So a request is not run where it is made: it is
// kept here and its server thread woken, and the game's own sceSifRpcLoop takes it (sceSifGetNextRequest) and runs the
// handler on that thread, as when the request came over the SIF.
#include "kuon_port.h"
#include "kuon_functions.h"
#include "bozo/ee/dispatcher.h"
#include "bozo/ee/kernel.h"
#include "bozo/libs/libraries.h"
#include "bozo/state.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <map>
#include <span>
#include <stdexcept>
#include <vector>

namespace kuon
{
    namespace
    {
        bool trace()
        {
            static const bool on = std::getenv("KUON_TRACE_SIF") != nullptr;
            return on;
        }

        struct EeServer
        {
            uint32_t service = 0, data = 0, buffer = 0, queue = 0; // data: the sceSifServeData, queue: the sceSifQueueData
            int32_t thread = 0;                                     // the thread of the queue's sceSifRpcLoop
        };
        struct Request
        {
            uint32_t service = 0, command = 0;
            std::vector<uint8_t> bytes;
        };
        std::map<uint32_t, EeServer> g_servers;
        std::deque<Request> g_requests;

        void write32(uint8_t *ram, uint32_t address, uint32_t v) { std::memcpy(ram + (address & 0x1ffffffu), &v, 4); }

        void addService(Runtime *rt, uint32_t service)
        {
            bozo::port::libraries(rt).sif.eeServers[service] =
                [rt, service](uint32_t command, std::span<const uint8_t> in, std::span<uint8_t> out)
            {
                if (trace())
                    std::printf("[kuon:sif] EE 0x%x command 0x%x, %zu bytes in, %zu out\n", service, command, in.size(), out.size());
                std::fill(out.begin(), out.end(), uint8_t(0));
                g_requests.push_back({service, command, {in.begin(), in.end()}});
                bozo::port::kernel(rt).wakeupThread(g_servers.at(service).thread, true);
            };
        }

        // sceSifRegisterRpc(server data, service, function, buffer, cfunc, cbuffer, queue): the game's own libsif fills the
        // structures, then the server is also a native EE service.
        void sifRegisterRpc(uint8_t *ram, R5900Context *ctx, Runtime *rt)
        {
            const EeServer s{ctx->r[5].uw[0], ctx->r[4].uw[0], ctx->r[7].uw[0], ctx->r[10].uw[0], bozo::port::currentThread(rt)};
            std::printf("[kuon:sif] EE server 0x%x: handler 0x%x buffer 0x%x, thread %d\n", s.service, ctx->r[6].uw[0], s.buffer,
                        s.thread);
            sceSifRegisterRpc_0x110ff8(ram, ctx, rt); // the generated function, not this override
            g_servers[s.service] = s;
            addService(rt, s.service);
        }

        // sceSifGetNextRequest(queue) (0x1111f0): the oldest request kept for the queue's servers, its bytes put in the
        // server's buffer and its fields set for sceSifExecRequest (0x111248); 0 when there is none (the loop then sleeps).
        // The fields: +0xc size, +0x20 the caller's packet, +0x24 command, +0x2c reply bytes, +0x30 reply mode, +0x34 packet id.
        void getNextRequest(uint8_t *ram, R5900Context *ctx, Runtime *)
        {
            const uint32_t queue = ctx->r[4].uw[0];
            uint32_t result = 0;
            const auto it = std::find_if(g_requests.begin(), g_requests.end(),
                                         [&](const Request &r) { return g_servers.at(r.service).queue == queue; });
            if (it != g_requests.end())
            {
                const EeServer &s = g_servers.at(it->service);
                std::memcpy(ram + (s.buffer & 0x1ffffffu), it->bytes.data(), it->bytes.size());
                write32(ram, s.data + 0x0c, static_cast<uint32_t>(it->bytes.size()));
                write32(ram, s.data + 0x20, kNoReply); // the caller's packet on the IOP: where the reply would go
                write32(ram, s.data + 0x24, it->command);
                write32(ram, s.data + 0x2c, 0);
                write32(ram, s.data + 0x30, 0);
                write32(ram, s.data + 0x34, 0);
                result = s.data;
                g_requests.erase(it);
            }
            write32(ram, queue + 4, result ? 1u : 0u); // the queue's "active" word, as libsif sets it
            ctx->r[2].ud[0] = result;
            ctx->pc = ctx->r[31].uw[0];
        }

        // sceSifExecRequest's end (0x1112b0) builds a reply packet and sends it. The handler has run by its first jal; the
        // packet comes from _sceRpcGetFPacket (0x110650), whose only callers are libsif's server side. The reply goes to
        // no one (the modules' calls do not wait), so sceSifSetDma of that packet is dropped in runtime/kuon_audio.cpp's
        // transfer (its IOP address is kNoReply).
        void getReplyPacket(uint8_t *, R5900Context *ctx, Runtime *)
        {
            ctx->r[2].ud[0] = 0x25aec0u; // libsif's own packet table (unused: BozoEngine answers its client side)
            ctx->pc = ctx->r[31].uw[0];
        }
    } // namespace

    // The native EE services and the requests waiting, in a save state.
    void serializeSif(bozo::state::Archive &a, bozo::libs::Libraries &libraries)
    {
        uint32_t servers = static_cast<uint32_t>(g_servers.size()), requests = static_cast<uint32_t>(g_requests.size());
        bozo::state::io(a, servers);
        bozo::state::io(a, requests);
        if (!a.loading())
        {
            for (auto &[service, server] : g_servers)
                bozo::state::pod(a, server);
            for (Request &r : g_requests)
            {
                bozo::state::io(a, r.service);
                bozo::state::io(a, r.command);
                bozo::state::io(a, r.bytes);
            }
            return;
        }
        auto *dispatcher = libraries.dispatcher();
        if (!dispatcher)
            throw std::runtime_error("EE RPC servers loaded without an EE");
        for (const auto &[service, server] : g_servers)
            libraries.sif.eeServers.erase(service);
        g_servers.clear();
        g_requests.clear();
        for (uint32_t i = 0; i < servers; ++i)
        {
            EeServer server;
            bozo::state::pod(a, server);
            g_servers[server.service] = server;
            addService(&dispatcher->runtime(), server.service);
        }
        for (uint32_t i = 0; i < requests; ++i)
        {
            Request r;
            bozo::state::io(a, r.service);
            bozo::state::io(a, r.command);
            bozo::state::io(a, r.bytes);
            g_requests.push_back(std::move(r));
        }
    }

    void installSif(bozo::port::Registry &r)
    {
        r.registerFunction(0x110ff8, sifRegisterRpc); // sceSifRegisterRpc
        r.registerFunction(0x1111f0, getNextRequest); // sceSifGetNextRequest
        r.registerFunction(0x110650, getReplyPacket); // _sceRpcGetFPacket
    }
} // namespace kuon
