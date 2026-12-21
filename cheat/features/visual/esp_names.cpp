#include "pch.h"

#include "cheat/features/visual/esp_names.h"

#include "sdk/lua.h"

#include <cctype>
#include <charconv>
#include <cmath>

namespace cheat::features::esp
{
    namespace
    {

        namespace lua = sdk::lua;

        // Small integers in the text table are system messages; display text IDs have 10 digits.
        constexpr std::int64_t minTextId = 1'000'000'000;
        constexpr std::size_t maxDropsShown = 3;
        constexpr std::chrono::seconds retryInterval{10};
        constexpr int maxAttempts = 6;

        // World points sit as close as 20 cm to each other, but then they differ in class.
        constexpr double pointTolerance = 150.0;
        constexpr double pointCellSize = 400.0;

        struct FamilyRule
        {
            std::string_view keyword;
            ObjectCategory category = ObjectCategory::other;
            // Empty: the readable class name.
            std::string_view name;
            bool showsName = false;
            std::int64_t textId = 0;
            bool isLore = false;
            bool isManual = false;
        };

        // ESP groups readable props with collectible rewards. Only the latter are loot.
        constexpr FamilyRule lore(std::string_view keyword, std::string_view name)
        {
            return {.keyword = keyword,
                    .category = ObjectCategory::collectible,
                    .name = name,
                    .isLore = true};
        }

        constexpr FamilyRule manual(std::string_view keyword, std::string_view name,
                                    std::int64_t textId)
        {
            return {.keyword = keyword,
                    .category = ObjectCategory::puzzle,
                    .name = name,
                    .showsName = true,
                    .textId = textId,
                    .isManual = true};
        }

        // First keyword in the class name wins, so specific classes precede the families containing
        // them. No table links a class to its prompt text; c_en IDs are matched by meaning
        // (CollectionCategory 1-3 are the small, medium and large chest).
        constexpr FamilyRule familyRules[] = {
            {"ChestSmall", ObjectCategory::chest, "Basic Chest", true, 1810100103},
            {"ChestMedium", ObjectCategory::chest, "Fine Chest", true, 1810100104},
            {"ChestLarge", ObjectCategory::chest, "Luxury Chest", true, 1810100105},
            {"ChestLightPillarSuperRare", ObjectCategory::chest, "Super Rare Chest", true},
            {"ChestLightPillarRare", ObjectCategory::chest, "Rare Chest", true},
            {"SkyChesh", ObjectCategory::chest, "Sky Chest", true},
            {"MailBox", ObjectCategory::chest, "Postbox", true, 1810100106},
            {"SafeBox", ObjectCategory::chest, "Safe", true, 1831300007},
            manual("SteelSafe", "Safe", 1831300007),
            {"Puzzle", ObjectCategory::puzzle},
            {"ConnectWire", ObjectCategory::puzzle},
            {"PressurePlate", ObjectCategory::puzzle},
            {"RotatingPedestal", ObjectCategory::puzzle},
            {"ThrowBallTarget", ObjectCategory::puzzle},
            {"Chest", ObjectCategory::chest, "Chest", true},
            {"PersistenceWoodBox", ObjectCategory::crate, "Wooden Crate", true},
            {"PersistenceBoxBase", ObjectCategory::crate, "Crate", true},
            {"Ornaments_Box", ObjectCategory::crate, "Package"},
            {"DropFlying", ObjectCategory::drop, "Loot Drop", true},
            {"PersistencePainting", ObjectCategory::collectible, "Painting"},
            {"Persistence_Phonograph", ObjectCategory::collectible, "Record"},
            {"CollectableNormal_Painting", ObjectCategory::collectible, "Painting", true},
            {"CollectableNormal_Record", ObjectCategory::collectible, "Record", true},
            {"CollectableNormal_Bubble", ObjectCategory::collectible, "Bubble", true},
            {"CollectableNormal_MindEcho", ObjectCategory::collectible, "Mind Echo", true},
            lore("Book_Scroll", "Scroll"),
            lore("LongScroll", "Scroll"),
            lore("OpenBook", "Book"),
            lore("Decorate_Book", "Book"),
            lore("Decorate_Newspaper", "Newspaper"),
            lore("Envelope", "Letter"),
            lore("Ornaments_None", "Collectible"),
            {"Ornaments", ObjectCategory::collectible, "Collectible"},
            {"CollectableNormal_BBQ", ObjectCategory::food, "Skewers"},
            {"CollectableNormal_Cafe", ObjectCategory::food, "Coffee"},
            {"CollectableNormal_apple", ObjectCategory::food, "Fruit"},
            {"CollectableNormal_bread", ObjectCategory::food, "Bread"},
            {"CollectableNormal_cake", ObjectCategory::food, "Cake"},
            {"CollectableNormal_drunk", ObjectCategory::food, "Drink"},
            {"CollectableNormal_flower", ObjectCategory::food, "Bouquet"},
            {"CollectableNormal_food", ObjectCategory::food, "Food"},
            {"CollectableNormal_milk", ObjectCategory::food, "Milk"},
            {"CollectableNormal_pijiu", ObjectCategory::food, "Beer"},
            {"CollectableNormal_pisa", ObjectCategory::food, "Pizza"},
            {"CollectableCreatureCrab",
             ObjectCategory::material,
             "Crystal Crab",
             false,
             1810100102},
            {"CollectableDoor", ObjectCategory::other},
            {"收集品", ObjectCategory::material},
            {"Teleporta", ObjectCategory::waypoint, "Fast Travel Point"},
            {"Checkpoint", ObjectCategory::waypoint, "Checkpoint"},
            {"CheckPoint", ObjectCategory::waypoint, "Checkpoint"},
            {"DungeonEntry", ObjectCategory::waypoint, "Dungeon Entrance"},
            {"rukou", ObjectCategory::waypoint, "Entrance"},
            {"Repeatable", ObjectCategory::waypoint},
            {"NPC", ObjectCategory::npc},
        };

