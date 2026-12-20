#include "pch.h"

#include "cheat/features/visual/fps_unlock.h"

#include "cheat/features/register.h"

namespace cheat::features
{
    namespace
    {

        constexpr const wchar_t* capVariable = L"t.MaxFPS";
        constexpr int maxLimit = 480;

        float readCap()
        {
            return SDK::UKismetSystemLibrary::GetConsoleVariableFloatValue(
                SDK::FString(capVariable));
        }

        void writeCap(SDK::UWorld* world, float cap)
        {
            const std::wstring command = std::format(L"{} {:.0f}", capVariable, cap);
            SDK::UKismetSystemLibrary::ExecuteConsoleCommand(
                world, SDK::FString(command.c_str()), nullptr);
        }

    } // namespace

    FpsUnlock::FpsUnlock()
        : Feature({
              .id = "fps_unlock",
              .name = "帧率解锁",
              .section = sections::visual,
              .description = "设置帧率上限。垂直同步仍会限制帧率。",
          })
    {
    }

    void FpsUnlock::drawMenu()
    {
        core::ui::sliderInt("上限", m_limit, 0, maxLimit, m_limit == 0 ? "不限" : "%d FPS");
    }

    std::string FpsUnlock::statusText() const
    {
        const int limit = m_limit;
        return limit == 0 ? "帧率无限制" : std::format("FPS {}", limit);
    }

    void FpsUnlock::onTick(float)
    {
        SDK::UWorld* world = sdk::getWorld();
        if (!world) return;
        // A cutscene holds a cap of its own and puts back the one it found.
        const auto* scenarios = sdk::getSystem<SDK::UScenarioPlayerManager>();
        if (scenarios && scenarios->bHasSavedMaxFrameRate) return;

        const float wanted = static_cast<float>(m_limit.get());
        const float current = readCap();
        if (current == wanted) return;
        if (current != m_written) m_original = current;

        writeCap(world, wanted);
        m_written = wanted;
        LOG_INFO("FPS Unlock: cap {:.0f} -> {:.0f}, reads {:.0f}", current, wanted, readCap());
    }

    void FpsUnlock::onDisable()
    {
        SDK::UWorld* world = sdk::getWorld();
        if (world && m_original && readCap() == m_written) writeCap(world, *m_original);
        m_original.reset();
        m_written.reset();
    }

} // namespace cheat::features
