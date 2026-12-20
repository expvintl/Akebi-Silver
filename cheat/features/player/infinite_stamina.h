#pragma once

#include "cheat/features/combat/battle.h"
#include "cheat/features/register.h"

namespace cheat::features
{

    class InfiniteStamina final : public core::Feature
    {
        public:
        InfiniteStamina()
            : Feature({
                  .id = "infinite_stamina",
                  .name = "耐力无限",
                  .section = sections::player,
                  .description = "保持全队耐力为满。",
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
            system->ExecuteSetPlayerInfiniteStamina(true);
            m_appliedAt = now;
        }

        void onDisable() override
        {
            if (!std::exchange(m_appliedAt, {}).character) return;
            if (SDK::USPNPCDebugSystem* system = battle::debugSystem())
                system->ExecuteSetPlayerInfiniteStamina(false);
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
