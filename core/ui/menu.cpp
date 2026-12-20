#include "pch.h"

#include "core/ui/menu.h"

#include "core/config/config.h"
#include "core/core.h"
#include "core/feature/feature_manager.h"
#include "core/input.h"
#include "core/settings.h"
#include "core/ui/overlay.h"
#include "core/ui/theme.h"
#include "core/ui/widgets.h"

#include <fonts/IconsFontAwesome6.h>

namespace core::ui::menu
{
    namespace
    {

        constexpr ImVec2 defaultSize{1080.0f, 744.0f};
        constexpr ImVec2 minimumSize{760.0f, 460.0f};
        constexpr float minPanelWidth = 360.0f;

        struct Layout
        {
            float sidebarWidth;
            float headerHeight;
            float footerHeight;
            float inset;
            float panelSpacing;

            explicit Layout(ImVec2 size)
                : sidebarWidth(size.x < 900.0f ? 204.0f : 228.0f)
                , headerHeight(size.y < 520.0f ? 68.0f : 76.0f)
                , footerHeight(size.y < 520.0f ? 50.0f : 60.0f)
                , inset(size.x < 900.0f ? 20.0f : 28.0f)
                , panelSpacing(size.y < 520.0f ? 12.0f : 16.0f)
            {
            }
        };

        std::atomic<bool> g_open{false};
        bool g_resetWindow = false;
        std::size_t g_section = 0;

        int enabledCount(const features::Section& section)
        {
            return static_cast<int>(std::ranges::count_if(
                features::all(),
                [&](const auto& feature)
                {
                    const FeatureInfo& info = feature->info();
                    return info.toggleable && info.section == section.id && feature->isEnabled();
                }));
        }

        void drawSidebar(const Layout& layout)
        {
            const float sidebarWidth = layout.sidebarWidth;
            const float headerHeight = layout.headerHeight;
            const float footerHeight = layout.footerHeight;
            const ImVec2 windowPos = ImGui::GetWindowPos();
            const float windowHeight = ImGui::GetWindowHeight();
            ImDrawList* drawList = ImGui::GetWindowDrawList();
            drawList->AddRectFilled(windowPos,
                                    {windowPos.x + sidebarWidth, windowPos.y + windowHeight},
                                    theme::sidebarBg,
                                    ImGui::GetStyle().WindowRounding,
                                    ImDrawFlags_RoundCornersLeft);
            drawList->AddLine({windowPos.x + sidebarWidth, windowPos.y},
                              {windowPos.x + sidebarWidth, windowPos.y + windowHeight},
                              theme::border);

            ImGui::PushStyleColor(ImGuiCol_ChildBg, IM_COL32(0, 0, 0, 0));
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {16.0f, 0.0f});
            ImGui::SetNextWindowScroll({0, 0});
            ImGui::BeginChild("##sidebar",
                              {sidebarWidth, 0.0f},
                              ImGuiChildFlags_AlwaysUseWindowPadding,
                              ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
            ImGui::PopStyleVar();
            ImGui::PopStyleColor();

            ImGui::PushFont(theme::headingFont, theme::logoFontSize);
            const float logoWidth =
                ImGui::CalcTextSize("AKEBI").x + 6.0f + ImGui::CalcTextSize("SILVER").x;
            ImGui::SetCursorPos({(sidebarWidth - logoWidth) * 0.5f,
                                 (headerHeight - ImGui::GetTextLineHeight()) * 0.5f});
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(theme::accentHovered), "AKEBI");
            ImGui::SameLine(0.0f, 6.0f);
            ImGui::TextUnformatted("SILVER");
            ImGui::PopFont();

