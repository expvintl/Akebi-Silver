#include "pch.h"

#include "cheat/features/movement/teleport.h"

#include "cheat/features/register.h"
#include "cheat/features/visual/esp_names.h"
#include "core/ui/notify.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <fonts/IconsFontAwesome6.h>
#include <misc/cpp/imgui_stdlib.h>

namespace cheat::features
{
    namespace
    {

        constexpr float dismountTimeout = 5.0f;
        // Keeps the character in place while the target area streams in, so it does not fall
        // through terrain that is not loaded yet.
        constexpr float minHoldSeconds = 0.5f;
        constexpr float maxHoldSeconds = 8.0f;
        constexpr const wchar_t* debugCaller = L"AkebiSilverTeleport";

        std::int64_t currentMapId()
        {
            auto* resetPoints = sdk::getSystem<SDK::USPResetPointSystem>();
            return resetPoints ? resetPoints->MapID : 0;
        }

        SDK::USPRoleManagerSystem& roleManager()
        {
            auto* roleManager = sdk::getSystem<SDK::USPRoleManagerSystem>();
            if (!roleManager) throw std::runtime_error("没有玩家角色");
            return *roleManager;
        }

        SDK::USPCommonMoveComponent* movement(const SDK::USPRoleManagerSystem& roleManager)
        {
            return sdk::findComponent<SDK::USPCommonMoveComponent>(
                roleManager.Ca_GetCurrentCharacter());
        }

        // Positions are feet locations, the form CorrectionLocation takes.
        SavedPosition toSaved(std::string name, const SDK::USPRoleManagerSystem& roleManager)
        {
            const SDK::FTransform transform = roleManager.Qm_GetPlayerCharacterTransform();
            const SDK::USPCommonMoveComponent* move = movement(roleManager);
            const SDK::FVector location =
                move ? move->GetCharacterFeetLocation() : transform.Translation;
            const SDK::FQuat& rotation = transform.Rotation;
            return {
                .name = std::move(name),
                .mapId = currentMapId(),
                .location = {location.X, location.Y, location.Z},
                .rotation = {rotation.X, rotation.Y, rotation.Z, rotation.W},
            };
        }

        SDK::FTransform toTransform(const SavedPosition& position)
        {
            SDK::FTransform transform{};
            transform.Rotation.X = position.rotation[0];
            transform.Rotation.Y = position.rotation[1];
            transform.Rotation.Z = position.rotation[2];
            transform.Rotation.W = position.rotation[3];
            transform.Translation = {
                position.location[0], position.location[1], position.location[2]};
            transform.Scale3D = {1.0, 1.0, 1.0};
            return transform;
        }

        float iconButtonWidth(const char* icon)
        {
            return ImGui::CalcTextSize(icon).x + ImGui::GetStyle().FramePadding.x * 2.0f;
        }

    } // namespace

    void to_json(nlohmann::json& json, const SavedPosition& p)
    {
        json = {{"name", p.name},
                {"mapId", p.mapId},
                {"location", p.location},
                {"rotation", p.rotation}};
    }

    void from_json(const nlohmann::json& json, SavedPosition& p)
    {
        if (!json.at("mapId").is_number_integer() || !json.at("location").is_array() ||
            json.at("location").size() != 3 ||
            (json.contains("rotation") &&
             (!json.at("rotation").is_array() || json.at("rotation").size() != 4)))
            throw std::invalid_argument("位置格式无效");
        p.name = json.value("name", std::string("位置"));
        p.mapId = json.at("mapId").get<std::int64_t>();
        p.location = json.at("location").get<std::array<double, 3>>();
        p.rotation = json.value("rotation", std::array<double, 4>{0, 0, 0, 1});
        if (p.mapId <= 0 || p.name.find('\0') != std::string::npos ||
            !std::ranges::all_of(p.location, [](double v) { return std::isfinite(v); }) ||
            !std::ranges::all_of(p.rotation,
                                 [](double v) { return std::isfinite(v) && std::abs(v) <= 1.001; }))
            throw std::invalid_argument("位置数据无效");
    }

