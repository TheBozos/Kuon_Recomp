#include "kuon_cheats.h"

#include <utility>
#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>

namespace kuon::cheats
{
    namespace
    {
        // The game's own places (docs/RECOMP_NOTES.md).
        constexpr uint32_t kGameState = 0x3a6415u; // 0 play, 1 an event, 2 the Select menu, 3 a cutscene, 4 the board game
        constexpr uint32_t kMap = 0x3a6419u;
        constexpr uint32_t kRoomRequest = 0x257f80u; // +0 asked, +4 the room, +6 the camera
        constexpr uint32_t kPlayer = 0x6b2c50u;      // the character: active byte +0, life +0x120, own data pointer +0x148
        constexpr uint32_t kEnemies = 0x6b2e10u, kEnemiesEnd = 0x6b8590u, kStride = 0x1c0u;
        constexpr uint32_t kCleared = 0x3a6438u;     // a byte a phase: finished once (all three open the last one's options)
        constexpr uint32_t kCounts = 0xa2fcb0u;      // [group][number]: the count, bit 7 "new"
        constexpr uint32_t kItemTable = 0xa30e60u;   // 16 bytes each, 128 a group: +0 the id, +4 its name (UTF-16)
        constexpr uint32_t kCardSlots = 0x8fa560u;   // the two cards in hand: 12 bytes each, +0 set, +2 the count, +4 the card
        constexpr uint32_t kRoomNames = 0xae6cb6u;   // the message file's 45 room names (UTF-16), always loaded there
        constexpr int kGroups = 5, kNumbers = 128;   // 1 things, 2 writings, 3 cards, 4 weapons

        std::atomic<bool> g_on[4];
        std::atomic<int> g_room{-1};
        std::mutex g_mutex; // guards the requests and the item list
        int g_puzzle = 0;
        int g_warp = -1;    // map << 8 | entry
        std::vector<uint16_t> g_gifts;
        std::vector<Item> g_items;
        std::vector<std::string> g_roomNames; // by map

        uint32_t word(const uint8_t *ram, uint32_t at)
        {
            uint32_t v;
            std::memcpy(&v, ram + (at & 0x1ffffffu), 4);
            return v;
        }
        void put(uint8_t *ram, uint32_t at, uint32_t v) { std::memcpy(ram + (at & 0x1ffffffu), &v, 4); }

        struct Poke
        {
            uint32_t address = 0, value = 0, bytes = 4;
            uint64_t first = 0, last = ~0ull;
        };
        std::vector<Poke> pokes(const char *s)
        {
            std::vector<Poke> out;
            while (s && *s)
            {
                Poke p;
                char *end = nullptr;
                p.address = static_cast<uint32_t>(std::strtoul(s, &end, 16)) & 0x1ffffffu;
                if (*end != '=')
                    break;
                p.value = static_cast<uint32_t>(std::strtoul(end + 1, &end, 16));
                if (*end == '/')
                    p.bytes = static_cast<uint32_t>(std::strtoul(end + 1, &end, 10));
                if (*end == '@')
                {
                    p.first = p.last = std::strtoull(end + 1, &end, 10);
                    if (*end == '-')
                        p.last = std::isdigit(static_cast<unsigned char>(end[1])) ? std::strtoull(end + 1, &end, 10) : (++end, ~0ull);
                }
                if (p.bytes == 1 || p.bytes == 2 || p.bytes == 4)
                    out.push_back(p);
                if (*end != ',')
                    break;
                s = end + 1;
            }
            return out;
        }

        void environment()
        {
            const char *const names[] = {"KUON_CHEAT_HEALTH", "KUON_CHEAT_ITEMS", "KUON_CHEAT_KILLS", "KUON_CHEAT_PHASES"};
            for (int i = 0; i < 4; ++i)
                if (const char *v = std::getenv(names[i]); v && *v && *v != '0')
                    g_on[i] = true;
            int map = 0, entry = 0;
            if (const char *v = std::getenv("KUON_WARP"); v && std::sscanf(v, "%d:%d", &map, &entry) == 2)
                requestWarp(map, entry);
        }

        // An item's name in the game's own table, to UTF-8 ("" for the unused numbers).
        std::string nameOf(const uint8_t *ram, uint32_t at)
        {
            std::string out;
            for (int i = 0; at && i < 64; ++i)
            {
                uint16_t c;
                std::memcpy(&c, ram + ((at + 2 * i) & 0x1ffffffu), 2);
                if (!c)
                    break;
                if (c >= 0x20 && c < 0x7f)
                    out += static_cast<char>(c);
            }
            return out;
        }

        // A card or a medicine: something used up. (Keys, maps, writings and weapons are had or not.)
        bool usedUp(int group, int number)
        {
            return group == 3 || (group == 1 && (number == 25 || number == 26 || number == 28 || number == 30));
        }

        void keepItems(uint8_t *ram)
        {
            // As many as the character had at most, since the game was entered.
            static std::array<uint8_t, kGroups * kNumbers> had{};
            static std::array<uint16_t, 2> hand{};
            static std::array<uint32_t, 2> handCard{};
            const bool on = g_on[int(Cheat::InfiniteItems)];
            for (int group = 1; group < kGroups; ++group)
                for (int n = 0; n < kNumbers; ++n)
                {
                    if (!usedUp(group, n))
                        continue;
                    uint8_t &count = ram[kCounts + group * kNumbers + n];
                    uint8_t &most = had[group * kNumbers + n];
                    const uint8_t now = count & 0x7f;
                    if (on && now < most)
                        count = static_cast<uint8_t>((count & 0x80) | most);
                    else
                        most = now;
                }
            for (uint32_t i = 0; i < 2; ++i)
            {
                const uint32_t slot = kCardSlots + i * 12u, card = word(ram, slot + 4);
                uint16_t now;
                std::memcpy(&now, ram + slot + 2, 2);
                if (on && ram[slot] && card == handCard[i] && now < hand[i])
                    std::memcpy(ram + slot + 2, &hand[i], 2);
                else
                    hand[i] = now, handCard[i] = card;
            }
        }
    } // namespace

