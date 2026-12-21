#pragma once

#include "cheat/features/lua_state.h"

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <stop_token>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <vector>

// Display names come from the game's own tables at runtime. Monster IDs live in UE DataTables;
// English text, items, drops and collectables live in the Lua config tables
// (_SP.DataManager.DataTableMap).
namespace cheat::features::esp
{

    struct StringHash
    {
        using is_transparent = void;

        std::size_t operator()(std::string_view text) const
        {
            return std::hash<std::string_view>{}(text);
        }
    };

    struct MonsterLabel
    {
        std::string name;
        std::string type;
        std::int64_t tier = 0;
    };

    enum class ObjectCategory : std::uint8_t
    {
        chest,
        crate,
        material,
        food,
        collectible,
        drop,
        puzzle,
        waypoint,
        npc,
        traversal,
        clue,
        other,
    };
    inline constexpr std::size_t objectCategoryCount = 12;

    // The categories a player takes something from.
    constexpr bool isLootCategory(ObjectCategory category)
    {
        switch (category)
        {
        case ObjectCategory::chest:
        case ObjectCategory::crate:
        case ObjectCategory::material:
        case ObjectCategory::food:
        case ObjectCategory::collectible:
        case ObjectCategory::drop:
            return true;
        default:
            return false;
        }
    }

    struct ObjectClass
    {
        ObjectCategory category = ObjectCategory::other;
        std::string name;
        // Containers are shown by name with their drops after it; pickups by what they give.
        bool showsName = false;
        // c_en ID of the name on the interaction prompt, where one is known.
        std::int64_t textId = 0;
        bool isLore = false;
        // Guarded by a puzzle, such as a safe's combination: never loot, whatever it holds.
        bool isManual = false;
    };

    // Category and readable name from an interactable's Blueprint class name. The class's
    // package path sorts classes no name rule knows by the game's own content folders.
    ObjectClass classifyObject(std::string_view className, std::string_view packagePath = {});

    struct CollectionLabel
    {
        ObjectCategory category = ObjectCategory::other;
        std::string actorClass;
        std::string name;
        // The name with the collection's fixed drops.
        std::string label;
    };

    // A P_WorldCollectObjTable spawn point.
    struct WorldPoint
    {
        std::int64_t id = 0;
        std::int64_t collection = 0;
        std::int64_t mapId = 0;
        SDK::FVector location;
    };

    // P_WorldCollectObjTable.BlockID and USPResetPointSystem::MapID are a map ID followed by nine
    // block digits (DT_ResetPoint.MapIDList holds 206001001001 where other tables say map 206).
    constexpr std::int64_t mapOf(std::int64_t blockId)
    {
        constexpr std::int64_t blockDigits = 1'000'000'000;
        return blockId >= blockDigits ? blockId / blockDigits : blockId;
    }

    struct MonsterTables
    {
        struct Archetype
        {
            std::int64_t infoId = -1;
            std::int64_t type = -1;
        };

        // Cluster ID -> the monster's ID inside the cluster -> patrol type.
        using Clusters = std::unordered_map<std::int64_t, std::map<std::int64_t, std::int64_t>>;

        std::unordered_map<std::int64_t, Archetype> archetypes;
        std::unordered_map<std::int64_t, std::int64_t> archetypeByInstance;
        std::unordered_map<std::int64_t, std::int64_t> battleIdByPatrolType;
        std::unordered_map<std::int64_t, std::string> pawnNames;
        // PatrolMonsterClusterTable and PatrolMonsterClusterTemplateTable reuse cluster IDs for
        // different monsters, so they are kept apart.
        Clusters staticClusters;
        Clusters templateClusters;
    };

    // Game thread: walks GObjects for the DataTables.
    MonsterTables readMonsterTables();

    class Names
    {
        public:
        struct Bound
        {
            const CollectionLabel* collection = nullptr;
            const WorldPoint* point = nullptr;
            // False when the entry or class is shared by collections with different drops.
            bool exact = false;
        };

        // Any thread. With no Lua state, monsters get developer names and nothing else resolves.
        static std::shared_ptr<const Names> build(const MonsterTables& tables,
                                                  std::uintptr_t globalState, std::stop_token stop);

