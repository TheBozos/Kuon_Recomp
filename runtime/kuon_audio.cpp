// Kuon's IOP modules: Sony's sound modules and the game's own FSSD, FSSDSYTH, FSSDIVAG and FSMFSTRM, statically compiled
// from the player's disc (tools/kuon_bozo_audio.py) and run by BozoEngine's native IRX host. The game reaches them through
// SIF RPC as on the console's IOP; no IOP is modelled. From Moto_GP4_Recomp's runtime/mgp4_audio.cpp.
#include "kuon_audio_modules.h"
#include "kuon_gs.h"
#include "kuon_port.h"
#include "kuon_vu1.h"
#include "bozo/libs/guest.h"
#include "bozo/libs/libraries.h"
#include "bozo/port.h"

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace kuon
{
    namespace
    {
        std::unique_ptr<bozo::native::irx::CompiledLibraries> sound;
        bozo::libs::Libraries *g_libraries = nullptr;

        int32_t loadByName(const std::string &file, const std::vector<std::string> &arguments)
        {
            // Answered at their EE APIs by BozoEngine (pad, memory card, disc streaming).
            for (const char *name : {"SIO2MAN.IRX", "PADMAN.IRX", "MCMAN.IRX", "MCSERV.IRX", "CDVDSTM.IRX"})
                if (file == name)
                    return 1;
            for (const char *name : {"LIBSD.IRX", "SDRDRV.IRX", "MODMIDI.IRX", "MODHSYN.IRX", "MODSEIN.IRX", "FSSD.IRX",
                                     "FSSDSYTH.IRX", "FSSDIVAG.IRX", "FSMFSTRM.IRX"})
                if (file == name)
                    return sound->startImage(file + ";1", arguments);
            return -1;
        }

        // sceSifLoadModuleBuffer(iop address, argument bytes, arguments, int *result) (0x115870): the game sends one
        // module, 857 bytes embedded in the executable ("ck01", 0x250880), right after the IOP reset (0x21c7f8). All it
        // does is ask cdvdman for its version (sceCdSC(-9)): it answers 5 when that is 1 and 1 (not resident)
        // otherwise. Sony's cdvdman in IOPRP280 has a real version, so 1; the game clears the two low bits and goes on.
        void loadModuleBuffer(uint8_t *ram, R5900Context *ctx, Runtime *)
        {
            const uint32_t resultAddress = ctx->r[7].uw[0] & 0x1ffffffu;
            const int32_t result = 1; // MODULE_NO_RESIDENT_END
            if (resultAddress)
                std::memcpy(ram + resultAddress, &result, 4);
            std::printf("[kuon:iop] load buffer %x (ck01)\n", ctx->r[4].uw[0]);
            ctx->r[2].ud[0] = 1;
            ctx->pc = ctx->r[31].uw[0];
        }

        // KUON_TRACE_RPC=1: every call the game makes to the IOP modules' RPC servers (service, command, first words).
        void traceRpc()
        {
            static const bool on = std::getenv("KUON_TRACE_RPC") != nullptr;
            static std::set<uint32_t> wrapped;
            if (!on || !g_libraries)
                return;
            for (auto &[service, handler] : g_libraries->sif.servers)
                if (wrapped.insert(service).second && (std::printf("[kuon:rpc] server %x\n", service), true))
                    handler = [service, inner = handler](bozo::libs::Libraries &l, bozo::libs::Guest &g,
                                                         const bozo::libs::NativeRpcRequest &r)
                    {
                        std::printf("[kuon:rpc] frame %llu %x/%x send %x (%u) receive %x (%u):",
                                    (unsigned long long)l.framesEnded, service, r.command, r.send, r.sendBytes, r.receive,
                                    r.receiveBytes);
                        for (uint32_t i = 0; i < r.sendBytes && i < 32; i += 4)
                            std::printf(" %08x", g.read32(r.send + i));
                        std::printf("\n");
                        inner(l, g, r);
                    };
        }
    } // namespace

    void installModuleLoads(bozo::port::Registry &r)
    {
        r.registerFunction(0x115870, loadModuleBuffer); // sceSifLoadModuleBuffer
    }

    void installAudio(bozo::libs::Libraries &libraries)
    {
        sound = std::make_unique<bozo::native::irx::CompiledLibraries>(libraries, kKuonAudioHeapStart);
        g_libraries = &libraries;
        addKuonAudioImages(*sound);
        // FSMFSTRM reads the disc itself through cdvdman: the native disc file backend reads the disc image for it.
        sound->useNativeDiscFiles();
        // The IOP's clock moves with its timers and the EE, not with the modules' instruction counts.
        sound->useWorkFreeClock();
        // FSSDIVAG waits 43 us (two of the SPU's samples) after it writes the voices' key-ons, reading the IOP's clock in
        // a loop (0xf04 in the module) which only its own work would move here: DelayThread(43) (its import at 0xfc)
        // instead, the return address kept.
        sound->bindNative(kFssdivagBase + 0xf04u, [](bozo::native::irx::Env &e) {
            e.cpu.gpr[4] = 43u;
            e.cpu.pc = kFssdivagBase + 0xfcu;
        });
        libraries.audioProvider = [](uint64_t cycle)
        {
            traceRpc();
            return sound->advanceTo(cycle);
        };
        libraries.sif.transfer = [](uint32_t address, const uint8_t *bytes, uint32_t count)
        {
            if (address != kNoReply)
                sound->writeBuffer(address, bytes, count);
        };
        libraries.sif.allocateBuffer = [](uint32_t bytes) { return sound->allocateBuffer(bytes); };
        libraries.sif.freeBuffer = [](uint32_t address) { return sound->freeBuffer(address); };
        libraries.sif.resetProvider = [] { sound->reset(); };
        libraries.sif.moduleLoaderWithArguments = [](const std::string &path, const std::vector<std::string> &arguments)
        {
            auto name = path.substr(path.find_last_of("/\\:") + 1);
            if (const auto version = name.find(';'); version != std::string::npos)
                name.resize(version);
            for (char &c : name)
                c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
            const int32_t result = loadByName(name, arguments);
            std::printf("[kuon:iop] load %s -> %d\n", path.c_str(), result);
            return result;
        };
    }

    // The port's save-state section: the sound modules' IOP host (memory, tasks, RPC servers, libsd, mixer), the native GS
    // reader's memory and registers, VU1's and VIF1's state (its programs are sent once, at boot) and the EE services.
    void installState(bozo::state::Sections &sections)
    {
        sections.add({"kuon",
                      [](bozo::state::Archive &a)
                      {
                          sound->serialize(a);
                          drainDrawing();
                          gs::serialize(a);
                          vu1::state(a);
                          serializeSif(a, *g_libraries);
                      },
                      [] { return sound ? sound->unsaveable() : std::string(); }});
    }
} // namespace kuon
