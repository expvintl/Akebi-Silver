#include "pch.h"

#include "cheat/features/world/auto_skip_dialogue.h"

#include "cheat/features/register.h"

namespace cheat::features
{
    namespace
    {

        constexpr std::chrono::seconds scanInterval{1};

    } // namespace

    AutoSkipDialogue::AutoSkipDialogue()
        : Feature({
              .id = "auto_skip_dialogue",
              .name = "自动跳过对话",
              .section = sections::world,
              .description = "推进对话，遇到选项时停止。",
          })
    {
    }

    void AutoSkipDialogue::drawMenu()
    {
        core::ui::sliderFloat("间隔", m_interval, 0.05f, 1.0f, "%.2f s");
    }

    void AutoSkipDialogue::onTick(float)
    {
        const auto now = Clock::now();
        if (now >= m_nextScan)
        {
            m_dialogues = umg::findWidgets<SDK::UUMG_Scenario_Dialogue_C>();
            m_nextScan = now + scanInterval;
        }
        if (now < m_nextPress) return;
        m_nextPress = now + std::chrono::duration_cast<Clock::duration>(
                                std::chrono::duration<float>(m_interval.get()));

        for (const auto& weak : m_dialogues)
        {
            const SDK::UUMG_Scenario_Dialogue_C* dialogue = weak.get();
            SDK::UButton* next = dialogue ? dialogue->Next_Button : nullptr;
            if (!umg::isClickable(next)) continue;

            if (!std::exchange(m_logged, true))
                LOG_INFO("Auto Skip Dialogue: next line runs {}", umg::describe(next->OnClicked));
            umg::fire(next->OnClicked);
        }
    }

    void AutoSkipDialogue::onDisable()
    {
        m_dialogues.clear();
        m_nextScan = {};
        m_logged = false;
    }

} // namespace cheat::features
