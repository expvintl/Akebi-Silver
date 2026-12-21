#include "pch.h"

#include "cheat/features/world/auto_loot.h"

#include "cheat/features/register.h"
#include "cheat/features/umg.h"
#include "cheat/features/world/loot_range.h"
#include "core/ui/menu.h"

#include <cppsdk/SDK/UMG_Common_InteractingObject_classes.hpp>

namespace cheat::features
{
    namespace
    {

        using namespace std::chrono_literals;
        namespace lua = sdk::lua;
        using Row = SDK::UUMG_Common_InteractingObject_C;

        constexpr auto widgetScanInterval = 1500ms;
        constexpr auto systemSearchInterval = 5s;
        // The prompt list ignores presses for 0.3 s after one.
        constexpr auto pressInterval = 350ms;
        constexpr auto retryInterval = 1500ms;
        constexpr auto mismatchTolerance = 1s;
        constexpr int maxRows = 128;
        // SMC_BW_InteractingObject.ShowState.OutStart: the row is leaving the list.
        constexpr std::int64_t leavingState = 3;
        constexpr int systemLogLimit = 8;
        constexpr auto absorbScanInterval = 500ms;
        // SMC_BW_InteractingObject.AbsorbDistance: how far the Focus absorb reaches. Loot Range
        // extends it.
        constexpr double absorbReach = 700.0;
        constexpr std::string_view stateFlowMap = "InterActingObjectStateMap";
        // SMC_BW_InteractingObject.ConditionState
        constexpr std::int64_t conditionActive = 2;
        constexpr double conditionFinished = 3.0;

        struct PromptRow
        {
            std::int32_t instance = 0;
            bool leaving = false;
        };

        // s_BW_InteractingObject_UIActionSystem_K2.ShowDataList: the entry at Lua index i fills
        // item i - 1 of the list widget. Empty when the indices are not a plain sequence.
        std::vector<PromptRow> promptRows(std::uintptr_t system)
        {
            std::vector<lua::Entry> items =
                lua::entries(lua_modules::tableField(system, "ShowDataList"));
            std::erase_if(items,
                          [](const lua::Entry& item)
                          { return !item.key.integer() || item.value.tag != lua::Tag::table; });
            std::ranges::sort(
                items, {}, [](const lua::Entry& item) { return *item.key.integer(); });

            std::vector<PromptRow> rows;
            for (std::size_t i = 0; i < items.size(); ++i)
            {
                if (*items[i].key.integer() != static_cast<std::int64_t>(i) + 1) return {};
                const std::uintptr_t row = items[i].value.object();
                const std::optional<std::int64_t> instance =
                    lua::field(row, "InstanceID").integer();
                const std::optional<std::int64_t> state = lua::field(row, "State").integer();
                rows.push_back({
                    .instance = static_cast<std::int32_t>(instance.value_or(0)),
                    .leaving = !instance || !state || *state >= leavingState ||
                               lua::field(row, "NeedRemove").tag == lua::Tag::boolTrue,
                });
            }
            return rows;
        }

        // The widget shown at an index, never a pooled one left over from another prompt.
        Row* displayedRow(SDK::UUniFallView* list, int index)
        {
            if (!list->BP_IsItemVisible(index)) return nullptr;
            auto* entry = list->GetEntryWidgetFromItem(index);
            if (!entry || !entry->Class || entry->Class->Name != Row::StaticName()) return nullptr;
            auto* row = static_cast<Row*>(entry);
            auto* button = row->Button_Item;
            if (!row->IsVisible() || !button || !button->bEnableInteraction ||
                !button->GetIsEnabled() || !umg::visibleRoot(button) ||
                button->OnClicked.InvocationList.Num() == 0)
                return nullptr;
            return row;
        }

        bool isPrompt(std::int64_t condition)
        {
            using Type = SDK::EInteractingConditionType;
            return condition == static_cast<std::int64_t>(Type::UIAction) ||
                   condition == static_cast<std::int64_t>(Type::UIAction_Angle) ||
                   condition == static_cast<std::int64_t>(Type::BoxUIAction);
        }

        // The condition an object waits on to start being absorbed, when its current state
        // offers no prompt. 0 otherwise.
        std::uintptr_t absorbCondition(std::uintptr_t stateFlowItem)
        {
            constexpr auto startAbsorbed =
                static_cast<std::int64_t>(SDK::EInteractingConditionType::StartAbsorbed);
            std::uintptr_t found = 0;
            for (const lua::Entry& group :
                 lua::entries(lua_modules::tableField(stateFlowItem, "CurrentConditionList")))
            {
                if (group.value.tag != lua::Tag::table) continue;
                const std::vector<lua::Entry> conditions = lua::entries(group.value.object());
                for (const lua::Entry& condition : conditions)
                {
                    const std::optional<std::int64_t> type = condition.key.integer();
                    if (!type || condition.value.tag != lua::Tag::table) continue;
                    if (isPrompt(*type)) return 0;
                    if (*type == startAbsorbed && conditions.size() == 1)
                        found = condition.value.object();
                }
            }
            return found;
        }