            const auto& sections = features::sections();
            const float count = static_cast<float>(sections.size());
            // Only the tab list can scroll. Resizing never pushes the shortcut off-screen.
            const float height = ImGui::GetWindowHeight();
            // Give up extra padding before making the tab list scroll.
            constexpr float logoGap = 24.0f;
            constexpr float tabGap = 8.0f;
            const float space = height - headerHeight - footerHeight;
            const float rowHeight =
                ImClamp(ImFloor((space - logoGap - (count - 1) * tabGap) / count), 42.0f, 50.0f);
            const float tabsTop = headerHeight + ImClamp(space - count * rowHeight, 0.0f, logoGap);
            const float available = ImMax(1.0f, height - tabsTop - footerHeight);
            const float gap =
                ImClamp((available - count * rowHeight) / ImMax(1.0f, count - 1.0f), 0.0f, tabGap);
            ImGui::SetCursorPosY(tabsTop);
            if (count * rowHeight <= available) ImGui::SetNextWindowScroll({0, 0});
            ImGui::BeginChild(
                "##tabs", {0.0f, available}, ImGuiChildFlags_None, ImGuiWindowFlags_NoBackground);
            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {10.0f, gap});
            ImGui::PushFont(nullptr, 18.0f);
            for (std::size_t i = 0; i < sections.size(); ++i)
            {
                if (navButton(sections[i].icon,
                              sections[i].name.c_str(),
                              i == g_section,
                              false,
                              enabledCount(sections[i]),
                              rowHeight))
                    g_section = i;
            }

            ImGui::PopFont();
            ImGui::PopStyleVar();

            ImGui::EndChild();

