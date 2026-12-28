// Kuon on BozoEngine: the headless runner (kuon-headless) and the window (kuon).
// The headless runner prints what is not native yet: the end reason, unknown device accesses by site, library calls by
// name (KUON_CALL_STATS=1). From Moto_GP4_Recomp's runtime/mgp4_main.cpp.
#include "bozo/app/frame_pacer.h"
#include "bozo/audio/wav.h"
#include "bozo/ee/dispatcher.h"
#include "bozo/host/free_host.h"
#include "bozo/port.h"
#include "kuon_cheats.h"
#include "kuon_console.h"
#include "kuon_functions.h"
#include "kuon_gs.h"
#include "kuon_port.h"
#include "kuon_menu.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <filesystem>
#include <string>
#include <thread>
#include <vector>
#ifdef KUON_WITH_WINDOW
#include "bozo/app/app.h"
#include "bozo/app/audio_device.h"
#include "bozo/app/device_pad.h"
#include "bozo/app/video_settings.h"
#include "bozo/app/window.h"
#include <SDL3/SDL_messagebox.h>
#endif
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace
{
    // The folder of this executable ("" when unknown). This and useStagedFolder are TLOTR_TTA_Recomp's (The Bozos).
    std::filesystem::path executableFolder()
    {
#ifdef _WIN32
        std::wstring buffer(32768, L'\0');
        const DWORD n = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
        if (n == 0 || n >= buffer.size())
            return {};
        buffer.resize(n);
        return std::filesystem::path(buffer).parent_path();
#else
        std::error_code ec;
        const std::filesystem::path self = std::filesystem::read_symlink("/proc/self/exe", ec);
        return ec ? std::filesystem::path() : self.parent_path();
#endif
    }

    // A game folder staged by tools/kuon_build.py (the release's launcher builds it on the player's machine) holds what
    // the build's absolute paths name in a developer's tree: the prepared ELF, disc.iso and kuon_symbols.txt beside the
    // executable. Each is taken from there when present, so the folder can be moved; the command line still comes first.
    void useStagedFolder(bozo::host::FreeOptions &options)
    {
        const std::filesystem::path here = executableFolder();
        std::error_code ec;
        // Only a folder the stage step made (it writes kuon_build.json), never a developer's build folder.
        if (here.empty() || !std::filesystem::exists(here / "kuon_build.json", ec))
            return;
        for (const auto &[name, option] : {std::pair<const char *, std::string *>{"kuon.elf", &options.elf},
                                           {"disc.iso", &options.iso}, {"kuon_symbols.txt", &options.symbolMap}})
            if (std::filesystem::exists(here / name, ec))
                *option = (here / name).string();
    }
}

