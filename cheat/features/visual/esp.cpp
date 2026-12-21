#include "pch.h"

#include "cheat/features/visual/esp.h"

#include "cheat/features/register.h"
#include "core/ui/theme.h"

#include <imgui_internal.h>

#include <cmath>
#include <numbers>

namespace cheat::features
{
    namespace
    {

        constexpr float refreshInterval = 0.5f;
        constexpr double centimetersPerMeter = 100.0;
        // Monsters walk, so entities just outside the range at a refresh are kept for updates.
        constexpr double refreshRangeSlack = 1.25;
        constexpr std::size_t maxMarks = 200;
        constexpr std::size_t monstersToLog = 16;
        constexpr std::size_t classesToLog = 24;
        constexpr int stateChangesToLog = 16;
        constexpr std::int64_t eliteTier = 2;
        constexpr std::int64_t bossTier = 3;
        // SMC_Common_Puzzle.PuzzleStateType
        constexpr std::int64_t puzzlePlaying = 6;
        constexpr std::int64_t puzzleFinished = 7;
        constexpr std::int64_t puzzleFinishing = 8;
        // SMC_Common_Puzzle.PuzzleInitStateType.Finish
        constexpr std::int64_t puzzleLoadedFinished = 2;
        constexpr std::string_view stateFlowMap = "InterActingObjectStateMap";
        constexpr std::string_view pickupConfirmed = "LogicEvent_CollectSuccess";
        // Where a pickup is on offer, so a flow that returns here can be taken again.
        constexpr std::int32_t readyState = 0;

        // The states an object only reaches after the server confirmed its pickup, from Lua's
        // copy of the object's state flow. They differ by object: a postbox ends in other states
        // than the ones C_CollectSystemConst names.
        std::vector<std::int32_t> takenStates(std::uintptr_t stateFlowItem)
        {
            struct Transition
            {
                std::int32_t from = 0;
                std::int32_t to = 0;
            };
            std::vector<Transition> transitions;
            std::vector<std::int32_t> taken;
            const auto add = [&taken](std::int32_t state)
            {
                if (state != readyState && std::ranges::find(taken, state) == taken.end())
                    taken.push_back(state);
            };
            for (const sdk::lua::Entry& entry : sdk::lua::entries(
                     lua_modules::follow(stateFlowItem, {"StateFlowLoader", "StateFlowConfig"})))
            {
                if (entry.value.tag != sdk::lua::Tag::table) continue;
                const std::uintptr_t config = entry.value.object();
                const auto from = sdk::lua::field(config, "FromStateIndex").integer();
                const auto to = sdk::lua::field(config, "ToStateIndex").integer();
                if (!from || !to) continue;
                transitions.push_back(
                    {static_cast<std::int32_t>(*from), static_cast<std::int32_t>(*to)});
                for (const sdk::lua::Entry& condition :
                     sdk::lua::entries(lua_modules::tableField(config, "ConditionGroup")))
                {
                    if (condition.value.tag != sdk::lua::Tag::table) continue;
                    const auto event = sdk::lua::toString(
                        sdk::lua::field(condition.value.object(), "LogicEventKey"));
                    if (event && event->starts_with(pickupConfirmed)) add(transitions.back().to);
                }
            }
            for (std::size_t i = 0; i < taken.size(); ++i)
            {
                for (const Transition& transition : transitions)
                    if (transition.from == taken[i]) add(transition.to);
            }
            return taken;
        }

        float stroke(float value)
        {
            return std::isfinite(value) ? std::clamp(value, 1.0f, 6.0f) : 1.0f;
        }

        ImU32 shadow(ImU32 color)
        {
            return core::ui::theme::withAlpha(color & IM_COL32_A_MASK, 0.8f);
        }

        void markerBox(ImDrawList& draw, ImRect box, ImU32 color, float width)
        {
            draw.AddRect(box.Min, box.Max, shadow(color), 0.0f, width + 2.0f);
            draw.AddRect(box.Min, box.Max, color, 0.0f, width);
        }

