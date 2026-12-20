#include "pch.h"

#include "cheat/features/player/infinite_ultimate.h"

#include "cheat/features/register.h"

namespace cheat::features
{

    InfiniteUltimate::InfiniteUltimate()
        : Feature({
              .id = "infinite_ultimate",
              .name = "大招无限",
              .section = sections::player,
              .description = "战斗中补满大招。",
          })
    {
    }

    void InfiniteUltimate::onTick(float)
    {
        auto* roleManager = sdk::getSystem<SDK::USPRoleManagerSystem>();
        if (!roleManager || !roleManager->IsInFight()) return;

        if (roleManager->IsUltimateFullyCharged())
        {
            m_charged = false;
            return;
        }
        if (m_charged && m_charge < 100.0f)
        {
            m_charge = 100.0f;
            LOG_INFO("Infinite Ultimate: a 1.0 charge did not fill it, using 100");
        }
        roleManager->ChargeUltimate(m_charge);
        m_charged = true;
    }

} // namespace cheat::features
