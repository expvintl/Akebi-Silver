#include "pch.h"

#include "cheat/features/world/auto_skip_cutscene.h"

#include "cheat/features/register.h"

namespace cheat::features
{
    namespace
    {

        constexpr std::chrono::seconds scanInterval{1};
        constexpr std::chrono::milliseconds pressInterval{400};

    } // namespace

    AutoSkipCutscene::AutoSkipCutscene()
        : Feature({
              .id = "auto_skip_cutscene",
              .name = "自动跳过剧情",
              .section = sections::world,
              .description = "跳过剧情片段并确认摘要。",
          })
    {
    }

    void AutoSkipCutscene::onTick(float)
    {
        const auto now = Clock::now();
        if (now >= m_nextScan)
        {
            m_skipButtons = umg::findWidgets<SDK::UUMG_Common_Btn_Skip_C>();
            m_popups = umg::findWidgets<SDK::UUMG_Scenario_Description_C>();
            m_cinematics = umg::findWidgets<SDK::UUMG_Scenario_DialogueB_C>();
            m_nextScan = now + scanInterval;
        }
        if (now < m_nextPress) return;
        m_nextPress = now + pressInterval;

        // One press per pass: each press changes which of these is on screen.
        if (!confirmPopup() && !pressSkip()) revealSkip();
    }

    void AutoSkipCutscene::onDisable()
    {
        m_skipButtons.clear();
        m_popups.clear();
        m_cinematics.clear();
        m_nextScan = {};
        m_loggedSkip = false;
        m_loggedConfirm = false;
    }

    bool AutoSkipCutscene::confirmPopup()
    {
        for (const auto& weak : m_popups)
        {
            const SDK::UUMG_Scenario_Description_C* popup = weak.get();
            SDK::UUMG_Common_Btn_Primary_Dark_C* confirm = popup ? popup->Btn_Skip_New : nullptr;
            if (!confirm || !umg::isShown(confirm)) continue;

            if (!std::exchange(m_loggedConfirm, true))
                LOG_INFO("Auto Skip Story: confirm runs {}",
                         umg::describe(confirm->ButtonClickedEvent));
            if (umg::fire(confirm->ButtonClickedEvent) == 0 && confirm->Btn_ClickArea)
                umg::fire(confirm->Btn_ClickArea->OnClicked);
            return true;
        }
        return false;
    }

    bool AutoSkipCutscene::pressSkip()
    {
        for (const auto& weak : m_skipButtons)
        {
            const SDK::UUMG_Common_Btn_Skip_C* skip = weak.get();
            SDK::USPButton* button = skip ? skip->Btn_Skip : nullptr;
            if (!umg::isClickable(button)) continue;

            if (!std::exchange(m_loggedSkip, true))
                LOG_INFO("Auto Skip Story: skip runs {}", umg::describe(button->OnClicked));
            umg::fire(button->OnClicked);
            return true;
        }
        return false;
    }

    // Cinematic dialogue keeps Skip hidden until the screen is clicked.
    void AutoSkipCutscene::revealSkip()
    {
        for (const auto& weak : m_cinematics)
        {
            const SDK::UUMG_Scenario_DialogueB_C* cinematic = weak.get();
            SDK::UButton* reveal = cinematic ? cinematic->VisibilitySkip_Button : nullptr;
            if (umg::isClickable(reveal)) umg::fire(reveal->OnClicked);
        }
    }

} // namespace cheat::features
