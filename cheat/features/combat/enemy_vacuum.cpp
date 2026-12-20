#include "pch.h"

#include "cheat/features/combat/enemy_vacuum.h"

#include "cheat/features/combat/battle.h"
#include "cheat/features/register.h"

#include <cmath>
#include <numbers>

namespace cheat::features
{
    namespace
    {

        using Clock = std::chrono::steady_clock;

        constexpr std::chrono::milliseconds pullInterval{500};
        constexpr double centimetersPerMeter = 100.0;
        // Monsters are spread on a ring so that they do not end up inside one another.
        constexpr double ringRadiusPerMonster = 35.0;
        constexpr double maxRingRadius = 250.0;
        // A monster this close to the pull point is left where it is.
        constexpr double settledSlack = 150.0;
        constexpr int logLimit = 16;
        constexpr const wchar_t* debugCaller = L"AkebiSilverVacuum";

        bool movePresent()
        {
            using Move = SDK::USPCommonMoveComponent;
            static const bool present =
                battle::has<Move>("SPCommonMoveComponent", "CorrectionLocation") &&
                battle::has<Move>("SPCommonMoveComponent", "GetCharacterFeetLocation");
            return present;
        }

        bool actorMovePresent()
        {
            static const bool present = battle::has<SDK::AActor>("Actor", "K2_SetActorLocation") &&
                                        battle::has<SDK::AActor>("Actor", "GetActorForwardVector");
            return present;
        }

    } // namespace

    EnemyVacuum::EnemyVacuum()
        : Feature({
              .id = "enemy_vacuum",
              .name = "敌人吸附",
              .section = sections::combat,
              .description = "把附近的敌人吸附到你面前。可选是否包括首领。",
          })
    {
    }

    void EnemyVacuum::drawMenu()
    {
        core::ui::sliderFloat("范围", m_range, 5.0f, 80.0f, "%.0f m");
        core::ui::sliderFloat("面前距离", m_distance, 1.0f, 10.0f, "%.1f m");
        core::ui::toggle("包括首领", m_bosses);
    }

    std::string EnemyVacuum::statusText() const
    {
        return std::format("吸附 {:.0f} m", m_range.get());
    }

    void EnemyVacuum::onTick(float)
    {
        const Clock::time_point now = Clock::now();
        if (now < m_nextPull) return;
        m_nextPull = now + pullInterval;

        SDK::ASPGameCharacterBase* character = battle::fieldedCharacter();
        if (!character || !actorMovePresent()) return;
        const SDK::FVector origin = character->K2_GetActorLocation();
        std::vector<battle::Monster> monsters =
            battle::monstersNear(origin, m_range.get() * centimetersPerMeter);
        const bool includeBosses = m_bosses;
        std::erase_if(monsters,
                      [&](const battle::Monster& monster)
                      { return monster.immovable || (monster.boss && !includeBosses); });
        if (monsters.empty()) return;

        SDK::FVector forward = character->GetActorForwardVector();
        forward.Z = 0.0;
        const double length = forward.Magnitude();
        if (length < 1e-3) return;
        const SDK::FVector center =
            origin + forward * (m_distance.get() * centimetersPerMeter / length);

        const SDK::USPCommonMoveComponent* playerMove =
            movePresent() ? sdk::findComponent<SDK::USPCommonMoveComponent>(character) : nullptr;
        const double feetHeight = playerMove ? playerMove->GetCharacterFeetLocation().Z : origin.Z;

        std::erase_if(m_placed, [](const Placed& placed) { return !placed.actor; });
        const double count = static_cast<double>(monsters.size());
        const double ringRadius =
            monsters.size() > 1 ? std::min(ringRadiusPerMonster * count, maxRingRadius) : 0.0;
        for (std::size_t i = 0; i < monsters.size(); ++i)
        {
            const battle::Monster& monster = monsters[i];
            logDrift(monster.actor, monster.location);
            SDK::FVector offset = monster.location - center;
            offset.Z = 0.0;
            if (offset.Magnitude() <= ringRadius + settledSlack) continue;

            const double angle = 2.0 * std::numbers::pi * static_cast<double>(i) / count;
            SDK::FVector target = center;
            target.X += std::cos(angle) * ringRadius;
            target.Y += std::sin(angle) * ringRadius;

            // Monsters that move through the game's own movement component are placed by
            // their feet, as the player is; any other actor keeps its height.
            auto* move = playerMove ? sdk::findComponent<SDK::USPCommonMoveComponent>(monster.actor)
                                    : nullptr;
            if (move)
            {
                target.Z = feetHeight;
                move->CorrectionLocation(debugCaller, target, true, false, true);
            }
            else
            {
                target.Z = monster.location.Z;
                monster.actor->K2_SetActorLocation(target, false, nullptr, true);
            }
            m_placed.push_back({.actor = monster.actor, .location = target});
            if (m_logged < logLimit)
            {
                ++m_logged;
                LOG_INFO("Enemy Vacuum: instance {} ({}) moved {:.0f} cm through {}",
                         monster.instanceId,
                         monster.actor->Class->GetName(),
                         (target - monster.location).Magnitude(),
                         move ? "its move component" : "the actor");
            }
        }
    }

    void EnemyVacuum::onDisable()
    {
        m_placed.clear();
        m_logged = 0;
    }

    // Tells from the next pull whether a monster stayed where it was put or snapped back.
    void EnemyVacuum::logDrift(SDK::AActor* actor, const SDK::FVector& location)
    {
        const auto placed = std::ranges::find_if(
            m_placed, [&](const Placed& entry) { return entry.actor == actor; });
        if (placed == m_placed.end()) return;
        if (m_logged < logLimit)
        {
            ++m_logged;
            LOG_INFO("Enemy Vacuum: {} is {:.0f} cm from where it was put {} ms ago",
                     actor->GetName(),
                     (location - placed->location).Magnitude(),
                     pullInterval.count());
        }
        m_placed.erase(placed);
    }

} // namespace cheat::features
