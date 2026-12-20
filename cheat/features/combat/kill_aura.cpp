#include "pch.h"

#include "cheat/features/combat/kill_aura.h"

#include "cheat/features/register.h"

#include <limits>

namespace cheat::features
{
    namespace
    {

        using Attribute = SDK::ESPAttributeType;
        using Clock = std::chrono::steady_clock;
        using Script = SDK::USPBluePrintComponentBase;

        constexpr std::chrono::milliseconds pulseInterval{250};
        constexpr std::chrono::seconds hitAllInterval{1};
        constexpr double centimetersPerMeter = 100.0;
        // Bosses are left alive so that their death scripts still run from a real hit.
        constexpr double bossHealthFloor = 0.01;
        // A monster that survives this many kill attacks has its health drained instead.
        constexpr int hitsBeforeDrain = 3;
        constexpr int logLimit = 20;

        constexpr int stunMode = 1;
        constexpr const char* modes[] = {"击杀", "眩晕"};

        double read(Script& attributes, SDK::AActor* actor, Attribute type)
        {
            return attributes.GetAttributeValue(actor, battle::attributeId(type));
        }

    } // namespace

    KillAura::KillAura()
        : Feature({
              .id = "kill_aura",
              .name = "击杀光环",
              .section = sections::combat,
              .description =
                  "反复击杀或眩晕附近敌人，可能影响整个战斗。",
          })
    {
    }

    void KillAura::drawMenu()
    {
        core::ui::combo("模式", m_mode, modes);
        core::ui::sliderFloat("半径", m_radius, 2.0f, 40.0f, "%.0f m");
        core::ui::toggle("包括首领", m_bosses);
        core::ui::toggle("单体目标够不到时攻击所有目标", m_hitAll);
    }

    std::string KillAura::statusText() const
    {
        return std::format(
            "{} 光环 {:.0f} m", m_mode.get() == stunMode ? "眩晕" : "击杀", m_radius.get());
    }

    void KillAura::onTick(float)
    {
        const Clock::time_point now = Clock::now();
        if (now < m_nextPulse) return;
        m_nextPulse = now + pulseInterval;

        SDK::ASPGameCharacterBase* character = battle::fieldedCharacter();
        if (!character) return;
        const SDK::FVector origin = character->K2_GetActorLocation();
        std::vector<battle::Monster> targets =
            battle::monstersNear(origin, m_radius.get() * centimetersPerMeter);
        if (!m_bosses)
            std::erase_if(targets, [](const battle::Monster& monster) { return monster.boss; });
        if (targets.empty()) return;

        if (m_mode == stunMode)
            stun(targets, origin);
        else
            kill(targets, origin);
    }

    void KillAura::onDisable()
    {
        m_struck.clear();
        m_drain = false;
        m_blockedByBoss = false;
        m_logged = 0;
    }

    void KillAura::kill(const std::vector<battle::Monster>& targets, const SDK::FVector& origin)
    {
        Script* script = battle::scriptComponent();
        auto* system = sdk::getSystem<SDK::USPBattleMonsterSystem>();
        if (!script || !system)
        {
            hitAll(false, targets, origin);
            return;
        }
        Script* attributes = battle::scriptAttributes();
        const SDK::FSPBattleGenericID killAttack = system->KillBoxAttackInfoBGID;
        if (killAttack.NetIndex <= 0 && !std::exchange(m_drain, true))
            LOG_INFO("Kill Aura: kill attack ID {} is not set, draining health instead",
                     killAttack.NetIndex);
        if (m_drain && !attributes)
        {
            hitAll(false, targets, origin);
            return;
        }

        std::erase_if(m_struck, [](const Struck& struck) { return !struck.actor; });
        std::vector<SDK::AActor*> attacked;
        for (const battle::Monster& monster : targets)
        {
            if (monster.boss)
            {
                if (attributes) weaken(*attributes, monster);
                continue;
            }
            const int hits = countHit(monster.actor);
            if (hits > hitsBeforeDrain && !std::exchange(m_drain, true))
                LOG_INFO("Kill Aura: kill attack {} left instance {} standing, draining health "
                         "instead",
                         killAttack.NetIndex,
                         monster.instanceId);
            if (!m_drain)
            {
                attacked.push_back(monster.actor);
                continue;
            }
            if (!attributes) continue;
            const double health = read(*attributes, monster.actor, Attribute::HP);
            attributes->AddAttributeValue(
                monster.actor, battle::attributeId(Attribute::HP), -health);
            if (hits == 2 * hitsBeforeDrain + 1)
                LOG_WARNING("Kill Aura: instance {} survives the health drain too, health {:.0f}",
                            monster.instanceId,
                            health);
        }
        if (attacked.empty()) return;

        // The engine only reads the array, so the vector keeps owning the storage.
        const auto count = static_cast<std::int32_t>(attacked.size());
        script->ApplyAttack(killAttack, SDK::TArray<SDK::AActor*>(attacked.data(), count, count));
        if (mayLog())
            LOG_INFO("Kill Aura: kill attack {} on {} monsters through {}",
                     killAttack.NetIndex,
                     count,
                     script->Class->GetName());
    }

