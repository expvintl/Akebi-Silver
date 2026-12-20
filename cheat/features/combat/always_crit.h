#pragma once

#include "cheat/features/combat/attribute_boost.h"

namespace cheat::features
{

    class AlwaysCrit final : public core::Feature
    {
        public:
        AlwaysCrit();

        void onEnable() override;
        void onTick(float deltaSeconds) override;
        void onDisable() override;

        private:
        AttributeBoost m_chance{"必定暴击", SDK::ESPAttributeType::ATK_CriticalChance};
    };

} // namespace cheat::features
