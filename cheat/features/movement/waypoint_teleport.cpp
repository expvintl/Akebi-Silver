#include "pch.h"

#include "cheat/features/movement/waypoint_teleport.h"
#include "cheat/features/register.h"
#include "cheat/features/visual/esp_names.h"
#include "cheat/features/world/target_filters.h"
#include "core/ui/notify.h"

#include <cmath>

namespace cheat::features
{
    WaypointTeleport::WaypointTeleport(Teleport& teleport)
        : Feature(
              {.id = "waypoint_teleport",
               .name = "传送点传送",
               .section = sections::teleport,
               .description = "传送到此地图上已加载的快速旅行点。需手动激活。",
               .toggleable = false})
        , m_teleport(teleport)
    {
    }

    std::vector<WaypointTeleport::Point> WaypointTeleport::scan() const
    {
        std::vector<Point> points;
        const auto* roles = sdk::getSystem<SDK::USPRoleManagerSystem>();
        const auto* player = roles ? roles->Ca_GetCurrentCharacter() : nullptr;
        const auto* reset = sdk::getSystem<SDK::USPResetPointSystem>();
        const auto* objects = sdk::getSystem<SDK::UInteractingObjectManager>();
        if (!player || !reset || reset->MapID <= 0 || !objects) return points;
        const auto origin = player->K2_GetActorLocation();
        for (const auto& entry : objects->InteractingObjectInfoMap)
        {
            const auto& info = entry.Value();
            const auto* actor = info.InteractingObjectActor;
            if (!actor || !actor->Class) continue;
            // The ESP category also includes dungeon entrances, checkpoints and benches.
            if (!isWaypoint(info.InteractingObjectTypeID, actor->Class->GetName())) continue;
            const auto location = actor->K2_GetActorLocation();
            const double meters = (location - origin).Magnitude() / 100.0;
            if (!std::isfinite(meters) || location.Magnitude() < 1.0) continue;
            points.push_back({esp::mapOf(reset->MapID), entry.Key(), location, meters});
        }
        std::ranges::sort(points, {}, &Point::meters);
        return points;
    }

    void WaypointTeleport::drawMenu()
    {
        if (core::ui::actionButton("最近的传送点", m_nearest)) request({});
        if (ImGui::Button("列出传送点", {-FLT_MIN, 0.0f}))
            core::features::post(
                [this]
                {
                    auto points = scan();
                    if (points.empty())
                        core::ui::notify::push(core::ui::notify::Type::info,
                                               "附近没有已加载的传送点");
                    const std::scoped_lock lock(m_mutex);
                    m_points = std::move(points);
                });

        const std::scoped_lock lock(m_mutex);
        for (const auto& point : m_points)
        {
            ImGui::PushID(point.id);
            const auto label = std::format("传送点 {}   {:.0f} m", point.id, point.meters);
            if (ImGui::Selectable(label.c_str())) request(point);
            ImGui::PopID();
        }
    }

    void WaypointTeleport::request(std::optional<Point> selected)
    {
        core::features::post(
            [this, selected]
            {
                const auto points = scan();
                const auto found = std::ranges::find_if(
                    points,
                    [&](const Point& point)
                    {
                        return !selected ||
                               sameWaypoint(point.map,
                                            point.id,
                                            selected->map,
                                            selected->id,
                                            (point.location - selected->location).Magnitude());
                    });
                if (found == points.end())
                {
                    const std::scoped_lock lock(m_mutex);
                    m_points.clear();
                    throw std::runtime_error(selected ? "传送点已改变，请刷新列表。"
                                                      : "附近没有已加载的传送点");
                }
                m_teleport.teleportTo(found->location + SDK::FVector{0.0, 0.0, 100.0},
                                      std::format("传送点 {}", found->id));
            });
    }
} // namespace cheat::features