        struct FolderRule
        {
            std::string_view folder;
            ObjectCategory category = ObjectCategory::other;
        };

        // Folders of /Game/InteractableObjectActor, for classes no name rule matches.
        constexpr FolderRule folderRules[] = {
            {"/Puzzle/", ObjectCategory::puzzle},
            {"/LockPicking/", ObjectCategory::puzzle},
            {"/SpecialMove/", ObjectCategory::traversal},
            {"/NPC/", ObjectCategory::npc},
            {"/Checkpoint/", ObjectCategory::waypoint},
            {"/TeleportationPoint/", ObjectCategory::waypoint},
            {"/Destination/", ObjectCategory::waypoint},
            {"/Research/", ObjectCategory::clue},
            {"/InspectAlternateLight/", ObjectCategory::clue},
            {"/Observe/", ObjectCategory::clue},
            {"/WantedPoster/", ObjectCategory::clue},
            {"/Message/", ObjectCategory::clue},
            {"/MindPalace/", ObjectCategory::clue},
        };

        // "BP_InteractableActorCollectableNormal_FireParasol01_C" -> "Fire Parasol".
        std::string readableName(std::string_view className)
        {
            const std::string_view original = className;
            if (className.ends_with("_C")) className.remove_suffix(2);
            for (const std::string_view prefix : {"BP_",
                                                  "InteractableActor",
                                                  "InteractablePlotActor",
                                                  "Interactable",
                                                  "收集品",
                                                  "普通",
                                                  "Creature",
                                                  "Ornaments",
                                                  "SM_Gen_Prop"})
            {
                if (className.starts_with(prefix)) className.remove_prefix(prefix.size());
                while (className.starts_with('_'))
                    className.remove_prefix(1);
            }
            while (!className.empty() &&
                   (className.back() == '_' ||
                    std::isdigit(static_cast<unsigned char>(className.back()))))
                className.remove_suffix(1);
            if (className.empty()) return std::string(original);

            // Words start at "aB" and after "NPC", which runs into the name that follows it.
            std::string name;
            for (std::size_t i = 0; i < className.size(); ++i)
            {
                const auto c = static_cast<unsigned char>(className[i]);
                const bool wordStart =
                    i > 0 && ((std::isupper(c) &&
                               std::islower(static_cast<unsigned char>(className[i - 1]))) ||
                              className.substr(0, i).ends_with("NPC"));
                if ((c == '_' || wordStart) && !name.ends_with(' ')) name += ' ';
                if (c != '_') name += static_cast<char>(c);
            }
            return name;
        }

        struct Column
        {
            std::int32_t offset = -1;
            std::int32_t size = 0;
            std::string type;
        };

