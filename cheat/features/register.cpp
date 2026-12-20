#include "pch.h"

#include "cheat/features/register.h"

#include "cheat/features/combat/always_crit.h"
#include "cheat/features/combat/auto_parry.h"
#include "cheat/features/combat/battle_actions.h"
#include "cheat/features/combat/damage_multiplier.h"
#include "cheat/features/combat/dumb_enemies.h"
#include "cheat/features/combat/enemy_vacuum.h"
#include "cheat/features/combat/kill_aura.h"
#include "cheat/features/combat/no_skill_cooldown.h"
#include "cheat/features/movement/loot_teleport.h"
#include "cheat/features/movement/marker_teleport.h"
#include "cheat/features/movement/mount_stamina.h"
#include "cheat/features/movement/no_clip.h"
#include "cheat/features/movement/no_world_boundary.h"
#include "cheat/features/movement/player_speed.h"
#include "cheat/features/movement/teleport.h"
#include "cheat/features/movement/teleport_route.h"
#include "cheat/features/movement/waypoint_teleport.h"
#include "cheat/features/player/god_mode.h"
#include "cheat/features/player/infinite_reactor_energy.h"
#include "cheat/features/player/infinite_stamina.h"
#include "cheat/features/player/infinite_ultimate.h"
#include "cheat/features/player/super_armor.h"
#include "cheat/features/visual/camera_fov.h"
#include "cheat/features/visual/esp.h"
#include "cheat/features/visual/fps_unlock.h"
#include "cheat/features/visual/free_camera.h"
#include "cheat/features/visual/uid_text.h"
#include "cheat/features/visual/hide_damage_numbers.h"
#include "cheat/features/world/auto_loot.h"
#include "cheat/features/world/auto_puzzle.h"
#include "cheat/features/world/auto_skip_cutscene.h"
#include "cheat/features/world/auto_skip_dialogue.h"
#include "cheat/features/world/cinematics.h"
#include "cheat/features/world/freeze_world.h"
#include "cheat/features/world/game_speed.h"
#include "cheat/features/world/instant_inspect.h"
#include "cheat/features/world/loot_range.h"
#include "cheat/features/world/time_of_day.h"

#include <fonts/IconsFontAwesome6.h>

namespace cheat
{

    void registerFeatures()
    {
        using core::features::add;
        using core::features::addSection;

        addSection({.id = sections::player, .name = "玩家", .icon = ICON_FA_USER});
        add<features::GodMode>();
        add<features::InfiniteStamina>();
        add<features::InfiniteUltimate>();
        add<features::InfiniteReactorEnergy>();
        add<features::SuperArmor>();

        addSection({.id = sections::movement, .name = "移动", .icon = ICON_FA_PERSON_RUNNING});
        add<features::NoClip>();
        add<features::NoWorldBoundary>();
        add<features::PlayerSpeed>();
        add<features::MountStamina>();

        addSection({.id = sections::teleport, .name = "传送", .icon = ICON_FA_LOCATION_DOT});
        features::Teleport& teleport = add<features::Teleport>();
        add<features::TeleportRoute>(teleport);
        add<features::MarkerTeleport>(teleport);
        add<features::WaypointTeleport>(teleport);
        add<features::LootTeleport>(teleport);

        addSection({.id = sections::combat, .name = "战斗", .icon = ICON_FA_HAND_FIST});
        add<features::BattleActions>();
        add<features::NoSkillCooldown>();
        add<features::DamageMultiplier>();
        add<features::AutoParry>();
        add<features::AlwaysCrit>();
        add<features::KillAura>();
        add<features::EnemyVacuum>();
        add<features::DumbEnemies>();

        addSection({.id = sections::world, .name = "世界", .icon = ICON_FA_EARTH_AMERICAS});
        add<features::GameSpeed>();
        add<features::FreezeWorld>();
        add<features::InstantInspect>();
        add<features::AutoPuzzle>();
        add<features::AutoSkipDialogue>();
        add<features::AutoSkipCutscene>();
        add<features::Cinematics>();
        add<features::LootRange>();
        add<features::AutoLoot>();
        add<features::TimeOfDay>();

        addSection({.id = sections::esp, .name = "ESP", .icon = ICON_FA_CROSSHAIRS});
        add<features::Esp>();

        addSection({.id = sections::visual, .name = "视觉", .icon = ICON_FA_EYE});
        add<features::UidText>();
        add<features::CameraFov>();
        add<features::FreeCamera>();
        add<features::FpsUnlock>();
        add<features::HideDamageNumbers>();
    }

} // namespace cheat
