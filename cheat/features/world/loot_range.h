#pragma once

#include "cheat/features/visual/esp_names.h"

#include <unordered_map>

namespace cheat::features
{
    class LootRange final : public core::Feature
    {
        public:
        LootRange();
        void drawMenu() override;
        void onTick(float) override;
        void onDisable() override;
        static bool isCollectable(SDK::AInteractingActor* actor);
        // Centimetres while the feature runs, 0 otherwise. Game thread only.
        static float reach()
        {
            return s_reach;
        }

        private:
        struct Distance
        {
            float original{}, written{};
            bool changed{};
            void update(float& value, float requested);
            void restore(float& value) const;
        };
        struct ClassInfo
        {
            std::string name;
            esp::ObjectClass object;
        };
        struct Pickup
        {
            sdk::WeakObject<SDK::AInteractingActor> actor;
            int key{};
            bool cacheEnabled{};
            bool resumeDistanceTick{};
            bool seen{}, checked{};
            Distance radial, horizontal, managerRadial, managerHorizontal;
            sdk::WeakObject<SDK::UInteractingCondition_UIAction_Angle> prompt;
            Distance showDistance;
            void updatePrompt(SDK::UInteractingObjectStateFlowLoader* loader, float reach);
            void restorePrompt();
            void restore(SDK::FInterActingObjectInfo* info);
        };

        bool isLoot(const SDK::AInteractingActor& actor, const SDK::FVector& location,
                    const esp::Names* names);

        core::Field<float> m_meters{configPath("prompt_meters"), 5.0f};
        std::shared_ptr<esp::NameLoader> m_names = esp::NameLoader::shared();
        std::unordered_map<const SDK::UClass*, ClassInfo> m_classes;
        sdk::WeakObject<SDK::UInteractingObjectManager> m_manager;
        std::unordered_map<SDK::AInteractingActor*, Pickup> m_pickups;
        std::atomic<int> m_count{0};
        static inline float s_reach{};
        int m_logged{}, m_checked{};
    };
} // namespace cheat::features
