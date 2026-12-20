#include "pch.h"

#include "cheat/features/world/freeze_world.h"

#include "cheat/features/combat/battle.h"
#include "cheat/features/register.h"

namespace cheat::features
{
    namespace
    {

        using Time = SDK::USPGlobalTimeSystemSubFlow;

        constexpr SDK::ETimeDilationType scope = SDK::ETimeDilationType::AllExceptPlayer;
        constexpr float frozen = 0.0f;
        // What the game passes for a request that lasts until it is cancelled.
        constexpr float untilCancelled = 99999.0f;
        constexpr std::chrono::seconds requestInterval{1};
        constexpr int logLimit = 8;

        Time* timeSystem()
        {
            static const bool present =
                battle::has<Time>("SPGlobalTimeSystemSubFlow", "RequestGlobalTimeDilationOutFight");
            return present ? sdk::getSystem<Time>() : nullptr;
        }

    } // namespace

    FreezeWorld::FreezeWorld()
        : Feature({
              .id = "freeze_world",
              .name = "冻结世界",
              .section = sections::world,
              .description = "非战斗状态下冻结除你以外的一切。",
          })
    {
    }

    void FreezeWorld::onTick(float)
    {
        const auto* roles = battle::roleManager();
        if (!roles || roles->IsInFight())
        {
            cancel();
            return;
        }
        Time* time = timeSystem();
        if (!time) return;
        if (m_request && time->QueryGlobalTimeDilationValueOutFight(scope) == frozen) return;

        const auto now = std::chrono::steady_clock::now();
        if (now < m_nextRequest) return;
        m_nextRequest = now + requestInterval;

        cancel();
        m_request = time->RequestGlobalTimeDilationOutFight(scope, untilCancelled, frozen);
        if (m_logs >= logLimit) return;
        ++m_logs;
        LOG_INFO("Freeze World: request {} for everything but the player, dilation reads {:.2f}",
                 *m_request,
                 time->QueryGlobalTimeDilationValueOutFight(scope));
    }

    void FreezeWorld::onDisable()
    {
        cancel();
        m_nextRequest = {};
        m_logs = 0;
    }

    void FreezeWorld::cancel()
    {
        const std::optional<std::int32_t> request = std::exchange(m_request, std::nullopt);
        if (!request) return;
        if (Time* time = timeSystem()) time->RequestCancelTimeDilationOutFight(*request);
    }

} // namespace cheat::features
