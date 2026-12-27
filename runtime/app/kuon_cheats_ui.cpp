// The window's Cheats tab (F2, beside Controls and Video): kuon_cheats.h's toggles, items and room warp. Window build only.
#include "kuon_cheats.h"

#include "bozo/app/settings_tabs.h"
#include "imgui.h"

#include <cstdio>
#include <string>

namespace kuon::cheats
{
    namespace
    {
        std::string placeName(int map)
        {
            char text[96];
            const std::string name = roomName(map);
            if (!name.empty())
                std::snprintf(text, sizeof text, "%s (%d)", name.c_str(), map);
            else
                std::snprintf(text, sizeof text, "Room %d", map);
            return text;
        }
        std::string doorName(const Warp &w)
        {
            return w.from ? "From " + placeName(w.from) + ", spot " + std::to_string(w.entry)
                          : "Spot " + std::to_string(w.entry);
        }
    } // namespace

    void registerMenu()
    {
        namespace ui = bozo::app::ui;
        ui::registerTab("Cheats", [] {
            const auto toggle = [](const char *label, const char *what, Cheat cheat) {
                bool on = enabled(cheat);
                if (ui::toggleRow(label, what, &on))
                    setEnabled(cheat, on);
            };
            ui::heading("Help in play");
            toggle("Infinite health", "Life stays full, and ailments wear off at once.", Cheat::InfiniteHealth);
            toggle("Infinite cards and medicines", "What you use up comes back.", Cheat::InfiniteItems);
            toggle("One-hit kills", "Every enemy falls at the first hit.", Cheat::OneHitKills);
            toggle("All phases open", "The Kuon phase and the finished phases' options at the title screen. A game saved "
                                      "while this is on keeps them.", Cheat::AllPhases);

            ui::heading("Items");
            const std::vector<Item> list = items();
            static int picked = 0;
            if (list.empty())
                ImGui::TextDisabled("Start or load a game first.");
            else
            {
                if (picked >= static_cast<int>(list.size()))
                    picked = 0;
                const auto label = [&](int i) { return list[i].name + "  x" + std::to_string(list[i].count); };
                ui::beginRow("Item", "A weapon, card, key or writing to put in the inventory.");
                ImGui::SetNextItemWidth(ui::rowWidth());
                if (ImGui::BeginCombo("##item", label(picked).c_str()))
                {
                    for (int i = 0; i < static_cast<int>(list.size()); ++i)
                        if (ImGui::Selectable((label(i) + "##" + std::to_string(list[i].id)).c_str(), i == picked))
                            picked = i;
                    ImGui::EndCombo();
                }
                ui::endRow(ImGui::IsItemFocused());
                if (ui::button("Give one"))
                    give(list[picked].id);
            }

            ui::heading("Room warp");
            const int now = room();
            if (now < 0)
                ImGui::TextDisabled("Start or load a game first.");
            else
            {
                ImGui::TextDisabled("Now in: %s", placeName(now).c_str());
                static int map = 0, door = -1;
                if (door < 0)
                    map = kWarps[door = 0].map;
                ui::beginRow("Room", nullptr);
                ImGui::SetNextItemWidth(ui::rowWidth());
                if (ImGui::BeginCombo("##room", placeName(map).c_str()))
                {
                    for (size_t i = 0; i < kWarpCount; ++i)
                        if ((i == 0 || kWarps[i].map != kWarps[i - 1].map) &&
                            ImGui::Selectable(placeName(kWarps[i].map).c_str(), kWarps[i].map == map))
                        {
                            map = kWarps[i].map;
                            door = static_cast<int>(i);
                        }
                    ImGui::EndCombo();
                }
                ui::endRow(ImGui::IsItemFocused());
                ui::beginRow("Where in it", nullptr);
                ImGui::SetNextItemWidth(ui::rowWidth());
                if (ImGui::BeginCombo("##door", doorName(kWarps[door]).c_str()))
                {
                    for (size_t i = 0; i < kWarpCount; ++i)
                        if (kWarps[i].map == map && ImGui::Selectable((doorName(kWarps[i]) + "##" + std::to_string(i)).c_str(),
                                                                      static_cast<int>(i) == door))
                            door = static_cast<int>(i);
                    ImGui::EndCombo();
                }
                ui::endRow(ImGui::IsItemFocused());
                if (ui::button("Warp"))
                    requestWarp(kWarps[door].map, kWarps[door].entry);
                ImGui::TextWrapped("The warp is made once you are in control again (close this window and the menu). Going "
                                   "ahead of the story can leave its events out of order: save first.");
            }
        });
    }
} // namespace kuon::cheats
