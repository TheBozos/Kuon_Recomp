// The port's options in the game's own menus, drawn with the game's font (kuon_menu.h).
//
// Where: the title menu and its Settings, the Select menu (its six names, Settings, Quit) and the pause. A line there says
// what opens them: Triangle, PC Options (Video, Cheats, Close Game); Square, Close Game. The F2 window has the same and more.
//
// The pages are GIF packets of the port's own, read by the GS reader after the game's frame and shown over it
// (gs::setPanel), in units of the picture's height (448), as wide as the picture is: any shape has them undistorted. The
// letters are the loaded font's (Font.ccm: docs/RECOMP_NOTES.md, "Font"), from the texture the game keeps in the GS's
// memory; the buttons are drawn as shapes.
//
// Input: the pad is wrapped. While a page is open the game reads an idle pad; the buttons held when it closes stay kept
// from the game until let go. The title goes back to its movie after a while without a button: its clock is held.
#include "kuon_menu.h"
#include "kuon_cheats.h"
#include "kuon_gs.h"
#include "kuon_port.h"
#include "bozo/libs/pad.h"

#ifdef KUON_WITH_WINDOW
#include "bozo/app/video_settings.h"
#endif

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace kuon::menu
{
    namespace
    {
        using namespace bozo::libs;

        // The game's places.
        constexpr uint32_t kGameState = 0x3a6415u;  // 2: the Select menu
        constexpr uint32_t kPaused = 0x3a641fu;     // 1: the pause
        constexpr uint32_t kTitle = 0xa33660u;      // the title's step: 0x10 its menu, 0x13 Settings
        constexpr uint32_t kTitleClock = 0xa33662u; // the frames without a button there (16 bits)
        constexpr uint32_t kPages = 0xa493a0u;      // the menus' pages: 12 pointers; +0x70 the part shown (-1 none), +0x74 hidden
        constexpr uint32_t kNames = 3, kSettings = 9; // the Select menu's names (part 0; its part 6 is Quit), Settings
        constexpr uint32_t kFont = 0xa639c0u;       // Font.ccm
        constexpr uint64_t kFontTexture = 0x2007ff8622c10000ull; // TEX0

        enum class Where { None, Title, TitleSettings, Names, Page, Pause };
        enum class Page { Closed, Main, Video, Cheats, Quit };

        // A button's picture in a string.
        constexpr const char *kTriangleIcon = "\x01", *kSquareIcon = "\x02", *kCrossIcon = "\x03", *kCircleIcon = "\x04";

        struct Row
        {
            std::string label, help;
            std::vector<std::string> values; // empty: a row that only opens or does something
            int value = 0;
            std::function<void(int)> set;    // a value chosen
            std::function<void()> open;      // Cross
        };

        Host g_host;
        std::mutex g_mutex;

        struct State
        {
            Where where = Where::None;
            Page page = Page::Closed;
            bool direct = false; // Close Game opened by its own button: No goes back to the game's menu
            int row = 0, mainRow = 0;
            uint32_t pulse = 0;
            uint16_t kept = 0, before = 0;
            uint32_t frame = ~0u;
            int item = 0, warp = 0;
            std::string said; // what a row did, in place of its help
            bool shown = false;
            uint16_t clock = 0;
        } g;

        uint32_t word(const uint8_t *ram, uint32_t at)
        {
            uint32_t v;
            std::memcpy(&v, ram + (at & 0x1fffffcu), 4);
            return v;
        }

        void go(Page page, int row = 0)
        {
            g.page = page;
            g.row = row;
            g.pulse = 0;
            g.said.clear();
        }
        void back()
        {
            if (g.page == Page::Main || (g.page == Page::Quit && g.direct))
                go(Page::Closed);
            else
                go(Page::Main, g.mainRow);
        }

#ifdef KUON_WITH_WINDOW
        namespace video = bozo::app::video;

        video::Settings settings()
        {
            const video::Shared s = video::shared();
            return s.open ? s.applied : video::edited();
        }

        template <typename T> void choice(std::vector<Row> &rows, const char *label, const char *help,
                                          std::vector<std::pair<std::string, T>> values, T now, void (*put)(video::Settings &, T))
        {
            Row r{label, help, {}, 0, {}, {}};
            std::vector<T> kept;
            for (size_t i = 0; i < values.size(); ++i)
            {
                r.values.push_back(values[i].first);
                kept.push_back(values[i].second);
                if (std::fabs(double(values[i].second) - double(now)) < std::fabs(double(kept[size_t(r.value)]) - double(now)))
                    r.value = static_cast<int>(i);
            }
            r.set = [kept, put](int i)
            {
                video::Settings s = settings();
                put(s, kept[static_cast<size_t>(i)]);
                video::post(s, true); // applied at the window's next frame, and saved
            };
            rows.push_back(std::move(r));
        }

        std::vector<Row> videoRows()
        {
            using S = video::Settings;
            std::vector<Row> rows;
            const video::Shared shared = video::shared();
            const S s = settings();
            const int shape = !s.widescreen ? 0 : s.widescreenUltrawide ? 2 + s.widescreenUltrawide : s.widescreen16x10 ? 2 : 1;
            choice<int>(rows, "Picture", "The picture's shape. The wide ones show more of the rooms.",
                        {{"4:3", 0}, {"16:9", 1}, {"16:10", 2}, {"21:9", 3}, {"32:9", 4}, {"48:9", 5}}, shape,
                        [](S &o, int v)
                        {
                            o.widescreen = v != 0;
                            o.widescreen16x10 = v == 2;
                            o.widescreenUltrawide = v >= 3 ? v - 2 : 0;
                        });
            if (shape >= 3)
                choice<int>(rows, "Menus and HUD", "At the screen's edges, or within the middle 16:9.",
                            {{"Full Width", 0}, {"Middle 16:9", 1}}, s.widescreenHud16x9 ? 1 : 0,
                            [](S &o, int v) { o.widescreenHud16x9 = v == 1; });
            std::vector<std::pair<std::string, int>> sizes;
            for (const auto &[w, h] : shared.resolutions)
                sizes.push_back({std::to_string(w) + " x " + std::to_string(h), w * 65536 + h});
            const int size = s.width * 65536 + s.height;
            if (std::none_of(sizes.begin(), sizes.end(), [size](const auto &p) { return p.second == size; }))
                sizes.push_back({std::to_string(s.width) + " x " + std::to_string(s.height), size});
            choice<int>(rows, "Resolution", "The window's size.", sizes, size,
                        [](S &o, int v) { o.width = v / 65536, o.height = v % 65536; });
            choice<int>(rows, "Display", "In a window, or the whole screen.",
                        {{"Window", 0}, {"Full Screen", 1}, {"Borderless", 2}}, static_cast<int>(s.mode),
                        [](S &o, int v) { o.mode = static_cast<video::WindowMode>(v); });
            choice<float>(rows, "Render Scale", "The picture drawn larger or smaller than the window.",
                          {{"0.5x", 0.5f}, {"0.75x", 0.75f}, {"1x", 1.0f}, {"1.5x", 1.5f}, {"2x", 2.0f}, {"3x", 3.0f}, {"4x", 4.0f}},
                          s.renderScale, [](S &o, float v) { o.renderScale = v; });
            choice<int>(rows, "Anti-Aliasing", "Smooth edges.", {{"Off", 0}, {"2x", 2}, {"4x", 4}, {"8x", 8}}, s.antiAliasing,
                        [](S &o, int v) { o.antiAliasing = v; });
            choice<int>(rows, "Texture Smoothing", "Textures seen from afar or from the side.",
                        {{"Off", 0}, {"Trilinear", 1}, {"2x", 2}, {"4x", 4}, {"8x", 8}, {"16x", 16}}, s.textureSmoothing,
                        [](S &o, int v) { o.textureSmoothing = v; });
            choice<int>(rows, "Texture Upscale", "Textures drawn from larger copies.", {{"Off", 1}, {"2x", 2}, {"4x", 4}},
                        std::max<int>(1, s.textureUpscale.factor),
                        [](S &o, int v) { o.textureUpscale.factor = static_cast<uint8_t>(v); });
            std::vector<std::pair<std::string, int>> rates = {{"As the Console", 0}, {"Monitor", -1}};
            if (shared.monitorRefresh > 0)
                rates[1].first += " (" + std::to_string(shared.monitorRefresh) + " Hz)";
            if (s.frameRate > 0)
                rates.push_back({std::to_string(s.frameRate), s.frameRate});
            choice<int>(rows, "Frame Rate", "Above the console's, pictures are drawn between the game's.", rates, s.frameRate,
                        [](S &o, int v) { o.frameRate = v; });
            return rows;
        }
#else
        std::vector<Row> videoRows() { return {}; }
#endif

        std::vector<Row> cheatRows()
        {
            using namespace cheats;
            std::vector<Row> rows;
            const auto toggle = [&rows](const char *label, const char *help, Cheat cheat)
            { rows.push_back({label, help, {"Off", "On"}, enabled(cheat) ? 1 : 0, [cheat](int v) { setEnabled(cheat, v == 1); }, {}}); };
            toggle("Infinite Health", "Life stays full, and ailments wear off.", Cheat::InfiniteHealth);
            toggle("Infinite Items", "Cards and medicines come back when used.", Cheat::InfiniteItems);
            toggle("One-Hit Kills", "Every enemy falls at the first hit.", Cheat::OneHitKills);
            toggle("All Phases Open", "Every phase can be chosen at the title.", Cheat::AllPhases);
            if (g.where == Where::Title || g.where == Where::TitleSettings)
                return rows;
            const std::vector<Item> list = items();
            if (!list.empty())
            {
                g.item = std::min(g.item, static_cast<int>(list.size()) - 1);
                Row r{"Get Item", std::string(kCrossIcon) + " gives one of it.", {}, g.item, [](int v) { g.item = v; }, {}};
                for (const Item &i : list)
                    r.values.push_back(i.name + "  x" + std::to_string(i.count));
                const Item chosen = list[static_cast<size_t>(g.item)];
                r.open = [chosen]
                {
                    give(chosen.id);
                    g.said = chosen.name + ": in the bag once the menu is closed.";
                };
                rows.push_back(std::move(r));
            }
            if (room() >= 0)
            {
                std::vector<size_t> first; // a door of each room
                Row r{"Go to Room", std::string(kCrossIcon) + " goes there. Out of order, the story can break.", {}, 0, [](int v) { g.warp = v; }, {}};
                for (size_t i = 0; i < kWarpCount; ++i)
                    if (i == 0 || kWarps[i].map != kWarps[i - 1].map)
                    {
                        const std::string name = roomName(kWarps[i].map);
                        first.push_back(i);
                        r.values.push_back((name.empty() ? "Room" : name) + " (" + std::to_string(kWarps[i].map) + ")");
                    }
                g.warp = std::min(g.warp, static_cast<int>(first.size()) - 1);
                r.value = g.warp;
                const Warp door = kWarps[first[static_cast<size_t>(g.warp)]];
                r.open = [door]
                {
                    requestWarp(door.map, door.entry);
                    g.said = "Going there once the menu is closed.";
                };
                rows.push_back(std::move(r));
            }
            return rows;
        }

        std::vector<Row> rowsOf(Page page)
        {
            const auto opens = [](const char *label, const char *help, Page to)
            { return Row{label, help, {}, 0, {}, [to] { g.mainRow = g.row; g.direct = false; go(to); }}; };
            std::vector<Row> rows;
            if (page == Page::Quit)
                return {{"No", "", {}, 0, {}, back},
                        {"Yes", "", {}, 0, {}, [] { if (g_host.quit) g_host.quit(); }}};
            if (page == Page::Main)
            {
                if (g_host.video)
                    rows.push_back(opens("Video", "The picture's shape, the window, the graphics.", Page::Video));
                rows.push_back(opens("Cheats", "Help in play, items, rooms.", Page::Cheats));
                rows.push_back(opens("Close Game", "Back to the desktop.", Page::Quit));
            }
            else
                rows = page == Page::Video ? videoRows() : cheatRows();
            rows.push_back({"Back", "", {}, 0, {}, back});
            return rows;
        }

        const char *titleOf(Page page)
        {
            return page == Page::Main ? "PC Options" : page == Page::Video ? "Video" : page == Page::Cheats ? "Cheats" : "Close the game?";
        }

        // A newly pressed button, a page open.
        void press(uint16_t pressed)
        {
            std::vector<Row> rows = rowsOf(g.page);
            const int count = static_cast<int>(rows.size());
            g.row = std::min(g.row, count - 1);
            Row &r = rows[static_cast<size_t>(g.row)];
            if (pressed & (kPadCircle | kPadTriangle))
                back();
            else if (pressed & kPadUp)
                go(g.page, (g.row + count - 1) % count);
            else if (pressed & kPadDown)
                go(g.page, (g.row + 1) % count);
            else if ((pressed & kPadCross) && r.open)
                r.open();
            else if ((pressed & (kPadLeft | kPadRight | kPadCross)) && r.values.size() > 1)
            {
                const int n = static_cast<int>(r.values.size());
                g.said.clear();
                r.set((pressed & kPadLeft) ? (r.value + n - 1) % n : (r.value + 1) % n);
            }
        }

        struct Watched final : PadInput
        {
            PadInput *inner = nullptr;
            void read(uint32_t frame, int player, PadInputState &out) override
            {
                if (inner)
                    inner->read(frame, player, out);
                if (player != 0)
                    return;
                const std::lock_guard lock(g_mutex);
                uint16_t now = out.buttons; // the left stick past half its way: a direction
                now |= (out.ly < 0x40 ? kPadUp : 0) | (out.ly > 0xc0 ? kPadDown : 0) | (out.lx < 0x40 ? kPadLeft : 0) | (out.lx > 0xc0 ? kPadRight : 0);
                uint16_t pressed = 0;
                if (frame != g.frame) // once a frame
                {
                    pressed = now & static_cast<uint16_t>(~g.before);
                    g.before = now;
                    g.frame = frame;
                }
                g.kept &= now;
                if (g.page != Page::Closed)
                {
                    if (pressed)
                        press(pressed);
                }
                else if (g.where != Where::None && (pressed & (kPadTriangle | kPadSquare)) && !(now & (kPadCross | kPadCircle | kPadStart)))
                {
                    g.direct = (pressed & kPadSquare) != 0;
                    g.mainRow = 0;
                    go(g.direct ? Page::Quit : Page::Main);
                }
                else
                {
                    if (g.kept)
                    {
                        out.buttons &= static_cast<uint16_t>(~g.kept);
                        if (g.kept & (kPadUp | kPadDown | kPadLeft | kPadRight))
                            out.lx = out.ly = 0x80;
                        clearPressure(out);
                    }
                    return;
                }
                g.kept = now;
                out.buttons = 0;
                out.lx = out.ly = out.rx = out.ry = 0x80;
                clearPressure(out);
            }
            static void clearPressure(PadInputState &s)
            {
                for (size_t k = 0; k < s.pressure.size(); ++k)
                    if (!(s.buttons & kPadPressureOrder[k]))
                        s.pressure[k] = 0;
            }
            void rumble(int player, bool small, uint8_t large) override
            {
                if (inner)
                    inner->rumble(player, small, large);
            }
        } g_pad;

        Where whereNow(const uint8_t *ram)
        {
            if (moviePlaying())
                return Where::None;
            if (ram[kTitle] == 0x10)
                return Where::Title;
            if (ram[kTitle] == 0x13)
                return Where::TitleSettings;
            if (ram[kPaused] == 1)
                return Where::Pause;
            if (ram[kGameState] != 2)
                return Where::None;
            const uint32_t list = word(ram, kPages);
            const auto part = [&](uint32_t page) -> int32_t // -1: not shown
            {
                const uint32_t at = list ? word(ram, list + 4 * page) : 0u;
                return at && word(ram, at + 0x74) == 0 ? static_cast<int32_t>(word(ram, at + 0x70)) : -1;
            };
            if (part(kSettings) >= 0 || part(kNames) == 6)
                return Where::Page;
            return part(kNames) == 0 ? Where::Names : Where::None;
        }

        // ---- Drawing: GIF packets in units of the picture's height (448 lines), x from the picture's left. ----
        struct Glyph
        {
            float u0, v0, u1, v1;
            int16_t left, width, advance, page;
        };

        struct Drawing
        {
            const uint8_t *ram;
            std::vector<uint32_t> out;
            float width;

            void put(uint64_t v) { out.push_back(static_cast<uint32_t>(v)), out.push_back(static_cast<uint32_t>(v >> 32)); }
            void registers(std::initializer_list<std::pair<uint64_t, uint64_t>> list)
            {
                put(0x1000000000008000ull | list.size());
                put(0xe);
                for (const auto &[reg, value] : list)
                    put(value), put(reg);
            }
            static uint64_t xy(float x, float y)
            {
                const auto fixed = [](float v) { return static_cast<uint64_t>(std::clamp(std::lround(v * 16.0f), 0L, 0xffffL)); };
                return fixed(x) | fixed(y) << 16;
            }
            // Four corners' colours: a plain rectangle, faded from side to side.
            void box(float x0, float y0, float x1, float y1, uint32_t left, uint32_t right)
            {
                const uint64_t one = 0x3f80000000000000ull;
                registers({{0x00, 0x4c}, {0x01, one | left}, {0x05, xy(x0, y0)}, {0x05, xy(x0, y1)}, // PRIM: a strip, shaded, blended
                           {0x01, one | right}, {0x05, xy(x1, y0)}, {0x05, xy(x1, y1)}});
            }
            void box(float x0, float y0, float x1, float y1, uint32_t c) { box(x0, y0, x1, y1, c, c); }

            bool glyph(unsigned char c, Glyph &g) const
            {
                if (c >= 1 && c <= 4) // (a button: drawn by button())
                {
                    g = {0, 0, 0, 0, 0, 24, 24, 2};
                    return true;
                }
                uint16_t ranges;
                std::memcpy(&ranges, ram + kFont + 0x12, 2);
                const uint32_t range = word(ram, kFont + 0x14), glyphs = word(ram, kFont + 0x18);
                for (uint32_t i = 0; i < std::min<uint32_t>(ranges, 64); ++i)
                    if (const uint32_t at = range + 12 * i; c >= word(ram, at) && c <= word(ram, at + 4))
                    {
                        std::memcpy(&g, ram + ((glyphs + 24 * (word(ram, at + 8) + c - word(ram, at))) & 0x1ffffffu), 24);
                        return true;
                    }
                return false;
            }
            static constexpr float kAcross = 448.0f * 4.0f / 3.0f / 512.0f; // the game's 512 columns in units of its lines
            float measure(std::string_view text, float scale) const
            {
                float w = 0.0f;
                Glyph g;
                for (unsigned char c : text)
                    if (glyph(c, g))
                        w += float(g.left + g.advance) * scale * kAcross;
                return w;
            }
            void triangle(float x0, float y0, float x1, float y1, float x2, float y2, uint32_t c)
            {
                registers({{0x00, 0x43}, {0x01, 0x3f80000000000000ull | c}, {0x05, xy(x0, y0)}, {0x05, xy(x1, y1)}, {0x05, xy(x2, y2)}});
            }
            // A button: its disc and its sign in its colour. (The game's own picture of it is in the GS's memory only where
            // the game shows one: not on the title nor the pause.)
            void button(unsigned char which, float x, float y, float r, uint32_t alpha)
            {
                constexpr float kTurn = 6.2831853f;
                const auto ring = [&](float a, float b, int n, float from, uint32_t c)
                {
                    for (int i = 0; i < n; ++i)
                    {
                        const float s = from + kTurn * float(i) / float(n), t = from + kTurn * float(i + 1) / float(n);
                        const float sx = std::cos(s), sy = std::sin(s), tx = std::cos(t), ty = std::sin(t);
                        triangle(x + sx * b, y + sy * b, x + tx * b, y + ty * b, x + sx * a, y + sy * a, c);
                        if (a > 0.0f)
                            triangle(x + tx * b, y + ty * b, x + tx * a, y + ty * a, x + sx * a, y + sy * a, c);
                    }
                };
                ring(0.0f, r, 28, 0.0f, alpha | 0x1c1814u);
                ring(r * 0.88f, r, 28, 0.0f, alpha | 0x383430u);
                const float w = r * 0.16f;
                if (which == 1)
                    ring(r * 0.62f - 2.0f * w, r * 0.62f, 3, -kTurn / 4.0f, alpha | 0x58781cu);
                else if (which == 2)
                    ring(r * 0.68f - 1.4f * w, r * 0.68f, 4, kTurn / 8.0f, alpha | 0x685080u);
                else if (which == 4)
                    ring(r * 0.55f - w, r * 0.55f, 24, 0.0f, alpha | 0x283080u);
                else
                    for (const float side : {1.0f, -1.0f})
                    {
                        const float l = r * 0.44f, h = w * 0.36f;
                        triangle(x - side * (l - h), y - l - h, x - side * (l + h), y - l + h, x + side * (l - h), y + l + h, alpha | 0x805828u);
                        triangle(x + side * (l + h), y + l - h, x - side * (l - h), y - l - h, x + side * (l - h), y + l + h, alpha | 0x805828u);
                    }
            }
            void letters(std::string_view text, float x, float y, float scale, uint32_t colour, bool shadow)
            {
                Glyph g;
                for (unsigned char c : text)
                {
                    if (!glyph(c, g))
                        continue;
                    x += float(g.left) * scale * kAcross;
                    if (g.page == 2 && !shadow)
                        button(c, x + 12.0f * scale * kAcross, y + 15.0f * scale, 11.5f * scale, colour & 0xff000000u);
                    if (c != ' ' && g.page != 2)
                    {
                        const auto st = [](float s, float t)
                        {
                            uint32_t a, b;
                            std::memcpy(&a, &s, 4);
                            std::memcpy(&b, &t, 4);
                            return a | static_cast<uint64_t>(b) << 32;
                        };
                        registers({{0x00, 0x5e}, {0x06, kFontTexture},
                                   {0x01, 0x3f80000000000000ull | colour},
                                   {0x02, st(g.u0, g.v0)}, {0x05, xy(x, y)}, {0x02, st(g.u1, g.v1)},
                                   {0x05, xy(x + float(g.width) * scale * kAcross, y + 30.0f * scale)}});
                    }
                    x += float(g.advance) * scale * kAcross;
                }
            }
            void text(std::string_view text, float x, float y, float scale, uint32_t colour)
            {
                letters(text, x + 1.8f, y + 2.0f, scale, colour & 0xff000000u, true); // the game's shadow
                letters(text, x, y, scale, colour, false);
            }
        };

        void drawHint(Drawing &d)
        {
            // Where the game's own lines leave room: at the bottom right, or at the top right (the Select menu's names have
            // their line at the bottom, the title its copyright).
            const float scale = 0.6f, y = g.where == Where::Names || g.where == Where::Title ? 17.0f : 394.0f;
            const std::string line = std::string(kTriangleIcon) + " PC Options  " + kSquareIcon + " Close Game";
            d.text(line, d.width - 36.0f - d.measure(line, scale), y, scale, 0x80808080u);
        }

        void drawPage(Drawing &d)
        {
            constexpr uint32_t kWhite = 0x80808080u, kGold = 0x80204c80u, kLine = 0x80206070u;
            const std::vector<Row> rows = rowsOf(g.page);
            g.row = std::min(g.row, static_cast<int>(rows.size()) - 1);
            ++g.pulse;
            d.box(0, 0, d.width, 448, 0x6c000000u); // the game's menu, dimmed
            const bool lone = std::none_of(rows.begin(), rows.end(), [](const Row &r) { return !r.values.empty(); });
            const float pitch = 27.0f, scale = 0.72f, across = lone ? 330.0f : 520.0f;
            const float height = pitch * float(rows.size()) + 66.0f;
            const float left = (d.width - across) * 0.5f, right = left + across, top = std::max(20.0f, 212.0f - height * 0.5f);
            const float middle = d.width * 0.5f;
            d.box(left, top, right, top + height, 0x70000000u);
            for (const float o : {0.0f, 4.0f}) // a double line, as the game's frames
            {
                d.box(left + o, top + o, right - o, top + o + 1.0f, kLine);
                d.box(left + o, top + height - o - 1.0f, right - o, top + height - o, kLine);
                d.box(left + o, top + o, left + o + 1.0f, top + height - o, kLine);
                d.box(right - o - 1.0f, top + o, right - o, top + height - o, kLine);
            }
            const std::string title = titleOf(g.page);
            d.text(title, middle - d.measure(title, 0.9f) * 0.5f, top + 12.0f, 0.9f, kGold);
            for (size_t i = 0; i < rows.size(); ++i)
            {
                const Row &r = rows[i];
                const bool chosen = static_cast<int>(i) == g.row;
                const float y = top + 50.0f + pitch * float(i);
                if (chosen) // the game's glow behind the line chosen
                {
                    const float wave = 0.5f + 0.5f * std::cos(float(g.pulse % 90u) * 6.2831853f / 90.0f);
                    const uint32_t glow = static_cast<uint32_t>(0x38 + 0x20 * wave) << 24 | 0x0a40c0u, none = 0x000a40c0u;
                    d.box(left + 10.0f, y, middle, y + 23.0f, none, glow);
                    d.box(middle, y, right - 10.0f, y + 23.0f, glow, none);
                }
                if (lone)
                {
                    d.text(r.label, middle - d.measure(r.label, scale) * 0.5f, y, scale, kWhite);
                    continue;
                }
                d.text(r.label, left + 26.0f, y, scale, kWhite);
                if (r.values.empty())
                    continue;
                std::string value = r.values[static_cast<size_t>(r.value)];
                if (chosen && r.values.size() > 1)
                    value = "< " + value + " >";
                const float room = across * 0.52f, wide = d.measure(value, scale), fit = scale * std::min(1.0f, room / wide);
                d.text(value, right - 26.0f - room * 0.5f - wide * fit / scale * 0.5f, y + 15.0f * (scale - fit), fit, kWhite);
            }
            const std::string &help = g.said.empty() ? rows[static_cast<size_t>(g.row)].help : g.said;
            if (!help.empty()) // over the game's own line there
            {
                d.box(0, 390.0f, middle, 420.0f, 0x40000000u, 0x78000000u);
                d.box(middle, 390.0f, d.width, 420.0f, 0x78000000u, 0x40000000u);
                d.text(help, middle - d.measure(help, 0.62f) * 0.5f, 394.0f, 0.62f, kWhite);
            }
        }
    } // namespace

    void install(Host host) { g_host = std::move(host); }

    PadInput *wrap(PadInput *inner)
    {
        g_pad.inner = inner;
        return &g_pad;
    }

    void frame(uint8_t *ram)
    {
        const std::lock_guard lock(g_mutex);
        g.where = g_pad.inner ? whereNow(ram) : Where::None;
        if (g.where == Where::None && g.page != Page::Closed)
            go(Page::Closed); // the game left its menu by itself
        if (g.where == Where::Title && g.page != Page::Closed)
            std::memcpy(ram + kTitleClock, &g.clock, 2);
        else
            std::memcpy(&g.clock, ram + kTitleClock, 2);
        const bool show = g.where != Where::None;
        if (!show && !g.shown)
            return;
        g.shown = show;
        const float aspect = std::max(4.0f / 3.0f, gs::widescreenAspect());
        Drawing d{ram, {}, 448.0f * aspect};
        if (show)
        {
            d.registers({{0x1a, 1}, {0x18, 0}, {0x40, 0x07ff000007ff0000ull}, {0x42, 0x44}, {0x47, 0x30000}, {0x14, 0x60}, {0x08, 5}, {0x4a, 0}});
            if (g.page == Page::Closed)
                drawHint(d);
            else
                drawPage(d);
        }
        gs::setPanel(std::move(d.out), d.width);
    }
} // namespace kuon::menu
