#include "pch.h"

#include "core/ui/overlay.h"

#include "core/feature/feature_manager.h"
#include "core/settings.h"
#include "core/ui/menu.h"
#include "core/ui/notify.h"
#include "core/ui/overlay_layout.h"
#include "core/ui/theme.h"
#include "core/ui/widgets.h"

#include <fonts/IconsFontAwesome6.h>
#include <cmath>

namespace core::ui::overlay
{
    namespace
    {
        constexpr float radius = 10.0f;
        std::atomic<bool> g_editing{false};
        Positions g_draft;
        ImVec2 g_grip{};
        std::string g_profile;
        ImRect g_bannerBounds;
        int g_bannerFrame = -1;

        struct Row
        {
            const char* icon;
            std::string text;
        };

        void status(Layout& layout, ImDrawList& list, ImVec2 available, float size)
        {
            if (available.x < size * 11.0f || available.y < size * 5.0f) return;
            std::vector<Row> rows;
            for (const auto& feature : features::all())
            {
                const auto& info = feature->info();
                if (!info.toggleable || !feature->isEnabled()) continue;
                const auto& sections = features::sections();
                const auto it = std::ranges::find(sections, info.section, &features::Section::id);
                rows.push_back({it == sections.end() ? ICON_FA_CIRCLE_CHECK : it->icon,
                                feature->statusText()});
            }
            if (rows.empty() && layout.editing)
                rows.push_back({ICON_FA_LAYER_GROUP, "已启用功能"});
            if (rows.empty()) return;

            const float pad = std::round(size * 0.85f);
            const float rowHeight = size + 9.0f;
            const float header = size + 26.0f;
            const float labelX = pad + size + 11.0f;
            const auto capacity =
                static_cast<std::size_t>((available.y - header - pad) / rowHeight);
            if (!capacity) return;
            const bool overflow = rows.size() > capacity;
            const auto visible = overflow ? capacity - 1 : rows.size();
            const auto count = std::to_string(rows.size());
            ImGui::PushFont(nullptr, size);
            float width = size * 11.0f;
            for (std::size_t i = 0; i < visible; ++i)
                width = ImMax(width, labelX + ImGui::CalcTextSize(rows[i].text.c_str()).x + pad);
            width = ImMin(width, available.x);
            const float height =
                header + pad + rowHeight * static_cast<float>(ImMin(capacity, rows.size()));
            const ImVec2 pos = layout.place(layout.positions.active, {width, height});
            const ImVec2 end = pos + ImVec2(width, height);
            panel(list, pos, end);
            const float centerY = pos.y + header * 0.5f;
            list.AddText(
                {pos.x + pad, centerY - size * 0.5f}, theme::accentHovered, ICON_FA_LAYER_GROUP);
            ImGui::PushFont(theme::headingFont, size);
            list.AddText({pos.x + labelX, centerY - size * 0.5f}, theme::text, "已启用");
            const float countWidth =
                ImMax(size + 10.0f, ImGui::CalcTextSize(count.c_str()).x + 14.0f);
            const float right = end.x - pad;
            list.AddRectFilled({right - countWidth, centerY - size * 0.5f - 3},
                               {right, centerY + size * 0.5f + 3},
                               theme::withAlpha(theme::accent, 0.23f),
                               size);
            list.AddText({right - (countWidth + ImGui::CalcTextSize(count.c_str()).x) * 0.5f,
                          centerY - size * 0.5f},
                         theme::text,
                         count.c_str());
            ImGui::PopFont();
            list.AddLine({pos.x + pad, pos.y + header}, {right, pos.y + header}, theme::border);
            float y = pos.y + header + pad * 0.5f + (rowHeight - size) * 0.5f;
            for (std::size_t i = 0; i < visible; ++i)
            {
                const auto& row = rows[i];
                const float iconWidth = ImGui::CalcTextSize(row.icon).x;
                list.AddText(
                    {pos.x + pad + (size - iconWidth) * 0.5f, y}, theme::textDisabled, row.icon);
                const ImVec2 start{pos.x + labelX, y};
                ImGui::RenderTextEllipsis(
                    &list, start, {right, y + size}, right, row.text.c_str(), nullptr, nullptr);
                y += rowHeight;
            }
            if (overflow)
                list.AddText({pos.x + labelX, y},
                             theme::textMuted,
                             std::format("还有 {} 个", rows.size() - visible).c_str());
            ImGui::PopFont();
        }