        void markerLabel(ImDrawList& draw, ImVec2 top, const char* text, ImU32 color,
                         bool background)
        {
            const ImVec2 size = ImGui::CalcTextSize(text);
            const ImVec2 pos{std::round(top.x - size.x * 0.5f), std::round(top.y - size.y - 7.0f)};
            const ImU32 shade = shadow(color);
            if (background)
            {
                const ImVec2 pad{5.0f, 2.0f};
                draw.AddRectFilled(pos - pad, pos + size + pad, shade, 4.0f);
            }
            else
            {
                draw.AddText(pos + ImVec2(-1, 0), shade, text);
                draw.AddText(pos + ImVec2(1, 0), shade, text);
                draw.AddText(pos + ImVec2(0, -1), shade, text);
                draw.AddText(pos + ImVec2(0, 1), shade, text);
            }
            draw.AddText(pos, color, text);
        }

        // Overworld monsters are UObjects without bounds; roughly a standing humanoid.
        const SDK::FVector defaultBoxExtent{40.0, 40.0, 90.0};
        // Interaction triggers make some actors' bounds far larger than what is visible.
        constexpr double maxBoxExtent = 300.0;

        double dot(const SDK::FVector& a, const SDK::FVector& b)
        {
            return a.X * b.X + a.Y * b.Y + a.Z * b.Z;
        }

        struct Axes
        {
            SDK::FVector forward;
            SDK::FVector right;
            SDK::FVector up;
        };

        // FRotationMatrix axes.
        Axes axesOf(const SDK::FRotator& rotation)
        {
            constexpr double toRadians = std::numbers::pi / 180.0;
            const double sp = std::sin(rotation.Pitch * toRadians);
            const double cp = std::cos(rotation.Pitch * toRadians);
            const double sy = std::sin(rotation.Yaw * toRadians);
            const double cy = std::cos(rotation.Yaw * toRadians);
            const double sr = std::sin(rotation.Roll * toRadians);
            const double cr = std::cos(rotation.Roll * toRadians);
            return {
                {cp * cy, cp * sy, sp},
                {sr * sp * cy - cr * sy, sr * sp * sy + cr * cy, -sr * cp},
                {-(cr * sp * cy + sr * sy), cy * sr - cr * sp * sy, cr * cp},
            };
        }

        // The camera FOV is horizontal.
        std::optional<ImVec2> project(const SDK::FVector& cameraLocation, float fov,
                                      const Axes& axes, const SDK::FVector& world,
                                      const ImVec2& screen)
        {
            const SDK::FVector delta = world - cameraLocation;
            const double depth = dot(delta, axes.forward);
            if (depth < 1.0) return std::nullopt;
            const double focal = screen.x * 0.5 / std::tan(fov * std::numbers::pi / 360.0);
            return ImVec2{
                static_cast<float>(screen.x * 0.5 + dot(delta, axes.right) * focal / depth),
                static_cast<float>(screen.y * 0.5 - dot(delta, axes.up) * focal / depth),
            };
        }

        std::optional<ImRect> projectBox(const SDK::FVector& cameraLocation, float fov,
                                         const Axes& axes, const SDK::FVector& center,
                                         const SDK::FVector& extent, const ImVec2& screen)
        {
            ImRect rect(FLT_MAX, FLT_MAX, -FLT_MAX, -FLT_MAX);
            for (int corner = 0; corner < 8; ++corner)
            {
                const SDK::FVector point{center.X + (corner & 1 ? extent.X : -extent.X),
                                         center.Y + (corner & 2 ? extent.Y : -extent.Y),
                                         center.Z + (corner & 4 ? extent.Z : -extent.Z)};
                const std::optional<ImVec2> projected =
                    project(cameraLocation, fov, axes, point, screen);
                if (!projected) return std::nullopt;
                rect.Add(*projected);
            }
            return rect;
        }

        void labelMonster(std::string& label, std::int64_t& tier, const esp::MonsterLabel* monster,
                          std::int64_t id)
        {
            if (!monster)
            {
                label = std::format("Monster {}", id);
                return;
            }
            tier = monster->tier;
            label = tier >= bossTier    ? monster->name + " [首领]"
                    : tier == eliteTier ? monster->name + " [精英]"
                                        : monster->name;
        }

        // The manager's key for a runtime monster ID says which member of its cluster it is.
        std::unordered_map<std::int32_t, SDK::FMonsterInstanceKey> monsterKeys()
        {
            std::unordered_map<std::int32_t, SDK::FMonsterInstanceKey> keys;
            if (const auto* manager = sdk::getSystem<SDK::UNPCMonsterManager>())
            {
                for (const auto& monster : manager->MonsterContainer.ClusterMonsterHash)
                    keys.emplace(monster.Value(), monster.Key());
            }
            return keys;
        }

