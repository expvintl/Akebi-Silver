#include "pch.h"

#include "core/ui/widgets.h"

#include "core/ui/theme.h"

#include <fonts/IconsFontAwesome6.h>

namespace core::ui
{
    namespace
    {

        constexpr float switchHeightRatio = 0.72f;
        constexpr float switchAspect = 1.85f;
        constexpr float sliderTrackHeight = 4.0f;
        constexpr float sliderGrabRadius = 7.0f;
        constexpr float navBadgeInset = 14.0f;
        constexpr float chipPaddingX = 8.0f;
        constexpr ImVec2 panelPadding{20.0f, 17.0f};
        constexpr float panelHeaderGap = 24.0f;
        constexpr float panelChipInset = 2.0f;
        constexpr float panelChipMaxShare = 0.5f;
        constexpr float panelBorderTint = 0.16f;

        ImVec2 switchSize()
        {
            const float height = ImGui::GetFrameHeight() * switchHeightRatio;
            return {height * switchAspect, height};
        }

        void drawSwitch(ImDrawList* drawList, const ImRect& bb, float t, bool hovered)
        {
            const float radius = bb.GetHeight() * 0.5f;
            drawList->AddRectFilled(bb.Min,
                                    bb.Max,
                                    theme::lerp(hovered ? theme::frameHovered : theme::frameBg,
                                                hovered ? theme::accentHovered : theme::accent,
                                                t),
                                    radius);
            drawList->AddRect(bb.Min, bb.Max, theme::withAlpha(theme::border, 1.0f - t), radius);
            const ImVec2 knob(ImLerp(bb.Min.x + radius, bb.Max.x - radius, t), bb.GetCenter().y);
            drawList->AddCircleFilled(
                knob, radius - 3.0f, theme::lerp(theme::textMuted, IM_COL32_WHITE, t));
        }

        bool switchAt(ImGuiID id, const ImRect& bb, bool* value)
        {
            bool hovered = false;
            bool held = false;
            const bool pressed = ImGui::ButtonBehavior(bb, id, &hovered, &held);
            if (pressed)
            {
                *value = !*value;
                ImGui::MarkItemEdited(id);
            }
            drawSwitch(ImGui::GetWindowDrawList(), bb, animate(id, *value ? 1.0f : 0.0f), hovered);
            ImGui::RenderNavCursor(bb, id);
            return pressed;
        }

        float labelRowStart(const char* label)
        {
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(label, ImGui::FindRenderedTextEnd(label));
            return ImGui::GetItemRectMin().x;
        }

        void wrappedItemTooltip(const char* text)
        {
            if (!ImGui::BeginItemTooltip()) return;
            ImGui::PushTextWrapPos(ImGui::GetFontSize() * 30.0f);
            ImGui::TextUnformatted(text);
            ImGui::PopTextWrapPos();
            ImGui::EndTooltip();
        }

        struct HotkeyChip
        {
            std::string keyName;
            float width = 0.0f;
            bool capturing = false;
            bool truncated = false;
        };

        // One snapshot per frame: the window thread can rebind between layout and drawing.
        HotkeyChip measureHotkeyChip(const HotkeyField& field, float height, float maxWidth)
        {
            HotkeyChip chip;
            chip.capturing = isCapturingHotkey(field);
            chip.width = height;

            const Hotkey key = field.key().get();
            if (key.empty()) return chip;

            chip.keyName = key.toString();
            const float wanted =
                ImMax(height, ImGui::CalcTextSize(chip.keyName.c_str()).x + chipPaddingX * 2.0f);
            chip.width = ImMin(wanted, ImMax(height, maxWidth));
            chip.truncated = chip.width < wanted;
            return chip;
        }