        // Row structs are picked by the table asset, so columns are found by name.
        Column column(const SDK::UStruct* rowStruct, std::string_view name)
        {
            for (const SDK::UStruct* type = rowStruct; type; type = type->SuperStruct)
            {
                for (const SDK::FField* field = type->ChildProperties; field; field = field->Next)
                {
                    if (field->Name.ToString() != name) continue;
                    const auto& property = static_cast<const SDK::FProperty&>(*field);
                    return {property.Offset,
                            property.ElementSize,
                            field->ClassPrivate->Name.ToString()};
                }
            }
            return {};
        }

        std::optional<std::int64_t> readInteger(const std::uint8_t* row, const Column& column)
        {
            const std::uint8_t* value = row + column.offset;
            switch (column.offset < 0 ? 0 : column.size)
            {
            case 1:
                return *value;
            case 2:
                return *reinterpret_cast<const std::int16_t*>(value);
            case 4:
                return *reinterpret_cast<const std::int32_t*>(value);
            case 8:
                return *reinterpret_cast<const std::int64_t*>(value);
            default:
                return std::nullopt;
            }
        }

        std::string readText(const std::uint8_t* row, const Column& column)
        {
            if (column.offset < 0) return {};
            if (column.type == "StrProperty")
                return reinterpret_cast<const SDK::FString*>(row + column.offset)->ToString();
            if (column.type == "NameProperty")
                return reinterpret_cast<const SDK::FName*>(row + column.offset)->ToString();
            return {};
        }

        // Both cluster tables' row structs extend FNPCCPatrolMonsterClusterInfoBase.
        MonsterTables::Clusters readClusters(const SDK::UDataTable* table)
        {
            MonsterTables::Clusters clusters;
            const SDK::UStruct* rowStruct = table ? table->RowStruct : nullptr;
            while (rowStruct && rowStruct->GetName() != "NPCCPatrolMonsterClusterInfoBase")
                rowStruct = rowStruct->SuperStruct;
            if (!rowStruct) return clusters;

            for (const auto& row : table->RowMap)
            {
                const auto& cluster =
                    *reinterpret_cast<const SDK::FNPCCPatrolMonsterClusterInfoBase*>(row.Value());
                auto& members = clusters[cluster.ClusterID];
                for (const SDK::FNPCPatrolMonsterInstanceInfo& monster : cluster.Monsters)
                    members[monster.InstanceID] = monster.TypeID.ID;
            }
            return clusters;
        }

        std::optional<std::int64_t> parseId(std::string_view text)
        {
            std::int64_t value = 0;
            const auto [end, error] =
                std::from_chars(text.data(), text.data() + text.size(), value);
            return error == std::errc{} && end == text.data() + text.size() ? std::optional{value}
                                                                            : std::nullopt;
        }

        using Fields = std::unordered_map<std::string, lua::Value, StringHash, std::equal_to<>>;

        // Short strings are interned, so key names are cached by TString address.
        class LuaReader
        {
            public:
            // Config tables are read-only proxies { __cache = ..., __protected = <rows> }.
            Fields fields(std::uintptr_t table)
            {
                Fields result;
                for (const lua::Entry& entry : lua::entries(table))
                {
                    if (entry.key.isString())
                        result.emplace(keyName(entry.key.object()), entry.value);
                }
                const auto inner = result.find("__protected");
                if (inner != result.end() && inner->second.tag == lua::Tag::table)
                    return fields(inner->second.object());
                return result;
            }

            std::vector<lua::Value> array(const lua::Value& value)
            {
                if (value.tag != lua::Tag::table) return {value};
                std::uintptr_t table = value.object();
                if (const lua::Value inner = lua::field(table, "__protected");
                    inner.tag == lua::Tag::table)
                    table = inner.object();

                std::vector<lua::Entry> items = lua::entries(table);
                std::erase_if(items, [](const lua::Entry& item) { return !item.key.integer(); });
                std::ranges::sort(
                    items, {}, [](const lua::Entry& item) { return *item.key.integer(); });
                std::vector<lua::Value> result;
                for (const lua::Entry& item : items)
                    result.push_back(item.value);
                return result;
            }

            // Calls visit(id, fields) for every row of DataTableMap[name].
            template <class Visit>
            void forEachRow(std::uintptr_t tableMap, std::string_view name, std::stop_token stop,
                            Visit&& visit)
            {
                const lua::Value table = lua::field(tableMap, name);
                if (table.tag != lua::Tag::table)
                {
                    LOG_WARNING("ESP: Lua table {} not found", name);
                    return;
                }
                const lua::Value rows = lua::field(table.object(), "__protected");
                for (const lua::Entry& entry :
                     lua::entries(rows.tag == lua::Tag::table ? rows.object() : table.object()))
                {
                    if (stop.stop_requested()) return;
                    if (entry.value.tag != lua::Tag::table) continue;
                    const Fields row = fields(entry.value.object());
                    const std::optional<std::int64_t> id = integer(row, "ID");
                    if (const auto key = id ? id : entry.key.integer()) visit(*key, row);
                }
            }

