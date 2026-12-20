#include "pch.h"

#include "cheat/features/movement/loot_teleport.h"

#include "cheat/features/movement/teleport.h"
#include "cheat/features/register.h"
#include "core/ui/notify.h"

#include <fonts/IconsFontAwesome6.h>

#include <limits>

namespace cheat::features
{
    namespace
    {

        constexpr double centimetersPerMeter = 100.0;
        // Spawn points are the object's own origin; arriving above it keeps the character out of
        // its mesh.
        const SDK::FVector arrivalOffset{0.0, 0.0, 100.0};

        namespace notify = core::ui::notify;

    } // namespace

    LootTeleport::LootTeleport(Teleport& teleport)
        : Feature({
              .id = "loot_teleport",
              .name = "资源传送",
              .section = sections::teleport,
              .configSection = sections::movement,
              .description = "传送到最近的未访问资源点。可用“撤销”返回。",
              .toggleable = false,
          })
        , m_teleport(teleport)
        , m_targets{{
              {ICON_FA_GEM "  最近的宝箱或保险箱",
               esp::ObjectCategory::chest,
               {configPath("chest_key"), {}, [this] { request(esp::ObjectCategory::chest); }}},
              {ICON_FA_BOX_OPEN "  最近的木箱或包裹",
               esp::ObjectCategory::crate,
               {configPath("crate_key"), {}, [this] { request(esp::ObjectCategory::crate); }}},
              {ICON_FA_LEAF "  最近的材料",
               esp::ObjectCategory::material,
               {configPath("material_key"),
                {},
                [this] { request(esp::ObjectCategory::material); }}},
              {ICON_FA_UTENSILS "  最近的食物或礼物",
               esp::ObjectCategory::food,
               {configPath("food_key"), {}, [this] { request(esp::ObjectCategory::food); }}},
              {ICON_FA_SCROLL "  最近的收集品",
               esp::ObjectCategory::collectible,
               {configPath("collectible_key"),
                {},
                [this] { request(esp::ObjectCategory::collectible); }}},
          }}
    {
    }

    void LootTeleport::drawMenu()
    {
        for (Target& target : m_targets)
        {
            if (core::ui::actionButton(target.label, target.key)) request(target.category);
        }
        ImGui::Spacing();
        ImGui::TextDisabled("本次会话已访问 %d 处", static_cast<int>(m_visitedCount.load()));
        if (core::ui::accentButton(ICON_FA_ROTATE_LEFT "  清除已访问"))
        {
            core::features::post(
                [this]
                {
                    m_visited.clear();
                    m_visitedCount = 0;
                });
        }
    }

    // Posted because hotkeys fire on the window thread and buttons on the render thread.
    void LootTeleport::request(esp::ObjectCategory category)
    {
        core::features::post(
            [this, category]
            {
                m_pending = category;
                const std::shared_ptr<const esp::Names> names = m_names->names();
                if (!names || names->worldPoints().empty())
                    notify::push(notify::Type::info, "Loot Teleport: loading locations...");
            });
    }

    void LootTeleport::onTick(float)
    {
        if (!m_pending) return;
        if (m_teleport.isTravelling())
        {
            m_pending.reset();
            notify::push(notify::Type::warning, "传送正在进行");
            return;
        }
        const auto* roleManager = sdk::getSystem<SDK::USPRoleManagerSystem>();
        const SDK::AActor* character =
            roleManager ? roleManager->Ca_GetCurrentCharacter() : nullptr;
        if (!character)
        {
            m_pending.reset();
            notify::push(notify::Type::warning, "Loot Teleport: no player character");
            return;
        }

        m_names->update();
        const std::shared_ptr<const esp::Names> names = m_names->names();
        if (!names || names->worldPoints().empty())
        {
            const esp::NameLoader::State state = m_names->state();
            if (state != esp::NameLoader::State::ready && state != esp::NameLoader::State::failed)
                return;
            m_pending.reset();
            notify::push(notify::Type::error,
                         "Loot Teleport: the game's collectable locations are not available");
            return;
        }
        teleportToNearest(
            *std::exchange(m_pending, std::nullopt), *names, character->K2_GetActorLocation());
    }

    void LootTeleport::teleportToNearest(esp::ObjectCategory category, const esp::Names& names,
                                         const SDK::FVector& player)
    {
        const auto* resetPoints = sdk::getSystem<SDK::USPResetPointSystem>();
        const std::int64_t mapId = resetPoints ? resetPoints->MapID : 0;
        const std::int64_t map = esp::mapOf(mapId);
        skipCollected(names);

        const esp::WorldPoint* nearest = nullptr;
        double nearestDistance = std::numeric_limits<double>::max();
        std::size_t onMap = 0;
        std::size_t inCategory = 0;
        std::size_t remaining = 0;
        for (const esp::WorldPoint& point : names.worldPoints())
        {
            if (point.mapId != map) continue;
            ++onMap;
            const esp::CollectionLabel* label = names.collection(point.collection);
            if (!label || label->category != category) continue;
            ++inCategory;
            if (m_visited.contains(point.id)) continue;
            ++remaining;
            const double distance = (point.location - player).Magnitude();
            if (distance >= nearestDistance) continue;
            nearest = &point;
            nearestDistance = distance;
        }
        if (std::exchange(m_loggedMap, mapId) != mapId)
        {
            LOG_INFO("Loot Teleport: map {} has {} of {} world points",
                     mapId,
                     onMap,
                     names.worldPoints().size());
        }
        if (!nearest)
        {
            notify::push(notify::Type::warning,
                         inCategory ? "Loot Teleport: all of these on this map were visited"
                                    : "Loot Teleport: none of these on this map");
            return;
        }

        const std::string& name = names.collection(nearest->collection)->label;
        LOG_INFO("Loot Teleport: {} point {} at ({:.0f}, {:.0f}, {:.0f}), {:.0f} m",
                 name,
                 nearest->id,
                 nearest->location.X,
                 nearest->location.Y,
                 nearest->location.Z,
                 nearestDistance / centimetersPerMeter);
        m_teleport.teleportTo(nearest->location + arrivalOffset, name);
        m_visited.insert(nearest->id);
        m_visitedCount = m_visited.size();
        notify::push(notify::Type::info,
                     std::format("{}: {:.0f} m, {} more on this map",
                                 name,
                                 nearestDistance / centimetersPerMeter,
                                 remaining - 1));
    }

    // Only objects that are streamed in can be checked; the rest are known by visits alone.
    void LootTeleport::skipCollected(const esp::Names& names)
    {
        const auto* manager = sdk::getSystem<SDK::UInteractingObjectManager>();
        if (!manager) return;
        for (const auto& object : manager->InteractingObjectInfoMap)
        {
            const SDK::AInteractingActor* actor = object.Value().InteractingObjectActor;
            if (!actor || !actor->Class || !names.isCollected(*actor)) continue;
            const esp::Names::Bound bound = names.bind(actor->Class->GetName(),
                                                       actor->InteractingObjectTypeID,
                                                       actor->K2_GetActorLocation());
            if (bound.point) m_visited.insert(bound.point->id);
        }
    }

} // namespace cheat::features
