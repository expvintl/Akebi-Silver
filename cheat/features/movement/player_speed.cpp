#include "pch.h"

#include "cheat/features/movement/player_speed.h"

#include "cheat/features/register.h"

#include <array>
#include <cstring>

namespace cheat::features
{
    namespace
    {

        using MoveParams = SDK::TMap<SDK::ESPMoveState, SDK::FSPMoveParam>;

        bool isScaled(SDK::ESPMoveState state)
        {
            return state != SDK::ESPMoveState::Float;
        }

        MoveParams& paramsOf(SDK::USPCommonMoveComponent& movement, bool combat)
        {
            return combat ? movement.CM_ConfigData.CombatMoveParamMap
                          : movement.CM_ConfigData.NormalMoveParamMap;
        }

        // The active parameters are an unreflected struct; logged to learn whether a config
        // edit reaches them without a move state change.
        void logActiveParams(const SDK::USPCommonMoveComponent& movement)
        {
            std::array<float, sizeof(movement.CM_MoveParams) / sizeof(float)> raw{};
            std::memcpy(raw.data(), &movement.CM_MoveParams, sizeof(movement.CM_MoveParams));
            std::string line;
            for (const float value : raw)
                line += std::format(" {:.1f}", value);
            LOG_INFO("Player Speed: active move parameters:{}", line);
        }

    } // namespace

    PlayerSpeed::PlayerSpeed()
        : Feature({
              .id = "player_speed",
              .name = "玩家速度",
              .section = sections::movement,
              .description = "按倍率调整移动速度。切换速度档后生效。",
          })
    {
    }

    void PlayerSpeed::drawMenu()
    {
        core::ui::sliderFloat("倍率", m_multiplier, 1.0f, 5.0f, "%.2fx");
        core::ui::toggle("战斗中同样生效", m_inCombat);
    }

    std::string PlayerSpeed::statusText() const
    {
        return std::format("Player Speed {:.2f}x", m_multiplier.get());
    }

    void PlayerSpeed::onTick(float)
    {
        auto* roleManager = sdk::getSystem<SDK::USPRoleManagerSystem>();
        auto* character = roleManager ? roleManager->Ca_GetCurrentCharacter() : nullptr;
        auto* movement = sdk::findComponent<SDK::USPCommonMoveComponent>(character);
        if (!(m_movement == movement))
        {
            restore();
            track(movement);
        }
        if (!m_movement) return;

        const float normalScale = m_multiplier;
        const float combatScale = m_inCombat ? normalScale : 1.0f;
        if (normalScale != m_appliedNormal || combatScale != m_appliedCombat)
            write(normalScale, combatScale);
    }

    void PlayerSpeed::onDisable()
    {
        restore();
        m_logged = false;
    }

    void PlayerSpeed::track(SDK::USPCommonMoveComponent* movement)
    {
        m_movement = movement;
        if (!movement) return;

        for (const bool combat : {false, true})
        {
            for (const auto& entry : paramsOf(*movement, combat))
            {
                const SDK::FSPMoveParam& param = entry.Value();
                if (!isScaled(entry.Key())) continue;
                m_originals.push_back({.combat = combat,
                                       .state = entry.Key(),
                                       .maxSpeed = param.MaxSpeed,
                                       .maxAcceleration = param.MaxAcceleration});
                if (!m_logged)
                    LOG_INFO("Player Speed: {} state {} max speed {:.1f}, acceleration {:.1f}",
                             combat ? "combat" : "normal",
                             static_cast<int>(entry.Key()),
                             param.MaxSpeed,
                             param.MaxAcceleration);
            }
        }
        if (!m_logged) logActiveParams(*movement);
        m_logged = true;
    }

    void PlayerSpeed::write(float normalScale, float combatScale)
    {
        SDK::USPCommonMoveComponent* movement = m_movement.get();
        if (!movement) return;

        for (const Original& original : m_originals)
        {
            const float scale = original.combat ? combatScale : normalScale;
            for (auto& entry : paramsOf(*movement, original.combat))
            {
                if (entry.Key() != original.state) continue;
                entry.Value().MaxSpeed = original.maxSpeed * scale;
                entry.Value().MaxAcceleration = original.maxAcceleration * scale;
            }
        }
        m_appliedNormal = normalScale;
        m_appliedCombat = combatScale;
    }

    void PlayerSpeed::restore()
    {
        write(1.0f, 1.0f);
        m_movement = {};
        m_originals.clear();
        m_appliedNormal = 1.0f;
        m_appliedCombat = 1.0f;
    }

} // namespace cheat::features
