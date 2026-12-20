#include "pch.h"

#include "cheat/features/world/instant_inspect.h"

#include "cheat/features/lua_modules.h"
#include "cheat/features/register.h"
#include "core/ui/notify.h"
#include "sdk/lua.h"

#include <cmath>

namespace cheat::features
{
    namespace
    {

        constexpr std::string_view progressKey = "MaxObserveProgress";
        constexpr std::string_view timerPrefix = "TurnTime_";
        // In game a twentieth left the inspection stuck and a fifth did not.
        constexpr double timerSpeed = 5.0;
        constexpr int describedTargets = 3;
        constexpr int maxDescribedLines = 150;
        constexpr int loggedFills = 12;
        // How often the timers are checked for the game having reloaded them.
        constexpr float checkInterval = 1.0f;
        constexpr float searchInterval = 5.0f;

        using lua_modules::follow;
        using lua_modules::tableField;

        bool isExposeSystem(std::uintptr_t table)
        {
            return table && sdk::lua::field(table, progressKey).number().has_value();
        }

        std::uintptr_t findExposeSystem(std::uintptr_t globalState)
        {
            const std::uintptr_t subModules =
                lua_modules::findSubModules(globalState, "ExposeModule");
            if (!subModules) return 0;

            for (const std::uintptr_t candidate : {
                     follow(subModules, {"ExposeModule", "ExposeSystem"}),
                     follow(subModules, {"ExposeModule", "SubSystems", "Expose"}),
                     follow(subModules,
                            {"FocusSubModule",
                             "SubSystems",
                             "FocusStateManager",
                             "ExposeModule",
                             "ExposeSystem"}),
                 })
            {
                if (isExposeSystem(candidate)) return candidate;
            }
            for (const sdk::lua::Entry& entry :
                 sdk::lua::entries(follow(subModules, {"ExposeModule", "SubSystems"})))
            {
                if (entry.value.tag == sdk::lua::Tag::table && isExposeSystem(entry.value.object()))
                    return entry.value.object();
            }
            return 0;
        }

        std::string describe(const sdk::lua::Value& value)
        {
            if (const std::optional<std::string> text = sdk::lua::toString(value))
                return std::format("\"{}\"", *text);
            if (const std::optional<double> number = value.number())
                return std::format("{}", *number);
            switch (value.tag)
            {
            case sdk::lua::Tag::boolTrue:
                return "true";
            case sdk::lua::Tag::boolFalse:
                return "false";
            case sdk::lua::Tag::table:
                return std::format("table of {}", sdk::lua::entries(value.object()).size());
            case sdk::lua::Tag::luaFunction:
                return "function";
            default:
                return std::format("tag {:#x}", static_cast<int>(value.tag));
            }
        }

        // The per-pedestrian state is unknown, so it is logged for the first few.
        void logTable(std::uintptr_t table, std::string_view prefix, int depth, int& lines)
        {
            for (const sdk::lua::Entry& entry : sdk::lua::entries(table))
            {
                if (lines >= maxDescribedLines) return;
                const std::string key = sdk::lua::toString(entry.key).value_or(describe(entry.key));
                ++lines;
                LOG_INFO("Instant Inspect: {}{} = {}", prefix, key, describe(entry.value));
                if (depth > 0 && entry.value.tag == sdk::lua::Tag::table)
                    logTable(
                        entry.value.object(), std::format("{}{}.", prefix, key), depth - 1, lines);
            }
        }

        sdk::lua::Value findMethod(std::uintptr_t instance, std::string_view name)
        {
            const std::uintptr_t meta = sdk::lua::metatable(instance);
            for (const std::uintptr_t table : {instance, meta, tableField(meta, "__index")})
            {
                if (!table) continue;
                if (const sdk::lua::Value value = sdk::lua::field(table, name);
                    value.tag == sdk::lua::Tag::luaFunction)
                    return value;
            }
            return {};
        }

        void logMethod(std::uintptr_t instance, std::string_view name)
        {
            std::string keys;
            for (const auto& key : sdk::lua::functionStrings(findMethod(instance, name)))
            {
                if (!keys.empty()) keys += ", ";
                keys += key;
            }
            LOG_INFO(
                "Instant Inspect: {} references {}", name, keys.empty() ? "(unavailable)" : keys);
        }

    } // namespace

    InstantInspect::InstantInspect()
        : Feature({
              .id = "instant_inspect",
              .name = "瞬间调查",
              .section = sections::world,
              .description = "调查一开始就立即完成。",
          })
    {
    }

    void InstantInspect::onTick(float deltaSeconds)
    {
        m_lua->request();
        if (m_lua->status() == LuaState::Status::failed && !std::exchange(m_reported, true))
            core::ui::notify::push(core::ui::notify::Type::error,
                                   "Instant Inspect: the game's Lua state was not found");
        if (m_lua->status() != LuaState::Status::found) return;

        m_sinceCheck += deltaSeconds;
        m_sinceSearch += deltaSeconds;
        if (m_sinceCheck >= checkInterval)
        {
            m_sinceCheck = 0.0f;
            if (!isExposeSystem(m_system) && !findSystem()) return;

            const bool current =
                !m_overrides.empty() &&
                std::ranges::all_of(
                    m_overrides,
                    [&](const Override& entry)
                    { return sdk::lua::field(m_system, entry.key).number() == entry.written; });
            if (!current)
            {
                restore();
                applyOverrides();
            }
        }
        if (m_system) completeObservation();
    }

