#pragma once

namespace cheat::features
{

    // Camera-relative free flight through CommonMove's CorrectionLocation, optionally no collision.
    class NoClip final : public core::Feature
    {
        public:
        NoClip();

        void drawMenu() override;

        void onTick(float deltaSeconds) override;
        void onDisable() override;

        private:
        bool attach(SDK::USPRoleManagerSystem& roleManager, SDK::AActor* character);
        void updateCollision();
        void release();

        core::Field<float> m_speed{configPath("speed"), 1500.0f};
        core::Field<float> m_boost{configPath("boost"), 3.0f};
        core::Field<bool> m_disableCollision{configPath("disable_collision"), true};

        sdk::WeakObject<SDK::AActor> m_character;
        sdk::WeakObject<SDK::USPCommonMoveComponent> m_movement;
        SDK::FVector m_position;
        bool m_collisionWasEnabled = true;
        bool m_collisionDisabled = false;
        bool m_ridingForbidden = false;
    };

} // namespace cheat::features