            static std::optional<std::int64_t> integer(const Fields& row, std::string_view key)
            {
                const auto it = row.find(key);
                return it == row.end() ? std::nullopt : it->second.integer();
            }

            static std::optional<double> number(const Fields& row, std::string_view key)
            {
                const auto it = row.find(key);
                return it == row.end() ? std::nullopt : it->second.number();
            }

            static std::string text(const Fields& row, std::string_view key)
            {
                const auto it = row.find(key);
                return it == row.end() ? std::string() : lua::toString(it->second).value_or("");
            }

            private:
            const std::string& keyName(std::uintptr_t tstring)
            {
                if (const auto it = m_keys.find(tstring); it != m_keys.end()) return it->second;
                return m_keys
                    .emplace(tstring, lua::toString({tstring, lua::Tag::shortString}).value_or(""))
                    .first->second;
            }

            std::unordered_map<std::uintptr_t, std::string> m_keys;
        };

        std::uintptr_t findTableMap(std::uintptr_t globalState)
        {
            std::uintptr_t table = lua::globals(globalState);
            for (const std::string_view key : {"_SP", "DataManager", "DataTableMap"})
            {
                const lua::Value next = table ? lua::field(table, key) : lua::Value{};
                table = next.tag == lua::Tag::table ? next.object() : 0;
            }
            return table;
        }

        std::string_view className(std::string_view objectPath)
        {
            const auto dot = objectPath.rfind('.');
            return dot == std::string_view::npos ? objectPath : objectPath.substr(dot + 1);
        }

        std::uint64_t cellKey(double x, double y)
        {
            const auto cell = [](double value)
            { return static_cast<std::uint32_t>(std::lround(std::floor(value / pointCellSize))); };
            return (static_cast<std::uint64_t>(cell(x)) << 32) | cell(y);
        }

    } // namespace

    ObjectClass classifyObject(std::string_view className, std::string_view packagePath)
    {
        for (const FamilyRule& rule : familyRules)
        {
            if (className.find(rule.keyword) == std::string_view::npos) continue;
            return {
                .category = rule.category,
                .name = rule.name.empty() ? readableName(className) : std::string(rule.name),
                .showsName = rule.showsName,
                .textId = rule.textId,
                .isLore = rule.isLore,
                .isManual = rule.isManual,
            };
        }
        for (const FolderRule& rule : folderRules)
        {
            if (packagePath.find(rule.folder) != std::string_view::npos)
                return {.category = rule.category, .name = readableName(className)};
        }
        return {.name = readableName(className)};
    }