        float fps(Layout& layout, ImDrawList& list, float size)
        {
            const std::string value = std::format("{:.0f}", ImGui::GetIO().Framerate);
            const float big = size + 5.0f;
            const float label = ImMax(12.0f, size - 3.0f);
            ImGui::PushFont(theme::headingFont, big);
            const float number = ImGui::CalcTextSize(value.c_str()).x;
            const float slot = ImMax(number, ImGui::CalcTextSize("888").x);
            const float width = size + slot + 2.0f * label + 48.0f;
            const float height = big + 18.0f;
            const ImVec2 pos = layout.place(layout.positions.fps, {width, height});
            panel(list, pos, pos + ImVec2(width, height));
            const float right = pos.x + size + 26.0f + slot;
            list.AddText({right - number, pos.y + 9}, theme::text, value.c_str());
            ImGui::PopFont();
            ImGui::PushFont(nullptr, size);
            list.AddText({pos.x + 13, pos.y + (height - size) * 0.5f},
                         theme::accentHovered,
                         ICON_FA_GAUGE_HIGH);
            ImGui::PopFont();
            ImGui::PushFont(nullptr, label);
            list.AddText({right + 7, pos.y + (height - label) * 0.5f + 1}, theme::textMuted, "FPS");
            ImGui::PopFont();
            return width;
        }
        constexpr ImGuiWindowFlags editorFlags =
            ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
            ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollWithMouse |
            ImGuiWindowFlags_NoNav;

        void editPanels(Layout& layout)
        {
            auto& list = *ImGui::GetWindowDrawList();
            for (int i = 0; i < layout.count; ++i)
            {
                const auto& rect = layout.panels[i];
                ImGui::SetCursorScreenPos(rect.Min);
                ImGui::PushID(i);
                ImGui::InvisibleButton("##drag", rect.GetSize());
                ImGui::PopID();
                const bool active = ImGui::IsItemActive();
                const bool hover = ImGui::IsItemHovered();
                list.AddRect(rect.Min - ImVec2(2, 2),
                             rect.Max + ImVec2(2, 2),
                             active || hover ? theme::accentHovered
                                             : theme::withAlpha(theme::text, 0.38f),
                             radius + 2,
                             active ? 2.0f : 1.0f);
                if (active || hover) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
                if (ImGui::IsItemActivated()) g_grip = ImGui::GetMousePos() - rect.Min;
                if (!active || !ImGui::IsMouseDragging(0) || !ImGui::IsMousePosValid()) continue;
                const auto travel = layout.bounds.GetSize() - rect.GetSize();
                const auto delta = ImGui::GetMousePos() - g_grip - layout.bounds.Min;
                auto& anchor = *layout.anchors[i];
                anchor = {fraction(delta.x, travel.x, anchor[0]),
                          fraction(delta.y, travel.y, anchor[1])};
                if (anchor[0] == 0.5f)
                    list.AddLine({layout.bounds.GetCenter().x, layout.bounds.Min.y},
                                 {layout.bounds.GetCenter().x, layout.bounds.Max.y},
                                 theme::accentHovered);
                if (anchor[1] == 0.5f)
                    list.AddLine({layout.bounds.Min.x, layout.bounds.GetCenter().y},
                                 {layout.bounds.Max.x, layout.bounds.GetCenter().y},
                                 theme::accentHovered);
            }
            g_draft = layout.positions;
        }

