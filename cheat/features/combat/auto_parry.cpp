#include "pch.h"

#include "cheat/features/combat/auto_parry.h"
#include "cheat/features/combat/battle.h"
#include "cheat/features/register.h"

namespace cheat::features
{
    namespace
    {
        using Key = SDK::ELogicKey;
        using Hub = SDK::USPInputHubSystem;
        using Monsters = SDK::USPBattleMonsterSystem;
        using Debug = SDK::USPNPCDebugSystem;
        using Warning = SDK::ESPAttackWarningType;

        constexpr auto projectileScanInterval = std::chrono::milliseconds(150);
        constexpr int logLimit = 16;

        // Tutorial 1011020048 uses StrafeSkill. Control labels 1000012178-81
        // pair Shift with Dodge and right mouse with Parry.
        Key parryKey()
        {
            static const auto parry = SDK::BasicFilesImplUtils::StringToName(L"StrafeSkill");
            const Hub* hub = sdk::getSystem<Hub>();
            if (!hub) return Key::LK_Key_Mouse1;
            SDK::FName action = parry;
            for (const auto& alias : hub->ExtraActionNameToUserSettingsNameConvertMap)
                if (alias.Key() == action)
                {
                    action = alias.Value();
                    break;
                }
            for (const auto& entry : hub->ActionNameToUserSettingsNameConvertMap)
                if (entry.Key() == action && entry.Value() != Key::LK_None &&
                    entry.Value() < Key::LK_MAX)
                    return entry.Value();
            return Key::LK_Key_Mouse1;
        }

        template <class T>
        const T* structComponent(const SDK::ASPGameCharacterBase& character, std::string_view name)
        {
            static const bool present = battle::has<SDK::ASPGameCharacterBase>(
                "SPGameCharacterBase", "GetSPStructComponentContainer");
            const SDK::USPStructComponentContainer* container =
                present ? character.GetSPStructComponentContainer() : nullptr;
            if (!container) return nullptr;
            for (const SDK::FInstancedStruct& component : container->RuntimeComponents)
                if (component.ScriptStruct && component.StructMemory &&
                    component.ScriptStruct->GetName() == name)
                    return reinterpret_cast<const T*>(component.StructMemory);
            return nullptr;
        }

        // The skill the parry key starts from a neutral stand, read from the character's own
        // command table.
        std::int32_t blockSkill(const SDK::ASPGameCharacterBase& character)
        {
            const auto* pool = structComponent<SDK::FSPSCommandPoolComponent>(
                character, "SPSCommandPoolComponent");
            if (!pool) return 0;
            const Key key = parryKey();
            for (const SDK::FSPCommandData& command : pool->AllCommandInfo)
                if (command.InputKeyInfo.LogicKey == key && command.MatchedSkillID != 0 &&
                    command.PreSkill == 0 && command.PreSkills.Num() == 0 && command.NeedTag == 0)
                    return command.MatchedSkillID;
            return 0;
        }

        // Blocking, or untouchable anyway: a block started during a parry's own animation
        // would cut it short.
        bool covered(const SDK::ASPGameCharacterBase& character)
        {
            const auto* states = structComponent<SDK::FSPSCharacterStatesComponent>(
                character, "SPSCharacterStatesComponent");
            if (!states) return false;
            const auto invincible =
                static_cast<std::uint32_t>(SDK::ECharacterBodyState::Invincible);
            return states->CharacterDefuseState != SDK::ECharacterDefuseState::NoCare ||
                   (static_cast<std::uint32_t>(states->CharacterBodyState) & invincible) != 0;
        }

        ProjectileTiming::Point point(const SDK::FVector& vector)
        {
            return {vector.X, vector.Y, vector.Z};
        }
    } // namespace

    AutoParry::AutoParry()
        : Feature({.id = "auto_parry",
                   .name = "自动招架",
                   .section = sections::combat,
                   .description = "当敌人出现招架提示时进行格挡，使攻击落在"
                                  "格挡上。没有提示的攻击不会招架。"})
    {
    }

