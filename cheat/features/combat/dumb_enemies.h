#pragma once

#include "cheat/features/combat/battle.h"
#include "cheat/features/register.h"

namespace cheat::features
{

    // The game reads the debug system's group-AI switch when monsters spawn, not afterwards.
    class DumbEnemies final : public core::Feature
    {
        public:
        DumbEnemies()
            : Feature({
                  .id = "dumb_enemies",
                  .name = "敌人变傻",
                  .section = sections::combat,
                  .description = "在你启用后开始的战斗中禁用群体 AI。",
              })
        {
        }

        void onTick(float) override
        {
            SDK::USPNPCDebugSystem* system = battle::debugSystem();
            if (system && system->bStartGroupAI) setGroupAi(*system, false);
        }

        void onDisable() override
        {
            onIdle();
        }

        // The debug system starts with group AI off once any feature has activated it, and can
        // load that default again later.
        void onIdle() override
        {
            auto* system = sdk::getSystem<SDK::USPNPCDebugSystem>();
            if (system && system->IsSystemActive && !system->bStartGroupAI)
                setGroupAi(*system, true);
        }

        private:
        void setGroupAi(SDK::USPNPCDebugSystem& system, bool enabled)
        {
            system.SetStartGroupAI(enabled);
            if (m_logged < loggedChanges)
            {
                ++m_logged;
                LOG_INFO("Dumb Enemies: monster group AI set {}, now reads {}",
                         enabled ? "on" : "off",
                         system.bStartGroupAI);
            }
        }

        static constexpr int loggedChanges = 12;
        int m_logged = 0;
    };

} // namespace cheat::features
