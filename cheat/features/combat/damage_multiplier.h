#pragma once

#include "cheat/features/combat/attribute_boost.h"

namespace cheat::features
{

    class DamageMultiplier final : public core::Feature
    {
        public:
        DamageMultiplier();

        void drawMenu() override;
        std::string statusText() const override;

        void onEnable() override;
        void onTick(float deltaSeconds) override;
        void onDisable() override;

        private:
        core::Field<float> m_multiplier{configPath("multiplier"), 2.0f};

        AttributeBoost m_attack{"伤害倍率", SDK::ESPAttributeType::ATK};
    };

} // namespace cheat::features
