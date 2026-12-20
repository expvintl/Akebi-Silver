#include "pch.h"

#include "cheat/features/visual/uid_text.h"
#include "cheat/features/register.h"
#include "cheat/features/umg.h"
#include "sdk/hooks.h"

#include <misc/cpp/imgui_stdlib.h>
#include <optional>

namespace cheat::features
{
    namespace
    {
        bool setDisplay(SDK::USPTextBlock& label, const std::wstring& value)
        {
            // Avoid running the player-info Blueprint when changing a single label.
            auto* convert = sdk::hooks::findFunction<SDK::UKismetTextLibrary>("KismetTextLibrary",
                                                                              "Conv_StringToText");
            auto* setter = sdk::hooks::findFunction<SDK::USPTextBlock>("SPTextBlock", "SetText");
            if (!convert || !setter || !convert->ExecFunction || !setter->ExecFunction ||
                !(static_cast<unsigned>(convert->FunctionFlags) &
                  static_cast<unsigned>(SDK::EFunctionFlags::Native)) ||
                !(static_cast<unsigned>(setter->FunctionFlags) &
                  static_cast<unsigned>(SDK::EFunctionFlags::Native)) ||
                !SDK::UKismetTextLibrary::GetDefaultObj() ||
                convert->Size != sizeof(SDK::FString) + sizeof(SDK::FText) ||
                setter->Size != sizeof(SDK::FText))
                return false;
            const auto text =
                SDK::UKismetTextLibrary::Conv_StringToText(SDK::FString(value.c_str()));
            if (!text.TextData) return false;
            label.SetText(text);
            return true;
        }
    } // namespace

    UidText::UidText()
        : Feature({.id = "uid_text",
                   .name = "自定义 UID 文本",
                   .section = sections::visual,
                   .description = "仅修改 HUD 显示的文本。清空可恢复原 UID。"})
    {
    }

    void UidText::drawMenu()
    {
        auto text = m_text.get();
        const float clearWidth =
            ImGui::CalcTextSize("清空").x + 2 * ImGui::GetStyle().FramePadding.x;
        ImGui::SetNextItemWidth(-clearWidth - ImGui::GetStyle().ItemSpacing.x);
        if (ImGui::InputTextWithHint("##uid", "自定义文本", &text)) m_text.set(text);
        ImGui::SameLine();
        ImGui::BeginDisabled(text.empty());
        if (ImGui::Button("清空")) m_text.set({});
        ImGui::EndDisabled();
        if (text.empty() || !isEnabled()) return;
        switch (m_status.load())
        {
        case Status::failed:
            ImGui::TextDisabled("UID 不可用，重试中...");
            break;
        case Status::invalid:
            ImGui::TextDisabled("有效文本最多 1023 个 UTF-16 码元。");
            break;
        case Status::waiting:
            ImGui::TextDisabled("等待 HUD 中...");
            break;
        default:
            break;
        }
    }

    void UidText::restore(Display& display)
    {
        auto* widget = display.widget.get();
        auto* label = display.label.get();
        if (widget && label && widget->Txt_UIDContent == label && !display.applied.empty() &&
            umg::readText(label->Text) == display.applied)
            setDisplay(*label, display.original);
        display.applied.clear();
        display.original.clear();
    }

    void UidText::onDisable()
    {
        reset();
    }

    void UidText::reset()
    {
        for (auto& display : m_displays)
            restore(display);
        m_displays.clear();
        m_scan = {};
        m_next = {};
        m_status = Status::idle;
        m_wanted.clear();
        m_source.clear();
    }

    void UidText::onTick(float)
    {
        const auto now = std::chrono::steady_clock::now();
        if (now < m_next) return;
        m_next = now + std::chrono::milliseconds(250);
        const auto text = m_text.get();
        if (text != m_source)
        {
            if (text.empty()) return reset();
            const int length =
                MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.c_str(), -1, nullptr, 0);
            if (text.find('\0') != std::string::npos || length <= 1 || length > 1024)
            {
                reset();
                m_source = text;
                m_status = Status::invalid;
                return;
            }
            m_source = text;
            m_wanted.resize(length);
            MultiByteToWideChar(
                CP_UTF8, MB_ERR_INVALID_CHARS, text.c_str(), -1, m_wanted.data(), length);
            m_wanted.pop_back();
            // Keep each original across edits so replacing the text never flashes the real UID.
            for (auto& display : m_displays)
                display.retryAfter = {};
        }
        if (m_wanted.empty()) return;
        const auto& wanted = m_wanted;
        if (now >= m_scan)
        {
            m_scan = now + std::chrono::seconds(2);
            std::erase_if(m_displays, [](const Display& item) { return !item.widget; });
            for (const auto& weak : umg::findWidgets<Widget>())
            {
                auto* widget = weak.get();
                if (!widget || std::ranges::any_of(m_displays,
                                                   [widget](const Display& item)
                                                   { return item.widget == widget; }))
                    continue;
                m_displays.push_back({weak});
            }
        }
        bool active = false;
        bool failed = false;
        for (auto& display : m_displays)
        {
            auto* widget = display.widget.get();
            auto* label = widget ? widget->Txt_UIDContent : nullptr;
            if (!sdk::cast<SDK::USPTextBlock>(label) || label->IsDefaultObject() ||
                !umg::isShown(label))
                continue;
            if (!(display.label == label))
            {
                display.label = label;
                display.original.clear();
                display.applied.clear();
                display.retryAfter = {};
            }
            const auto current = umg::readText(label->Text);
            if (!current)
            {
                failed = true;
                continue;
            }
            if (*current == wanted)
            {
                active = true;
                continue;
            }
            if (now < display.retryAfter)
            {
                failed = true;
                continue;
            }
            if (*current != display.applied) display.original = *current;
            if (!setDisplay(*label, wanted) || display.label.get() != label ||
                umg::readText(label->Text) != wanted)
            {
                display.retryAfter = now + std::chrono::seconds(2);
                LOG_WARNING("Custom UID Text: label update could not be verified");
                failed = true;
                continue;
            }
            display.retryAfter = {};
            if (display.applied.empty()) LOG_INFO("Custom UID Text: label change verified");
            display.applied = wanted;
            active = true;
        }
        m_status = active ? Status::active : (failed ? Status::failed : Status::waiting);
    }
} // namespace cheat::features
