#include "pch.h"

#include "core/ui/theme.h"

#include "core/log.h"

#include <fonts/fa_solid_900.h>
#include <fonts/roboto_medium.h>

namespace core::ui::theme
{
    namespace
    {

        ImVec4 toVec4(ImU32 color)
        {
            return ImGui::ColorConvertU32ToFloat4(color);
        }

        // The UI is translated to Simplified Chinese, so a CJK face has to be merged into every
        // font. Windows 11 ships Microsoft YaHei (and fallbacks); nothing is copied with the DLL.
        std::string chineseFontPath()
        {
            char windows[MAX_PATH]{};
            const UINT length = GetWindowsDirectoryA(windows, MAX_PATH);
            if (!length || length >= MAX_PATH) return {};
            const std::string directory = std::string(windows) + "/Fonts/";
            for (const char* name : {"msyh.ttc", "msyh.ttf", "simhei.ttf", "simsun.ttc"})
            {
                const std::string path = directory + name;
                if (GetFileAttributesA(path.c_str()) != INVALID_FILE_ATTRIBUTES) return path;
            }
            return {};
        }

    } // namespace

    ImU32 withAlpha(ImU32 color, float alpha)
    {
        const auto a = static_cast<ImU32>(static_cast<float>((color >> IM_COL32_A_SHIFT) & 0xFF) *
                                          ImClamp(alpha, 0.0f, 1.0f));
        return (color & ~IM_COL32_A_MASK) | (a << IM_COL32_A_SHIFT);
    }

    ImU32 lerp(ImU32 from, ImU32 to, float t)
    {
        return ImGui::ColorConvertFloat4ToU32(
            ImLerp(toVec4(from), toVec4(to), ImClamp(t, 0.0f, 1.0f)));
    }

    void apply()
    {
        ImGuiStyle& style = ImGui::GetStyle();
        style = ImGuiStyle();

        style.FontSizeBase = baseFontSize;
        style.WindowPadding = {14.0f, 14.0f};
        style.FramePadding = {12.0f, 7.0f};
        style.ItemSpacing = {12.0f, 10.0f};
        style.ItemInnerSpacing = {9.0f, 7.0f};
        style.ScrollbarSize = 10.0f;
        style.GrabMinSize = 10.0f;

        style.WindowBorderSize = 1.0f;
        style.ChildBorderSize = 1.0f;
        style.PopupBorderSize = 1.0f;
        style.FrameBorderSize = 0.0f;

        style.WindowRounding = 10.0f;
        style.ChildRounding = 8.0f;
        style.FrameRounding = 6.0f;
        style.PopupRounding = 6.0f;
        style.ScrollbarRounding = 6.0f;
        style.GrabRounding = 6.0f;
        style.TabRounding = 6.0f;

        style.WindowTitleAlign = {0.5f, 0.5f};
        style.SelectableTextAlign = {0.0f, 0.5f};

        ImVec4* colors = style.Colors;
        colors[ImGuiCol_Text] = toVec4(text);
        colors[ImGuiCol_TextDisabled] = toVec4(textDisabled);
        colors[ImGuiCol_WindowBg] = toVec4(windowBg);
        colors[ImGuiCol_ChildBg] = toVec4(panelBg);
        colors[ImGuiCol_PopupBg] = toVec4(panelBg);
        colors[ImGuiCol_Border] = toVec4(border);
        colors[ImGuiCol_BorderShadow] = {0, 0, 0, 0};
        colors[ImGuiCol_FrameBg] = toVec4(frameBg);
        colors[ImGuiCol_FrameBgHovered] = toVec4(frameHovered);
        colors[ImGuiCol_FrameBgActive] = toVec4(frameHovered);
        colors[ImGuiCol_TitleBg] = toVec4(windowBg);
        colors[ImGuiCol_TitleBgActive] = toVec4(windowBg);
        colors[ImGuiCol_TitleBgCollapsed] = toVec4(windowBg);
        colors[ImGuiCol_MenuBarBg] = toVec4(sidebarBg);
        colors[ImGuiCol_ScrollbarBg] = {0, 0, 0, 0};
        colors[ImGuiCol_ScrollbarGrab] = toVec4(border);
        colors[ImGuiCol_ScrollbarGrabHovered] = toVec4(accentDark);
        colors[ImGuiCol_ScrollbarGrabActive] = toVec4(accent);
        colors[ImGuiCol_CheckMark] = toVec4(accent);
        colors[ImGuiCol_SliderGrab] = toVec4(accent);
        colors[ImGuiCol_SliderGrabActive] = toVec4(accentHovered);
        colors[ImGuiCol_Button] = toVec4(frameBg);
        colors[ImGuiCol_ButtonHovered] = toVec4(accentDark);
        colors[ImGuiCol_ButtonActive] = toVec4(accentActive);
        colors[ImGuiCol_Header] = toVec4(withAlpha(accent, 0.25f));
        colors[ImGuiCol_HeaderHovered] = toVec4(withAlpha(accent, 0.35f));
        colors[ImGuiCol_HeaderActive] = toVec4(withAlpha(accent, 0.5f));
        colors[ImGuiCol_Separator] = toVec4(border);
        colors[ImGuiCol_SeparatorHovered] = toVec4(accentDark);
        colors[ImGuiCol_SeparatorActive] = toVec4(accent);
        colors[ImGuiCol_ResizeGrip] = {0, 0, 0, 0};
        colors[ImGuiCol_ResizeGripHovered] = toVec4(withAlpha(accent, 0.6f));
        colors[ImGuiCol_ResizeGripActive] = toVec4(accent);
        colors[ImGuiCol_InputTextCursor] = toVec4(text);
        colors[ImGuiCol_Tab] = toVec4(frameBg);
        colors[ImGuiCol_TabHovered] = toVec4(accentDark);
        colors[ImGuiCol_TabSelected] = toVec4(accentActive);
        colors[ImGuiCol_TabSelectedOverline] = toVec4(accent);
        colors[ImGuiCol_TabDimmed] = toVec4(frameBg);
        colors[ImGuiCol_TabDimmedSelected] = toVec4(frameHovered);
        colors[ImGuiCol_PlotLines] = toVec4(accent);
        colors[ImGuiCol_PlotHistogram] = toVec4(accent);
        colors[ImGuiCol_TableHeaderBg] = toVec4(frameBg);
        colors[ImGuiCol_TableBorderStrong] = toVec4(border);
        colors[ImGuiCol_TableBorderLight] = toVec4(border);
        colors[ImGuiCol_TextSelectedBg] = toVec4(withAlpha(accent, 0.35f));
        colors[ImGuiCol_NavCursor] = toVec4(accent);
        colors[ImGuiCol_ModalWindowDimBg] = {0, 0, 0, 0.6f};
    }

