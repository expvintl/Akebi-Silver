#include "pch.h"

#include "cheat/features/world/game_speed.h"

#include "cheat/features/register.h"

namespace cheat::features
{

    GameSpeed::GameSpeed()
        : Feature({
              .id = "game_speed",
              .name = "游戏速度",
              .section = sections::world,
              .description = "修改游戏速度。默认在战斗中暂停。",
          })
    {
    }

    void GameSpeed::drawMenu()
    {
        core::ui::sliderFloat("速度", m_speed, 0.1f, 5.0f, "%.2fx");
        core::ui::toggle("战斗中暂停", m_pauseInFight);
    }

    std::string GameSpeed::statusText() const
    {
        return std::format("Game Speed {:.2f}x", m_speed.get());
    }

    void GameSpeed::onTick(float)
    {
        if (m_pauseInFight)
        {
            auto* roleManager = sdk::getSystem<SDK::USPRoleManagerSystem>();
            if (!roleManager || roleManager->IsInFight())
            {
                restore();
                return;
            }
        }

        SDK::UWorld* world = sdk::getWorld();
        if (!world) return;
        const float speed = m_speed;
        if (SDK::UGameplayStatics::GetGlobalTimeDilation(world) != speed)
            SDK::UGameplayStatics::SetGlobalTimeDilation(world, speed);
        m_written = speed;
    }

    void GameSpeed::onDisable()
    {
        restore();
    }

    // Leaves a dilation the game set since alone.
    void GameSpeed::restore()
    {
        SDK::UWorld* world = sdk::getWorld();
        if (world && m_written != 0.0f &&
            SDK::UGameplayStatics::GetGlobalTimeDilation(world) == m_written)
            SDK::UGameplayStatics::SetGlobalTimeDilation(world, 1.0f);
        m_written = 0.0f;
    }

} // namespace cheat::features