        void drawHotkeyChipLabel(ImDrawList* drawList, const HotkeyChip& chip, const ImRect& bb,
                                 float hoverT)
        {
            const bool bound = !chip.keyName.empty();
            const char* label = chip.capturing ? ICON_FA_ELLIPSIS
                                               : (bound ? chip.keyName.c_str() : ICON_FA_KEYBOARD);
            const ImU32 color = chip.capturing
                                    ? theme::accent
                                    : theme::lerp(bound ? theme::textMuted : theme::textDisabled,
                                                  theme::text,
                                                  hoverT);
            const ImVec2 textSize = ImGui::CalcTextSize(label);
            const ImVec2 textMin = bb.GetCenter() - textSize * 0.5f;
            if (chip.capturing || !chip.truncated)
            {
                drawList->AddText(textMin, color, label);
                return;
            }

            const ImVec2 clipMin(bb.Min.x + chipPaddingX, textMin.y);
            const ImVec2 clipMax(bb.Max.x - chipPaddingX, textMin.y + textSize.y);
            ImGui::PushStyleColor(ImGuiCol_Text, color);
            ImGui::RenderTextEllipsis(
                drawList, clipMin, clipMax, clipMax.x, label, nullptr, &textSize);
            ImGui::PopStyleColor();
        }

        void hotkeyChipTooltip(const HotkeyChip& chip)
        {
            if (chip.capturing)
                ImGui::SetItemTooltip("按下按键进行绑定\nEsc 取消");
            else if (chip.keyName.empty())
                ImGui::SetItemTooltip("热键：无\n点击绑定");
            else
                ImGui::SetItemTooltip("热键：%s\n点击重新绑定，右键清除",
                                      chip.keyName.c_str());
        }

        // Returns pressed; right-click clears the binding.
        bool hotkeyChipAt(HotkeyField& field, const HotkeyChip& chip, const ImRect& bb)
        {
            ImGui::PushID(&field);
            const ImGuiID id = ImGui::GetID("##hotkey");
            ImGui::PopID();
            if (!ImGui::ItemAdd(bb, id)) return false;

            bool hovered = false;
            bool held = false;
            const bool pressed = ImGui::ButtonBehavior(bb,
                                                       id,
                                                       &hovered,
                                                       &held,
                                                       ImGuiButtonFlags_MouseButtonLeft |
                                                           ImGuiButtonFlags_MouseButtonRight);

            const float rounding = ImGui::GetStyle().FrameRounding;
            ImDrawList* drawList = ImGui::GetWindowDrawList();
            const float t = animate(id, hovered || chip.capturing ? 1.0f : 0.0f);
            drawList->AddRectFilled(
                bb.Min, bb.Max, theme::lerp(theme::frameBg, theme::frameHovered, t), rounding);
            if (chip.capturing)
            {
                const float pulse =
                    0.5f + 0.5f * ImSin(static_cast<float>(ImGui::GetTime()) * 6.0f);
                drawList->AddRect(bb.Min,
                                  bb.Max,
                                  theme::withAlpha(theme::accent, 0.4f + 0.6f * pulse),
                                  rounding,
                                  0,
                                  1.5f);
            }
            else
            {
                drawList->AddRect(bb.Min, bb.Max, theme::border, rounding);
            }
            drawHotkeyChipLabel(drawList, chip, bb, t);
            hotkeyChipTooltip(chip);

            if (pressed && ImGui::IsMouseReleased(ImGuiMouseButton_Right))
            {
                cancelHotkeyCapture();
                field.key().set({});
                return false;
            }
            if (pressed) beginHotkeyCapture(field);
            return pressed;
        }

        bool hotkeyChip(HotkeyField& field, const HotkeyChip& chip, float height)
        {
            ImGuiWindow* window = ImGui::GetCurrentWindow();
            if (window->SkipItems) return false;

            const ImVec2 pos = window->DC.CursorPos;
            const ImRect bb(pos, pos + ImVec2(chip.width, height));
            ImGui::ItemSize(bb);
            return hotkeyChipAt(field, chip, bb);
        }

