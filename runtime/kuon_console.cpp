#include "kuon_console.h"
#include "kuon_cheats.h"

#include <cstdio>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace kuon::console
{
    namespace
    {
        /// An answer, on a line of its own and in one piece: other threads write to the same pipe.
        void answer(const std::string &text)
        {
            const std::string line = "\n" + text + "\n";
            std::fflush(stdout);
            std::fwrite(line.data(), 1, line.size(), stdout);
            std::fflush(stdout);
        }

        class Pad final : public bozo::libs::PadInput
        {
        public:
            void read(uint32_t, int player, bozo::libs::PadInputState &out) override
            {
                out = {};
                out.connected = player == 0;
                if (player != 0)
                    return;
                out.buttons = buttons;
                out.lx = lx;
                out.ly = ly;
                out.pressure.fill(buttons ? 0xff : 0);
            }
            uint16_t buttons = 0;
            uint8_t lx = 0x80, ly = 0x80;
        } g_pad;

        uint64_t g_until = 0;
        uint32_t g_address = 0, g_mask = 0, g_value = 0;
        bool g_first = true, g_ended = false;

        bool run(std::istringstream &in, uint64_t frame, uint8_t *ram, const Host &host, const std::string &command)
        {
            if (command == "run" || command == "runto")
            {
                uint64_t n = 1;
                in >> n;
                g_until = frame + (n ? n : 1);
                g_mask = 0;
                if (command == "runto")
                    in >> std::hex >> g_address >> g_mask >> g_value;
                g_address &= 0x1ffffffu;
                return true;
            }
            if (command == "pad")
            {
                unsigned buttons = 0, lx = 0x80, ly = 0x80;
                in >> std::hex >> buttons >> std::dec >> lx >> ly;
                g_pad.buttons = static_cast<uint16_t>(buttons);
                g_pad.lx = static_cast<uint8_t>(lx);
                g_pad.ly = static_cast<uint8_t>(ly);
            }
            else if (command == "read")
            {
                uint32_t at = 0, count = 0;
                in >> std::hex >> at >> std::dec >> count;
                std::string out = "> ";
                static const char digits[] = "0123456789abcdef";
                for (uint32_t i = 0; i < count; ++i)
                {
                    const uint8_t b = ram[(at + i) & 0x1ffffffu];
                    out += digits[b >> 4];
                    out += digits[b & 15];
                }
                answer(out);
            }
            else if (command == "write")
            {
                uint32_t at = 0;
                std::string bytes;
                in >> std::hex >> at >> bytes;
                for (size_t i = 0; i + 1 < bytes.size(); i += 2)
                    ram[(at + i / 2) & 0x1ffffffu] = static_cast<uint8_t>(std::stoul(bytes.substr(i, 2), nullptr, 16));
            }
            else if (command == "warp")
            {
                int map = 0, entry = 0;
                in >> map >> entry;
                cheats::requestWarp(map, entry);
            }
            else if (command == "puzzle")
            {
                int number = 0;
                in >> number;
                cheats::requestPuzzle(number);
            }
            else if (command == "cheat")
            {
                int which = 0, on = 0;
                in >> which >> on;
                if (which >= 0 && which < 4)
                    cheats::setEnabled(static_cast<cheats::Cheat>(which), on != 0);
            }
            else if (command == "give")
            {
                unsigned id = 0;
                in >> id;
                cheats::give(static_cast<uint16_t>(id));
            }
            else if (command == "save" || command == "load")
            {
                std::string path;
                in >> path;
                (command == "save" ? host.save : host.load)(path);
            }
            else if (command == "shot")
                answer("> shot " + (host.shot ? host.shot() : std::string()));
            else if (command == "quit")
            {
                g_ended = true;
                host.stop();
                return true;
            }
            else if (!command.empty())
                answer("> unknown command " + command);
            return false;
        }
    } // namespace

    bozo::libs::PadInput *pad() { return &g_pad; }

    void frame(uint64_t frame, uint8_t *ram, const Host &host)
    {
        if (g_ended)
            return;
        // (the frame number jumps when a state is loaded)
        const bool hit = g_mask && (ram[g_address] & g_mask) == g_value;
        if (!g_first && !hit && frame < g_until && frame + 1000000u > g_until)
            return;
        g_first = false;
        answer("> frame " + std::to_string(frame) + (hit ? " hit" : ""));
        std::fflush(stdout);
        for (std::string line; std::getline(std::cin, line);)
        {
            std::istringstream in(line);
            std::string command;
            in >> command;
            const bool go = run(in, frame, ram, host, command);
            std::fflush(stdout);
            if (go)
                return;
        }
        g_ended = true;
        host.stop();
    }
} // namespace kuon::console