    MonsterTables readMonsterTables()
    {
        std::unordered_map<std::string, const SDK::UDataTable*> tables{
            {"DT_BattleMonster", nullptr},
            {"DT_BattleMonsterInstance", nullptr},
            {"PatrolMonsterTypeTable", nullptr},
            {"PatrolMonsterClusterTable", nullptr},
            {"PatrolMonsterClusterTemplateTable", nullptr},
            {"DT_AllCharacter", nullptr},
        };
        sdk::forEachInstance<SDK::UDataTable>(
            [&](const SDK::UDataTable& table)
            {
                const auto it = tables.find(table.GetName());
                if (it != tables.end() && !it->second) it->second = &table;
            });

        MonsterTables result;
        if (const SDK::UDataTable* table = tables["DT_BattleMonster"])
        {
            const Column infoId = column(table->RowStruct, "MonsterInfoID");
            const Column type = column(table->RowStruct, "MonsterType");
            for (const auto& row : table->RowMap)
            {
                if (const auto id = parseId(row.Key().ToString()))
                    result.archetypes[*id] = {
                        .infoId = readInteger(row.Value(), infoId).value_or(-1),
                        .type = readInteger(row.Value(), type).value_or(-1),
                    };
            }
        }
        if (const SDK::UDataTable* table = tables["DT_BattleMonsterInstance"])
        {
            const Column archetypeId = column(table->RowStruct, "ArcheTypeID");
            for (const auto& row : table->RowMap)
            {
                const auto id = parseId(row.Key().ToString());
                const auto archetype = readInteger(row.Value(), archetypeId);
                if (id && archetype) result.archetypeByInstance[*id] = *archetype;
            }
        }
        if (const SDK::UDataTable* table = tables["PatrolMonsterTypeTable"])
        {
            const Column typeId = column(table->RowStruct, "TypeID");
            const Column battleId = column(table->RowStruct, "BattleMonsterID");
            for (const auto& row : table->RowMap)
            {
                const auto type = readInteger(row.Value(), typeId);
                const auto battle = readInteger(row.Value(), battleId);
                if (type && battle) result.battleIdByPatrolType[*type] = *battle;
            }
        }
        result.staticClusters = readClusters(tables["PatrolMonsterClusterTable"]);
        result.templateClusters = readClusters(tables["PatrolMonsterClusterTemplateTable"]);
        if (const SDK::UDataTable* table = tables["DT_AllCharacter"])
        {
            const Column pawnId = column(table->RowStruct, "PawnID");
            const Column pawnName = column(table->RowStruct, "PawnName");
            for (const auto& row : table->RowMap)
            {
                if (const auto pawn = readInteger(row.Value(), pawnId))
                    result.pawnNames[*pawn] = readText(row.Value(), pawnName);
            }
        }

        LOG_INFO("ESP: {} monster archetypes, {} instances, {} patrol types, {} + {} patrol "
                 "clusters, {} pawns",
                 result.archetypes.size(),
                 result.archetypeByInstance.size(),
                 result.battleIdByPatrolType.size(),
                 result.staticClusters.size(),
                 result.templateClusters.size(),
                 result.pawnNames.size());
        return result;
    }

