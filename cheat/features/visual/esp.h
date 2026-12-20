#pragma once

#include "cheat/features/visual/esp_names.h"

#include <imgui.h>

#include <array>
#include <memory>
#include <mutex>
#include <optional>
#include <unordered_map>
#include <unordered_set>

namespace cheat::features
{

    // Labels monsters, chests, collectables and other interactables with the names shown in game,
    // with optional tracer lines from the player and boxes.
    class Esp final : public core::Feature
    {
        public:
        Esp();

        void drawMenu() override;
        void drawOverlay() override;
        void onTick(float deltaSeconds) override;
        void onDisable() override;

        private:
        enum class Kind : std::uint8_t
        {
            none,
            monster,
            battleMonster,
            interactable,
            puzzle,
        };

        struct ClassInfo
        {
            Kind kind = Kind::none;
            std::string name;
            esp::ObjectClass object;
        };

        struct Entity
        {
            sdk::WeakObject<SDK::UObject> object;
            Kind kind = Kind::none;
            esp::ObjectCategory category = esp::ObjectCategory::other;
            // C_MonsterTypeTable.MonsterTier: 1 normal, 2 elite, 3 boss.
            std::int64_t tier = 0;
            // Opened or picked up.
            bool collected = false;
            std::string label;
            SDK::FVector location;
            // Box relative to location; a zero extent means no box.
            SDK::FVector boxOffset;
            SDK::FVector boxExtent;
        };

        struct View
        {
            SDK::FVector location;
            SDK::FRotator rotation;
            float fov = 90.0f;
        };

        struct Mark
        {
            std::string text;
            ImU32 color = 0;
            SDK::FVector location;
            SDK::FVector boxCenter;
            SDK::FVector boxExtent;
            double distance = 0.0;
        };

        struct Frame
        {
            View view;
            std::optional<SDK::FVector> player;
            bool lines = false;
            std::vector<Mark> marks;
        };

        struct CategorySetting
        {
            const char* label;
            core::Field<bool> shown;
            core::Field<std::uint32_t> color;
        };

        // The fields as of one tick, so entities are not filtered through their locks.
        struct Settings
        {
            bool overworldMonsters = false;
            bool battleMonsters = false;
            std::int64_t minimumTier = 0;
            bool hideCollected = false;
            bool boxes = false;
            double range = 0.0;
            std::array<bool, esp::objectCategoryCount> shown{};
            std::array<ImU32, esp::objectCategoryCount> colors{};
            std::array<ImU32, 3> tierColors{};

            bool shows(const Entity& entity) const;
            ImU32 colorOf(const Entity& entity) const;
        };

        using MonsterKeys = std::unordered_map<std::int32_t, SDK::FMonsterInstanceKey>;

        Settings settings() const;
        const ClassInfo& classOf(const SDK::UClass* type);
        void refresh(const View& view, const Settings& settings, const esp::Names* names);
        void labelNpcMonster(Entity& entity, const MonsterKeys& keys, const esp::Names* names);
        void addBattleMonsters(const View& view, const Settings& settings, const esp::Names* names);
        void labelInteractable(Entity& entity, const SDK::AInteractingActor& actor,
                               const ClassInfo& type, const esp::Names& names);
        void measure(Entity& entity, const SDK::AActor* actor, const Settings& settings) const;
        void updateMonsters();
        void publish(const View& view, const Settings& settings);

        core::Field<bool> m_overworldMonsters{configPath("overworld_monsters"), true};
        core::Field<bool> m_battleMonsters{configPath("battle_monsters"), true};
        core::Field<int> m_minimumTier{configPath("minimum_tier"), 0};
        core::Field<bool> m_hideCollected{configPath("hide_collected"), true};
        core::Field<bool> m_showNames{configPath("show_names"), true};
        core::Field<bool> m_showDistance{configPath("show_distance"), true};
        core::Field<bool> m_lines{configPath("lines"), false};
        core::Field<bool> m_boxes{configPath("boxes"), false};
        core::Field<int> m_textSize{configPath("text_size"), 16};
        core::Field<float> m_lineWidth{configPath("line_thickness"), 1.0f};
        core::Field<float> m_boxWidth{configPath("box_thickness"), 1.0f};
        core::Field<bool> m_labelBackground{configPath("label_background"), false};
        core::Field<float> m_maxDistance{configPath("max_distance"), 150.0f};

        ImGuiTextFilter m_filter;

        // Indexed by esp::ObjectCategory.
        std::array<CategorySetting, esp::objectCategoryCount> m_categories{{
            {"宝箱与保险箱",
             {configPath("chests"), true},
             {configPath("chest_color"), IM_COL32(255, 215, 0, 255)}},
            {"木箱和包裹",
             {configPath("crates"), true},
             {configPath("crate_color"), IM_COL32(215, 160, 100, 255)}},
            {"材料",
             {configPath("materials"), true},
             {configPath("material_color"), IM_COL32(120, 220, 120, 255)}},
            {"食物和礼物",
             {configPath("food"), false},
             {configPath("food_color"), IM_COL32(255, 150, 190, 255)}},
            {"收集品与文献",
             {configPath("collectibles"), true},
             {configPath("collectible_color"), IM_COL32(190, 140, 255, 255)}},
            {"掉落物",
             {configPath("drops"), true},
             {configPath("drop_color"), IM_COL32(255, 255, 140, 255)}},
            {"谜题",
             {configPath("puzzles"), true},
             {configPath("puzzle_color"), IM_COL32(90, 200, 255, 255)}},
            {"传送点与入口",
             {configPath("waypoints"), false},
             {configPath("waypoint_color"), IM_COL32(80, 230, 210, 255)}},
            {"NPC",
             {configPath("npcs"), false},
             {configPath("npc_color"), IM_COL32(210, 210, 210, 255)}},
            {"其他可交互物",
             {configPath("other"), false},
             {configPath("other_color"), IM_COL32(170, 170, 170, 255)}},
        }};

        core::Field<std::uint32_t> m_monsterColor{configPath("monster_color"),
                                                  IM_COL32(235, 235, 235, 255)};
        core::Field<std::uint32_t> m_eliteColor{configPath("elite_color"),
                                                IM_COL32(255, 170, 60, 255)};
        core::Field<std::uint32_t> m_bossColor{configPath("boss_color"),
                                               IM_COL32(255, 70, 70, 255)};

        std::shared_ptr<esp::NameLoader> m_names = esp::NameLoader::shared();

        // Game thread.
        std::unordered_map<const SDK::UClass*, ClassInfo> m_classes;
        std::vector<Entity> m_entities;
        const SDK::UWorld* m_world = nullptr;
        float m_sinceRefresh = 0.0f;
        // Diagnostics, one line per cluster member, class and state change.
        std::unordered_set<std::int64_t> m_loggedMonsters;
        std::unordered_set<const SDK::UClass*> m_loggedClasses;
        std::unordered_map<std::int32_t, std::int32_t> m_states;
        int m_stateChangesLogged = 0;

        std::mutex m_frameMutex;
        std::shared_ptr<const Frame> m_frame;
    };

} // namespace cheat::features