            // Unloading is unavailable in the manually mapped build.
            // if (navButton(ICON_FA_POWER_OFF, "卸载", false, true)) requestUnload();
            const auto key = settings::menuKey();
            if (!key.empty() && height >= headerHeight + footerHeight)
            {
                const std::string hint =
                    std::format(ICON_FA_KEYBOARD "   {}   切换菜单", key.toString());
                const float hintWidth = ImGui::CalcTextSize(hint.c_str()).x;
                if (hintWidth < sidebarWidth - 16.0f)
                {
                    ImGui::SetCursorPos(
                        {(sidebarWidth - hintWidth) * 0.5f,
                         height - (footerHeight + ImGui::GetTextLineHeight()) * 0.5f});
                    ImGui::TextDisabled("%s", hint.c_str());
                }
            }
            ImGui::EndChild();
        }

        void drawFeaturePanel(Feature& feature, float width)
        {
            const FeatureInfo& info = feature.info();
            ImGui::PushID(&feature);
            if (beginPanel(info.name.c_str(),
                           width,
                           info.toggleable ? &feature.enabledField() : nullptr,
                           info.toggleable ? &feature.toggleKey() : nullptr,
                           info.description.c_str()))
                feature.drawMenu();
            endPanel();
            ImGui::PopID();
        }

        void drawContent(const Layout& layout)
        {
            const auto& section = features::sections()[g_section];
            const float headerHeight = layout.headerHeight;
            const float inset = layout.inset;
            const float panelSpacing = layout.panelSpacing;

            // Keep navigation and the current profile visible while scrolling a long tab.
            ImGui::PushStyleColor(ImGuiCol_ChildBg, IM_COL32(0, 0, 0, 0));
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0.0f, 0.0f});
            ImGui::BeginChild("##content",
                              {0.0f, 0.0f},
                              ImGuiChildFlags_None,
                              ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
            ImGui::PopStyleVar();

            const float width = ImGui::GetContentRegionAvail().x;
            ImGui::PushFont(theme::headingFont, theme::sectionFontSize);
            ImGui::SetCursorPos({inset, (headerHeight - ImGui::GetTextLineHeight()) * 0.5f});
            ImGui::TextUnformatted(section.name.c_str());
            ImGui::PopFont();

            const auto profile = config::activeProfile();
            const std::string label = std::format(ICON_FA_LAYER_GROUP "   {}", profile);
            const float buttonWidth =
                ImMin(width * 0.45f, ImGui::CalcTextSize(label.c_str()).x + 36.0f);
            constexpr float buttonHeight = 36.0f;
            ImGui::SetCursorPos(
                {width - inset - buttonWidth, (headerHeight - buttonHeight) * 0.5f});
            if (ImGui::Button(label.c_str(), {buttonWidth, buttonHeight}))
            {
                const auto& sections = features::sections();
                for (std::size_t i = 0; i < sections.size(); ++i)
                    if (sections[i].id == settings::sectionId) g_section = i;
            }
            ImGui::SetItemTooltip("管理方案 (%s)", profile.c_str());

            const ImVec2 headerEnd = ImGui::GetWindowPos() + ImVec2(0, headerHeight - 1.0f);
            ImGui::GetWindowDrawList()->AddLine(
                headerEnd + ImVec2(inset, 0), headerEnd + ImVec2(width - inset, 0), theme::border);
            ImGui::SetCursorPos({0, headerHeight});
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {inset, panelSpacing + 4.0f});
            ImGui::BeginChild(
                section.id.c_str(), {0.0f, 0.0f}, ImGuiChildFlags_AlwaysUseWindowPadding);
            ImGui::PopStyleVar();
            ImGui::PopStyleColor();

            const float available = ImGui::GetContentRegionAvail().x;
            const float startX = ImGui::GetCursorPosX();
            std::vector<Feature*> panels;
            for (const auto& feature : features::all())
            {
                if (feature->info().section == section.id) panels.push_back(feature.get());
            }

            const int columns =
                panels.size() > 1 && available >= minPanelWidth * 2.0f + panelSpacing ? 2 : 1;
            const float columnWidth = (available - panelSpacing * static_cast<float>(columns - 1)) /
                                      static_cast<float>(columns);
            const float startY = ImGui::GetCursorPosY();
            float columnY[2]{startY, startY};

            for (Feature* feature : panels)
            {
                const int column = columns == 2 && columnY[1] < columnY[0] ? 1 : 0;
                ImGui::SetCursorPos(
                    {startX + static_cast<float>(column) * (columnWidth + panelSpacing),
                     columnY[column]});
                drawFeaturePanel(*feature, columnWidth);
                columnY[column] += ImGui::GetItemRectSize().y + panelSpacing;
            }
            const float bottom = ImMax(columnY[0], columnY[1]) - panelSpacing;
            ImGui::SetCursorPos({startX, ImMax(startY, bottom)});
            ImGui::Dummy({0.0f, 0.0f});

            ImGui::EndChild();
            ImGui::EndChild();
        }

    } // namespace

    bool isOpen()
    {
        return g_open;
    }

    void setOpen(bool open)
    {
        if (g_open.exchange(open) != open) input::menuVisibilityChanged(open);
    }

    void toggle()
    {
        setOpen(!g_open);
    }

    void resetWindow()
    {
        g_resetWindow = true;
    }

    void draw()
    {
        if (!g_open || overlay::editing() || features::sections().empty()) return;
        g_section = ImMin(g_section, features::sections().size() - 1);

        const ImGuiViewport* viewport = ImGui::GetMainViewport();
        if (viewport->WorkSize.x <= 0 || viewport->WorkSize.y <= 0) return;
        const ImVec2 lower = viewport->WorkPos;
        const ImVec2 upper = lower + viewport->WorkSize;
        const ImVec2 minimum = ImMin(minimumSize, viewport->WorkSize);
        ImVec2 maximum = viewport->WorkSize;
        if (g_resetWindow)
        {
            const ImVec2 size = ImMin(defaultSize, maximum);
            ImGui::SetNextWindowSize(size);
            ImGui::SetNextWindowPos(viewport->GetWorkCenter() - size * 0.5f);
            g_resetWindow = false;
        }
        else if (const ImGuiWindow* window = ImGui::FindWindowByName("Silver Palace"))
        {
            // Recover a saved or dragged window after the game resolution changes.
            const ImVec2 size = ImClamp(window->SizeFull, minimum, maximum);
            const ImVec2 position = ImClamp(window->Pos, lower, ImMax(lower, upper - size));
            if (window->Pos.x != position.x || window->Pos.y != position.y)
                ImGui::SetNextWindowPos(position);
            maximum = ImMax(minimum, upper - position);
        }
        else
        {
            ImGui::SetNextWindowPos(
                viewport->GetWorkCenter(), ImGuiCond_FirstUseEver, {0.5f, 0.5f});
            ImGui::SetNextWindowSize(ImMin(defaultSize, maximum), ImGuiCond_FirstUseEver);
        }
        ImGui::SetNextWindowSizeConstraints(minimum, maximum);
        ImGui::SetNextWindowScroll({0, 0});

        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0.0f, 0.0f});
        const auto lockFlags =
            settings::menuLocked() ? ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize : 0;
        const bool visible =
            ImGui::Begin("Silver Palace",
                         nullptr,
                         lockFlags | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse |
                             ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
        ImGui::PopStyleVar();
        if (visible)
        {
            const Layout layout(ImGui::GetWindowSize());
            drawSidebar(layout);
            ImGui::SameLine(0.0f, 0.0f);
            drawContent(layout);
        }
        ImGui::End();
    }

} // namespace core::ui::menu
