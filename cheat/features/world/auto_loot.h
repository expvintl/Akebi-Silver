#pragma once

#include "cheat/features/lua_modules.h"
#include "cheat/features/visual/esp_names.h"

#include <cppsdk/SDK/UMG_BigWorld_InteractingObject_MultiList_classes.hpp>

#include <chrono>
#include <memory>
#include <optional>
#include <vector>

namespace cheat::features
{

    // Presses the interaction prompt of nearby loot. Each prompt row is tied to its object through
    // the Lua system that fills the list, so the prompt's text is never compared. Loot the game
    // opens through the Focus absorb has no prompt and is absorbed instead.
    class AutoLoot final : public core::Feature
    {
        public:
        AutoLoot();

        void drawMenu() override;
        void onTick(float deltaSeconds) override;
        void onDisable() override;

        private:
        using Clock = std::chrono::steady_clock;
        using List = SDK::UUMG_BigWorld_InteractingObject_MultiList_C;

        struct Press
        {
            std::int32_t instance = 0;
            Clock::time_point retryAt;
        };

        bool wants(esp::ObjectCategory category) const;
        bool takes(const SDK::FInterActingObjectInfo& info, const esp::Names& names) const;
        void absorb(Clock::time_point now, const SDK::FVector& origin,
                    const SDK::UInteractingObjectManager& objects, const esp::Names& names);
        std::uintptr_t promptSystem(Clock::time_point now);

        core::Field<bool> m_chests{configPath("chests"), false};
        core::Field<bool> m_crates{configPath("crates"), true};
        core::Field<bool> m_food{configPath("pickups"), true};
        core::Field<bool> m_materials{configPath("resources"), false};
        core::Field<bool> m_collectibles{configPath("collectibles"), false};
        core::Field<bool> m_drops{configPath("drops"), true};

        std::shared_ptr<esp::NameLoader> m_names = esp::NameLoader::shared();
        std::shared_ptr<LuaState> m_lua = LuaState::shared();

        // Game thread.
        std::vector<sdk::WeakObject<List>> m_lists;
        Clock::time_point m_widgetScan;
        const SDK::UWorld* m_world = nullptr;
        std::uintptr_t m_promptSystem = 0;
        Clock::time_point m_systemSearch;
        // Unset while the list and the Lua rows agree.
        std::optional<Clock::time_point> m_mismatchSince;
        std::vector<Press> m_pressed;
        Clock::time_point m_nextPress;
        int m_systemLogs = 0;
        lua_modules::System m_stateFlows;
        Clock::time_point m_absorbScan;
    };

} // namespace cheat::features
