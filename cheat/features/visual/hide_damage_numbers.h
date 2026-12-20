#pragma once

#include "cheat/features/register.h"

namespace cheat::features
{

    // The number pop system's own switch. It has no getter, so it is applied once for each world in
    // case level travel resets it.
    class HideDamageNumbers final : public core::Feature
    {
        public:
        HideDamageNumbers()
            : Feature({
                  .id = "hide_damage_numbers",
                  .name = "隐藏伤害数字",
                  .section = sections::visual,
                  .description = "隐藏飘浮的伤害和治疗数字。",
              })
        {
        }

        void onTick(float) override
        {
            const SDK::UWorld* world = sdk::getWorld();
            if (world == m_appliedIn) return;
            SDK::UNumberPopSystem::SetNumberPopDisabled(true);
            m_appliedIn = world;
        }

        void onDisable() override
        {
            SDK::UNumberPopSystem::SetNumberPopDisabled(false);
            m_appliedIn = nullptr;
        }

        private:
        // Compared only, never dereferenced.
        const SDK::UWorld* m_appliedIn = nullptr;
    };

} // namespace cheat::features
