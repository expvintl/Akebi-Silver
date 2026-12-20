#include "pch.h"

#include "cheat/features/movement/marker_teleport.h"

#include "cheat/features/register.h"
#include "core/ui/notify.h"

#include <fonts/IconsFontAwesome6.h>

namespace cheat::features
{
    namespace
    {

        constexpr std::string_view stylePrefix = "UMG_NavigationTrack_";
        constexpr std::string_view questStyle = "Default";
        constexpr double unitsPerMeter = 100.0;

        std::string styleOf(const SDK::UWidget& node)
        {
            std::string name = node.Class->GetName();
            if (name.starts_with(stylePrefix)) name.erase(0, stylePrefix.size());
            if (name.ends_with("_C")) name.erase(name.size() - 2);
            return name;
        }

    } // namespace

    MarkerTeleport::MarkerTeleport(Teleport& teleport)
        : Feature({
              .id = "marker_teleport",
              .name = "标记传送",
              .section = sections::teleport,
              .configSection = sections::movement,
              .description = "跳到当前地图上可见的标记。",
              .toggleable = false,
          })
        , m_teleport(teleport)
    {
    }

    void MarkerTeleport::drawMenu()
    {
        if (core::ui::actionButton(ICON_FA_LOCATION_ARROW "  传送到追踪的任务",
                                   m_questKey))
            goToQuest();
        if (ImGui::Button(ICON_FA_ROTATE "  列出标记", {-FLT_MIN, 0.0f}))
            core::features::post([this] { refresh(); });

        const std::scoped_lock lock(m_mutex);
        for (std::size_t i = 0; i < m_markers.size(); ++i)
        {
            const Marker& marker = m_markers[i];
            ImGui::PushID(static_cast<int>(i));
            if (ImGui::Button(ICON_FA_LOCATION_ARROW))
                core::features::post(
                    [this, marker]
                    {
                        refresh();
                        const std::scoped_lock lock(m_mutex);
                        const auto it = std::ranges::find_if(
                            m_markers,
                            [&](const Marker& current)
                            {
                                return current.type == marker.type &&
                                       (current.location - marker.location).Magnitude() <
                                           unitsPerMeter;
                            });
                        if (it == m_markers.end())
                            throw std::runtime_error(
                                "标记已移动或消失，请重新选择。");
                        goTo(*it);
                    });
            ImGui::SameLine();
            ImGui::Text("%s  %.0f m", marker.type.c_str(), marker.meters);
            ImGui::PopID();
        }
    }

    void MarkerTeleport::refresh()
    {
        auto* roleManager = sdk::getSystem<SDK::USPRoleManagerSystem>();
        if (!roleManager || !roleManager->Ca_GetCurrentCharacter())
        {
            const std::scoped_lock lock(m_mutex);
            m_markers.clear();
            return;
        }
        const SDK::FVector player = roleManager->Qm_GetPlayerCharacterTransform().Translation;

        std::vector<Marker> markers;
        sdk::forEachInstance<SDK::UTrackBox>(
            [&](const SDK::UTrackBox& box)
            {
                for (int i = 0; i < box.Slots.Num(); ++i)
                {
                    const auto* slot = sdk::cast<SDK::UTrackBoxSlot>(box.Slots[i]);
                    if (!slot || !slot->Content || !slot->Content->IsVisible()) continue;
                    const SDK::FVector& at = slot->WorldLocation;
                    const double distance =
                        std::hypot(at.X - player.X, at.Y - player.Y, at.Z - player.Z);
                    if (!std::isfinite(distance)) continue;
                    markers.push_back({styleOf(*slot->Content), at, distance / unitsPerMeter});
                }
            });
        std::ranges::sort(markers, {}, &Marker::meters);
        LOG_INFO("Marker Teleport: {} markers", markers.size());
        for (const Marker& marker : markers)
            LOG_INFO("Marker Teleport: {} at {:.0f}, {:.0f}, {:.0f} ({:.0f} m)",
                     marker.type,
                     marker.location.X,
                     marker.location.Y,
                     marker.location.Z,
                     marker.meters);

        const std::scoped_lock lock(m_mutex);
        m_markers = std::move(markers);
    }

    void MarkerTeleport::goToQuest()
    {
        core::features::post(
            [this]
            {
                refresh();
                std::optional<Marker> quest;
                {
                    const std::scoped_lock lock(m_mutex);
                    const auto found = std::ranges::find_if(
                        m_markers, [](const Marker& marker) { return marker.type == questStyle; });
                    if (found != m_markers.end()) quest = *found;
                }
                if (quest)
                    goTo(*quest);
                else
                    core::ui::notify::push(core::ui::notify::Type::warning,
                                           "屏幕上没有追踪的任务标记");
            });
    }

    void MarkerTeleport::goTo(const Marker& marker)
    {
        m_teleport.teleportTo(marker.location, std::format("{} marker", marker.type));
    }

} // namespace cheat::features