        template <class T>
        bool sliderScalar(const char* label, ImGuiDataType type, T* value, T min, T max,
                          const char* format)
        {
            ImGuiWindow* window = ImGui::GetCurrentWindow();
            if (window->SkipItems) return false;

            ImGuiContext& g = *GImGui;
            const ImGuiStyle& style = g.Style;
            const ImGuiID id = window->GetID(label);
            const ImVec2 pos = window->DC.CursorPos;
            const float width = ImGui::GetContentRegionAvail().x;
            const float textHeight = ImGui::GetTextLineHeight();

            const ImRect bb(
                pos,
                pos +
                    ImVec2(width, textHeight + style.ItemInnerSpacing.y + sliderGrabRadius * 2.0f));
            const ImRect sliderBb({bb.Min.x, bb.Max.y - sliderGrabRadius * 2.0f}, bb.Max);
            ImGui::ItemSize(bb);
            if (!ImGui::ItemAdd(bb, id)) return false;

            const bool hovered = ImGui::ItemHoverable(sliderBb, id, g.LastItemData.ItemFlags);
            if ((hovered &&
                 ImGui::IsMouseClicked(ImGuiMouseButton_Left, ImGuiInputFlags_None, id)) ||
                g.NavActivateId == id)
            {
                ImGui::SetActiveID(id, window);
                ImGui::SetFocusID(id, window);
                ImGui::FocusWindow(window);
                g.ActiveIdUsingNavDirMask |= (1 << ImGuiDir_Left) | (1 << ImGuiDir_Right);
            }

            ImRect grabBb;
            const bool changed = ImGui::SliderBehavior(
                sliderBb, id, type, value, &min, &max, format, ImGuiSliderFlags_None, &grabBb);
            if (changed) ImGui::MarkItemEdited(id);

            ImDrawList* drawList = window->DrawList;
            ImGui::RenderText(bb.Min, label);

            char valueText[64]{};
            const char* valueEnd =
                valueText + ImGui::DataTypeFormatString(
                                valueText, IM_ARRAYSIZE(valueText), type, value, format);
            const ImVec2 valueSize = ImGui::CalcTextSize(valueText, valueEnd);
            drawList->AddText(
                {bb.Max.x - valueSize.x, bb.Min.y}, theme::textMuted, valueText, valueEnd);

            const float trackY = sliderBb.GetCenter().y;
            const float grabX =
                grabBb.GetWidth() > 0.0f ? grabBb.GetCenter().x : sliderBb.Min.x + sliderGrabRadius;
            const float halfTrack = sliderTrackHeight * 0.5f;
            drawList->AddRectFilled({sliderBb.Min.x, trackY - halfTrack},
                                    {sliderBb.Max.x, trackY + halfTrack},
                                    theme::frameBg,
                                    halfTrack);
            drawList->AddRectFilled({sliderBb.Min.x, trackY - halfTrack},
                                    {grabX, trackY + halfTrack},
                                    theme::accent,
                                    halfTrack);

            const bool active = g.ActiveId == id;
            const float t = animate(id, hovered || active ? 1.0f : 0.0f);
            drawList->AddCircleFilled({grabX, trackY},
                                      sliderGrabRadius * (0.8f + 0.2f * t),
                                      active ? theme::accentHovered : theme::accent);
            drawList->AddCircleFilled({grabX, trackY}, sliderGrabRadius * 0.35f, theme::text);
            return changed;
        }

        template <class T>
        bool editField(Field<T>& field, auto&& edit)
        {
            T value = field.get();
            if (!edit(&value)) return false;
            field.set(value);
            return true;
        }

        ImRect centeredInRow(const ImRect& row, float x, const ImVec2& size)
        {
            const float y = row.Min.y + (row.GetHeight() - size.y) * 0.5f;
            return {x, y, x + size.x, y + size.y};
        }

        void drawNavBadge(ImDrawList* drawList, const ImRect& row, int count)
        {
            const std::string text = std::to_string(count);
            ImGui::PushFont(nullptr, theme::smallFontSize);
            const ImVec2 textSize = ImGui::CalcTextSize(text.c_str());
            const float height = textSize.y + 4.0f;
            const float width = ImMax(height, textSize.x + 10.0f);
            const ImRect bb =
                centeredInRow(row, row.Max.x - navBadgeInset - width, {width, height});
            drawList->AddRectFilled(
                bb.Min, bb.Max, theme::withAlpha(theme::accent, 0.25f), height * 0.5f);
            drawList->AddText(bb.GetCenter() - textSize * 0.5f, theme::text, text.c_str());
            ImGui::PopFont();
        }