        const SDK::FInterActingObjectInfo* objectOf(const SDK::UInteractingObjectManager& objects,
                                                    std::int32_t instance)
        {
            for (const auto& entry : objects.InteractingObjectInfoMap)
            {
                if (entry.Value().InteractingObjectInstanceID == instance) return &entry.Value();
            }
            return nullptr;
        }

    } // namespace

    AutoLoot::AutoLoot()
        : Feature({
              .id = "auto_loot",
              .name = "自动拾取",
              .section = sections::world,
              .description = "徒步时拾取附近的战利品。类别与悬浮标记一致。",
          })
    {
    }

    void AutoLoot::drawMenu()
    {
        core::ui::toggle("宝箱", m_chests);
        ImGui::SetItemTooltip("包含邮筒。组合保险箱属于自动解谜。");
        core::ui::toggle("木箱和包裹", m_crates);
        core::ui::toggle("食物和礼物", m_food);
        core::ui::toggle("材料", m_materials);
        core::ui::toggle("收集品", m_collectibles);
        ImGui::SetItemTooltip("记录、画作等。书籍和信件仍需手动。");
        core::ui::toggle("掉落物", m_drops);
    }

    bool AutoLoot::wants(esp::ObjectCategory category) const
    {
        switch (category)
        {
        case esp::ObjectCategory::chest:
            return m_chests;
        case esp::ObjectCategory::crate:
            return m_crates;
        case esp::ObjectCategory::food:
            return m_food;
        case esp::ObjectCategory::material:
            return m_materials;
        case esp::ObjectCategory::collectible:
            return m_collectibles;
        case esp::ObjectCategory::drop:
            return m_drops;
        default:
            return false;
        }
    }

    bool AutoLoot::takes(const SDK::FInterActingObjectInfo& info, const esp::Names& names) const
    {
        SDK::AInteractingActor* actor = info.InteractingObjectActor;
        if (!actor || !actor->Class || !LootRange::isCollectable(actor)) return false;
        const std::string className = actor->Class->GetName();
        const esp::Interactable target = esp::describe(esp::classifyObject(className),
                                                       className,
                                                       actor->InteractingObjectTypeID,
                                                       actor->K2_GetActorLocation(),
                                                       &names);
        if (!target.isLoot || !wants(target.category)) return false;
        return !actor->bHidden && !actor->bInDestroyState && !names.isCollected(*actor) &&
               info.InteractingObjectState != SDK::EInteractingObjectState::Closed;
    }

    // Postboxes and loot drops have no prompt: the Focus absorb takes them. The absorb only
    // finishes the object's StartAbsorbed condition, which its own tick then acts on, so that
    // condition is finished here and the rest of the flow is the game's.
    void AutoLoot::absorb(Clock::time_point now, const SDK::FVector& origin,
                          const SDK::UInteractingObjectManager& objects, const esp::Names& names)
    {
        if (now < m_absorbScan) return;
        m_absorbScan = now + absorbScanInterval;

        const double reach = std::max<double>(absorbReach, LootRange::reach());
        std::vector<const SDK::AInteractingActor*> nearby;
        for (const auto& entry : objects.InteractingObjectInfoMap)
        {
            const SDK::FInterActingObjectInfo& info = entry.Value();
            const SDK::AInteractingActor* actor = info.InteractingObjectActor;
            if (actor && (actor->K2_GetActorLocation() - origin).Magnitude() <= reach &&
                takes(info, names))
                nearby.push_back(actor);
        }
        if (nearby.empty()) return;

        const std::uintptr_t system =
            m_stateFlows.get(*m_lua, "InteractingObjectSubModule", "StateFlowSystem", stateFlowMap);
        for (const lua::Entry& item : lua::entries(lua_modules::tableField(system, stateFlowMap)))
        {
            const std::optional<std::int64_t> instance = item.key.integer();
            if (!instance || item.value.tag != lua::Tag::table) continue;
            if (!std::ranges::contains(
                    nearby, *instance, &SDK::AInteractingActor::InteractingObjectInstanceID))
                continue;
            const std::uintptr_t condition = absorbCondition(item.value.object());
            if (!condition) continue;
            const std::uintptr_t slot = lua::fieldSlot(condition, "ConditionState");
            if (slot && lua::readSlot(slot).integer() == conditionActive)
                lua::setNumber(slot, conditionFinished);
        }
    }

