#include "pch.h"

#include "cheat/features/combat/damage_multiplier.h"

#include "cheat/features/combat/battle.h"
#include "cheat/features/register.h"

namespace cheat::features
{
    namespace
    {

        // The adaptive difficulty system holds a damage rate of its own; logged to learn what
        // it reads in play before anything is built on it.
        void logDifficultyDamageRate()
        {
            using System = SDK::USPAdaptiveDifficultySystem;
            static bool logged = false;
            if (std::exchange(logged, true)) return;
            if (!battle::has<System>("SPAdaptiveDifficultySystem", "GetAttackModeDamageRate"))
                return;
            if (const auto* system = sdk::getSystem<System>())
                LOG_INFO("Damage Multiplier: adaptive difficulty attack mode damage rate {}",
                         system->GetAttackModeDamageRate());
            else
                LOG_INFO("Damage Multiplier: adaptive difficulty system is not registered");
        }

    } // namespace

    DamageMultiplier::DamageMultiplier()
        : Feature({
              .id = "damage_multiplier",
              .name = "伤害倍率",
              .section = sections::combat,
              .description = "按倍率放大全队攻击。服务器可能拒绝过高伤害。",
          })
    {
    }

    void DamageMultiplier::drawMenu()
    {
        core::ui::sliderFloat("倍率", m_multiplier, 1.0f, 20.0f, "%.1fx");
    }

    std::string DamageMultiplier::statusText() const
    {
        return std::format("伤害 {:.1f}x", m_multiplier.get());
    }

    void DamageMultiplier::onEnable()
    {
        logDifficultyDamageRate();
    }

    void DamageMultiplier::onTick(float)
    {
        const double multiplier = m_multiplier.get();
        m_attack.hold([multiplier](double original) { return original * multiplier; });
    }

    void DamageMultiplier::onDisable()
    {
        m_attack.release();
    }

} // namespace cheat::features