    void KillAura::stun(const std::vector<battle::Monster>& targets, const SDK::FVector& origin)
    {
        Script* attributes = battle::scriptAttributes();
        if (!attributes)
        {
            hitAll(true, targets, origin);
            return;
        }
        for (const battle::Monster& monster : targets)
        {
            if (attributes->IsInStunState(monster.actor)) continue;
            const double value = read(*attributes, monster.actor, Attribute::Stun);
            const double limit = read(*attributes, monster.actor, Attribute::MaxStun);
            if (limit <= 0.0 || value >= limit) continue;
            attributes->AddAttributeValue(
                monster.actor, battle::attributeId(Attribute::Stun), limit - value);
            if (mayLog())
                LOG_INFO("Kill Aura: stun of instance {} raised from {:.0f} to its limit {:.0f}",
                         monster.instanceId,
                         value,
                         limit);
        }
    }

    void KillAura::weaken(Script& attributes, const battle::Monster& boss)
    {
        const double health = read(attributes, boss.actor, Attribute::HP);
        const double floor = read(attributes, boss.actor, Attribute::MAXHP) * bossHealthFloor;
        if (floor <= 0.0 || health <= floor * 1.05) return;
        attributes.AddAttributeValue(
            boss.actor, battle::attributeId(Attribute::HP), floor - health);
        if (mayLog())
            LOG_INFO("Kill Aura: boss instance {} brought from {:.0f} to {:.0f} health",
                     boss.instanceId,
                     health,
                     floor);
    }

    // Without a script component the game only offers debug functions that hit every monster
    // of the battle, in range or not.
    void KillAura::hitAll(bool stunning, const std::vector<battle::Monster>& targets,
                          const SDK::FVector& origin)
    {
        using BattleSystem = SDK::USPBattleMonsterSystem;
        using ManageSystem = SDK::USPMonsterManageSystem;
        static const bool canKill =
            battle::has<BattleSystem>("SPBattleMonsterSystem", "KillAllCachedMonsters");
        static const bool canStun =
            battle::has<ManageSystem>("SPMonsterManageSystem", "K2_Debug_StunToLimit");
        static const bool canReadStun =
            battle::has<BattleSystem>("SPBattleMonsterSystem", "GetIsMonsterStunByInstanceID");

        const Clock::time_point now = Clock::now();
        if (!m_hitAll || now < m_nextHitAll) return;
        m_nextHitAll = now + hitAllInterval;

        auto* battleSystem = sdk::getSystem<BattleSystem>();
        auto* manageSystem = sdk::getSystem<ManageSystem>();
        if (!battleSystem || !(stunning ? canStun && manageSystem : canKill)) return;

        // A kill of everything would take bosses with it, and so would a stun unless bosses
        // are included.
        if (!stunning || !m_bosses)
        {
            const std::vector<battle::Monster> all =
                battle::monstersNear(origin, std::numeric_limits<double>::max());
            const bool bossPresent = std::ranges::any_of(
                all, [](const battle::Monster& monster) { return monster.boss; });
            if (bossPresent != m_blockedByBoss && mayLog())
                LOG_INFO("Kill Aura: hitting all monsters is {} a boss on the field",
                         bossPresent ? "held back by" : "no longer held back by");
            m_blockedByBoss = bossPresent;
            if (bossPresent) return;
        }

        if (!stunning)
        {
            battleSystem->KillAllCachedMonsters();
            if (mayLog())
                LOG_INFO("Kill Aura: no script component, killed all monsters with {} in range",
                         targets.size());
            return;
        }
        const bool allStunned =
            canReadStun &&
            std::ranges::all_of(
                targets,
                [&](const battle::Monster& monster)
                { return battleSystem->GetIsMonsterStunByInstanceID(monster.instanceId); });
        if (allStunned) return;
        manageSystem->K2_Debug_StunToLimit();
        if (mayLog())
            LOG_INFO("Kill Aura: no targeted stun, stunned all monsters with {} in range",
                     targets.size());
    }

    int KillAura::countHit(SDK::AActor* actor)
    {
        const auto known = std::ranges::find_if(
            m_struck, [&](const Struck& struck) { return struck.actor == actor; });
        if (known != m_struck.end()) return ++known->hits;
        m_struck.push_back({.actor = actor, .hits = 1});
        return 1;
    }

    bool KillAura::mayLog()
    {
        return m_logged++ < logLimit;
    }

} // namespace cheat::features
