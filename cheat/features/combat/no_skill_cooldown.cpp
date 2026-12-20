#include "pch.h"

#include "cheat/features/combat/no_skill_cooldown.h"

#include "cheat/features/register.h"

namespace cheat::features
{
    namespace
    {

        constexpr float chargeInterval = 0.25f;
        // Depot handlers are rebuilt on weapon changes as well as character switches.
        constexpr float scanInterval = 5.0f;

        std::vector<std::int32_t> allDepotIds()
        {
            std::vector<std::int32_t> ids;
            sdk::forEachInstance<SDK::USPAmmoDepotHandler>(
                [&](const SDK::USPAmmoDepotHandler& handler)
                {
                    for (const SDK::FSPAmmoDepot& depot : handler.AmmoDepots)
                    {
                        if (std::ranges::find(ids, depot.ID) == ids.end()) ids.push_back(depot.ID);
                    }
                });
            return ids;
        }

    } // namespace

    NoSkillCooldown::NoSkillCooldown()
        : Feature({
              .id = "no_skill_cooldown",
              .name = "技能无冷却",
              .section = sections::combat,
              .description = "战斗中补满技能次数和能量。大招另行处理。",
          })
    {
    }

    // Charges every depot ID any handler knows; assumes the game ignores IDs the current weapon
    // does not have.
    void NoSkillCooldown::onTick(float deltaSeconds)
    {
        m_sinceCharge += deltaSeconds;
        m_sinceScan += deltaSeconds;
        if (m_sinceCharge < chargeInterval) return;
        m_sinceCharge = 0.0f;

        auto* roleManager = sdk::getSystem<SDK::USPRoleManagerSystem>();
        if (!roleManager || !roleManager->IsInFight()) return;
        const SDK::AActor* character = roleManager->Ca_GetCurrentCharacter();
        if (character != m_character || m_sinceScan >= scanInterval)
        {
            m_character = character;
            m_sinceScan = 0.0f;
            m_depotIds = allDepotIds();
        }

        auto* facade = sdk::getSystem<SDK::USPCharacterInfoFacade>();
        std::int32_t weapon = 0;
        if (!facade || !facade->GetCurrentWeaponIndex(&weapon)) return;
        for (const std::int32_t id : m_depotIds)
            roleManager->ChargeDepot(weapon, id);
    }

} // namespace cheat::features