        void toolbar(const Layout& layout)
        {
            if (ImGui::IsKeyPressed(ImGuiKey_Escape, false))
            {
                g_editing = false;
                return;
            }
            const ImVec2 center = layout.bounds.GetCenter();
            ImVec2 origin{center.x, layout.bounds.Min.y};
            for (float y : {layout.bounds.Min.y, layout.bounds.Max.y - 90, center.y - 45})
            {
                const ImRect strip({center.x - 170, y}, {center.x + 170, y + 90});
                bool clear = true;
                for (int i = 0; i < layout.count; ++i)
                    if (strip.Overlaps(layout.panels[i])) clear = false;
                if (clear)
                {
                    origin.y = y;
                    break;
                }
            }
            ImGui::SetNextWindowPos(origin, ImGuiCond_Always, {0.5f, 0});
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {16, 12});
            if (ImGui::Begin(
                    "##layout-tools", nullptr, editorFlags | ImGuiWindowFlags_AlwaysAutoResize))
            {
                ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(theme::textMuted),
                                   ICON_FA_ARROWS_UP_DOWN_LEFT_RIGHT "   拖动面板以移动");
                if (ImGui::Button(ICON_FA_ROTATE_LEFT "  重置")) g_draft = {};
                ImGui::SameLine();
                if (ImGui::Button("取消")) g_editing = false;
                ImGui::SameLine();
                if (accentButton(ICON_FA_LOCK "  保存并锁定"))
                {
                    settings::setOverlayPositions(g_draft);
                    g_editing = false;
                }
            }
            ImGui::End();
            ImGui::PopStyleVar();
        }
    } // namespace

    bool editing()
    {
        return g_editing.load();
    }

    void edit()
    {
        g_draft = settings::overlayPositions();
        g_profile = config::activeProfile();
        g_editing = true;
    }

    void panel(ImDrawList& draw, ImVec2 min, ImVec2 max, float alpha)
    {
        draw.AddRectFilled(min + ImVec2(0, 3),
                           max + ImVec2(0, 4),
                           theme::withAlpha(IM_COL32_BLACK, alpha * 0.24f),
                           radius);
        draw.AddRectFilled(min, max, theme::withAlpha(theme::sidebarBg, alpha * 0.95f), radius);
        draw.AddRect(min, max, theme::withAlpha(theme::border, alpha), radius);
    }

    void draw()
    {
        if (editing() && (!menu::isOpen() || config::activeProfile() != g_profile))
            g_editing = false;
        const bool editor = editing();
        const auto* viewport = ImGui::GetMainViewport();
        const float size = settings::overlayTextSize();
        const float margin = settings::overlayMargin();
        const ImVec2 available = viewport->WorkSize - ImVec2(margin, margin) * 2.0f;
        if (available.x < 1 || available.y < 1) return;
        const ImVec2 pos = viewport->WorkPos + ImVec2(margin, margin);
        Layout layout{
            {pos, pos + available}, editor ? g_draft : settings::overlayPositions(), editor};
        // Feature overlays draw before this pass. Only reserve a banner while it is visible.
        if (!editor && g_bannerFrame == ImGui::GetFrameCount())
            layout.panels[layout.count++] = g_bannerBounds;
        if (editor)
        {
            ImGui::SetNextWindowPos(viewport->WorkPos);
            ImGui::SetNextWindowSize(viewport->WorkSize);
            ImGui::SetNextWindowBgAlpha(0.42f);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0, 0});
            ImGui::Begin(
                "##overlay-layout", nullptr, editorFlags | ImGuiWindowFlags_NoBringToFrontOnFocus);
            ImGui::PopStyleVar();
        }
        auto& list = editor ? *ImGui::GetWindowDrawList() : *ImGui::GetBackgroundDrawList();
        constexpr float gap = 12.0f;
        ImVec2 left = available;
        ImVec2 right = available;
        if ((editor || settings::showFpsOverlay()) && available.x >= size * 8 + 32 &&
            available.y >= size + 23)
        {
            left.x -= fps(layout, list, size) + gap;
            right.y -= size + 23.0f + gap;
        }
        const bool showList = editor || settings::showStatusOverlay();
        const float minList = size * 11.0f;
        if (showList && right.x >= minList + gap + settings::notificationTextSize() * 11.0f)
            right.x -= minList + gap;
        const ImVec2 toasts = notify::draw(layout, right);
        if (toasts.x > 0)
        {
            const float beside = available.x - toasts.x - gap;
            if (beside >= minList)
                left.x = ImMin(left.x, beside);
            else
                left.y -= toasts.y + gap;
        }
        if (showList) status(layout, list, left, size);
        if (editor)
        {
            editPanels(layout);
            ImGui::End();
            toolbar(layout);
        }
    }

    void banner(const char* text, float relativeY, float size)
    {
        if (editing()) return;
        const auto* viewport = ImGui::GetMainViewport();
        const float margin = settings::overlayMargin();
        const ImVec2 pad{18, 10};
        const float width = viewport->WorkSize.x - 2 * (margin + pad.x);
        const float height = viewport->WorkSize.y - 2 * (margin + pad.y);
        if (width < 64 || height < 12) return;
        ImGui::PushFont(theme::headingFont, size);
        ImVec2 extent = ImGui::CalcTextSize(text);
        if (extent.x > width || extent.y > height)
        {
            ImGui::PopFont();
            size = std::floor(size * ImMin(width / extent.x, height / extent.y));
            ImGui::PushFont(theme::headingFont, size);
            extent = ImGui::CalcTextSize(text);
        }
        const ImVec2 pos{
            viewport->GetWorkCenter().x - extent.x * 0.5f,
            viewport->WorkPos.y + pad.y +
                ImClamp(viewport->WorkSize.y * relativeY, margin, margin + height - extent.y)};
        auto& list =
            menu::isOpen() ? *ImGui::GetBackgroundDrawList() : *ImGui::GetForegroundDrawList();
        g_bannerBounds = ImRect(pos - pad, pos + extent + pad);
        g_bannerFrame = ImGui::GetFrameCount();
        panel(list, g_bannerBounds.Min, g_bannerBounds.Max);
        list.AddText(pos, theme::text, text);
        ImGui::PopFont();
    }
} // namespace core::ui::overlay