    std::shared_ptr<const Names> Names::build(const MonsterTables& tables,
                                              std::uintptr_t globalState, std::stop_token stop)
    {
        auto names = std::make_shared<Names>();
        names->m_tables = tables;

        std::unordered_map<std::int64_t, std::string> text;
        std::unordered_map<std::int64_t, std::int64_t> monsterInfoName;
        std::unordered_map<std::int64_t, MonsterLabel> monsterTypes;
        std::unordered_map<std::int64_t, std::string> itemNames;
        std::unordered_map<std::int64_t, std::vector<std::string>> drops;
        std::unordered_map<std::int64_t, std::string> actorClassByEntry;

        const std::uintptr_t tableMap = globalState ? findTableMap(globalState) : 0;
        if (tableMap)
        {
            LuaReader reader;
            reader.forEachRow(tableMap,
                              "c_en",
                              stop,
                              [&](std::int64_t id, const Fields& row)
                              { text[id] = LuaReader::text(row, "TransInfo"); });
            const auto lookupText = [&](std::optional<std::int64_t> id) -> std::string
            {
                const auto it = id && *id >= minTextId ? text.find(*id) : text.end();
                return it == text.end() ? std::string() : it->second;
            };

            reader.forEachRow(tableMap,
                              "C_MonsterInfoTable",
                              stop,
                              [&](std::int64_t id, const Fields& row)
                              {
                                  if (const auto name = LuaReader::integer(row, "Name"))
                                      monsterInfoName[id] = *name;
                              });
            reader.forEachRow(tableMap,
                              "C_MonsterTypeTable",
                              stop,
                              [&](std::int64_t id, const Fields& row)
                              {
                                  monsterTypes[id] = {
                                      .type = LuaReader::text(row, "ESP_MonsterType"),
                                      .tier = LuaReader::integer(row, "MonsterTier").value_or(0),
                                  };
                              });
            reader.forEachRow(tableMap,
                              "C_ItemUITable",
                              stop,
                              [&](std::int64_t id, const Fields& row)
                              {
                                  std::string name = lookupText(LuaReader::integer(row, "Name"));
                                  if (!name.empty()) itemNames[id] = std::move(name);
                              });
            reader.forEachRow(
                tableMap,
                "P_DropTable_System",
                stop,
                [&](std::int64_t id, const Fields& row)
                {
                    const auto fixed = row.find("FixedDrop");
                    if (fixed == row.end()) return;
                    for (const lua::Value& value : reader.array(fixed->second))
                    {
                        // "<item id>=<count>"
                        const std::string entry = lua::toString(value).value_or("");
                        const auto equals = entry.find('=');
                        const auto item = parseId(std::string_view(entry).substr(0, equals));
                        const auto name = item ? itemNames.find(*item) : itemNames.end();
                        if (name == itemNames.end()) continue;
                        const std::string_view count =
                            equals == std::string::npos
                                ? std::string_view()
                                : std::string_view(entry).substr(equals + 1);
                        drops[id].push_back(count.empty() || count == "1"
                                                ? name->second
                                                : std::format("{} x{}", name->second, count));
                    }
                });

            std::unordered_map<std::int64_t, std::string> actorPaths;
            reader.forEachRow(tableMap,
                              "C_InteractingActorTypeTable",
                              stop,
                              [&](std::int64_t id, const Fields& row)
                              { actorPaths[id] = LuaReader::text(row, "TargetActorPath"); });
            reader.forEachRow(tableMap,
                              "C_InteractingObjectEntryTable",
                              stop,
                              [&](std::int64_t id, const Fields& row)
                              {
                                  const auto type =
                                      LuaReader::integer(row, "InteractingActorTypeID");
                                  const auto path =
                                      type ? actorPaths.find(*type) : actorPaths.end();
                                  if (path != actorPaths.end())
                                      actorClassByEntry[id] = std::string(className(path->second));
                              });
            reader.forEachRow(
                tableMap,
                "P_CollectionTable",
                stop,
                [&](std::int64_t id, const Fields& row)
                {
                    std::vector<std::string> items;
                    if (const auto dropIds = row.find("DropID"); dropIds != row.end())
                    {
                        for (const lua::Value& dropId : reader.array(dropIds->second))
                        {
                            const auto drop =
                                dropId.integer() ? drops.find(*dropId.integer()) : drops.end();
                            if (drop != drops.end())
                                items.insert(items.end(), drop->second.begin(), drop->second.end());
                        }
                    }
                    std::string given;
                    for (std::size_t i = 0; i < std::min(items.size(), maxDropsShown); ++i)
                        given += (i ? ", " : "") + items[i];

                    CollectionLabel& label = names->m_collections[id];
                    const auto entry = LuaReader::integer(row, "UUID");
                    if (const auto actor =
                            entry ? actorClassByEntry.find(*entry) : actorClassByEntry.end();
                        actor != actorClassByEntry.end())
                        label.actorClass = actor->second;

                    ObjectClass object = classifyObject(label.actorClass);
                    if (std::string prompt = lookupText(object.textId); !prompt.empty())
                        object.name = std::move(prompt);
                    if (object.name.empty()) object.name = "收集品";
                    // CollectionType 1 marks chests and containers, whatever the class is called.
                    const bool container = LuaReader::integer(row, "CollectionType") == 1;
                    label.category = container ? ObjectCategory::chest : object.category;
                    label.name = object.name;
                    label.label = given.empty() ? object.name
                                  : container || object.showsName
                                      ? std::format("{} ({})", object.name, given)
                                      : given;

                    if (!entry) return;
                    names->m_collectionsByEntry[*entry].push_back(id);
                    if (!label.actorClass.empty())
                        names->m_collectionsByClass[label.actorClass].push_back(id);
                });
            reader.forEachRow(
                tableMap,
                "P_WorldCollectObjTable",
                stop,
                [&](std::int64_t id, const Fields& row)
                {
                    const auto collection = LuaReader::integer(row, "TemplateID");
                    const auto x = LuaReader::number(row, "PosX");
                    const auto y = LuaReader::number(row, "PosY");
                    const auto z = LuaReader::number(row, "PosZ");
                    if (!collection || !x || !y || !z) return;
                    names->m_points.push_back({
                        .id = id,
                        .collection = *collection,
                        .mapId = mapOf(LuaReader::integer(row, "BlockID").value_or(0)),
                        .location = {*x, *y, *z},
                    });
                });
            for (std::size_t i = 0; i < names->m_points.size(); ++i)
            {
                const SDK::FVector& location = names->m_points[i].location;
                names->m_pointGrid[cellKey(location.X, location.Y)].push_back(i);
            }
            reader.forEachRow(tableMap,
                              "C_SafeTable",
                              stop,
                              [&](std::int64_t id, const Fields& row)
                              {
                                  auto code = LuaReader::text(row, "Password");
                                  if (code.size() == 4 &&
                                      code.find_first_not_of("0123456789") == std::string::npos)
                                      names->m_safeCodes.emplace(id, std::move(code));
                              });
            reader.forEachRow(
                tableMap,
                "C_CollectSystemConst",
                stop,
                [&](std::int64_t, const Fields& row)
                {
                    static constexpr std::array<std::string_view, 3> columns{
                        "OperatedStateID", "OperatedInitialStateID", "DestroyStateID"};
                    for (std::size_t i = 0; i < columns.size(); ++i)
                    {
                        if (const auto state = LuaReader::integer(row, columns[i]))
                            names->m_collectedStates[i] = *state;
                    }
                });

            names->m_hasDisplayNames = !text.empty();
            LOG_INFO("ESP: {} texts, {} items, {} collections, {} world points, {} safe "
                     "combinations from Lua",
                     text.size(),
                     itemNames.size(),
                     names->m_collections.size(),
                     names->m_points.size(),
                     names->m_safeCodes.size());

            for (const auto& [archetype, row] : tables.archetypes)
            {
                MonsterLabel label;
                if (const auto info = monsterInfoName.find(row.infoId);
                    info != monsterInfoName.end())
                    label.name = lookupText(info->second);
                if (const auto type = monsterTypes.find(row.type); type != monsterTypes.end())
                {
                    label.type = type->second.type;
                    label.tier = type->second.tier;
                }
                names->m_monsters[archetype] = std::move(label);
            }
        }
        else if (globalState)
        {
            LOG_WARNING("ESP: _SP.DataManager.DataTableMap not found in the Lua state");
        }

        for (const auto& [archetype, row] : tables.archetypes)
        {
            MonsterLabel& label = names->m_monsters[archetype];
            if (!label.name.empty()) continue;
            const auto pawn = tables.pawnNames.find(archetype);
            label.name = pawn != tables.pawnNames.end() && !pawn->second.empty()
                             ? pawn->second
                             : std::format("Monster {}", archetype);
        }
        return names;
    }