    Teleport::Teleport()
        : Feature({
              .id = "teleport",
              .name = "传送",
              .section = sections::teleport,
              .configSection = sections::movement,
              .description = "保存并重温此地图上的位置。会先下坐骑。",
              .toggleable = false,
          })
    {
    }

    void Teleport::drawMenu()
    {
        const ImGuiStyle& style = ImGui::GetStyle();
        const std::vector<SavedPosition> positions = m_positions.get();

        const auto map = m_map.load();
        if (core::config::changedOnDisk())
        {
            ImGui::TextWrapped("配置文件已更改，自动保存和路线已暂停。重新加载会"
                               "丢弃整个配置文件中未保存的更改。");
            if (ImGui::Button("重新加载配置"))
            {
                if (!core::config::reloadProfile())
                    core::ui::notify::push(core::ui::notify::Type::error,
                                           "配置无效或缺失，已保留当前位置。");
                return;
            }
        }
        if (map > 0)
            ImGui::TextDisabled("地图 %lld", static_cast<long long>(map));
        else
            ImGui::TextDisabled("等待地图");
        ImGui::SameLine();
        ImGui::Checkbox("显示其他地图", &m_allMaps);

        constexpr const char* saveLabel = ICON_FA_LOCATION_DOT "  保存";
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - iconButtonWidth(saveLabel) -
                                style.ItemSpacing.x);
        ImGui::InputTextWithHint("##name", "位置名称", &m_nameInput);
        ImGui::SameLine();
        ImGui::BeginDisabled(!map);
        if (core::ui::accentButton(saveLabel))
        {
            std::string name = m_nameInput.empty()
                                   ? std::format("位置 {}", positions.size() + 1)
                                   : std::exchange(m_nameInput, {});
            core::features::post([this, name = std::move(name)] { saveCurrent(name); });
            m_filter.clear();
        }
        ImGui::EndDisabled();

        if (positions.empty()) ImGui::TextDisabled("没有已保存的位置");

