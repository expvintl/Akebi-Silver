#include "pch.h"

#include "cheat/features/combat/battle_actions.h"

#include "cheat/features/register.h"
#include "core/ui/notify.h"

#include <fonts/IconsFontAwesome6.h>

namespace cheat::features
{
    namespace
    {

        // Posted because hotkeys fire on the window thread and buttons on the render thread.
        template <class System, class Action>
        void runOn(const char* label, Action action)
        {
            core::features::post(
                [label, action]
                {
                    auto* system = sdk::getSystem<System>();
                    if (!system)
                    {
                        core::ui::notify::push(core::ui::notify::Type::warning,
                                               std::format("{}: system not available", label));
                        return;
                    }
                    action(*system);
                    core::ui::notify::push(core::ui::notify::Type::info, label);
                });
        }

        constexpr std::int32_t reviveHealthPercent = 100;

    } // namespace

    BattleActions::BattleActions()
        : Feature({
              .id = "battle_actions",
              .name = "战斗操作",
              .section = sections::combat,
              .description = "对附近敌人执行一次击杀或眩晕，或为全队添加复活。服务器"
                             "可能会拒绝击杀。",
              .toggleable = false,
          })
    {
    }

    void BattleActions::drawMenu()
    {
        if (core::ui::actionButton(ICON_FA_SKULL "  击杀全部怪物", m_killKey)) killAll();
        if (core::ui::actionButton(ICON_FA_BOLT "  眩晕全部怪物", m_stunKey)) stunAll();
        if (core::ui::actionButton(ICON_FA_HEART_PULSE "  全队复活", m_reviveKey))
            addRevive();
    }

    void BattleActions::killAll()
    {
        runOn<SDK::USPBattleMonsterSystem>("击杀全部怪物",
                                           [](auto& system) { system.KillAllCachedMonsters(); });
    }

    void BattleActions::stunAll()
    {
        runOn<SDK::USPMonsterManageSystem>("眩晕全部怪物",
                                           [](auto& system) { system.K2_Debug_StunToLimit(); });
    }

    void BattleActions::addRevive()
    {
        runOn<SDK::USPTeamResourcesManager>(
            "全队复活",
            [](auto& system) { system.AddRebirthTeamParam(1, reviveHealthPercent); });
    }

} // namespace cheat::features