int main(int argc, char **argv)
{
    bozo::host::FreeOptions options;
    options.framePeriodCycles = 294912000 / 60;
    bool window = false, console = false;
#ifdef KUON_WITH_WINDOW
    window = true;
    bozo::app::setIdentity({"Kuon", "Kuon_Recomp", "kuon-recomp", "SLUS_210.07"});
    bozo::app::WindowOptions windowOptions;
    windowOptions.title = "Kuon - BozoEngine";
    windowOptions.width = 960;
    windowOptions.height = 720;
#endif
    options.elf = KUON_DEFAULT_ELF;
    options.iso = KUON_DEFAULT_ISO;
    options.symbolMap = KUON_SYMBOL_MAP;
    useStagedFolder(options);
    options.frames = window ? 0 : 600;
    options.printGameOutput = true;
    // The IOP modules advance while no frame ends (a boot that waits on an RPC server before its first frame).
    options.advanceLibrariesWhileStalled = true;
    std::string wav, dumpRam;
    for (int i = 1; i < argc; ++i)
    {
        const std::string a = argv[i];
        if (a == "--frames" && i + 1 < argc)
            options.frames = std::stoul(argv[++i]);
        else if (a == "--pad-script" && i + 1 < argc)
            options.padScript = argv[++i];
        else if (a == "--card-dir" && i + 1 < argc)
            options.cardDir = argv[++i];
        else if (a == "--elf" && i + 1 < argc)
            options.elf = argv[++i];
        else if (a == "--iso" && i + 1 < argc)
            options.iso = argv[++i];
        else if (a == "--symbols" && i + 1 < argc)
            options.symbolMap = argv[++i];
        else if (a == "--wav" && i + 1 < argc)
            wav = argv[++i];
        else if (a == "--headless")
            window = false;
        else if (a == "--console") // driven through the standard input (kuon_console.h)
            console = true;
        else if (a == "--profile-io")
            options.profileIo = true;
        else if (a == "--quiet")
            options.printGameOutput = false;
        else if (a == "--dump-ram" && i + 1 < argc)
            dumpRam = argv[++i];
        else if (a == "--load-state" && i + 1 < argc)
            options.loadState = argv[++i];
        else if (a == "--save-state" && i + 1 < argc)
            options.saveState = argv[++i];
        else if (a == "--save-state-at" && i + 1 < argc)
            options.saveStateFrame = std::stoul(argv[++i]);
#ifdef KUON_WITH_WINDOW
        else if (a == "--no-vsync")
            windowOptions.vsync = false;
        else if (a == "--hidden") // no window on the desktop and no sound: captures from the offscreen picture
            windowOptions.hidden = true;
        else if (a == "--fullscreen")
            windowOptions.fullscreen = true;
        else if (a == "--capture-dir" && i + 1 < argc)
            windowOptions.captureDir = argv[++i];
        else if (a == "--capture-frame" && i + 1 < argc)
            windowOptions.captureFrames.push_back(std::stoull(argv[++i]));
#endif
        else
        {
            std::fprintf(stderr, "Usage: kuon [--frames N] [--headless] [--elf FILE] [--iso FILE] [--symbols FILE] [--card-dir DIR]\n"
                                 "            [--pad-script FILE] [--wav FILE] [--profile-io] [--quiet] [--dump-ram FILE]\n"
                                 "            [--load-state FILE] [--save-state FILE --save-state-at N] [--console]\n"
                                 "            [--fullscreen] [--no-vsync] [--hidden] [--capture-dir DIR --capture-frame N]\n");
            return a == "--help" ? 0 : 2;
        }
    }
    options.realTime = window;
#ifdef KUON_WITH_WINDOW
    // A played game's memory cards live in the user folder. Scripted and hidden runs keep fresh cards in memory unless
    // given --card-dir, so a test never touches the player's saves.
    if (window && !windowOptions.hidden && options.padScript.empty() && options.cardDir.empty() &&
        !bozo::app::userDirectory().empty())
    {
        options.cardDir = bozo::app::userDirectory().string();
        std::printf("[kuon] memory cards in %s\n", options.cardDir.c_str());
    }
#endif
    // A start that fails says so: a player's game has no console window.
    const auto fail = [&](const std::string &message)
    {
        std::fprintf(stderr, "%s\n", message.c_str());
#ifdef KUON_WITH_WINDOW
        if (window && !windowOptions.hidden && !console && options.padScript.empty())
            SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Kuon", message.c_str(), nullptr);
#endif
        return 2;
    };
    std::error_code found;
    if (!std::filesystem::is_regular_file(options.iso, found))
        return fail("The disc image was not found:\n  " + options.iso +
                    "\n\nGive the path of your own copy of the game (SLUS-21007) with --iso FILE.");
    if (!std::filesystem::is_regular_file(options.elf, found))
        return fail("The game's executable was not found:\n  " + options.elf +
                    "\n\nBuild the game first (the launcher, or scripts/build_runtime.sh), or give it with --elf FILE.");
    options.gameTag = "SLUS-21007"; // a save state loads only into this game
    if (const char *v = std::getenv("KUON_STALL_FIELDS"))
        options.stallFields = static_cast<uint32_t>(std::strtoul(v, nullptr, 0));

    bozo::audio::WavWriter recording;
    if (!wav.empty() && !recording.open(wav))
    {
        std::fprintf(stderr, "cannot open WAV %s\n", wav.c_str());
        return 2;
    }
    bozo::host::FreeHost host(options);
    bozo::ee::Dispatcher d(host);
    bozo::port::Registry registry;
    kuon::installAudio(host.libraries());
    kuon::installDrawing(host.libraries(), d.runtime().memory.ram());
    d.setFunctions(kuon_function_table, kuon_function_count, kuon_resume_table, kuon_resume_count);
    kuon::install(d.runtime(), registry, host.libraries());
    kuon::installState(*host.stateSections());
    std::string error;
    if (!host.setUp(d, kuon_external_table, kuon_external_count, &registry, error))
    {
        return fail(error);
    }
    bozo::app::FramePacer pacer;
    pacer.setPaced(window);
    // KUON_THREADS_AT=<frame>: every thread's state and pc at that frame (where a loop spins).
    auto threads = [&]
    {
        for (const auto &[id, t] : d.kernel().threads())
        {
            const uint32_t pc = t->frames.empty() ? 0 : t->frames.front()->ctx.pc;
            const uint32_t ra = t->frames.empty() ? 0 : t->frames.front()->ctx.r[31].uw[0];
            std::printf("[kuon:threads] %d state=%u wait=%u object=%u entry=%x pc=%x ra=%x %s\n", id, unsigned(t->state),
                        t->waitReason, t->waitObject, t->entry, pc, ra, host.functionAt(pc).c_str());
        }
    };
    // The console's pictures: the window takes one when the game's frame count reaches a number of its list, so each is
    // asked for by showing it a number no game reaches.
    constexpr uint64_t kShots = 1'000'000'000'000ull;
    std::atomic<uint64_t> shot{0}, shotsTaken{0};
    uint64_t shots = 0;
    const uint64_t threadsAt = std::getenv("KUON_THREADS_AT") ? std::strtoull(std::getenv("KUON_THREADS_AT"), nullptr, 0) : 0;
    host.onFrame = [&](uint64_t f, const R5900Context *ctx)
    {
        if (threadsAt && f == threadsAt)
            threads();
        // KUON_WATCH=<addr>[,<addr>...]: a 32-bit word of the game's RAM each, logged when it changes (at frame ends).
        static const std::vector<uint32_t> watch = []
        {
            std::vector<uint32_t> out;
            if (const char *s = std::getenv("KUON_WATCH"))
                for (char *end = nullptr; *s; s = *end ? end + 1 : end)
                    out.push_back(static_cast<uint32_t>(std::strtoul(s, &end, 16)) & 0x1fffffcu);
            return out;
        }();
        kuon::cheats::apply(f, d.runtime().memory.ram());
        static std::vector<uint32_t> last(watch.size(), 0xdeadbeefu);
        for (size_t k = 0; k < watch.size(); ++k)
        {
            uint32_t v;
            std::memcpy(&v, d.runtime().memory.ram() + watch[k], 4);
            if (v != last[k])
                std::printf("[kuon:watch] frame %llu %06x = %08x\n", (unsigned long long)f, watch[k], v);
            last[k] = v;
        }
#ifdef KUON_WITH_WINDOW
        // A hidden run holds the console's rate only around its captures (the picture is taken as it is presented).
        if (window && windowOptions.hidden)
        {
            const auto &c = windowOptions.captureFrames;
            pacer.setPaced(std::any_of(c.begin(), c.end(), [f](uint64_t at) { return f + 20 >= at && f <= at + 5; }));
        }
#endif
        pacer.frameEnd();
        if (console)
            kuon::console::frame(f, d.runtime().memory.ram(),
                                 {[&](const std::string &path) { host.requestSave(path); },
                                  [&](const std::string &path) { host.requestLoad(path); }, [&] { host.requestStop(); },
                                  [&]() -> std::string
                                  {
#ifdef KUON_WITH_WINDOW
                                      if (!window || windowOptions.captureDir.empty())
                                          return "";
                                      const uint64_t number = ++shots;
                                      shot = kShots + number;
                                      for (int i = 0; i < 2000 && shotsTaken < number; ++i)
                                          std::this_thread::sleep_for(std::chrono::milliseconds(5));
                                      shot = 0;
                                      return windowOptions.captureDir + "/frame_" + std::to_string(kShots + number) + ".png";
#else
                                      return "";
#endif
                                  }});
        else if (f % 60 == 0)
        {
            static auto before = std::chrono::steady_clock::now();
            const auto now = std::chrono::steady_clock::now();
            std::printf("[kuon] frame=%llu pc=%x cycles=%llu wall=%.0f ms/60\n", (unsigned long long)f, ctx->pc,
                        (unsigned long long)d.now(), std::chrono::duration<double, std::milli>(now - before).count());
            before = now;
        }
    };
    // Video, Cheats and Close Game in the game's own menus.
#ifdef KUON_WITH_WINDOW
    kuon::menu::install({window, [&] { host.requestStop(); }});
#else
    kuon::menu::install({false, [&] { host.requestStop(); }});
#endif
    if (console)
        host.libraries().pad.input = kuon::menu::wrap(kuon::console::pad());
#ifdef KUON_WITH_WINDOW
    bozo::app::DevicePad devices;
    bozo::app::AudioOptions audioOptions;
    bozo::app::AudioDevice audio(audioOptions);
    if (window && !console && options.padScript.empty())
        host.libraries().pad.input = kuon::menu::wrap(&devices);
    if (window)
        host.onStateMessage = [](bool, const std::string &message) { bozo::app::notify(message); };
#endif
    host.onAudio = [&](uint64_t, const int16_t *pcm, size_t count)
    {
        if (recording.isOpen())
            recording.write(pcm, count);
#ifdef KUON_WITH_WINDOW
        if (window && !windowOptions.hidden)
            audio.push(pcm, count);
#endif
    };

    auto run = [&]() -> int
    {
#ifdef KUON_WITH_WINDOW
        if (window && !windowOptions.hidden)
            audio.open();
#endif
        uint64_t frames = 0;
        int failed = 0;
        try
        {
            frames = host.run();
        }
        catch (const std::exception &e)
        {
            std::fprintf(stderr, "[kuon] native failure: %s\n", e.what());
            threads();
            failed = 1;
        }
        if (!dumpRam.empty())
            if (FILE *f = std::fopen(dumpRam.c_str(), "wb"))
            {
                std::fwrite(d.runtime().memory.ram(), 1, bozo::kFlatBytes, f);
                std::fclose(f);
            }
        std::printf("[kuon] frames=%llu end=%s (%llu drawn)\n", (unsigned long long)frames, host.endReason().c_str(),
                    (unsigned long long)kuon::gs::frame());
        const auto &stats = host.stats();
        std::printf("[kuon] %llu register accesses, %llu unknown; %llu kernel, %llu library, %llu port calls\n",
                    (unsigned long long)stats.ioAccesses, (unsigned long long)stats.ioUnknown,
                    (unsigned long long)stats.kernelCalls, (unsigned long long)stats.libraryCalls,
                    (unsigned long long)stats.overrideCalls);
        for (const auto &[name, count] : stats.unanswered)
            std::printf("[kuon:unanswered] %10llu %s\n", (unsigned long long)count, name.c_str());
        if (std::getenv("KUON_CALL_STATS"))
        {
            std::vector<std::pair<uint64_t, std::string>> byName;
            for (const auto &[name, count] : stats.libraryByName)
                byName.emplace_back(count, name);
            std::sort(byName.rbegin(), byName.rend());
            for (const auto &[count, name] : byName)
                std::printf("[kuon:lib] %10llu %s\n", (unsigned long long)count, name.c_str());
        }
        for (const auto &[site, counts] : stats.ioSites)
            std::printf("[kuon:io] pc=%08x address=%08x reads=%llu writes=%llu %s\n", site.first, site.second,
                        (unsigned long long)counts[0], (unsigned long long)counts[1], host.functionAt(site.first).c_str());
        if (!failed && host.endReason().find("frame") == std::string::npos)
            threads();
        return failed || host.endReason().rfind("FAULT:", 0) == 0 ? 1 : 0;
    };
    int result;
#ifdef KUON_WITH_WINDOW
    if (window)
    {
        if (windowOptions.hidden && !std::getenv("PS2X_VIDEO_CONFIG"))
        {
            const std::string none = (std::filesystem::temp_directory_path() / "kuon_no_video.ini").string();
#ifdef _WIN32
            _putenv_s("PS2X_VIDEO_CONFIG", none.c_str());
#else
            setenv("PS2X_VIDEO_CONFIG", none.c_str(), 1);
#endif
        }
        bozo::app::video::loadAtStartup(windowOptions.width, windowOptions.height);
        // Widescreen in the Video tab: the 3D widened to the shape chosen, the 2D kept in its own (kuon_gs.h).
        bozo::app::video::offerWidescreen(true);
        bozo::app::video::offerWidescreen16x10(true);
        bozo::app::video::offerWidescreenUltrawide(true);
        kuon::gs::widescreenWanted = []
        {
            const bozo::app::video::Shared shared = bozo::app::video::shared();
            const float aspect = bozo::app::video::widescreenAspect(shared.applied);
            // Monitors sold as 21:9 are 64:27 (2560 x 1080), 43:18 (3440 x 1440) or 12:5 (3840 x 1600): on one, its own
            // shape, so that no bar is left at the sides.
            if (shared.applied.widescreenUltrawide == 1 && aspect > 0.0f && shared.monitor.second > 0)
                if (const float own = static_cast<float>(shared.monitor.first) / static_cast<float>(shared.monitor.second);
                    own > 2.3f && own < 2.45f)
                    return own;
            return aspect;
        };
        kuon::gs::widescreenHudCentred = [] { return bozo::app::video::shared().applied.widescreenHud16x9; };
        kuon::gs::widescreenShown = [](float aspect) { bozo::app::setPictureAspect(aspect); };
        if (windowOptions.fullscreen)
            bozo::app::video::edited().mode = bozo::app::video::WindowMode::Borderless;
        windowOptions.videoSettings = true;
        kuon::cheats::registerMenu();
        bozo::app::Game game;
        game.run = run;
        game.stop = [&] { host.requestStop(); };
        game.memoryCards = options.cardDir; // the Memory cards tab: saves brought in from a PS2 card file, or taken out
        game.framesEnded = [&] { const uint64_t asked = shot; return asked ? asked : host.framesEnded(); };
        if (console && windowOptions.hidden)
        {
            for (uint64_t i = 1; i <= 20000; ++i)
                windowOptions.captureFrames.push_back(kShots + i);
            windowOptions.onCaptured = [&](uint64_t) { ++shotsTaken; };
        }
        game.saveState = [&](int slot) { host.requestSave(bozo::app::stateSlotPath(slot)); };
        game.loadState = [&](int slot) { host.requestLoad(bozo::app::stateSlotPath(slot)); };
        result = bozo::app::runWindow(windowOptions, game, &devices);
    }
    else
#endif
        result = run();
    recording.close();
    return result;
}
