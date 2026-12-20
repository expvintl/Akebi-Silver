#pragma once

#include "cheat/features/player/body_state_hold.h"
#include "cheat/features/register.h"

namespace cheat::features
{

    class SuperArmor final : public core::Feature
    {
        public:
        SuperArmor()
            : Feature({
                  .id = "super_armor",
                  .name = "霸体",
                  .section = sections::player,
                  .description = "免疫硬直和击倒。",
              })
        {
        }

        void onTick(float) override
        {
            m_superArmor.sync(true);
        }
        void onDisable() override
        {
            m_superArmor.releaseFielded();
        }
        void onIdle() override
        {
            m_superArmor.sync(false);
        }

        private:
        BodyStateHold m_superArmor{"霸体",
                                   SDK::ECharacterBodyState::SuperArmor,
                                   &SDK::USPNPCDebugSystem::ExecuteSetPlayerSuperArmor};
    };

} // namespace cheat::features