        if (!positions.empty())
        {
            ImGui::SetNextItemWidth(-FLT_MIN);
            ImGui::InputTextWithHint("##filter", "搜索已保存的位置", &m_filter);
        }
        const float buttonsWidth = iconButtonWidth(ICON_FA_COPY) + style.ItemSpacing.x +
                                   iconButtonWidth(ICON_FA_LOCATION_ARROW) +
                                   iconButtonWidth(ICON_FA_ELLIPSIS) + style.ItemSpacing.x;
        const float buttonsX =
            ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - buttonsWidth;
        bool matched = false;
        for (std::size_t i = 0; i < positions.size(); ++i)
        {
            const SavedPosition& position = positions[i];
            const bool local = map && esp::mapOf(position.mapId) == esp::mapOf(map);
            if (!local && !m_allMaps) continue;
            if (!m_filter.empty() &&
                std::ranges::search(position.name,
                                    m_filter,
                                    [](unsigned char a, unsigned char b)
                                    { return std::tolower(a) == std::tolower(b); })
                    .empty())
                continue;
            matched = true;
            ImGui::PushID(static_cast<int>(i));
            ImGui::AlignTextToFramePadding();
            const auto start = ImGui::GetCursorScreenPos();
            ImGui::PushClipRect(
                start,
                {start.x + ImGui::GetContentRegionAvail().x - buttonsWidth - style.ItemSpacing.x,
                 start.y + ImGui::GetFrameHeight()},
                true);
            if (local)
                ImGui::TextUnformatted(position.name.c_str());
            else
                ImGui::TextDisabled("%s", position.name.c_str());
            ImGui::PopClipRect();
            ImGui::SetItemTooltip("%s\nMap %lld   %.0f, %.0f, %.0f",
                                  position.name.c_str(),
                                  static_cast<long long>(position.mapId),
                                  position.location[0],
                                  position.location[1],
                                  position.location[2]);
            ImGui::SameLine(buttonsX);
            if (ImGui::Button(ICON_FA_COPY))
                ImGui::SetClipboardText(std::format("{}, {}, {}",
                                                    position.location[0],
                                                    position.location[1],
                                                    position.location[2])
                                            .c_str());
            ImGui::SetItemTooltip("复制坐标");
            ImGui::SameLine();
            ImGui::BeginDisabled(!local);
            if (ImGui::Button(ICON_FA_LOCATION_ARROW))
                core::features::post(
                    [this, position]
                    {
                        if (std::ranges::count(m_positions.get(), position)) request(position);
                    });
            ImGui::EndDisabled();
            ImGui::SetItemTooltip("%s", local ? "传送" : "已保存在其他地图");
            ImGui::SameLine();
            if (ImGui::Button(ICON_FA_ELLIPSIS))
            {
                m_selected = position;
                m_rename = position.name;
                ImGui::OpenPopup("位置");
            }
            ImGui::SetItemTooltip("编辑路线或删除");
            if (ImGui::BeginPopup("位置"))
            {
                if (!m_selected || *m_selected != position)
                    ImGui::CloseCurrentPopup();
                else
                {
                    ImGui::SetNextItemWidth(170.0f);
                    ImGui::InputText("##rename", &m_rename);
                    if (ImGui::MenuItem("重命名",
                                        nullptr,
                                        false,
                                        !m_rename.empty() && m_rename != position.name))
                    {
                        core::features::post(
                            [this, i, position, name = m_rename]
                            {
                                auto saved = m_positions.get();
                                if (i >= saved.size() || saved[i] != position)
                                    throw std::runtime_error("位置已更改");
                                saved[i].name = name;
                                m_positions.set(std::move(saved));
                            });
                    }
                    if (ImGui::MenuItem("加载坐标", nullptr, false, local))
                        m_coordinates = position.location;
                    if (ImGui::MenuItem("上移", nullptr, false, local))
                        core::features::post([this, i, position] { edit(i, position, -1); });
                    if (ImGui::MenuItem("下移", nullptr, false, local))
                        core::features::post([this, i, position] { edit(i, position, 1); });
                    if (ImGui::BeginMenu("删除"))
                    {
                        if (ImGui::MenuItem("确认删除"))
                            core::features::post([this, i, position] { edit(i, position, 0); });
                        ImGui::EndMenu();
                    }
                }
                ImGui::EndPopup();
            }
            ImGui::PopID();
        }

        if (!matched && !positions.empty()) ImGui::TextDisabled("没有匹配的位置");

