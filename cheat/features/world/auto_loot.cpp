#include "pch.h"

#include "cheat/features/world/auto_loot.h"

#include "cheat/features/lua_modules.h"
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
        ImGui::SetItemTooltip("保险箱和邮筒仍需手动。");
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
        if (!roles || !roles->Ca_GetCurrentCharacter() || !objects || roles->IsInFight() ||
            roles->Vr_IsRidingState())
            return;
        auto* filter = sdk::getSystem<SDK::UInputHubMessageFilterSystem>();
        if (!filter || filter->IsAbsorbingState) return;
        const auto mode = filter->GetSPInputStateForPlayControl();
        if (mode != SDK::ESPInputStateForPlayControl::Normal &&
            mode != SDK::ESPInputStateForPlayControl::Normal_Alt)
            return;
        const std::shared_ptr<const esp::Names> names = m_names->names();
        if (!names) return;

        // Only discovery walks all engine objects. Cached lists are read every tick.
        const auto now = Clock::now();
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
            SDK::AInteractingActor* actor = info ? info->InteractingObjectActor : nullptr;
            if (!actor || !actor->Class || !LootRange::isCollectable(actor)) continue;

            const std::string className = actor->Class->GetName();
            const esp::Interactable target = esp::describe(esp::classifyObject(className),
                                                           className,
                                                           actor->InteractingObjectTypeID,
                                                           actor->K2_GetActorLocation(),
                                                           names.get());
            if (!target.isLoot || !wants(target.category)) continue;
            const bool taken = actor->bHidden || actor->bInDestroyState ||
                               names->isCollected(*actor) ||
                               info->InteractingObjectState == SDK::EInteractingObjectState::Closed;
            if (taken) continue;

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
    }

} // namespace cheat::features