        void panelEnabledMarker(const ImRect& row, float t)
        {
            if (t <= 0.0f) return;
            // The window clip rect starts one pixel in, past the border.
            const float left = ImGui::GetWindowPos().x + 1.0f;
            ImGui::GetWindowDrawList()->AddRectFilled({left, row.Min.y + 4.0f},
                                                      {left + 3.0f, row.Max.y - 4.0f},
                                                      theme::withAlpha(theme::accent, t),
                                                      2.0f,
                                                      ImDrawFlags_RoundCornersRight);
        }

        float panelSwitch(const ImRect& row, Field<bool>& enabled, bool value)
        {
            const ImVec2 size = switchSize();
            const ImRect bb = centeredInRow(row, row.Max.x - size.x, size);
            const ImGuiID id = ImGui::GetID("##enabled");
            if (ImGui::ItemAdd(bb, id) && switchAt(id, bb, &value)) enabled.set(value);
            return bb.Min.x;
        }

        float panelHotkey(const ImRect& row, float right, float maxWidth, HotkeyField& hotkey)
        {
            const float height = row.GetHeight() - panelChipInset * 2.0f;
            const HotkeyChip chip = measureHotkeyChip(hotkey, height, maxWidth);
            const ImRect bb = centeredInRow(row, right - chip.width, {chip.width, height});
            hotkeyChipAt(hotkey, chip, bb);
            return bb.Min.x;
        }

        struct PanelTitle
        {
            const char* begin = nullptr;
            const char* end = nullptr;
            ImVec2 size;
        };

        PanelTitle measurePanelTitle(const char* title)
        {
            const char* end = ImGui::FindRenderedTextEnd(title);
            ImGui::PushFont(nullptr, theme::titleFontSize);
            const ImVec2 size = ImGui::CalcTextSize(title, end);
            ImGui::PopFont();
            return {title, end, size};
        }

        float panelTitle(const ImRect& row, float maxWidth, const PanelTitle& title)
        {
            const ImRect bb = centeredInRow(
                row, row.Min.x, {ImClamp(maxWidth, 0.0f, title.size.x), title.size.y});
            if (ImGui::ItemAdd(bb, 0))
            {
                ImGui::PushFont(nullptr, theme::titleFontSize);
                ImGui::RenderTextEllipsis(ImGui::GetWindowDrawList(),
                                          bb.Min,
                                          bb.Max,
                                          bb.Max.x,
                                          title.begin,
                                          title.end,
                                          &title.size);
                ImGui::PopFont();
            }
            if (title.size.x > bb.GetWidth())
                ImGui::SetItemTooltip(
                    "%.*s", static_cast<int>(title.end - title.begin), title.begin);
            return bb.Max.x;
        }

        void panelHelp(const ImRect& row, float x, const char* description)
        {
            const ImRect bb = centeredInRow(row, x, ImGui::CalcTextSize(ICON_FA_CIRCLE_QUESTION));
            if (!ImGui::ItemAdd(bb, 0)) return;
            ImGui::GetWindowDrawList()->AddText(bb.Min,
                                                ImGui::IsItemHovered() ? theme::text
                                                                       : theme::textDisabled,
                                                ICON_FA_CIRCLE_QUESTION);
            wrappedItemTooltip(description);
        }

        // Right-side controls take their width first so the title can never run under them.
        void panelHeader(const ImRect& row, const char* title, Field<bool>* enabled, bool isEnabled,
                         HotkeyField* hotkey, const char* description)
        {
            const ImGuiStyle& style = ImGui::GetStyle();
            const bool hasHelp = description && *description;
            const float helpReserve =
                hasHelp ? ImGui::CalcTextSize(ICON_FA_CIRCLE_QUESTION).x + style.ItemInnerSpacing.x
                        : 0.0f;

            const PanelTitle text = measurePanelTitle(title);

            float right = row.Max.x;
            if (enabled) right = panelSwitch(row, *enabled, isEnabled) - style.ItemSpacing.x;
            if (hotkey)
            {
                const float room = right - row.Min.x - helpReserve - style.ItemSpacing.x;
                const float unusedByTitle = room - text.size.x;
                const float maxWidth = ImMax(room * panelChipMaxShare, unusedByTitle);
                right = panelHotkey(row, right, maxWidth, *hotkey) - style.ItemSpacing.x;
            }

            const float titleRoom = right - row.Min.x - helpReserve;
            const float titleRight = panelTitle(row, titleRoom, text);
            if (hasHelp && titleRoom >= 0.0f)
                panelHelp(row, titleRight + style.ItemInnerSpacing.x, description);
        }

    } // namespace

