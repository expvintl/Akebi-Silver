#include "pch.h"

#include "cheat/features/world/time_of_day.h"

#include "cheat/features/register.h"

#include <array>

namespace cheat::features
{
    namespace
    {

        // The system's period is a P_GameTimeTable row ID, starting at Morning (1), and not
        // ESkyTimePeriod.
        constexpr std::array periods{"早晨", "正午", "黄昏", "夜晚", "深夜"};
        constexpr int firstPeriod = 1;
        // ESPTODWeatherType starting at Sunny (1).
        constexpr std::array weathers{"晴天", "下雨", "雨后", "有雾"};
        constexpr int firstWeather = 1;
        constexpr std::chrono::seconds applyInterval{1};

    } // namespace

    TimeOfDay::TimeOfDay()
        : Feature({
              .id = "time_of_day",
              .name = "时间",
              .section = sections::world,
              .description = "在脚本场景之外锁定时间和天气。",
          })
    {
    }

    void TimeOfDay::drawMenu()
    {
        core::ui::combo("时间", m_period, periods);
        core::ui::combo("天气", m_weather, weathers);
    }

    void TimeOfDay::onTick(float)
    {
        const auto now = std::chrono::steady_clock::now();
        if (now < m_nextApply) return;
        m_nextApply = now + applyInterval;

        auto* system = sdk::getSystem<SDK::USPTODSystem>();
        if (!system || system->bBattleTODActive) return;

        const Setting current{system->GetCurrentTimePeriod(),
                              static_cast<int>(system->GetCurrentWeather())};
        const int period = std::clamp(m_period.get(), 0, static_cast<int>(periods.size()) - 1);
        const Setting wanted{period + firstPeriod, m_weather + firstWeather};
        if (current == wanted) return;
        if (!m_original) m_original = current;

        const bool accepted = system->SetTOD(wanted.period, wanted.weather);
        if (std::exchange(m_logged, wanted) != wanted)
            LOG_INFO("Time of Day: period {} weather {} -> period {} weather {}: {}, now period "
                     "{} (sky {}) weather {}",
                     current.period,
                     current.weather,
                     wanted.period,
                     wanted.weather,
                     accepted ? "accepted" : "refused",
                     system->GetCurrentTimePeriod(),
                     static_cast<int>(system->GetSkyTimePeriod()),
                     static_cast<int>(system->GetCurrentWeather()));
    }

    void TimeOfDay::onDisable()
    {
        auto* system = sdk::getSystem<SDK::USPTODSystem>();
        if (system && m_original) system->SetTOD(m_original->period, m_original->weather);
        m_original.reset();
        m_logged.reset();
        m_nextApply = {};
    }

} // namespace cheat::features
