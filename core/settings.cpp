#include "pch.h"

#include "core/settings.h"

#include "core/core.h"
#include "core/feature/feature_manager.h"
#include "core/log.h"
#include "core/ui/menu.h"
#include "core/ui/notify.h"
#include "core/ui/overlay.h"
#include "core/ui/overlay_layout.h"
#include "core/ui/widgets.h"

#include <fonts/IconsFontAwesome6.h>
#include <misc/cpp/imgui_stdlib.h>

namespace core::ui::overlay
{
    NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(Positions, active, fps, notifications)
}

namespace core::settings
{
    namespace
    {

        class General final : public Feature
        {
            public:
            General()
                : Feature({.id = "general",
                           .name = "通用",
                           .section = sectionId,
                           .toggleable = false})
            {
                log::setConsoleVisible(m_console);
            }

            void drawMenu() override
            {
                ui::hotkey("菜单热键", m_menuKey);
                // ui::hotkey("卸载热键", m_unloadKey);
                ui::toggle("屏蔽游戏输入", m_blockInput);
                if (ui::toggle("显示控制台", m_console)) log::setConsoleVisible(m_console);
                ImGui::Separator();
                ui::toggle("锁定菜单位置和大小", m_lockMenu);
                if (ImGui::Button(ICON_FA_ROTATE_LEFT "  重置菜单窗口", {-FLT_MIN, 0}))
                    ui::menu::resetWindow();
            }

            HotkeyField m_menuKey{
                configPath("menu_key"), {.vk = VK_INSERT}, [] { ui::menu::toggle(); }};
            // No unload shortcut for the manually mapped build.
            // HotkeyField m_unloadKey{configPath("unload_key"), {}, [] { requestUnload(); }};
            Field<bool> m_blockInput{configPath("block_input"), true};
            Field<bool> m_lockMenu{configPath("lock_menu"), false};
            Field<bool> m_notifications{configPath("notifications"), true};
            Field<bool> m_console{configPath("console"), true};
        };

        class Overlay final : public Feature
        {
            public:
            explicit Overlay(Field<bool>& notifications)
                : Feature({.id = "overlay",
                           .name = "悬浮窗",
                           .section = sectionId,
                           .toggleable = false})
                , m_notifications(notifications)
            {
            }

            void drawMenu() override
            {
                if (ui::accentButton(ICON_FA_ARROWS_UP_DOWN_LEFT_RIGHT "  编辑布局"))
                    ui::overlay::edit();
                ImGui::SameLine();
                if (ImGui::Button(ICON_FA_ROTATE_LEFT "  重置位置")) m_positions.set({});
                ImGui::SetItemTooltip("将三个悬浮窗恢复到默认角落。");
                ImGui::Separator();
                ui::toggle("已启用功能列表", m_status);
                ui::toggle("FPS 计数器", m_fps);
                ui::sliderInt("悬浮窗文字", m_size, 13, 24, "%d px");
                ui::sliderInt("屏幕边距", m_margin, 8, 64, "%d px");
                ImGui::Separator();
                ui::toggle("通知", m_notifications);
                if (m_notifications)
                {
                    ui::sliderInt("通知文字", m_toastSize, 16, 28, "%d px");
                    ui::sliderInt("持续时间", m_duration, 2, 12, "%d s");
                    if (ImGui::Button(ICON_FA_BELL "  预览通知", {-FLT_MIN, 0}))
                        ui::notify::push(ui::notify::Type::success, "通知预览");
                }
            }

            Field<bool>& m_notifications;
            Field<ui::overlay::Positions> m_positions{configPath("positions"), {}};
            Field<bool> m_status{configPath("status"), true};
            Field<bool> m_fps{configPath("fps"), false};
            Field<int> m_size{configPath("text_size"), 17};
            Field<int> m_margin{configPath("margin"), 20};
            Field<int> m_toastSize{configPath("notification_text_size"), 20};
            Field<int> m_duration{configPath("notification_duration"), 5};
        };

        class Profiles final : public Feature
        {
            public:
            Profiles()
                : Feature({.id = "profiles",
                           .name = "配置方案",
                           .section = sectionId,
                           .toggleable = false})
            {
            }