    const MonsterLabel* Names::monsterByArchetype(std::int64_t archetype) const
    {
        const auto it = m_monsters.find(archetype);
        return it == m_monsters.end() ? nullptr : &it->second;
    }

    const MonsterLabel* Names::monsterByInstance(std::int64_t instance) const
    {
        const auto it = m_tables.archetypeByInstance.find(instance);
        return it == m_tables.archetypeByInstance.end() ? nullptr : monsterByArchetype(it->second);
    }

    // PatrolMonsterTypeTable.BattleMonsterID is a battle instance for most types and an archetype
    // for the rest.
    const MonsterLabel* Names::monsterByPatrolType(std::int64_t patrolType) const
    {
        const auto battle = m_tables.battleIdByPatrolType.find(patrolType);
        if (battle == m_tables.battleIdByPatrolType.end()) return nullptr;
        if (const MonsterLabel* label = monsterByInstance(battle->second)) return label;
        return monsterByArchetype(battle->second);
    }

    std::int64_t Names::patrolType(bool templateCluster, std::int64_t cluster,
                                   std::optional<std::int64_t> member) const
    {
        const MonsterTables::Clusters& clusters =
            templateCluster ? m_tables.templateClusters : m_tables.staticClusters;
        const auto it = clusters.find(cluster);
        if (it == clusters.end() || it->second.empty()) return 0;
        const auto monster = member ? it->second.find(*member) : it->second.end();
        return monster != it->second.end() ? monster->second : it->second.begin()->second;
    }

    const CollectionLabel* Names::collection(std::int64_t id) const
    {
        const auto it = m_collections.find(id);
        return it == m_collections.end() ? nullptr : &it->second;
    }

    Names::Bound Names::bind(std::string_view className, std::int64_t entryId,
                             const SDK::FVector& location) const
    {
        const auto byClass = m_collectionsByClass.find(className);
        if (byClass == m_collectionsByClass.end()) return {};
        if (const WorldPoint* point = pointNear(location, className))
            return {.collection = collection(point->collection), .point = point, .exact = true};

        const auto byEntry = m_collectionsByEntry.find(entryId);
        const std::vector<std::int64_t>& candidates =
            byEntry != m_collectionsByEntry.end() ? byEntry->second : byClass->second;
        const CollectionLabel* first = collection(candidates.front());
        return {
            .collection = first,
            .exact = std::ranges::all_of(
                candidates, [&](std::int64_t id) { return collection(id)->label == first->label; }),
        };
    }