    float animate(ImGuiID id, float target, float speed)
    {
        float* value = ImGui::GetStateStorage()->GetFloatRef(ImHashStr("anim", 0, id), target);
        *value = ImLerp(*value, target, ImSaturate(ImGui::GetIO().DeltaTime * speed));
        if (ImAbs(*value - target) < 0.002f) *value = target;
        return *value;
    }

    bool toggle(const char* label, bool* value)
    {
        ImGuiWindow* window = ImGui::GetCurrentWindow();
        if (window->SkipItems) return false;

        const ImGuiStyle& style = ImGui::GetStyle();
        const ImGuiID id = window->GetID(label);
        const ImVec2 pos = window->DC.CursorPos;
        const ImRect bb(pos,
                        pos + ImVec2(ImGui::GetContentRegionAvail().x, ImGui::GetFrameHeight()));
        ImGui::ItemSize(bb, style.FramePadding.y);
        if (!ImGui::ItemAdd(bb, id)) return false;

        bool hovered = false;
        bool held = false;
        const bool pressed = ImGui::ButtonBehavior(bb, id, &hovered, &held);
        if (pressed)
        {
            *value = !*value;
            ImGui::MarkItemEdited(id);
        }

        const ImVec2 size = switchSize();
        const ImRect switchBb({bb.Max.x - size.x, bb.GetCenter().y - size.y * 0.5f},
                              {bb.Max.x, bb.GetCenter().y + size.y * 0.5f});
        drawSwitch(window->DrawList, switchBb, animate(id, *value ? 1.0f : 0.0f), hovered);
        ImGui::RenderNavCursor(bb, id);
        ImGui::RenderText({bb.Min.x, bb.Min.y + style.FramePadding.y}, label);
        return pressed;
    }

    bool toggle(const char* label, Field<bool>& field)
    {
        return editField(field, [&](bool* value) { return toggle(label, value); });
    }

    bool switchButton(const char* id, bool* value)
    {
        ImGuiWindow* window = ImGui::GetCurrentWindow();
        if (window->SkipItems) return false;

        const ImVec2 size = switchSize();
        const ImVec2 pos =
            window->DC.CursorPos + ImVec2(0.0f, (ImGui::GetFrameHeight() - size.y) * 0.5f);
        const ImRect bb(pos, pos + size);
        const ImGuiID itemId = window->GetID(id);
        ImGui::ItemSize(ImVec2(size.x, ImGui::GetFrameHeight()));
        if (!ImGui::ItemAdd(bb, itemId)) return false;
        return switchAt(itemId, bb, value);
    }

    bool sliderFloat(const char* label, float* value, float min, float max, const char* format)
    {
        return sliderScalar(label, ImGuiDataType_Float, value, min, max, format);
    }

    bool sliderFloat(const char* label, Field<float>& field, float min, float max,
                     const char* format)
    {
        return editField(field,
                         [&](float* value) { return sliderFloat(label, value, min, max, format); });
    }

    bool sliderInt(const char* label, int* value, int min, int max, const char* format)
    {
        return sliderScalar(label, ImGuiDataType_S32, value, min, max, format);
    }

    bool sliderInt(const char* label, Field<int>& field, int min, int max, const char* format)
    {
        return editField(field,
                         [&](int* value) { return sliderInt(label, value, min, max, format); });
    }