            void drawMenu() override
            {
                const std::string active = config::activeProfile();
                ImGui::SetNextItemWidth(-FLT_MIN);
                if (ImGui::BeginCombo("##profiles", active.c_str()))
                {
                    for (const std::string& name : config::profiles())
                    {
                        if (ImGui::Selectable(name.c_str(), name == active) && name != active)
                        {
                            if (config::loadProfile(name))
                                ui::notify::push(ui::notify::Type::success,
                                                 std::format("已加载方案“{}”", name));
                            else
                                ui::notify::push(
                                    ui::notify::Type::error,
                                    "请检查方案文件并处理未保存的更改。");
                        }
                    }
                    ImGui::EndCombo();
                }

                if (config::changedOnDisk())
                {
                    ImGui::TextWrapped("自动保存已暂停。重新加载文件将丢弃本地更改，"
                                       "或另存为新名称。");
                    if (ImGui::Button("从磁盘重新加载方案"))
                    {
                        if (config::reloadProfile())
                            ui::notify::push(ui::notify::Type::success, "方案已重新加载");
                        else
                            ui::notify::push(ui::notify::Type::error,
                                             "方案缺失或无效，已保留本地设置。");
                    }
                }
                const float buttonWidth = ImGui::CalcTextSize(ICON_FA_FLOPPY_DISK "  另存为").x +
                                          ImGui::GetStyle().FramePadding.x * 2.0f;
                ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - buttonWidth -
                                        ImGui::GetStyle().ItemSpacing.x);
                ImGui::InputTextWithHint("##name", "新方案名称", &m_newName);
                ImGui::SameLine();
                if (ImGui::Button(ICON_FA_FLOPPY_DISK "  另存为"))
                {
                    if (config::saveProfileAs(m_newName))
                    {
                        ui::notify::push(ui::notify::Type::success,
                                         std::format("已保存方案“{}”", m_newName));
                        m_newName.clear();
                    }
                    else
                    {
                        ui::notify::push(ui::notify::Type::error,
                                         "保存失败。请使用字母、数字、"
                                         "空格、- 或 _ 组成的名称。");
                    }
                }
            }

            private:
            std::string m_newName;
        };

        General* g_general = nullptr;
        Overlay* g_overlay = nullptr;

    } // namespace

    void registerFeatures()
    {
        features::addSection({.id = sectionId, .name = "设置", .icon = ICON_FA_GEAR});
        g_general = &features::add<General>();
        g_overlay = &features::add<Overlay>(g_general->m_notifications);
        features::add<Profiles>();
    }

    Hotkey menuKey()
    {
        return g_general ? g_general->m_menuKey.key().get() : Hotkey{};
    }

    bool blockInput()
    {
        return ui::overlay::editing() || !g_general || g_general->m_blockInput;
    }

    bool menuLocked()
    {
        return g_general && g_general->m_lockMenu;
    }

    ui::overlay::Positions overlayPositions()
    {
        return g_overlay ? g_overlay->m_positions.get() : ui::overlay::Positions{};
    }

    void setOverlayPositions(const ui::overlay::Positions& positions)
    {
        if (g_overlay) g_overlay->m_positions.set(positions);
    }

    bool showStatusOverlay()
    {
        return g_overlay && g_overlay->m_status;
    }

    bool showFpsOverlay()
    {
        return g_overlay && g_overlay->m_fps;
    }

    bool showNotifications()
    {
        return !g_general || g_general->m_notifications;
    }

    float overlayTextSize()
    {
        return g_overlay ? static_cast<float>(std::clamp(g_overlay->m_size.get(), 13, 24)) : 17.0f;
    }

    float overlayMargin()
    {
        return g_overlay ? static_cast<float>(std::clamp(g_overlay->m_margin.get(), 8, 64)) : 20.0f;
    }

    float notificationTextSize()
    {
        return g_overlay ? static_cast<float>(std::clamp(g_overlay->m_toastSize.get(), 16, 28))
                         : 20.0f;
    }

    float notificationDuration()
    {
        return g_overlay ? static_cast<float>(std::clamp(g_overlay->m_duration.get(), 2, 12))
                         : 5.0f;
    }

} // namespace core::settings
