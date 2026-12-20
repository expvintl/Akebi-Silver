#include "pch.h"

#include "core/ui/notify.h"

#include "core/settings.h"
#include "core/ui/overlay.h"
#include "core/ui/overlay_layout.h"
#include "core/ui/theme.h"

#include <fonts/IconsFontAwesome6.h>

namespace core::ui::notify
{
    namespace
    {

        using Clock = std::chrono::steady_clock;
        constexpr float fadeTime = 0.25f;
        constexpr std::size_t maxVisible = 6;

        struct Toast
        {
            Type type;
            std::string text;
            Clock::time_point created;
        };

        std::mutex g_mutex;
        std::vector<Toast> g_toasts;

        const char* iconFor(Type type)
        {
            switch (type)
            {
            case Type::success:
                return ICON_FA_CIRCLE_CHECK;
            case Type::warning:
                return ICON_FA_TRIANGLE_EXCLAMATION;
            case Type::error:
                return ICON_FA_CIRCLE_XMARK;
            default:
                return ICON_FA_CIRCLE_INFO;
            }
        }

        ImU32 colorFor(Type type)
        {
            switch (type)
            {
            case Type::success:
                return theme::success;
            case Type::warning:
                return theme::warning;
            case Type::error:
                return theme::accentHovered;
            default:
                return IM_COL32(123, 183, 255, 255);
            }
        }

    } // namespace

    void push(Type type, std::string text)
    {
        if (text.empty()) return;
        std::scoped_lock lock(g_mutex);
        const auto now = Clock::now();
        if (!g_toasts.empty() && g_toasts.back().type == type && g_toasts.back().text == text)
        {
            g_toasts.back().created = now;
            return;
        }
        g_toasts.push_back({type, std::move(text), now});
        if (g_toasts.size() > maxVisible) g_toasts.erase(g_toasts.begin());
    }

    ImVec2 draw(overlay::Layout& layout, ImVec2 available)
    {
        const bool enabled = settings::showNotifications();
        const float lifetime = settings::notificationDuration();
        const auto now = Clock::now();
        std::vector<Toast> toasts;
        {
            std::scoped_lock lock(g_mutex);
            if (!enabled) g_toasts.clear();
            std::erase_if(
                g_toasts,
                [&](const Toast& toast)
                { return now - toast.created >= std::chrono::duration<float>(lifetime); });
            toasts = g_toasts;
        }
        if (layout.editing) toasts = {{Type::info, "通知", now}};
        if (toasts.empty()) return {};

        const float fontSize = settings::notificationTextSize();
        const float width = ImMin(20.0f * fontSize, available.x);
        const float pad = 16.0f;
        const float iconSize = fontSize + 16.0f;
        const float labelOffset = pad + iconSize + 14.0f;
        const float wrap = width - labelOffset - pad;
        if (wrap < fontSize * 3.0f) return {};

        auto& list = layout.editing ? *ImGui::GetWindowDrawList() : *ImGui::GetForegroundDrawList();
        ImGui::PushFont(nullptr, fontSize);
        constexpr float gap = 10.0f;
        std::array<float, maxVisible> textHeights{};
        std::size_t visible = 0;
        float total = 0;
        for (auto it = toasts.rbegin(); it != toasts.rend(); ++it)
        {
            const float textHeight = ImGui::CalcTextSize(it->text.c_str(), nullptr, false, wrap).y;
            const float height = ImMax(textHeight, iconSize) + pad * 2.0f;
            const float space = available.y - total - (visible ? gap : 0.0f);
            if ((visible && height > space) || space < iconSize + pad) break;
            textHeights[visible++] = textHeight;
            total = available.y - space + ImMin(height, space);
        }
        if (!visible)
        {
            ImGui::PopFont();
            return {};
        }
        auto& anchor = layout.positions.notifications;
        const ImVec2 origin = layout.place(anchor, {width, total});
        const float left = origin.x;
        const bool down = anchor[1] < 0.5f;
        float cursor = down ? origin.y : origin.y + total;
        for (std::size_t i = 0; i < visible; ++i)
        {
            const auto it = toasts.rbegin() + i;
            const float age =
                layout.editing
                    ? lifetime * 0.25f
                    : ImMax(0.0f, std::chrono::duration<float>(now - it->created).count());
            const float alpha =
                ImMin(ImSaturate(age / fadeTime), ImSaturate((lifetime - age) / fadeTime));
            const float remaining = ImSaturate(1.0f - age / lifetime);
            const char* text = it->text.c_str();
            const float textHeight = textHeights[i];
            const float height = ImMin(total, ImMax(textHeight, iconSize) + pad * 2.0f);
            const float top = down ? cursor : cursor - height;
            const float bottom = top + height;
            const ImVec2 pos{left, top};
            const ImVec2 end{left + width, bottom};
            overlay::panel(list, pos, end, alpha);
            const ImU32 color = colorFor(it->type);
            const float centerY = (top + bottom) * 0.5f - 2.0f;
            const ImVec2 center{left + pad + iconSize * 0.5f, centerY};
            const char* icon = iconFor(it->type);
            list.AddCircleFilled(center, iconSize * 0.5f, theme::withAlpha(color, 0.15f * alpha));
            list.AddText(
                center - ImGui::CalcTextSize(icon) * 0.5f, theme::withAlpha(color, alpha), icon);
            const float textY = ImMax(top + 8.0f, centerY - textHeight * 0.5f);
            list.PushClipRect(pos, end - ImVec2(0, 10), true);
            list.AddText(ImGui::GetFont(),
                         ImGui::GetFontSize(),
                         {left + labelOffset, textY},
                         theme::withAlpha(theme::text, alpha),
                         text,
                         nullptr,
                         wrap);
            list.PopClipRect();
            const ImVec2 start{left + pad, bottom - 7};
            list.AddRectFilled(
                start, {end.x - pad, bottom - 4}, theme::withAlpha(theme::border, alpha), 2);
            list.AddRectFilled(start,
                               {start.x + (width - 2 * pad) * remaining, bottom - 4},
                               theme::withAlpha(color, alpha),
                               2);
            cursor = down ? bottom + gap : top - gap;
        }
        ImGui::PopFont();
        return {width, total};
    }

} // namespace core::ui::notify
