#pragma once

#include "cheat/features/lua_state.h"
#include "sdk/lua.h"

#include <chrono>
#include <cstdint>
#include <deque>
#include <initializer_list>
#include <string_view>
#include <unordered_set>
#include <utility>

// The game's Lua modules: a main module holds named sub-modules, and each sub-module its systems
// under SubSystems.
namespace cheat::features::lua_modules
{

    inline constexpr std::size_t maxSearchDepth = 3;
    inline constexpr std::size_t maxSearchTables = 2000;

    inline std::uintptr_t tableField(std::uintptr_t table, std::string_view key)
    {
        const sdk::lua::Value value = sdk::lua::field(table, key);
        return value.tag == sdk::lua::Tag::table ? value.object() : 0;
    }

    inline std::uintptr_t follow(std::uintptr_t table, std::initializer_list<std::string_view> path)
    {
        for (const std::string_view key : path)
        {
            if (!table) return 0;
            table = tableField(table, key);
        }
        return table;
    }

    // The SubModules table that includes the named sub-module, or 0. The ModuleManager field
    // holding the main module is unknown, so it is searched for.
    inline std::uintptr_t findSubModules(std::uintptr_t globalState, std::string_view subModule)
    {
        const std::uintptr_t root =
            follow(sdk::lua::globals(globalState), {"_SP", "ModuleManager"});
        if (!root) return 0;

        std::deque<std::pair<std::uintptr_t, std::size_t>> pending{{root, 0}};
        std::unordered_set<std::uintptr_t> seen{root};
        while (!pending.empty() && seen.size() < maxSearchTables)
        {
            const auto [table, depth] = pending.front();
            pending.pop_front();
            if (const std::uintptr_t subModules = tableField(table, "SubModules");
                subModules && tableField(subModules, subModule))
                return subModules;
            if (depth == maxSearchDepth) continue;
            for (const sdk::lua::Entry& entry : sdk::lua::entries(table))
            {
                if (entry.value.tag == sdk::lua::Tag::table &&
                    seen.insert(entry.value.object()).second)
                    pending.emplace_back(entry.value.object(), depth + 1);
            }
        }
        return 0;
    }

    // A system of a sub-module, found once and kept while it still holds the member that
    // identifies it. A failed search is not repeated for a few seconds.
    class System
    {
        public:
        std::uintptr_t get(LuaState& lua, std::string_view subModule, std::string_view system,
                           std::string_view member)
        {
            if (m_table && tableField(m_table, member)) return m_table;
            m_table = 0;
            const auto now = std::chrono::steady_clock::now();
            if (now < m_nextSearch) return 0;
            m_nextSearch = now + std::chrono::seconds(5);
            lua.request();
            if (lua.status() != LuaState::Status::found) return 0;
            m_table =
                follow(findSubModules(lua.get(), subModule), {subModule, "SubSystems", system});
            return m_table;
        }

        private:
        std::uintptr_t m_table = 0;
        std::chrono::steady_clock::time_point m_nextSearch{};
    };

} // namespace cheat::features::lua_modules