    void AutoParry::onTick(float)
    {
        static const bool canReadCues =
            battle::has<Monsters>("SPBattleMonsterSystem", "GetMonsterAttackWarningType");
        static const bool canBlock =
            battle::has<Debug>("SPNPCDebugSystem", "DebugReleaseSkillForCurrentCharacter");
        const auto* roles = battle::roleManager();
        const auto* monsters = canReadCues && canBlock && roles && roles->IsInFight()
                                   ? sdk::getSystem<Monsters>()
                                   : nullptr;
        SDK::ASPGameCharacterBase* player = monsters ? battle::fieldedCharacter() : nullptr;
        if (!player)
        {
            if (m_player.get()) onDisable();
            return;
        }
        if (m_player.get() != player)
        {
            m_timing = {};
            m_blockUntil = 0.0;
            m_player = player;
        }

        readCues(*monsters);
        const double now = SDK::UGameplayStatics::GetTimeSeconds(player);
        const bool cue = m_timing.update(now, m_cues);
        if (cue) m_blockUntil = now + ParryTiming::blockWindow;
        if (now >= m_blockUntil) m_blockUntil = 0.0;
        m_inbound = projectileInbound(*player, now);
        // Some attacks land after the block ends: a slow strike keeps its warning up, a shot
        // is still in flight.
        const bool outstanding = m_inbound || (!m_timing.pending && !m_cues.empty());
        if (m_blockUntil == 0.0 && !outstanding) return;

        const std::int32_t skill = blockSkill(*player);
        Debug* debug = skill != 0 ? battle::debugSystem() : nullptr;
        // The game refuses the skill during some of the player's own actions. Ask again until
        // the block reads back or the hit is due.
        if (!debug || (!cue && covered(*player)))
        {
            m_blockUntil = 0.0;
            return;
        }
        const auto clock = std::chrono::steady_clock::now();
        if (!cue && clock < m_nextRelease) return;
        if (m_blockLogs < logLimit)
        {
            ++m_blockLogs;
            LOG_INFO("Auto Parry: {} {:.0f} ms after cue with skill {}, {} cueing",
                     cue ? "block" : "block again",
                     (now - m_timing.started) * 1000.0,
                     skill,
                     m_cues.size());
        }
        // Started as a skill, the block needs no input state: the game drops a simulated key
        // while its cursor is shown, a menu is open or the window is unfocused.
        debug->DebugReleaseSkillForCurrentCharacter(skill, false);
        m_nextRelease = clock + ParryTiming::retry;
    }

    void AutoParry::readCues(const Monsters& monsters)
    {
        m_cues.clear();
        // The global yellow flag rises when an attack starts. Only a monster's own warning
        // leads the hit by a fixed time.
        for (const auto& entry : monsters.CachedAllSpawnedMonsters)
            if (monsters.GetMonsterAttackWarningType(entry.Key()) == Warning::AttackWarningYellow)
                m_cues.push_back(entry.Key());
        if (const auto* track = sdk::getSystem<SDK::USPMonsterTrackSystem>())
            for (const auto& item : track->CurMonsterTrackData.TrackDataList)
                if (item.IsAttacking && item.AttackWarningType == Warning::AttackWarningYellow &&
                    std::ranges::find(m_cues, item.MonsterUID) == m_cues.end())
                    m_cues.push_back(item.MonsterUID);
    }

    bool AutoParry::projectileInbound(const SDK::ASPGameCharacterBase& player, double now)
    {
        const auto clock = std::chrono::steady_clock::now();
        // Projectiles are pooled, so one found once stays known. Look for new ones only
        // while an attack is expected.
        if (m_timing.watching && clock >= m_nextProjectileScan)
        {
            m_nextProjectileScan = clock + projectileScanInterval;
            std::erase_if(m_projectiles, [](const Projectile& item) { return !item.actor.get(); });
            sdk::forEachInstance<SDK::ASPSummonedActor>(
                [this, now](SDK::ASPSummonedActor& actor)
                {
                    const auto known =
                        std::ranges::find(m_projectiles,
                                          &actor,
                                          [](const Projectile& item) { return item.actor.get(); });
                    if (known != m_projectiles.end()) return;
                    const SDK::FVector location = actor.K2_GetActorLocation();
                    m_projectiles.push_back({.actor = &actor,
                                             .launch = location,
                                             .last = location,
                                             .launched = now,
                                             .moved = now});
                });
        }

        const ProjectileTiming::Point target = point(player.K2_GetActorLocation());
        bool inbound = false;
        for (Projectile& item : m_projectiles)
        {
            const SDK::AActor* actor = item.actor.get();
            if (!actor) continue;
            const SDK::FVector location = actor->K2_GetActorLocation();
            const double step = std::hypot(
                location.X - item.last.X, location.Y - item.last.Y, location.Z - item.last.Z);
            if (step >= 1.0)
            {
                if (step > ProjectileTiming::teleport || now - item.moved > ProjectileTiming::idle)
                {
                    item.launch = location;
                    item.launched = now;
                }
                item.last = location;
                item.moved = now;
            }
            if (now - item.moved > ProjectileTiming::idle ||
                !ProjectileTiming::arrives(
                    point(item.launch), point(location), now - item.launched, target))
                continue;
            if (!m_inbound && !inbound && m_projectileLogs < logLimit)
            {
                ++m_projectileLogs;
                LOG_INFO(
                    "Auto Parry: projectile {} inbound, {:.0f} cm away after {:.0f} ms of flight",
                    actor->GetName(),
                    std::hypot(target.x - location.X, target.y - location.Y, target.z - location.Z),
                    (now - item.launched) * 1000.0);
            }
            inbound = true;
        }
        return inbound;
    }

    void AutoParry::onDisable()
    {
        m_timing = {};
        m_player = {};
        m_cues.clear();
        m_projectiles.clear();
        m_blockUntil = 0.0;
        m_inbound = false;
        m_blockLogs = m_projectileLogs = 0;
    }
} // namespace cheat::features
