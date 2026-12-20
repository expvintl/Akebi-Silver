#pragma once

#include "cheat/features/combat/battle.h"
#include "cheat/features/register.h"

namespace cheat::features
{

    class InfiniteReactorEnergy final : public core::Feature
    {
        public:
        InfiniteReactorEnergy()
            : Feature({
                  .id = "infinite_reactor_energy",
                  .name = "反应堆能量无限",
                  .section = sections::player,
                  .description = "保持反应堆槽处于满值。",
              })
        {
        }

        void onTick(float) override
        {
            const SDK::USPRoleManagerSystem* roleManager = battle::roleManager();
            if (!roleManager) return;
            const Moment now{.character = roleManager->Ca_GetCurrentCharacter(),
                             .inFight = roleManager->IsInFight()};
            if (!now.character || now == m_appliedAt) return;
            SDK::USPNPCDebugSystem* system = battle::debugSystem();
            if (!system) return;
            system->ExecuteSetPlayerInfiniteReactorEnergy(true);
            m_appliedAt = now;
        }

        void onDisable() override
        {
            if (!std::exchange(m_appliedAt, {}).character) return;
            if (SDK::USPNPCDebugSystem* system = battle::debugSystem())
                system->ExecuteSetPlayerInfiniteReactorEnergy(false);
        }

        private:
        // Compared only, never dereferenced.
        struct Moment
        {
            const SDK::AActor* character = nullptr;
            bool inFight = false;

            bool operator==(const Moment&) const = default;
        };

        // The switch has no readable state, so it is set again when the team's state may have
        // been rebuilt.
        Moment m_appliedAt;
    };

} // namespace cheat::features
