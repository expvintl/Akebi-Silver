#include "pch.h"

#include "cheat/features/movement/mount_stamina.h"
#include "cheat/features/register.h"

namespace cheat::features
{
    namespace
    {
        SDK::UVehicleGameplayUnit_Stamina* staminaUnit(SDK::ASPGameCharacterBase* horse)
        {
            auto* gameplay = mount::gameplay(horse);
            if (!gameplay) return nullptr;
            for (const auto& entry : gameplay->RuntimeGameplayUnitMap)
            {
                if (entry.Key() != SDK::EVehicleGameplayUnitType::Unit_Stamina) continue;
                auto* unit = sdk::cast<SDK::UVehicleGameplayUnit_Stamina>(entry.Value());
                if (unit && !unit->IsDefaultObject()) return unit;
            }
            return nullptr;
        }

        SDK::FStaminaRuntimeConfig* staminaConfig(SDK::UVehicleGameplayUnit_Stamina* unit)
        {
            if (!unit) return nullptr;
            const auto& runtime = unit->RuntimeConfig;
            using Config = SDK::FStaminaRuntimeConfig;
            if (!runtime.ScriptStruct || !runtime.StructMemory ||
                runtime.ScriptStruct->Size != sizeof(Config) ||
                reinterpret_cast<std::uintptr_t>(runtime.StructMemory) % alignof(Config) != 0 ||
                runtime.ScriptStruct->GetName() != "StaminaRuntimeConfig")
                return nullptr;
            return reinterpret_cast<Config*>(runtime.StructMemory);
        }
    } // namespace

    MountStamina::MountStamina()
        : Feature({
              .id = "mount_stamina",
              .name = "坐骑耐力无限",
              .section = sections::movement,
              .description = "骑乘时不再消耗冲刺和飞行耐力。恢复速度不变。",
          })
    {
    }

    void MountStamina::onTick(float)
    {
        auto* horse = mount::currentHorse();
        auto* unit = horse ? staminaUnit(horse) : nullptr;
        auto* config = staminaConfig(unit);
        if (!config)
        {
            if (m_config) onDisable();
            if (horse && !m_warned)
                LOG_WARNING("Mount Stamina: waiting for a valid runtime config (unit present: {})",
                            unit != nullptr);
            m_warned = horse != nullptr;
            return;
        }
        if (m_unit.get() != unit || m_config != config)
        {
            onDisable();
            m_unit = unit;
            m_config = config;
            LOG_INFO(
                "Mount Stamina: sprint cost {:.2f}, flight cost {:.2f}, flight multiplier {:.2f}",
                config->StaminaSprintCost,
                config->FlyingStaminaBaseCost,
                config->FlyingStaminaCostMulti);
        }

        // UnitConfig is a shared asset. Only change the live unit's private copy.
        for (std::size_t i = 0; i < costs.size(); ++i)
            m_costs[i].apply(config->*costs[i], 0.0f);
    }

    void MountStamina::onDisable()
    {
        if (auto* config = staminaConfig(m_unit.get()); config && config == m_config)
        {
            for (std::size_t i = 0; i < costs.size(); ++i)
                m_costs[i].restore(config->*costs[i]);
        }
        m_costs = {};
        m_unit = {};
        m_config = nullptr;
        m_warned = false;
    }
} // namespace cheat::features