    void InstantInspect::onDisable()
    {
        restore();
        m_system = 0;
        m_searched = false;
        m_observed = -1;
    }

    bool InstantInspect::findSystem()
    {
        if (m_searched && m_sinceSearch < searchInterval) return false;
        m_searched = true;
        m_sinceSearch = 0.0f;
        m_overrides.clear();
        m_system = findExposeSystem(m_lua->get());
        if (!m_system)
        {
            if (!std::exchange(m_reported, true))
            {
                LOG_WARNING("Instant Inspect: Lua Expose system not found");
                core::ui::notify::push(core::ui::notify::Type::warning,
                                       "Instant Inspect: the Expose system was not found");
            }
            return false;
        }
        LOG_INFO("Instant Inspect: Lua Expose system at 0x{:X}", m_system);

        return true;
    }

    void InstantInspect::setOverride(std::string key, double written)
    {
        const std::uintptr_t slot = sdk::lua::fieldSlot(m_system, key);
        const std::optional<double> original = sdk::lua::readSlot(slot).number();
        if (original && *original != written && sdk::lua::setNumber(slot, written))
            m_overrides.push_back({std::move(key), *original, written});
    }

    void InstantInspect::applyOverrides()
    {
        for (const sdk::lua::Entry& entry : sdk::lua::entries(m_system))
        {
            const std::optional<double> original = entry.value.number();
            if (!entry.key.isString() || !original || *original <= 0.0) continue;
            std::string key = sdk::lua::toString(entry.key).value_or("");
            // Never 0, which the game may divide by or read as "no timer".
            if (key.starts_with(timerPrefix))
                setOverride(std::move(key), std::max(1.0, std::round(*original / timerSpeed)));
        }
        // One turn is the game's own minimum.
        if (const std::optional<double> turns =
                sdk::lua::field(m_system, "MinObserveTurn").number();
            turns && *turns >= 1.0)
            setOverride("MaxObserveTurn", *turns);
        LOG_INFO("Instant Inspect: {} values overridden", m_overrides.size());
    }

    void InstantInspect::restore()
    {
        for (const Override& entry : m_overrides)
        {
            const std::uintptr_t slot = sdk::lua::fieldSlot(m_system, entry.key);
            // A value the game has reloaded since is already the original.
            if (sdk::lua::readSlot(slot).number() == entry.written)
                sdk::lua::setNumber(slot, entry.original);
        }
        m_overrides.clear();
    }

    void InstantInspect::completeObservation()
    {
        const std::optional<std::int64_t> target =
            sdk::lua::field(m_system, "CurrentObserveHumanFlowID").integer();
        if (!target || *target < 0)
        {
            m_observed = -1;
            return;
        }
        const std::uintptr_t info = tableField(m_system, "CurrentObserveInfo");
        const bool isNew = std::exchange(m_observed, *target) != *target;
        if (isNew)
        {
            m_observedAt = std::chrono::steady_clock::now();
            m_ready = false;
        }
        if (isNew && info && m_described < describedTargets)
        {
            ++m_described;
            int lines = 0;
            LOG_INFO("Instant Inspect: inspecting {}, state at 0x{:X}", *target, info);
            logTable(info, "info.", 1, lines);
            logMethod(info, "AdvanceProgress");
            for (const auto name :
                 {"ObserveTick", "EndObserve", "StartObserveTarget", "CheckCanExposeMonster"})
                logMethod(m_system, name);
        }
        logReady(*target);

        const std::optional<double> full = sdk::lua::field(m_system, progressKey).number();
        if (!info || !full || !(*full > 0)) return;
        // Let AdvanceProgress cross the threshold and dispatch completion itself.
        const auto slot = sdk::lua::fieldSlot(info, "toProgress");
        if (!slot) return;
        const auto progress = sdk::lua::readSlot(slot).number();
        if (progress && *progress < *full && sdk::lua::setNumber(slot, *full) &&
            m_fillsLogged < loggedFills)
        {
            ++m_fillsLogged;
            LOG_INFO("Instant Inspect: toProgress raised from {} to {}", *progress, *full);
        }
    }

    void InstantInspect::logReady(std::int64_t target)
    {
        const auto* input = sdk::getSystem<SDK::UInputHubMessageFilterSystem>();
        if (m_ready || !input || !input->bCanExposeMonster) return;
        m_ready = true;
        LOG_INFO("Instant Inspect: {} could be exposed after {} ms",
                 target,
                 std::chrono::duration_cast<std::chrono::milliseconds>(
                     std::chrono::steady_clock::now() - m_observedAt)
                     .count());
    }

} // namespace cheat::features
