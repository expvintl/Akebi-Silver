#include "pch.h"

#include "cheat/features/movement/no_jump_cooldown.h"

#include "cheat/features/register.h"

namespace cheat::features
{
    namespace
    {

        // Not 0, so the game's own cooldown timer still completes.
        constexpr float shortCooldown = 0.01f;

    } // namespace

    NoJumpCooldown::NoJumpCooldown()
        : Feature({
              .id = "no_jump_cooldown",
              .name = "跳跃无冷却",
              .section = sections::movement,
              .description = "落地后可立即再次跳跃。不会增加空中跳跃次数。",
          })
    {
    }

    void NoJumpCooldown::drawMenu()
    {
        core::ui::toggle("同时清除钩爪冷却", m_grappleHook);
    }

    void NoJumpCooldown::onTick(float)
    {
        applyJump();
        applyHook(m_grappleHook);
    }

    void NoJumpCooldown::onDisable()
    {
        for (const Original& original : m_originals)
            if (SDK::USPSpecialMoveComponent* component = original.component.get())
                component->SpecialMoveConfigData.SM_JumpUp_Cooldown = original.cooldown;
        m_originals.clear();
        applyHook(false);
    }

    void NoJumpCooldown::applyJump()
    {
        auto* roleManager = sdk::getSystem<SDK::USPRoleManagerSystem>();
        auto* component = sdk::findComponent<SDK::USPSpecialMoveComponent>(
            roleManager ? roleManager->Ca_GetCurrentCharacter() : nullptr);
        if (!component) return;

        float& cooldown = component->SpecialMoveConfigData.SM_JumpUp_Cooldown;
        if (cooldown == shortCooldown) return;
        std::erase_if(m_originals,
                      [&](const Original& original)
                      { return !original.component || original.component == component; });
        m_originals.push_back({component, cooldown});
        LOG_INFO("No Jump Cooldown: jump {:.2f} s -> {:.2f} s", cooldown, shortCooldown);
        cooldown = shortCooldown;
    }

    void NoJumpCooldown::applyHook(bool wanted)
    {
        auto* manager = sdk::getSystem<SDK::USPSpecialMoveManager>();
        if (!manager)
        {
            m_hookOriginal.reset();
            return;
        }
        float& cooldown = manager->SPSM_ConfigData.HookMove_CooldownTime;
        if (wanted && cooldown != shortCooldown)
        {
            LOG_INFO("No Jump Cooldown: hook {:.2f} s -> {:.2f} s", cooldown, shortCooldown);
            m_hookOriginal = std::exchange(cooldown, shortCooldown);
        }
        else if (!wanted && m_hookOriginal)
        {
            if (cooldown == shortCooldown) cooldown = *m_hookOriginal;
            m_hookOriginal.reset();
        }
    }

} // namespace cheat::features