    void loadFonts()
    {
        ImFontAtlas* fonts = ImGui::GetIO().Fonts;
        fonts->Clear();

        ImFontConfig textConfig;
        textConfig.OversampleH = 2;
        fonts->AddFontFromMemoryCompressedTTF(roboto_medium_compressed_data,
                                              static_cast<int>(roboto_medium_compressed_size),
                                              baseFontSize,
                                              &textConfig);

        ImFontConfig iconConfig;
        iconConfig.MergeMode = true;
        iconConfig.PixelSnapH = true;
        iconConfig.GlyphMinAdvanceX = baseFontSize;
        fonts->AddFontFromMemoryCompressedTTF(fa_solid_900_compressed_data,
                                              static_cast<int>(fa_solid_900_compressed_size),
                                              baseFontSize * 0.9f,
                                              &iconConfig);

        const std::string chineseFont = chineseFontPath();
        if (chineseFont.empty())
            LOG_WARNING("No Chinese font found in the Windows font directory; Chinese text may "
                        "not render");
        else
        {
            ImFontConfig chineseConfig;
            chineseConfig.MergeMode = true;
            chineseConfig.PixelSnapH = true;
            fonts->AddFontFromFileTTF(chineseFont.c_str(), baseFontSize, &chineseConfig);
        }

        // Use a true bold face for the wordmark and page headings when available.
        // PushFont(nullptr, size) falls back to the embedded face on minimal installs.
        headingFont = nullptr;
        char windows[MAX_PATH]{};
        const UINT length = GetWindowsDirectoryA(windows, MAX_PATH);
        if (length && length < MAX_PATH)
        {
            const std::string path = std::string(windows) + "/Fonts/segoeuib.ttf";
            if (GetFileAttributesA(path.c_str()) != INVALID_FILE_ATTRIBUTES)
            {
                headingFont = fonts->AddFontFromFileTTF(path.c_str(), logoFontSize);
                if (headingFont && !chineseFont.empty())
                {
                    ImFontConfig chineseConfig;
                    chineseConfig.MergeMode = true;
                    chineseConfig.PixelSnapH = true;
                    fonts->AddFontFromFileTTF(chineseFont.c_str(), logoFontSize, &chineseConfig);
                }
            }
        }
    }

} // namespace core::ui::theme