    bool combo(const char* label, Field<int>& field, std::span<const char* const> items)
    {
        const int current = field.get();
        const char* preview = current >= 0 && current < static_cast<int>(items.size())
                                  ? items[static_cast<std::size_t>(current)]
                                  : "";

        ImGui::PushID(label);
        const float start = ImGui::GetCursorPosX();
        const float available = ImGui::GetContentRegionAvail().x;
        const float comboWidth = ImMax(120.0f, available * 0.5f);
        labelRowStart(label);
        ImGui::SameLine();
        ImGui::SetCursorPosX(start + available - comboWidth);
        ImGui::SetNextItemWidth(comboWidth);

        bool changed = false;
        if (ImGui::BeginCombo("##combo", preview))
        {
            for (int i = 0; i < static_cast<int>(items.size()); ++i)
            {
                const bool selected = i == current;
                if (ImGui::Selectable(items[static_cast<std::size_t>(i)], selected))
                {
                    field.set(i);
                    changed = true;
                }
                if (selected) ImGui::SetItemDefaultFocus();
            }
            ImGui::EndCombo();
        }
        ImGui::PopID();
        return changed;
    }

    bool hotkey(const char* label, HotkeyField& field)
    {
        const float start = ImGui::GetCursorPosX();
        const float available = ImGui::GetContentRegionAvail().x;
        const float height = ImGui::GetFrameHeight();
        const float labelWidth = ImGui::CalcTextSize(label, nullptr, true).x;
        const HotkeyChip chip = measureHotkeyChip(
            field, height, available - labelWidth - ImGui::GetStyle().ItemSpacing.x);

        labelRowStart(label);
        ImGui::SameLine();
        ImGui::SetCursorPosX(start + available - chip.width);
        return hotkeyChip(field, chip, height);
    }