    // The system is found again after a world change and whenever its rows stop matching the list.
    std::uintptr_t AutoLoot::promptSystem(Clock::time_point now)
    {
        if (const SDK::UWorld* world = sdk::getWorld(); world != m_world)
        {
            m_world = world;
            m_promptSystem = 0;
        }
        if (m_promptSystem && lua_modules::tableField(m_promptSystem, "ShowDataList"))
            return m_promptSystem;
        m_promptSystem = 0;
        if (now < m_systemSearch) return 0;
        m_systemSearch = now + systemSearchInterval;

        m_lua->request();
        if (m_lua->status() != LuaState::Status::found) return 0;
        constexpr std::string_view subModule = "InteractingObjectSubModule";
        const std::uintptr_t system =
            lua_modules::follow(lua_modules::findSubModules(m_lua->get(), subModule),
                                {subModule, "SubSystems", "UIActionSystem"});
        if (system && lua_modules::tableField(system, "ShowDataList")) m_promptSystem = system;
        if (m_systemLogs++ < systemLogLimit)
        {
            if (m_promptSystem)
                LOG_INFO("Auto Loot: Lua prompt system at {:#x}", m_promptSystem);
            else
                LOG_WARNING("Auto Loot: Lua prompt system not found (system table {:#x})", system);
        }
        return m_promptSystem;
    }

    void AutoLoot::onTick(float)
    {
        m_names->update();
        if (core::ui::menu::isOpen() || (GetAsyncKeyState('F') & 0x8000)) return;
        auto* roles = sdk::getSystem<SDK::USPRoleManagerSystem>();
        const auto* objects = sdk::getSystem<SDK::UInteractingObjectManager>();
        const auto* player = roles ? roles->Ca_GetCurrentCharacter() : nullptr;
        if (!player || !objects || roles->IsInFight() || roles->Vr_IsRidingState()) return;
        auto* filter = sdk::getSystem<SDK::UInputHubMessageFilterSystem>();
        if (!filter || filter->IsAbsorbingState) return;
        const auto mode = filter->GetSPInputStateForPlayControl();
        if (mode != SDK::ESPInputStateForPlayControl::Normal &&
            mode != SDK::ESPInputStateForPlayControl::Normal_Alt)
            return;
        const std::shared_ptr<const esp::Names> names = m_names->names();
        if (!names) return;
        const auto now = Clock::now();
        absorb(now, player->K2_GetActorLocation(), *objects, *names);

        // Only discovery walks all engine objects. Cached lists are read every tick.
        if (now >= m_widgetScan ||
            (!m_lists.empty() &&
             std::ranges::none_of(m_lists, [](const auto& panel) { return panel.get(); })))
        {
            m_lists = umg::findWidgets<List>();
            m_widgetScan = now + widgetScanInterval;
        }
        SDK::UUniFallView* list = nullptr;
        int count = 0;
        for (const auto& weak : m_lists)
        {
            auto* panel = weak.get();
            auto* candidate = panel ? panel->UniFallView_Interacting : nullptr;
            if (!candidate || !panel->IsVisible() || !umg::visibleRoot(candidate) ||
                candidate->IsRefreshPending())
                continue;
            const int items = candidate->GetListItems();
            if (items <= 0 || items > maxRows) continue;
            list = candidate;
            count = items;
            break;
        }
        if (!list)
        {
            m_pressed.clear();
            m_mismatchSince.reset();
            return;
        }

        const std::uintptr_t system = promptSystem(now);
        if (!system) return;
        const std::vector<PromptRow> rows = promptRows(system);
        if (rows.size() != static_cast<std::size_t>(count))
        {
            // The two differ for a moment while a row animates in or out.
            if (!m_mismatchSince) m_mismatchSince = now;
            if (now - *m_mismatchSince < mismatchTolerance) return;
            if (m_systemLogs++ < systemLogLimit)
                LOG_WARNING("Auto Loot: the list shows {} rows and Lua lists {}; finding the "
                            "prompt system again",
                            count,
                            rows.size());
            m_promptSystem = 0;
            m_mismatchSince.reset();
            return;
        }
        m_mismatchSince.reset();
        std::erase_if(m_pressed,
                      [&](const Press& press)
                      {
                          return std::ranges::none_of(rows,
                                                      [&](const PromptRow& row)
                                                      { return row.instance == press.instance; });
                      });
        if (now < m_nextPress) return;

        for (int i = 0; i < count; ++i)
        {
            const PromptRow& prompt = rows[static_cast<std::size_t>(i)];
            if (prompt.leaving) continue;
            const SDK::FInterActingObjectInfo* info = objectOf(*objects, prompt.instance);
            if (!info || !takes(*info, *names)) continue;

            const auto pressed = std::ranges::find(m_pressed, prompt.instance, &Press::instance);
            if (pressed != m_pressed.end() && now < pressed->retryAt) continue;
            Row* row = displayedRow(list, i);
            if (!row) continue;

            if (pressed != m_pressed.end())
                pressed->retryAt = now + retryInterval;
            else
                m_pressed.push_back({prompt.instance, now + retryInterval});
            m_nextPress = now + pressInterval;
            umg::fire(row->Button_Item->OnClicked);
            return;
        }
    }

    void AutoLoot::onDisable()
    {
        m_lists.clear();
        m_widgetScan = {};
        m_world = nullptr;
        m_promptSystem = 0;
        m_systemSearch = {};
        m_mismatchSince.reset();
        m_pressed.clear();
        m_nextPress = {};
        m_systemLogs = 0;
        m_absorbScan = {};
    }

} // namespace cheat::features
