#include "pch.h"

#include "cheat/features/movement/teleport_route.h"

#include "cheat/features/register.h"
#include "core/ui/notify.h"

#include <fonts/IconsFontAwesome6.h>

namespace cheat::features
{

    TeleportRoute::TeleportRoute(Teleport& teleport)
        : Feature({
              .id = "teleport_route",
              .name = "传送路线",
              .section = sections::teleport,
              .configSection = sections::movement,
              .description =
                  "按顺序访问已保存的站点。战斗会暂停路线，编辑站点会结束路线。",
          })
        , m_teleport(teleport)
    {
    }

    void TeleportRoute::drawMenu()
    {
        core::ui::sliderFloat("每站停留", m_wait, 1.0f, 60.0f, "%.0f s");
        core::ui::toggle("循环", m_loop);
        if (core::ui::actionButton(ICON_FA_FORWARD_STEP "  下一站", m_nextKey)) postStep(1);
        if (core::ui::actionButton(ICON_FA_BACKWARD_STEP "  上一站", m_previousKey))
            postStep(-1);
    }

    void TeleportRoute::onEnable()
    {
        m_profile = core::config::activeProfile();
        m_stops = m_teleport.stopsOnCurrentMap();
        m_stop = -1;
        m_leaveAt = {};
        m_travelling = false;
    }

    void TeleportRoute::onTick(float)
    {
        if (core::config::changedOnDisk())
        {
            setEnabled(false);
            return;
        }
        if (m_teleport.isTravelling())
        {
            m_travelling = true;
            return;
        }
        const auto now = Clock::now();
        if (std::exchange(m_travelling, false))
            m_leaveAt =
                now + std::chrono::duration_cast<Clock::duration>(
                          std::chrono::duration<float>(std::clamp(m_wait.get(), 1.0f, 60.0f)));
        if (now < m_leaveAt) return;

        auto* roleManager = sdk::getSystem<SDK::USPRoleManagerSystem>();
        if (!roleManager || roleManager->IsInFight()) return;
        if (!step(1)) setEnabled(false);
    }

    void TeleportRoute::postStep(int direction)
    {
        core::features::post([this, direction] { step(direction); });
    }

    bool TeleportRoute::step(int direction)
    {
        if (m_teleport.isTravelling()) return true;
        if (core::config::changedOnDisk()) return false;
        const auto profile = core::config::activeProfile();
        const auto stops = m_teleport.stopsOnCurrentMap();
        if (m_profile != profile || m_stops != stops)
        {
            m_stop = -1;
            m_profile = profile;
            m_stops = stops;
            if (isEnabled())
            {
                core::ui::notify::push(core::ui::notify::Type::warning,
                                       "路线已改变，请重新开始以使用新站点。");
                setEnabled(false);
                return false;
            }
        }
        const auto count = static_cast<std::ptrdiff_t>(stops.size());
        if (count == 0)
        {
            core::ui::notify::push(core::ui::notify::Type::warning,
                                   "传送路线：此地图没有已保存的位置");
            return false;
        }

        std::ptrdiff_t next = m_stop < 0 && direction < 0 ? count - 1 : m_stop + direction;
        if (next >= count || next < 0)
        {
            if (!m_loop)
            {
                core::ui::notify::push(core::ui::notify::Type::info,
                                       "传送路线：到达路线终点");
                return false;
            }
            next = next < 0 ? count - 1 : 0;
        }
        m_stop = next;

        const SavedPosition& stop = stops[static_cast<std::size_t>(next)];
        m_teleport.teleportTo({stop.location[0], stop.location[1], stop.location[2]}, stop.name);
        return true;
    }

} // namespace cheat::features