    bool accentButton(const char* label, const ImVec2& size)
    {
        ImGui::PushStyleColor(ImGuiCol_Button, theme::accentActive);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, theme::accent);
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, theme::accentDark);
        const bool pressed = ImGui::Button(label, size);
        ImGui::PopStyleColor(3);
        return pressed;
    }

    bool actionButton(const char* label, HotkeyField& hotkey)
    {
        const float spacing = ImGui::GetStyle().ItemSpacing.x;
        const float available = ImGui::GetContentRegionAvail().x;
        const float height = ImGui::GetFrameHeight();
        const HotkeyChip chip = measureHotkeyChip(hotkey, height, available * 0.5f);
        const bool pressed = accentButton(label, {available - chip.width - spacing, 0.0f});
        ImGui::SameLine(0.0f, spacing);
        hotkeyChip(hotkey, chip, height);
        return pressed;
    }

    bool colorEdit(const char* label, Field<std::uint32_t>& field)
    {
        ImVec4 color = ImGui::ColorConvertU32ToFloat4(field.get());
        const float start = ImGui::GetCursorPosX();
        const float available = ImGui::GetContentRegionAvail().x;
        labelRowStart(label);
        ImGui::SameLine();
        ImGui::SetCursorPosX(start + available - ImGui::GetFrameHeight());
        ImGui::PushID(label);
        const bool changed =
            ImGui::ColorEdit4("##color",
                              &color.x,
                              ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_NoLabel |
                                  ImGuiColorEditFlags_AlphaBar);
        ImGui::PopID();
        if (changed) field.set(ImGui::ColorConvertFloat4ToU32(color));
        return changed;
    }

    void helpMarker(const char* text)
    {
        ImGui::TextDisabled(ICON_FA_CIRCLE_QUESTION);
        wrappedItemTooltip(text);
    }

    bool navButton(const char* icon, const char* label, bool selected, bool danger, int badge,
                   float height)
    {
        ImGuiWindow* window = ImGui::GetCurrentWindow();
        if (window->SkipItems) return false;

        const ImGuiID id = window->GetID(label);
        const ImVec2 pos = window->DC.CursorPos;
        const ImRect bb(pos, pos + ImVec2(ImGui::GetContentRegionAvail().x, height));
        ImGui::ItemSize(bb);
        if (!ImGui::ItemAdd(bb, id)) return false;

        bool hovered = false;
        bool held = false;
        const bool pressed = ImGui::ButtonBehavior(bb, id, &hovered, &held);

        const float t = animate(id, selected ? 1.0f : 0.0f, 10.0f);
        const float h = animate(id + 1, hovered ? 1.0f : 0.0f);
        ImDrawList* drawList = window->DrawList;
        const float rounding = ImGui::GetStyle().FrameRounding;

        if (h > 0.0f)
            drawList->AddRectFilled(
                bb.Min,
                bb.Max,
                theme::withAlpha(danger ? theme::accentDark : theme::frameHovered, h * (1.0f - t)),
                rounding);
        if (t > 0.0f)
        {
            const ImU32 strong = theme::withAlpha(theme::accent, 0.38f * t);
            const ImU32 clear = theme::withAlpha(theme::accent, 0.0f);
            drawList->AddRectFilledMultiColor(
                bb.Min, {bb.Min.x + bb.GetWidth() * t, bb.Max.y}, strong, clear, clear, strong);
            drawList->AddRectFilled({bb.Min.x, bb.Min.y + 8.0f},
                                    {bb.Min.x + 3.0f, bb.Max.y - 8.0f},
                                    theme::withAlpha(theme::accent, t),
                                    2.0f);
        }

        ImGui::RenderNavCursor(bb, id);
        const float textY = bb.GetCenter().y - ImGui::GetTextLineHeight() * 0.5f;
        const ImU32 idle = danger ? theme::accent : theme::textMuted;
        const float iconCenter = bb.GetWidth() < 180.0f ? 26.0f : 36.0f;
        drawList->AddText(
            {bb.Min.x + iconCenter - ImGui::CalcTextSize(icon).x * 0.5f, textY},
            theme::lerp(idle, danger ? theme::text : theme::accentHovered, danger ? h : t),
            icon);
        drawList->AddText({bb.Min.x + iconCenter + 26.0f, textY},
                          theme::lerp(idle, theme::text, ImMax(t, h)),
                          label,
                          ImGui::FindRenderedTextEnd(label));
        if (badge > 0) drawNavBadge(drawList, bb, badge);
        return pressed;
    }

    bool beginPanel(const char* title, float width, Field<bool>* enabled, HotkeyField* hotkey,
                    const char* description)
    {
        const bool isEnabled = enabled && enabled->get();
        const float enabledT =
            enabled ? animate(ImGui::GetID(title), isEnabled ? 1.0f : 0.0f) : 0.0f;

        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, panelPadding);
        ImGui::PushStyleColor(
            ImGuiCol_Border, theme::lerp(theme::border, theme::accent, panelBorderTint * enabledT));
        const bool visible =
            ImGui::BeginChild(title,
                              {width, 0.0f},
                              ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY,
                              ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
        ImGui::PopStyleColor();
        ImGui::PopStyleVar();
        if (!visible) return false;

        ImGuiWindow* window = ImGui::GetCurrentWindow();
        const ImVec2 rowMin = window->DC.CursorPos;
        const ImRect row(
            rowMin, rowMin + ImVec2(ImGui::GetContentRegionAvail().x, ImGui::GetFrameHeight()));
        // Item spacing only advances the next control, so switch-only cards stay compact.
        ImGui::PushStyleVarY(ImGuiStyleVar_ItemSpacing, panelHeaderGap);
        ImGui::ItemSize(row);
        ImGui::PopStyleVar();
        panelEnabledMarker(row, enabledT);
        panelHeader(row, title, enabled, isEnabled, hotkey, description);
        return true;
    }

    void endPanel()
    {
        const ImGuiWindow* window = ImGui::GetCurrentWindow();
        const ImVec2 start = window->DC.CursorStartPos;
        const float headerBottom = start.y + ImGui::GetFrameHeight();
        if (!window->SkipItems && window->DC.CursorMaxPos.y > headerBottom)
        {
            const float y = headerBottom + panelHeaderGap * 0.5f;
            window->DrawList->AddLine({start.x, y}, {window->WorkRect.Max.x, y}, theme::border);
        }
        ImGui::EndChild();
    }

} // namespace core::ui