        constexpr const char* goLabel = ICON_FA_LOCATION_ARROW "  前往";
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - iconButtonWidth(goLabel) -
                                style.ItemSpacing.x);
        ImGui::InputScalarN("##coordinates",
                            ImGuiDataType_Double,
                            m_coordinates.data(),
                            3,
                            nullptr,
                            nullptr,
                            "%.0f");
        ImGui::SetItemTooltip("当前地图上的 X, Y, Z");
        ImGui::SameLine();
        if (ImGui::Button(goLabel))
            core::features::post([this, at = m_coordinates]
                                 { teleportTo({at[0], at[1], at[2]}, "坐标"); });

        ImGui::BeginDisabled(!m_hasUndo);
        if (ImGui::Button(ICON_FA_ROTATE_LEFT "  撤销上次传送", {-FLT_MIN, 0.0f}))
        {
            core::features::post(
                [this]
                {
                    if (m_undo) request(*m_undo);
                });
        }
        ImGui::EndDisabled();
    }

    void Teleport::saveCurrent(std::string name)
    {
        std::vector<SavedPosition> positions = m_positions.get();
        auto& roles = roleManager();
        if (!currentMapId() || !roles.Ca_GetCurrentCharacter())
            throw std::runtime_error("正在等待玩家和地图");
        auto saved = toSaved(std::move(name), roles);
        if (std::ranges::find(positions, saved) != positions.end())
            throw std::runtime_error("位置已保存");
        positions.push_back(std::move(saved));
        m_positions.set(std::move(positions));
    }

    void Teleport::edit(std::size_t index, const SavedPosition& expected, int direction)
    {
        auto positions = m_positions.get();
        if (index >= positions.size() || positions[index] != expected)
            throw std::runtime_error("列表已改变，请重新选择位置。");
        if (!direction)
            positions.erase(positions.begin() + index);
        else
        {
            auto next = static_cast<std::ptrdiff_t>(index) + direction;
            while (next >= 0 && next < std::ssize(positions) &&
                   esp::mapOf(positions[next].mapId) != esp::mapOf(expected.mapId))
                next += direction;
            if (next < 0 || next >= std::ssize(positions)) return;
            std::swap(positions[index], positions[next]);
        }
        m_positions.set(std::move(positions));
    }

    void Teleport::teleportTo(const SDK::FVector& location, std::string name)
    {
        request({.name = std::move(name),
                 .mapId = currentMapId(),
                 .location = {location.X, location.Y, location.Z}});
    }

    std::vector<SavedPosition> Teleport::stopsOnCurrentMap() const
    {
        std::vector<SavedPosition> stops = m_positions.get();
        std::erase_if(stops,
                      [map = currentMapId()](const SavedPosition& stop)
                      { return !map || esp::mapOf(stop.mapId) != esp::mapOf(map); });
        return stops;
    }

    void Teleport::request(SavedPosition target)
    {
        if (!std::ranges::all_of(target.location,
                                 [](double value) { return std::isfinite(value); }))
            throw std::runtime_error("传送坐标无效");
        if (m_pending) throw std::runtime_error("传送正在进行");
        if (target.mapId <= 0 || esp::mapOf(target.mapId) != esp::mapOf(currentMapId()))
            throw std::runtime_error(std::format("'{}' 保存在另一张地图上", target.name));
        m_pending = std::move(target);
        m_pendingSeconds = 0.0f;
        m_heldSeconds = 0.0f;
        m_dismountRequested = false;
        m_moved = false;
    }

    void Teleport::onTick(float deltaSeconds)
    {
        const auto map = currentMapId();
        const auto profile = core::config::activeProfile();
        if (esp::mapOf(m_map.exchange(map)) != esp::mapOf(map) || profile != m_profile)
        {
            if (!m_profile.empty()) m_pending.reset();
            m_profile = profile;
            m_undo.reset();
            m_hasUndo = false;
        }
        if (!m_pending) return;

        auto* roleManager = sdk::getSystem<SDK::USPRoleManagerSystem>();
        m_pendingSeconds += deltaSeconds;
        if (!roleManager || esp::mapOf(m_pending->mapId) != esp::mapOf(map) ||
            m_pendingSeconds > (m_moved ? dismountTimeout + maxHoldSeconds : dismountTimeout))
        {
            m_pending.reset();
            core::ui::notify::push(core::ui::notify::Type::error, "传送已中断");
            return;
        }

        if (roleManager->Vr_IsRidingState())
        {
            if (!std::exchange(m_dismountRequested, true)) roleManager->QuickGetOffVehicle();
            return;
        }
        SDK::USPCommonMoveComponent* move = movement(*roleManager);
        if (!move) return;

        if (!m_moved)
        {
            m_undo = toSaved("撤销", *roleManager);
            m_hasUndo = true;
            m_moved = true;
        }
        const SDK::FTransform target = toTransform(*m_pending);
        move->CorrectionLocation(debugCaller, target.Translation, true, false, true);

        m_heldSeconds += deltaSeconds;
        auto* transmit = sdk::getSystem<SDK::USPTransmitSystem>();
        const bool streamed = !transmit || transmit->IsLocationStreamingCompletedInWP(target);
        if ((streamed && m_heldSeconds >= minHoldSeconds) || m_heldSeconds >= maxHoldSeconds)
            m_pending.reset();
    }

} // namespace cheat::features
