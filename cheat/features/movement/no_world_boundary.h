#pragma once

#include "cheat/features/register.h"

namespace cheat::features
{

    // The air wall system's own disable flag, which the game also sets and clears.
    class NoWorldBoundary final : public core::Feature
    {
        public:
        NoWorldBoundary()
            : Feature({
                  .id = "no_world_boundary",
                  .name = "无世界边界",
                  .section = sections::movement,
                  .description = "关闭地图边缘的空气墙。",
              })
        {
        }

        void onTick(float) override
        {
            auto* walls = sdk::getSystem<SDK::USPAirWallMananger>();
            if (!walls || walls->bDisableState) return;
            walls->UpdateAirWallDiableState(true);
            if (std::exchange(m_disabled, true)) return;
            LOG_INFO("No World Boundary: air walls {}",
                     walls->bDisableState ? "disabled" : "still enabled");
        }

        void onDisable() override
        {
            if (!std::exchange(m_disabled, false)) return;
            auto* walls = sdk::getSystem<SDK::USPAirWallMananger>();
            if (walls && walls->bDisableState) walls->UpdateAirWallDiableState(false);
        }

        private:
        // Game thread. Stays false while the game itself keeps the walls off.
        bool m_disabled = false;
    };

} // namespace cheat::features