        bool hasDisplayNames() const
        {
            return m_hasDisplayNames;
        }
        // False when the Lua config tables were not loaded yet, which leaves collections empty.
        bool isComplete() const
        {
            return m_hasDisplayNames && !m_collections.empty();
        }

        const MonsterLabel* monsterByArchetype(std::int64_t archetype) const;
        const MonsterLabel* monsterByInstance(std::int64_t instance) const;
        const MonsterLabel* monsterByPatrolType(std::int64_t patrolType) const;
        // UNPCMonsterInstanceBase::TemplateID is a patrol cluster, and member is the monster's ID
        // inside it; without a member, the cluster's first monster. 0 when the table has no such
        // cluster.
        std::int64_t patrolType(bool templateCluster, std::int64_t cluster,
                                std::optional<std::int64_t> member) const;

        const CollectionLabel* collection(std::int64_t id) const;
        // The collection of a live interactable: the world point it stands on, else its entry
        // (InteractingObjectTypeID), else its class.
        Bound bind(std::string_view className, std::int64_t entryId,
                   const SDK::FVector& location) const;
        std::span<const WorldPoint> worldPoints() const
        {
            return m_points;
        }
        std::string safeCode(std::int64_t id) const
        {
            const auto it = m_safeCodes.find(id);
            return it == m_safeCodes.end() ? std::string{} : it->second;
        }
        // Game thread. An opened or picked-up collectable: its state flow is in one of the
        // operated or destroy states of C_CollectSystemConst.
        bool isCollected(const SDK::AInteractingActor& actor) const;

        private:
        const WorldPoint* pointNear(const SDK::FVector& location, std::string_view className) const;

        std::unordered_map<std::int64_t, std::string> m_safeCodes;
        MonsterTables m_tables;
        std::unordered_map<std::int64_t, MonsterLabel> m_monsters;
        std::unordered_map<std::int64_t, CollectionLabel> m_collections;
        std::unordered_map<std::int64_t, std::vector<std::int64_t>> m_collectionsByEntry;
        std::unordered_map<std::string, std::vector<std::int64_t>, StringHash, std::equal_to<>>
            m_collectionsByClass;
        std::vector<WorldPoint> m_points;
        std::unordered_map<std::uint64_t, std::vector<std::size_t>> m_pointGrid;
        // OperatedStateID, OperatedInitialStateID and DestroyStateID.
        std::array<std::int64_t, 3> m_collectedStates{1991, 1992, 1999};
        bool m_hasDisplayNames = false;
    };

    struct Interactable
    {
        ObjectCategory category = ObjectCategory::other;
        std::string label;
        Names::Bound bound;
        // Something to take that needs no reading or input from the player.
        bool isLoot = false;
    };

    // A live interactable as markers and looting both see it, so a category covers the same
    // objects in each. Without names, the class alone decides.
    Interactable describe(const ObjectClass& type, std::string_view className, std::int64_t entryId,
                          const SDK::FVector& location, const Names* names);

    // Loads the names once for every feature that uses them. The features hold it, so the worker
    // is joined when they are destroyed on unload.
    class NameLoader
    {
        public:
        enum class State : std::uint8_t
        {
            idle,
            loading,
            ready,
            failed,
        };

        static std::shared_ptr<NameLoader> shared();

        // Game thread, every tick while the names are wanted.
        void update();
        State state() const
        {
            return m_state;
        }
        // Any thread. Null until the game's tables are loaded.
        std::shared_ptr<const Names> names() const;

        private:
        void start();
        void build();

        std::shared_ptr<LuaState> m_lua = LuaState::shared();

        // Game thread.
        bool m_started = false;
        std::optional<std::chrono::steady_clock::time_point> m_lastAttempt;
        int m_attempts = 0;
        std::optional<MonsterTables> m_tables;

        std::atomic<State> m_state{State::idle};
        // Set by the worker when the game's Lua tables were not loaded yet.
        std::atomic<bool> m_incomplete{false};
        mutable std::mutex m_mutex;
        std::shared_ptr<const Names> m_names;

        // Declared last so it is joined before the state it publishes to is destroyed.
        std::jthread m_worker;
    };

} // namespace cheat::features::esp