        template <class Setting>
        void categoryRow(Setting& setting)
        {
            ImVec4 color = ImGui::ColorConvertU32ToFloat4(setting.color.get());
            ImGui::PushID(setting.label);
            if (ImGui::ColorEdit4("##color",
                                  &color.x,
                                  ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_NoLabel |
                                      ImGuiColorEditFlags_AlphaBar))
                setting.color.set(ImGui::ColorConvertFloat4ToU32(color));
            ImGui::PopID();
            ImGui::SameLine();
            core::ui::toggle(setting.label, setting.shown);
        }

    } // namespace

    Esp::Esp()
        : Feature({
              .id = "esp",
              .name = "悬浮标记",
              .section = sections::esp,
              .configSection = sections::visual,
              .description = "选择显示哪些标记以及它们的外观。",
          })
    {
    }

    void Esp::drawMenu()
    {
        const bool wide = ImGui::GetContentRegionAvail().x >= 650.0f;
        ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, {18.0f, 4.0f});
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {12.0f, 8.0f});
        if (ImGui::BeginTable("##esp-options",
                              wide ? 2 : 1,
                              ImGuiTableFlags_SizingStretchSame |
                                  (wide ? ImGuiTableFlags_BordersInnerV : 0)))
        {
            ImGui::TableNextColumn();
            ImGui::SeparatorText("世界过滤");
            const bool showClear = m_filter.IsActive();
            ImGui::SetNextItemWidth(
                showClear ? -ImGui::GetFrameHeight() - ImGui::GetStyle().ItemSpacing.x : -FLT_MIN);
            ImGui::InputTextWithHint("##filter",
                                     "筛选类别",
                                     m_filter.InputBuf,
                                     IM_ARRAYSIZE(m_filter.InputBuf));
            if (ImGui::IsItemEdited()) m_filter.Build();
            if (showClear)
            {
                ImGui::SameLine();
                if (ImGui::Button("x##clear", {ImGui::GetFrameHeight(), 0})) m_filter.Clear();
                ImGui::SetItemTooltip("清除过滤");
            }
            bool found = false;
            for (CategorySetting& category : m_categories)
            {
                if (!m_filter.PassFilter(category.label)) continue;
                categoryRow(category);
                found = true;
            }
            if (!found) ImGui::TextDisabled("没有匹配的类别");
            ImGui::Separator();
            core::ui::toggle("隐藏已打开、已收集和已解开", m_hideCollected);

            ImGui::TableNextColumn();
            ImGui::SeparatorText("显示");
            core::ui::sliderFloat("最大距离", m_maxDistance, 10.0f, 1000.0f, "%.0f m");
            core::ui::toggle("名称", m_showNames);
            core::ui::toggle("距离", m_showDistance);
            const bool labels = m_showNames || m_showDistance;
            if (labels)
            {
                core::ui::sliderInt("标签大小", m_textSize, 12, 32, "%d px");
                core::ui::toggle("标签背景", m_labelBackground);
            }
            core::ui::toggle("连线", m_lines);
            if (m_lines)
                core::ui::sliderFloat("线宽", m_lineWidth, 1.0f, 6.0f, "%.1f px");
            core::ui::toggle("方框", m_boxes);
            if (m_boxes) core::ui::sliderFloat("方框线宽", m_boxWidth, 1.0f, 6.0f, "%.1f px");

            const float fontSize = static_cast<float>(std::clamp(m_textSize.get(), 12, 32));
            const ImVec2 start = ImGui::GetCursorScreenPos();
            const ImVec2 size{ImGui::GetContentRegionAvail().x, 64.0f + (labels ? fontSize : 0.0f)};
            ImGui::Dummy(size);
            if (ImGui::IsItemVisible())
            {
                auto& list = *ImGui::GetWindowDrawList();
                list.AddRectFilled(start, start + size, core::ui::theme::frameBg, 7);
                const ImVec2 bottom = start + ImVec2(size.x * 0.5f, size.y - 16);
                const ImVec2 top = bottom - ImVec2(0, 26);
                const ImU32 color = m_categories[1].color.get();
                if (m_lines)
                    list.AddLine(
                        start + ImVec2(14, size.y - 10), bottom, color, stroke(m_lineWidth));
                if (m_boxes)
                    markerBox(list,
                              {top - ImVec2(18, 0), bottom + ImVec2(18, 0)},
                              color,
                              stroke(m_boxWidth));
                else
                    list.AddCircleFilled(bottom, 3, color);
                if (labels)
                {
                    const char* example =
                        m_showNames ? (m_showDistance ? "Crate [12m]" : "Crate") : "[12m]";
                    ImGui::PushFont(nullptr, fontSize);
                    markerLabel(list,
                                m_boxes ? top : bottom - ImVec2(0, 12),
                                example,
                                color,
                                m_labelBackground);
                    ImGui::PopFont();
                }
            }

            ImGui::SeparatorText("怪物");
            core::ui::toggle("大世界怪物", m_overworldMonsters);
            core::ui::toggle("战斗怪物", m_battleMonsters);
            static constexpr std::array<const char*, 3> tiers{
                "全部", "精英与首领", "仅首领"};
            core::ui::combo("等级", m_minimumTier, tiers);
            core::ui::colorEdit("普通", m_monsterColor);
            core::ui::colorEdit("精英", m_eliteColor);
            core::ui::colorEdit("首领", m_bossColor);
            ImGui::EndTable();
        }
        ImGui::PopStyleVar(2);
        static constexpr std::array<const char*, 4> states{
            "启用 ESP 以加载名称。",
            "正在加载游戏内名称...",
            "游戏内名称已加载。",
            "使用内部名称。",
        };
        ImGui::TextDisabled("%s", states[static_cast<std::size_t>(m_names->state())]);
    }

    void Esp::drawOverlay()
    {
        std::shared_ptr<const Frame> frame;
        {
            std::scoped_lock lock(m_frameMutex);
            frame = m_frame;
        }
        if (!frame) return;

        const ImVec2 screen = ImGui::GetIO().DisplaySize;
        const View& view = frame->view;
        const Axes axes = axesOf(view.rotation);
        ImDrawList* draw = ImGui::GetBackgroundDrawList();

        ImVec2 lineOrigin{screen.x * 0.5f, screen.y};
        if (frame->player)
        {
            if (const std::optional<ImVec2> player =
                    project(view.location, view.fov, axes, *frame->player, screen))
                lineOrigin = *player;
        }

        const float lineWidth = stroke(m_lineWidth);
        const float boxWidth = stroke(m_boxWidth);
        const bool background = m_labelBackground;
        const float fontSize = static_cast<float>(std::clamp(m_textSize.get(), 12, 32));
        struct Label
        {
            const Mark* mark;
            ImVec2 top;
        };
        std::array<Label, maxMarks> labels;
        std::size_t count = 0;
        for (const Mark& mark : frame->marks)
        {
            const std::optional<ImVec2> point =
                project(view.location, view.fov, axes, mark.location, screen);
            if (!point) continue;

            ImVec2 top = *point;
            ImVec2 bottom = *point;
            const std::optional<ImRect> box =
                mark.boxExtent.X > 0.0
                    ? projectBox(
                          view.location, view.fov, axes, mark.boxCenter, mark.boxExtent, screen)
                    : std::nullopt;
            if (box)
            {
                markerBox(*draw, *box, mark.color, boxWidth);
                top = {box->GetCenter().x, box->Min.y - boxWidth * 0.5f};
                bottom = {box->GetCenter().x, box->Max.y};
            }
            else
            {
                draw->AddCircleFilled(*point, 3.0f, mark.color);
            }
            if (frame->lines) draw->AddLine(lineOrigin, bottom, mark.color, lineWidth);
            if (!mark.text.empty() && count < labels.size()) labels[count++] = {&mark, top};
        }
        // Paint nearby labels last so other markers' lines cannot cross their text.
        ImGui::PushFont(nullptr, fontSize);
        while (count)
        {
            const auto& [mark, top] = labels[--count];
            markerLabel(*draw, top, mark->text.c_str(), mark->color, background);
        }
        ImGui::PopFont();
    }

    void Esp::onTick(float deltaSeconds)
    {
        const SDK::APlayerController* controller = sdk::getLocalPlayerController();
        const SDK::APlayerCameraManager* camera =
            controller ? controller->PlayerCameraManager : nullptr;
        if (!camera)
        {
            onDisable();
            return;
        }
        m_names->update();

        if (const SDK::UWorld* world = sdk::getWorld(); world != m_world)
        {
            m_world = world;
            m_classes.clear();
            m_entities.clear();
            m_states.clear();
            m_takenStates.clear();
            m_sinceRefresh = refreshInterval;
        }

        const View view{
            camera->GetCameraLocation(), camera->GetCameraRotation(), camera->GetFOVAngle()};
        const Settings current = settings();
        m_sinceRefresh += deltaSeconds;
        if (m_sinceRefresh >= refreshInterval)
        {
            m_sinceRefresh = 0.0f;
            const std::shared_ptr<const esp::Names> names = m_names->names();
            refresh(view, current, names.get());
        }
        else
        {
            updateMonsters();
        }
        publish(view, current);
    }

    void Esp::onDisable()
    {
        m_entities.clear();
        m_solvedPieces.clear();
        m_takenStates.clear();
        m_unreadFlows.clear();
        std::scoped_lock lock(m_frameMutex);
        m_frame.reset();
    }

    bool Esp::Settings::shows(const Entity& entity) const
    {
        if (entity.kind == Kind::monster || entity.kind == Kind::battleMonster)
            return (entity.kind == Kind::monster ? overworldMonsters : battleMonsters) &&
                   std::max<std::int64_t>(entity.tier, 1) >= minimumTier;
        return shown[static_cast<std::size_t>(entity.category)] &&
               !(hideCollected && entity.collected);
    }

    ImU32 Esp::Settings::colorOf(const Entity& entity) const
    {
        if (entity.kind == Kind::monster || entity.kind == Kind::battleMonster)
            return tierColors[static_cast<std::size_t>(
                std::clamp<std::int64_t>(entity.tier, 1, bossTier) - 1)];
        return colors[static_cast<std::size_t>(entity.category)];
    }

    Esp::Settings Esp::settings() const
    {
        Settings result{
            .overworldMonsters = m_overworldMonsters,
            .battleMonsters = m_battleMonsters,
            .minimumTier = m_minimumTier + 1,
            .hideCollected = m_hideCollected,
            .boxes = m_boxes,
            .range = m_maxDistance * centimetersPerMeter,
            .tierColors = {m_monsterColor, m_eliteColor, m_bossColor},
        };
        for (std::size_t i = 0; i < m_categories.size(); ++i)
        {
            result.shown[i] = m_categories[i].shown;
            result.colors[i] = m_categories[i].color;
        }
        return result;
    }

    const Esp::ClassInfo& Esp::classOf(const SDK::UClass* type)
    {
        if (const auto it = m_classes.find(type); it != m_classes.end()) return it->second;
        ClassInfo info;
        if (type->IsSubclassOf(SDK::UNPCMonsterInstanceBase::StaticClass()))
            info.kind = Kind::monster;
        else if (type->IsSubclassOf(SDK::ASPPuzzleInstanceActor::StaticClass()))
            info.kind = Kind::puzzle;
        else if (type->IsSubclassOf(SDK::AInteractingActor::StaticClass()))
            info.kind = Kind::interactable;
        if (info.kind == Kind::puzzle || info.kind == Kind::interactable)
        {
            info.name = type->GetName();
            info.object = esp::classifyObject(info.name, type->Outer ? type->Outer->GetName() : "");
            if (info.kind == Kind::puzzle) info.object.category = esp::ObjectCategory::puzzle;
        }
        return m_classes.emplace(type, std::move(info)).first->second;
    }

    // Walks all of GObjects every refresh (about 0.5M objects).
    void Esp::refresh(const View& view, const Settings& settings, const esp::Names* names)
    {
        m_entities.clear();
        m_solvedPieces.clear();
        m_unreadFlows.clear();
        if (settings.hideCollected) readSolvedPieces();
        const double range = settings.range * refreshRangeSlack;
        const MonsterKeys keys = settings.overworldMonsters ? monsterKeys() : MonsterKeys{};
        const std::int32_t count = SDK::UObject::GObjects->Num();
        for (std::int32_t i = 0; i < count; ++i)
        {
            SDK::UObject* object = SDK::UObject::GObjects->GetByIndex(i);
            if (!object || !object->Class) continue;
            const ClassInfo& type = classOf(object->Class);
            if (type.kind == Kind::none || object->IsDefaultObject()) continue;

            Entity entity{.object = object, .kind = type.kind};
            if (type.kind == Kind::monster)
            {
                if (!settings.overworldMonsters) continue;
                entity.location =
                    static_cast<const SDK::UNPCMonsterInstanceBase&>(*object).GetLocation();
                if ((entity.location - view.location).Magnitude() > range) continue;
                labelNpcMonster(entity, keys, names);
                measure(entity, nullptr, settings);
                m_entities.push_back(std::move(entity));
                continue;
            }
            if (!settings.shown[static_cast<std::size_t>(type.object.category)]) continue;
            const auto& actor = static_cast<const SDK::AActor&>(*object);
            entity.location = actor.K2_GetActorLocation();
            if ((entity.location - view.location).Magnitude() > range) continue;
            entity.category = type.object.category;
            entity.label = type.object.name;
            if (type.kind == Kind::interactable)
            {
                const auto& interacting = static_cast<const SDK::AInteractingActor&>(actor);
                entity.collected =
                    settings.hideCollected &&
                    (isTaken(interacting) || (names && names->isCollected(interacting)));
                if (names) labelInteractable(entity, interacting, type, *names);
            }
            measure(entity, &actor, settings);
            m_entities.push_back(std::move(entity));
        }
        learnTakenStates();
        addBattleMonsters(view, settings, names);
    }

    // A finished puzzle keeps its objects, in whatever state each one ended. One solved in an
    // earlier session is created as finished and loads only its permanent objects, unless its
    // task starts it again.
    void Esp::readSolvedPieces()
    {
        constexpr std::string_view puzzles = "CurrentPuzzleInstanceList";
        const std::uintptr_t manager =
            m_puzzleManager.get(*m_lua, "PuzzleModule", "PuzzleManager", puzzles);
        for (const sdk::lua::Entry& puzzle :
             sdk::lua::entries(lua_modules::tableField(manager, puzzles)))
        {
            if (puzzle.value.tag != sdk::lua::Tag::table) continue;
            const auto state = sdk::lua::field(puzzle.value.object(), "PuzzleState").integer();
            const auto loaded = sdk::lua::field(puzzle.value.object(), "PuzzleInitState").integer();
            const bool finished = state == puzzleFinished || state == puzzleFinishing ||
                                  (loaded == puzzleLoadedFinished && state != puzzlePlaying);
            if (!finished) continue;
            for (const sdk::lua::Entry& object :
                 sdk::lua::entries(lua_modules::tableField(puzzle.value.object(), "PuzzleObjects")))
            {
                if (object.value.tag != sdk::lua::Tag::table) continue;
                const std::uintptr_t handle =
                    lua_modules::tableField(object.value.object(), "ObjectHandle");
                if (!handle) continue;
                if (const auto instance =
                        sdk::lua::field(handle, "InteractingObjectInstanceID").integer())
                    m_solvedPieces.insert(static_cast<std::int32_t>(*instance));
            }
        }
    }

    bool Esp::isTaken(const SDK::AInteractingActor& actor)
    {
        const std::int32_t instance = actor.InteractingObjectInstanceID;
        if (actor.bInDestroyState || m_solvedPieces.contains(instance)) return true;
        const auto known = m_takenStates.find(actor.InteractingObjectTypeID);
        if (known == m_takenStates.end())
        {
            m_unreadFlows.emplace(instance, actor.InteractingObjectTypeID);
            return false;
        }
        return std::ranges::find(known->second, actor.InteractingObjectCurrentStateIndex) !=
               known->second.end();
    }

    // One pass over Lua's objects for every type met for the first time. A type Lua holds no
    // flow for is remembered as having no taken states.
    void Esp::learnTakenStates()
    {
        if (m_unreadFlows.empty()) return;
        const std::uintptr_t system =
            m_stateFlows.get(*m_lua, "InteractingObjectSubModule", "StateFlowSystem", stateFlowMap);
        if (!system) return;
        for (const sdk::lua::Entry& entry :
             sdk::lua::entries(lua_modules::tableField(system, stateFlowMap)))
        {
            const auto instance = entry.key.integer();
            if (!instance || entry.value.tag != sdk::lua::Tag::table) continue;
            const auto unread = m_unreadFlows.find(static_cast<std::int32_t>(*instance));
            if (unread == m_unreadFlows.end() || m_takenStates.contains(unread->second)) continue;
            const auto& states =
                m_takenStates.emplace(unread->second, takenStates(entry.value.object()))
                    .first->second;
            if (states.empty() || m_takenLogged++ >= classesToLog) continue;
            std::string list;
            for (const std::int32_t state : states)
                list += std::format("{}{}", list.empty() ? "" : " ", state);
            LOG_INFO("ESP: entry {} is taken in states {}", unread->second, list);
        }
        for (const auto& [instance, type] : m_unreadFlows)
            m_takenStates.try_emplace(type);
    }

    // UNPCMonsterInstanceBase::TemplateID is the monster's patrol cluster, not a monster type.
    void Esp::labelNpcMonster(Entity& entity, const MonsterKeys& keys, const esp::Names* names)
    {
        const auto& monster =
            static_cast<const SDK::UNPCMonsterInstanceBase&>(*entity.object.get());
        const std::int32_t cluster = monster.TemplateID;
        const auto found = keys.find(monster.ID);
        const SDK::FMonsterInstanceKey* key =
            found != keys.end() && found->second.ClusterTemplateID == cluster ? &found->second
                                                                              : nullptr;
        const bool trackable = key && key->Category == SDK::ENPCMonsterCategory::Trackable;
        // Static clusters are rows of the cluster table; task and dungeon clusters are spawned
        // from the template table, which reuses some of the same IDs.
        const bool templateCluster = key && key->ClusterType != SDK::ENPCMonsterClusterType::Static;
        const std::optional<std::int64_t> member =
            key ? std::optional<std::int64_t>(key->MonsterInstanceID) : std::nullopt;

        std::int64_t patrolType = 0;
        std::int64_t otherType = 0;
        const esp::MonsterLabel* label = nullptr;
        if (names && !trackable)
        {
            patrolType = names->patrolType(templateCluster, cluster, member);
            otherType = names->patrolType(!templateCluster, cluster, member);
            if (!patrolType) patrolType = otherType;
            label = names->monsterByPatrolType(patrolType);
        }
        // Trackables have an avatar but no battle monster, so the tables hold no name for them.
        if (trackable)
            entity.label = "追踪目标";
        else
            labelMonster(entity.label, entity.tier, label, patrolType ? patrolType : cluster);

        if (!names || !names->hasDisplayNames() || m_loggedMonsters.size() >= monstersToLog ||
            !m_loggedMonsters.insert(static_cast<std::int64_t>(cluster) << 16 | member.value_or(0))
                 .second)
            return;
        LOG_INFO("ESP binding: monster {} cluster {} key [{}] -> patrol type {} (other table {}) "
                 "-> {}",
                 monster.ID,
                 cluster,
                 found != keys.end() ? std::format("cluster {} type {} category {} member {}",
                                                   found->second.ClusterTemplateID,
                                                   static_cast<int>(found->second.ClusterType),
                                                   static_cast<int>(found->second.Category),
                                                   found->second.MonsterInstanceID)
                                     : std::string("none"),
                 patrolType,
                 otherType,
                 label || trackable ? entity.label : std::string("无匹配"));
    }

    void Esp::addBattleMonsters(const View& view, const Settings& settings, const esp::Names* names)
    {
        if (!settings.battleMonsters) return;
        auto* system = sdk::getSystem<SDK::USPBattleMonsterSystem>();
        if (!system) return;
        const double range = settings.range * refreshRangeSlack;
        // The returned array is engine-allocated and never freed here.
        for (SDK::AActor* actor : system->K2_GetAllMonsters())
        {
            if (!actor) continue;
            Entity entity{.object = actor,
                          .kind = Kind::battleMonster,
                          .location = actor->K2_GetActorLocation()};
            if ((entity.location - view.location).Magnitude() > range) continue;

            std::int32_t instance = 0;
            std::int32_t archetype = 0;
            system->GetMonsterIDsByActor(actor, &instance, &archetype);
            const esp::MonsterLabel* label = nullptr;
            if (names)
            {
                label = names->monsterByArchetype(archetype);
                if (!label) label = names->monsterByInstance(instance);
            }
            labelMonster(entity.label, entity.tier, label, archetype);
            measure(entity, actor, settings);
            m_entities.push_back(std::move(entity));
        }
    }

    // InteractingObjectInstanceID is a runtime counter, so the collection comes from where the
    // actor stands and from its entry.
    void Esp::labelInteractable(Entity& entity, const SDK::AInteractingActor& actor,
                                const ClassInfo& type, const esp::Names& names)
    {
        esp::Interactable described = esp::describe(
            type.object, type.name, actor.InteractingObjectTypeID, entity.location, &names);
        const esp::Names::Bound bound = described.bound;
        if (!bound.collection) return;
        entity.category = described.category;
        entity.label = std::move(described.label);

        // Whether the state index holds C_CollectSystemConst state IDs is not confirmed in game;
        // the two logs below show it.
        const std::int32_t state = actor.InteractingObjectCurrentStateIndex;
        if (!names.hasDisplayNames()) return;

        const bool hidden = actor.bHidden;
        if (m_loggedClasses.size() < classesToLog && m_loggedClasses.insert(actor.Class).second)
        {
            LOG_INFO("ESP binding: {} entry {} -> {} via {} (state {}, hidden {})",
                     type.name,
                     actor.InteractingObjectTypeID,
                     entity.label,
                     bound.point   ? std::format("world point {}", bound.point->id)
                     : bound.exact ? std::string("entry")
                                   : std::string("共享条目"),
                     state,
                     hidden);
        }
        const auto [known, added] = m_states.try_emplace(actor.InteractingObjectInstanceID, state);
        if (added || known->second == state) return;
        if (m_stateChangesLogged++ < stateChangesToLog)
        {
            LOG_INFO("ESP state: {} instance {} state {} -> {} (destroy {}, hidden {})",
                     type.name,
                     actor.InteractingObjectInstanceID,
                     known->second,
                     state,
                     actor.bInDestroyState,
                     hidden);
        }
        known->second = state;
    }

    // Bounds are taken at refresh and follow the actor's location between refreshes.
    void Esp::measure(Entity& entity, const SDK::AActor* actor, const Settings& settings) const
    {
        if (!settings.boxes) return;
        if (!actor)
        {
            entity.boxExtent = defaultBoxExtent;
            return;
        }
        SDK::FVector origin;
        SDK::FVector extent;
        actor->GetActorBounds(false, &origin, &extent, false);
        entity.boxOffset = origin - entity.location;
        entity.boxExtent = {std::min(extent.X, maxBoxExtent),
                            std::min(extent.Y, maxBoxExtent),
                            std::min(extent.Z, maxBoxExtent)};
    }

    void Esp::updateMonsters()
    {
        std::erase_if(m_entities, [](const Entity& entity) { return !entity.object.get(); });
        for (Entity& entity : m_entities)
        {
            if (entity.kind == Kind::monster)
                entity.location =
                    static_cast<SDK::UNPCMonsterInstanceBase*>(entity.object.get())->GetLocation();
            else if (entity.kind == Kind::battleMonster)
                entity.location =
                    static_cast<SDK::AActor*>(entity.object.get())->K2_GetActorLocation();
        }
    }

    void Esp::publish(const View& view, const Settings& settings)
    {
        auto frame = std::make_shared<Frame>();
        frame->view = view;
        frame->lines = m_lines;
        if (frame->lines)
        {
            const auto* roleManager = sdk::getSystem<SDK::USPRoleManagerSystem>();
            if (const SDK::AActor* character =
                    roleManager ? roleManager->Ca_GetCurrentCharacter() : nullptr)
                frame->player = character->K2_GetActorLocation();
        }

        const bool showNames = m_showNames;
        const bool showDistance = m_showDistance;
        for (const Entity& entity : m_entities)
        {
            const double distance = (entity.location - view.location).Magnitude();
            if (distance > settings.range || !settings.shows(entity)) continue;

            std::string text = showNames ? entity.label : std::string();
            if (showDistance)
                text += std::format(
                    "{}[{:.0f}m]", text.empty() ? "" : " ", distance / centimetersPerMeter);
            frame->marks.push_back({
                .text = std::move(text),
                .color = settings.colorOf(entity),
                .location = entity.location,
                .boxCenter = entity.location + entity.boxOffset,
                .boxExtent = entity.boxExtent,
                .distance = distance,
            });
        }
        std::ranges::sort(frame->marks, {}, &Mark::distance);
        if (frame->marks.size() > maxMarks) frame->marks.resize(maxMarks);

        std::scoped_lock lock(m_frameMutex);
        m_frame = std::move(frame);
    }

} // namespace cheat::features
