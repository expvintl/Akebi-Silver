#pragma once

#include "cheat/features/player/body_state_hold.h"
#include "cheat/features/register.h"

namespace cheat::features
{

    class GodMode final : public core::Feature
    {
        public:
        GodMode()
            : Feature({
                  .id = "god_mode",
                  .name = "无敌模式",
                  .section = sections::player,
                  .description = "使当前角色免疫伤害。",
              })
        {
        }

        void onTick(float) override
        {
            m_invincible.sync(true);
        }
        void onDisable() override
        {
            m_invincible.releaseFielded();
        }
        void onIdle() override
        {
            m_invincible.sync(false);
        }

        private:
        BodyStateHold m_invincible{"无敌模式",
                                   SDK::ECharacterBodyState::Invincible,
                                   &SDK::USPNPCDebugSystem::ExecuteSetPlayerInvincible};
    };

} // namespace cheat::features