    bool enabled(Cheat cheat) { return g_on[int(cheat)]; }
    void setEnabled(Cheat cheat, bool on) { g_on[int(cheat)] = on; }
    int room() { return g_room; }
    std::string roomName(int map)
    {
        const std::lock_guard lock(g_mutex);
        return map >= 0 && map < static_cast<int>(g_roomNames.size()) ? g_roomNames[map] : std::string();
    }

    void requestPuzzle(int number) { g_puzzle = number >= 1 && number <= 3 ? number : 0; }
    int takePuzzle() { return std::exchange(g_puzzle, 0); }

    void requestWarp(int map, int entry)
    {
        const std::lock_guard lock(g_mutex);
        g_warp = (map & 0xff) << 8 | (entry & 0xff);
    }
    void give(uint16_t id)
    {
        const std::lock_guard lock(g_mutex);
        g_gifts.push_back(id);
    }
    std::vector<Item> items()
    {
        const std::lock_guard lock(g_mutex);
        return g_items;
    }

    namespace
    {
        // The rooms' names as the save list shows them, one after the other in the order of the maps (kWarps' order).
        void readRoomNames(const uint8_t *ram)
        {
            std::vector<std::string> names(256);
            uint32_t at = kRoomNames;
            for (size_t i = 0; i < kWarpCount; ++i)
            {
                if (i && kWarps[i].map == kWarps[i - 1].map)
                    continue;
                std::string name = nameOf(ram, at);
                if (name.empty() || name.size() > 40)
                    return;
                while (ram[at] || ram[at + 1])
                    at += 2;
                at += 2;
                while (!name.empty() && name.back() == ' ')
                    name.pop_back();
                names[kWarps[i].map] = std::move(name);
            }
            g_roomNames = std::move(names);
        }
    } // namespace

    void apply(uint64_t frame, uint8_t *ram)
    {
        static const std::vector<Poke> poked = pokes(std::getenv("KUON_POKE"));
        static const bool once = (environment(), true);
        (void)once;
        for (const Poke &p : poked)
            if (frame >= p.first && frame <= p.last)
                std::memcpy(ram + p.address, &p.value, p.bytes);

        if (g_on[int(Cheat::AllPhases)] && !ram[kMap])
            std::memset(ram + kCleared, 1, 3);

        const bool inRoom = ram[kMap] != 0 && ram[kPlayer] != 0 && ram[kGameState] <= 3;
        g_room = inRoom ? ram[kMap] : -1;
        if (!inRoom)
            return;
        const bool play = ram[kGameState] == 0;
        const int32_t life = static_cast<int32_t>(word(ram, kPlayer + 0x120u));
        if (g_on[int(Cheat::InfiniteHealth)] && life > 0)
        {
            if (const uint32_t own = word(ram, kPlayer + 0x148u))
            {
                put(ram, kPlayer + 0x120u, word(ram, own + 0x19cu)); // the character's full life (100 or 120)
                put(ram, own + 0x1a0u, 0);
            }
        }
        if (g_on[int(Cheat::OneHitKills)] && play)
            for (uint32_t at = kEnemies; at < kEnemiesEnd; at += kStride)
                if (ram[at] && static_cast<int32_t>(word(ram, at + 0x120u)) > 1)
                    put(ram, at + 0x120u, 1);
        keepItems(ram);

        const std::lock_guard lock(g_mutex);
        if (play && life > 0 && g_warp >= 0 && !ram[kRoomRequest])
        {
            const uint16_t map = static_cast<uint16_t>(g_warp >> 8), entry = static_cast<uint16_t>(g_warp & 0xff);
            ram[kRoomRequest] = 1;
            std::memcpy(ram + kRoomRequest + 4, &map, 2);
            std::memcpy(ram + kRoomRequest + 6, &entry, 2);
            g_warp = -1;
        }
        for (const uint16_t id : g_gifts)
        {
            const int group = id / 10000, number = id % 1000;
            if (group < 1 || group >= kGroups || number >= kNumbers)
                continue;
            uint8_t &count = ram[kCounts + group * kNumbers + number];
            const int most = usedUp(group, number) ? 99 : 1;
            count = static_cast<uint8_t>(0x80 | std::min((count & 0x7f) + 1, most));
        }
        g_gifts.clear();
        if (frame % 30 == 0)
        {
            if (g_roomNames.empty())
                readRoomNames(ram);
            g_items.clear();
            for (int group = 1; group < kGroups; ++group)
                for (int n = 0; n < kNumbers; ++n)
                {
                    const uint32_t row = kItemTable + (group * kNumbers + n) * 16u, id = word(ram, row);
                    if (id < 10000u || id > 49999u)
                        continue;
                    if (std::string name = nameOf(ram, word(ram, row + 4)); !name.empty())
                        g_items.push_back({static_cast<uint16_t>(id), std::move(name),
                                           static_cast<uint8_t>(ram[kCounts + group * kNumbers + n] & 0x7f)});
                }
        }
    }
} // namespace kuon::cheats
