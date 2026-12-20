#include "pch.h"

#include "cheat/features/combat/always_crit.h"

#include "cheat/features/combat/battle.h"
#include "cheat/features/register.h"

namespace cheat::features
{
    namespace
    {

        using Attribute = SDK::ESPAttributeType;

        // Unit unknown: 0..1 is taken as a fraction; anything else is raised past what is certain
        // in percent and in parts per ten thousand.
        double certainChance(double original)
        {
            return original > 0.0 && original <= 1.0 ? 1.0 : 10000.0;
        }

        void logCriticalAttributes()
        {
            static bool logged = false;
            SDK::ASPGameCharacterBase* character = battle::fieldedCharacter();
            if (!character || std::exchange(logged, true)) return;
            const auto read = [&](Attribute type)
            { return battle::readAttribute(character, type).value_or(-1.0); };
            LOG_INFO("Always Crit: {} has critical chance {:.0f}, critical damage {:.0f}, "
                     "critical threshold {:.0f}",
                     character->GetName(),
                     read(Attribute::ATK_CriticalChance),
                     read(Attribute::ATK_CriticalDamage),
                     read(Attribute::DEF_Critical_ThresholdValue));
        }

    } // namespace

    AlwaysCrit::AlwaysCrit()
        : Feature({
              .id = "always_crit",
              .name = "必定暴击",
              .section = sections::combat,
              .description = "使全队攻击必定暴击。服务器可能会判定异常伤害。",
          })
    {
    }

    void AlwaysCrit::onEnable()
    {
        logCriticalAttributes();
    }

    void AlwaysCrit::onTick(float)
    {
        m_chance.hold(certainChance);
    }

    void AlwaysCrit::onDisable()
    {
        m_chance.release();
    }

} // namespace cheat::features