    const WorldPoint* Names::pointNear(const SDK::FVector& location,
                                       std::string_view className) const
    {
        const WorldPoint* nearest = nullptr;
        double nearestDistance = pointTolerance;
        for (const double x : {location.X - pointCellSize, location.X, location.X + pointCellSize})
        {
            for (const double y :
                 {location.Y - pointCellSize, location.Y, location.Y + pointCellSize})
            {
                const auto cell = m_pointGrid.find(cellKey(x, y));
                if (cell == m_pointGrid.end()) continue;
                for (const std::size_t index : cell->second)
                {
                    const WorldPoint& point = m_points[index];
                    const double distance = (point.location - location).Magnitude();
                    if (distance >= nearestDistance) continue;
                    const CollectionLabel* label = collection(point.collection);
                    if (!label || label->actorClass != className) continue;
                    nearest = &point;
                    nearestDistance = distance;
                }
            }
        }
        return nearest;
    }

    bool Names::isCollected(const SDK::AInteractingActor& actor) const
    {
        return actor.bInDestroyState ||
               std::ranges::find(m_collectedStates, actor.InteractingObjectCurrentStateIndex) !=
                   m_collectedStates.end();
    }

    Interactable describe(const ObjectClass& type, std::string_view className, std::int64_t entryId,
                          const SDK::FVector& location, const Names* names)
    {
        Interactable result{.category = type.category, .label = type.name};
        if (names) result.bound = names->bind(className, entryId, location);
        if (const CollectionLabel* collection = result.bound.collection)
        {
            if (!type.isManual) result.category = collection->category;
            result.label = result.bound.exact ? collection->label : collection->name;
        }
        result.isLoot = !type.isLore && !type.isManual && isLootCategory(result.category);
        return result;
    }

    std::shared_ptr<NameLoader> NameLoader::shared()
    {
        static std::mutex mutex;
        static std::weak_ptr<NameLoader> instance;
        std::scoped_lock lock(mutex);
        std::shared_ptr<NameLoader> loader = instance.lock();
        if (!loader)
        {
            loader = std::make_shared<NameLoader>();
            instance = loader;
        }
        return loader;
    }

    void NameLoader::update()
    {
        if (m_incomplete.exchange(false)) m_started = false;
        const auto now = std::chrono::steady_clock::now();
        if (!m_started && (!m_lastAttempt || now - *m_lastAttempt >= retryInterval))
        {
            m_lastAttempt = now;
            start();
        }
        if (m_tables) build();
    }

    std::shared_ptr<const Names> NameLoader::names() const
    {
        std::scoped_lock lock(m_mutex);
        return m_names;
    }

    // The game's tables load with the world, so nothing is built from the title screen.
    void NameLoader::start()
    {
        const auto* roleManager = sdk::getSystem<SDK::USPRoleManagerSystem>();
        if (!roleManager || !roleManager->Ca_GetCurrentCharacter()) return;
        MonsterTables tables = readMonsterTables();
        if (tables.archetypes.empty()) return;

        m_started = true;
        ++m_attempts;
        m_tables = std::move(tables);
        {
            std::scoped_lock lock(m_mutex);
            m_names = Names::build(*m_tables, 0, {});
        }
        m_state = State::loading;
        m_lua->request();
    }

    // Waits for the shared Lua state, then builds the names off the game thread.
    void NameLoader::build()
    {
        const LuaState::Status status = m_lua->status();
        if (status == LuaState::Status::failed)
        {
            LOG_WARNING("ESP: no Lua state, showing developer names");
            m_state = State::failed;
            m_tables.reset();
            return;
        }
        if (status != LuaState::Status::found) return;

        m_worker = std::jthread(
            [this,
             tables = std::move(*m_tables),
             state = m_lua->get(),
             canRetry = m_attempts < maxAttempts](std::stop_token stop)
            {
                try
                {
                    const auto started = std::chrono::steady_clock::now();
                    std::shared_ptr<const Names> built = Names::build(tables, state, stop);
                    if (stop.stop_requested()) return;
                    const bool ready = built->hasDisplayNames();
                    const bool retry = ready && !built->isComplete() && canRetry;
                    {
                        std::scoped_lock lock(m_mutex);
                        m_names = std::move(built);
                    }
                    m_state = retry ? State::loading : ready ? State::ready : State::failed;
                    m_incomplete = retry;
                    LOG_INFO(
                        "ESP: names {} after {:.1f}s",
                        retry   ? "incomplete, retrying"
                        : ready ? "ready"
                                : "unavailable",
                        std::chrono::duration<double>(std::chrono::steady_clock::now() - started)
                            .count());
                }
                catch (const std::exception& e)
                {
                    LOG_ERROR("ESP: loading names failed: {}", e.what());
                    m_state = State::failed;
                }
            });
        m_tables.reset();
    }

} // namespace cheat::features::esp
