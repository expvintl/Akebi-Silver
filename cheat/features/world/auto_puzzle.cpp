#include "pch.h"

#include "cheat/features/world/auto_puzzle.h"

#include "cheat/features/register.h"
#include "cheat/features/umg.h"
#include "core/ui/notify.h"
#include "core/ui/overlay.h"

#include <cppsdk/SDK/UMG_SafeDepositBox_Main_classes.hpp>
#include <deque>
#include <fonts/IconsFontAwesome6.h>
#include <span>
#include <unordered_map>
#include <unordered_set>

namespace cheat::features
{
    namespace notify = core::ui::notify;

    namespace
    {
        using namespace std::chrono_literals;
        using Clock = std::chrono::steady_clock;

        // The game drops a turn it is not ready for, and its panel then ignores every press
        // until a release.
        constexpr auto turnGrace = 400ms;
        constexpr auto turnRetry = 300ms;
        constexpr double turnedDegrees = 0.01;
        constexpr std::string_view lockPanelClass = "UMG_Lockpick_Main_C";

        constexpr auto rulePacing = 1s;
        constexpr int ruleTriesPerPuzzle = 8;
        constexpr int ruleDepth = 3;
        // Built into every puzzle rule set.
        constexpr std::int32_t finishAction = 0;
        constexpr std::int32_t alwaysMetCondition = 0;
        // SMC_Common_Puzzle.PuzzleStateType
        constexpr double playingState = 6;
        constexpr double finishedState = 7;
        constexpr double finishingState = 8;
        // SMC_Common_Puzzle.PuzzleInitStateType.Finish
        constexpr std::int64_t loadedFinished = 2;
        constexpr double arrivedDistance = 1.0;

        struct Flow
        {
            std::int32_t from = 0;
            std::int32_t to = 0;
            // Logic event that takes the transition, if one does.
            std::string event;
            // The event carries a target pose, which only a puzzle rule supplies.
            bool lerps = false;
            // The game takes the transition unprompted.
            bool automatic = false;
            std::string conditions;
        };

        struct Piece
        {
            const SDK::FSPPuzzleObject* object = nullptr;
            // InteractingObjectInstanceID of the object Lua spawned for it, or 0.
            std::int32_t handle = 0;
            SDK::AInteractingActor* actor = nullptr;
            std::vector<Flow> flows;
        };

        struct Puzzle
        {
            SDK::USPPuzzleSystem& system;
            const SDK::USPPuzzleInstance& instance;
            std::optional<double> gameplayState;
            std::vector<Piece> pieces;
            std::vector<std::string> done;
            std::vector<std::string> blocked;
        };

        struct Condition
        {
            const SDK::FInstancedStruct* data = nullptr;
            const Piece* piece = nullptr;
        };

        struct Controller
        {
            SDK::USPGameMVVMViewModel* model = nullptr;
            SDK::UUserWidget* widget = nullptr;
            std::int32_t id = 0;
        };

        bool isSet(const SDK::FInstancedStruct& value)
        {
            return value.ScriptStruct && value.StructMemory;
        }

        std::string kindOf(const SDK::FInstancedStruct& value)
        {
            return isSet(value) ? value.ScriptStruct->GetName() : std::string{};
        }

        template <class T>
        const T& as(const SDK::FInstancedStruct& value)
        {
            return *reinterpret_cast<const T*>(value.StructMemory);
        }

        bool contains(const SDK::TArray<std::int32_t>& values, std::int32_t value)
        {
            for (const std::int32_t entry : values)
                if (entry == value) return true;
            return false;
        }

        std::string join(const SDK::TArray<std::int32_t>& values)
        {
            std::string text;
            for (const std::int32_t value : values)
                text += std::format("{}{}", text.empty() ? "" : " ", value);
            return text;
        }

        std::string text(const SDK::FVector& value)
        {
            return std::format("({:.0f} {:.0f} {:.0f})", value.X, value.Y, value.Z);
        }

        // Puzzle data is relative to the instance, whatever scale its transform carries.
        SDK::FVector toWorld(const SDK::USPPuzzleInstance& instance, const SDK::FVector& relative)
        {
            SDK::FTransform frame = instance.InstanceTransform;
            frame.Scale3D = {1.0, 1.0, 1.0};
            return SDK::UKismetMathLibrary::TransformLocation(frame, relative);
        }

        // The shown widget of a class, with the view model and controller ID that route its
        // input to Lua.
        Controller findController(std::string_view className)
        {
            Controller hidden;
            std::unordered_map<const SDK::UClass*, bool> matches;
            const SDK::UClass* type = SDK::USPGameMVVMViewModel::StaticClass();
            const std::int32_t count = SDK::UObject::GObjects->Num();
            for (std::int32_t i = 0; i < count; ++i)
            {
                SDK::UObject* object = SDK::UObject::GObjects->GetByIndex(i);
                if (!object || object->Class != type || object->IsDefaultObject()) continue;
                auto* model = static_cast<SDK::USPGameMVVMViewModel*>(object);
                if (model->bUnInitializing) continue;
                for (const auto& entry : model->IDToUserWidget)
                {
                    SDK::UUserWidget* widget = entry.Value();
                    if (!widget || !widget->Class) continue;
                    const auto [known, added] = matches.try_emplace(widget->Class, false);
                    if (added) known->second = widget->Class->GetName() == className;
                    if (!known->second) continue;
                    const Controller found{model, widget, entry.Key()};
                    if (umg::isShown(widget)) return found;
                    hidden = found;
                }
            }
            return hidden;
        }

        std::string text(const sdk::lua::Value& value)
        {
            if (auto string = sdk::lua::toString(value)) return std::move(*string);
            if (const auto number = value.number()) return std::format("{:g}", *number);
            if (value.tag == sdk::lua::Tag::boolTrue) return "true";
            if (value.tag == sdk::lua::Tag::boolFalse) return "false";
            return "?";
        }

        std::int32_t whole(const sdk::lua::Value& value)
        {
            return static_cast<std::int32_t>(value.integer().value_or(-1));
        }

        // The game moves each object's state flow into Lua when the object spawns and empties
        // the native loader, so the transitions are read from Lua's copy.
        std::vector<Flow> readFlows(std::uintptr_t stateFlowItem)
        {
            using Type = SDK::EInteractingConditionType;
            std::vector<Flow> flows;
            for (const sdk::lua::Entry& entry : sdk::lua::entries(
                     lua_modules::follow(stateFlowItem, {"StateFlowLoader", "StateFlowConfig"})))
            {
                if (entry.value.tag != sdk::lua::Tag::table) continue;
                const std::uintptr_t config = entry.value.object();
                Flow flow{.from = whole(sdk::lua::field(config, "FromStateIndex")),
                          .to = whole(sdk::lua::field(config, "ToStateIndex"))};
                bool waitsForPlayer = false;
                for (const sdk::lua::Entry& condition :
                     sdk::lua::entries(lua_modules::tableField(config, "ConditionGroup")))
                {
                    if (condition.value.tag != sdk::lua::Tag::table) continue;
                    const auto type = static_cast<Type>(
                        whole(sdk::lua::field(condition.value.object(), "EnumType")));
                    if (type >= Type::LogicEvent && type <= Type::LogicEvent_LerpMoveOffset)
                    {
                        flow.event =
                            text(sdk::lua::field(condition.value.object(), "LogicEventKey"));
                        flow.lerps = type != Type::LogicEvent;
                    }
                    else if (type != Type::TimePass && type != Type::AlwaysTrue)
                        waitsForPlayer = true;

                    std::string fields;
                    for (const sdk::lua::Entry& member :
                         sdk::lua::entries(condition.value.object()))
                    {
                        if (member.key.isString() && member.value.tag != sdk::lua::Tag::table)
                            fields += std::format(" {}={}", text(member.key), text(member.value));
                    }
                    flow.conditions +=
                        std::format("{}{{{}}}", flow.conditions.empty() ? "" : " + ", fields);
                }
                flow.automatic = flow.event.empty() && !waitsForPlayer && !flow.conditions.empty();
                flows.push_back(std::move(flow));
            }
            return flows;
        }

        // stateMap is Lua's StateFlowSystem.InterActingObjectStateMap, keyed by instance ID.
        void loadFlows(std::uintptr_t stateMap, std::span<Piece> pieces)
        {
            for (const sdk::lua::Entry& entry : sdk::lua::entries(stateMap))
            {
                const std::optional<std::int64_t> handle = entry.key.integer();
                if (!handle || entry.value.tag != sdk::lua::Tag::table) continue;
                for (Piece& piece : pieces)
                {
                    if (piece.actor && piece.handle == *handle)
                        piece.flows = readFlows(entry.value.object());
                }
            }
        }

        // The first transition on the shortest chain to a state that logic events and the
        // game's own transitions can walk.
        const Flow* firstStepTowards(const std::vector<Flow>& flows, std::int32_t from,
                                     std::int32_t to)
        {
            struct Step
            {
                std::int32_t state = 0;
                const Flow* first = nullptr;
            };
            std::deque<Step> pending{{from, nullptr}};
            std::unordered_set<std::int32_t> seen{from};
            while (!pending.empty())
            {
                const Step step = pending.front();
                pending.pop_front();
                for (const Flow& flow : flows)
                {
                    if (flow.from != step.state || seen.contains(flow.to)) continue;
                    if (flow.event.empty() && !flow.automatic) continue;
                    const Flow* first = step.first ? step.first : &flow;
                    if (flow.to == to) return first;
                    seen.insert(flow.to);
                    pending.push_back({flow.to, first});
                }
            }
            return nullptr;
        }

        bool safeViewOpen()
        {
            return std::ranges::any_of(umg::findWidgets<SDK::UUMG_SafeDepositBox_Main_C>(),
                                       [](const auto& panel) { return umg::isShown(panel.get()); });
        }

        bool sendsLogicEvent(std::string_view actionKind)
        {
            return actionKind == "SPPuzzleAction_LogicKey" ||
                   actionKind == "SPPuzzleAction_Transform" ||
                   actionKind == "SPPuzzleAction_MultiTransform";
        }

        Condition findCondition(const Puzzle& puzzle, std::int32_t id)
        {
            for (const Piece& piece : puzzle.pieces)
            {
                for (const SDK::FInstancedStruct& condition : piece.object->Conditions)
                {
                    if (isSet(condition) &&
                        as<SDK::FSPPuzzleCondition>(condition).ConditionID == id)
                        return {&condition, &piece};
                }
            }
            return {};
        }

        void solveRule(Puzzle& puzzle, const SDK::FSPPuzzleRule& rule, int depth);

        void reachPuzzleState(Puzzle& puzzle, std::int32_t state, int depth)
        {
            if (puzzle.gameplayState == state) return;
            if (depth < ruleDepth)
            {
                for (const Piece& piece : puzzle.pieces)
                {
                    for (const SDK::FInstancedStruct& action : piece.object->Actions)
                    {
                        if (kindOf(action) != "SPPuzzleAction_SetPuzzleState" ||
                            as<SDK::FSPPuzzleAction_SetPuzzleState>(action).TargetState != state)
                            continue;
                        const std::int32_t id = as<SDK::FSPPuzzleAction>(action).ActionID;
                        for (const SDK::FSPPuzzleRule& rule : puzzle.instance.ContainerData->Rules)
                        {
                            if (contains(rule.ActionIDs, id))
                                return solveRule(puzzle, rule, depth + 1);
                        }
                    }
                }
            }
            puzzle.blocked.push_back(std::format("no rule sets puzzle state {}", state));
        }

        void reachState(Puzzle& puzzle, const Piece& piece, std::int32_t state, int depth)
        {
            const std::int32_t current = piece.actor->InteractingObjectCurrentStateIndex;
            if (current == state) return;
            const Flow* step = firstStepTowards(piece.flows, current, state);
            if (step && step->automatic) return;
            if (step && !step->lerps)
            {
                const std::wstring key(step->event.begin(), step->event.end());
                piece.actor->SendLogicEvent(SDK::FString(key.c_str()));
                puzzle.done.push_back(
                    std::format("object {} event {}", piece.object->PuzzleObjectID, step->event));
                return;
            }
            // The object's event comes with data from a rule, or its flow is unknown: bring
            // about a rule that sends it.
            if (depth < ruleDepth)
            {
                for (const SDK::FInstancedStruct& action : piece.object->Actions)
                {
                    if (!sendsLogicEvent(kindOf(action)) ||
                        (step && as<SDK::FSPPuzzleAction_LogicKey>(action).LogicKey.ToString() !=
                                     step->event))
                        continue;
                    const std::int32_t id = as<SDK::FSPPuzzleAction>(action).ActionID;
                    for (const SDK::FSPPuzzleRule& rule : puzzle.instance.ContainerData->Rules)
                    {
                        if (contains(rule.ActionIDs, id)) return solveRule(puzzle, rule, depth + 1);
                    }
                }
            }
            puzzle.blocked.push_back(std::format("object {} state {} to {} needs the player",
                                                 piece.object->PuzzleObjectID,
                                                 current,
                                                 state));
        }

        void moveTo(Puzzle& puzzle, const Piece& piece, const SDK::FVector& relative)
        {
            const SDK::FVector target = toWorld(puzzle.instance, relative);
            if ((piece.actor->K2_GetActorLocation() - target).Magnitude() < arrivedDistance) return;
            const bool moved = piece.actor->K2_SetActorLocation(target, false, nullptr, true);
            (moved ? puzzle.done : puzzle.blocked)
                .push_back(std::format("object {} {} {}",
                                       piece.object->PuzzleObjectID,
                                       moved ? "moved to" : "could not move to",
                                       text(target)));
        }

        void rotateTo(Puzzle& puzzle, const Piece& piece,
                      const SDK::FSPPuzzleCondition_Rotation& rotation)
        {
            using Puzzles = SDK::USPPuzzleSystem;
            SDK::FTransform pose = piece.actor->GetTransform();
            const float current =
                Puzzles::CalculateDiffBetweenQuatAndTransform(rotation.TargetQuat, pose);
            if ((current <= rotation.Threshold) == rotation.CheckInsideOrOutside) return;
            // Whether the target is a world rotation or relative to the puzzle is not in the
            // data; the game's own comparison picks.
            const SDK::FQuat candidates[] = {
                rotation.TargetQuat,
                SDK::UKismetMathLibrary::Multiply_QuatQuat(
                    puzzle.instance.InstanceTransform.Rotation, rotation.TargetQuat),
            };
            for (const SDK::FQuat& candidate : candidates)
            {
                pose.Rotation = candidate;
                if (!rotation.CheckInsideOrOutside ||
                    Puzzles::CalculateDiffBetweenQuatAndTransform(rotation.TargetQuat, pose) >
                        rotation.Threshold)
                    continue;
                piece.actor->K2_SetActorRotation(SDK::UKismetMathLibrary::Quat_Rotator(candidate),
                                                 true);
                puzzle.done.push_back(std::format(
                    "object {} rotated, was {:.1f} off", piece.object->PuzzleObjectID, current));
                return;
            }
            puzzle.blocked.push_back(std::format("object {} rotation {:.1f} off, limit {:.1f}",
                                                 piece.object->PuzzleObjectID,
                                                 current,
                                                 rotation.Threshold));
        }

        void satisfy(Puzzle& puzzle, const Condition& condition, int depth)
        {
            const SDK::FInstancedStruct& data = *condition.data;
            const Piece& piece = *condition.piece;
            const std::string kind = kindOf(data);
            if (kind == "SPPuzzleCondition_PuzzleState")
                return reachPuzzleState(
                    puzzle, as<SDK::FSPPuzzleCondition_PuzzleState>(data).TargetState, depth);
            if (kind == "SPPuzzleCondition_Message")
            {
                // Addressed to the object the condition belongs to, so the message cannot
                // outlive this puzzle and finish another one.
                const SDK::FString& name = as<SDK::FSPPuzzleCondition_Message>(data).ConditionName;
                if (!piece.handle)
                {
                    puzzle.blocked.push_back(
                        std::format("message {} has no object", name.ToString()));
                    return;
                }
                puzzle.system.NotifyMessage(name, piece.handle);
                puzzle.done.push_back(std::format("message {}", name.ToString()));
                return;
            }

            const bool positional =
                kind == "SPPuzzleCondition_State" || kind == "SPPuzzleCondition_Range" ||
                kind == "SPPuzzleCondition_Sphere" || kind == "SPPuzzleCondition_MultiRange" ||
                kind == "SPPuzzleCondition_Rotation";
            if (!positional)
            {
                puzzle.blocked.push_back(std::format("waits for {}", kind));
                return;
            }
            if (!piece.actor)
            {
                puzzle.blocked.push_back(
                    std::format("object {} is not spawned", piece.object->PuzzleObjectID));
                return;
            }
            if (kind == "SPPuzzleCondition_State")
                return reachState(
                    puzzle, piece, as<SDK::FSPPuzzleCondition_State>(data).TargetState, depth);
            if (kind == "SPPuzzleCondition_Rotation")
                return rotateTo(puzzle, piece, as<SDK::FSPPuzzleCondition_Rotation>(data));

            const SDK::FVector* center = nullptr;
            bool inside = false;
            if (kind == "SPPuzzleCondition_Range")
            {
                const auto& range = as<SDK::FSPPuzzleCondition_Range>(data);
                center = &range.Center;
                inside = range.CheckInsideOrOutside;
            }
            else if (kind == "SPPuzzleCondition_Sphere")
            {
                const auto& sphere = as<SDK::FSPPuzzleCondition_Sphere>(data);
                center = &sphere.Center;
                inside = sphere.CheckInsideOrOutside;
            }
            else
            {
                const auto& boxes = as<SDK::FSPPuzzleCondition_MultiRange>(data);
                if (boxes.Instances.Num() > 0) center = &boxes.Instances[0].Position;
                inside = boxes.CheckInsideOrOutside;
            }
            if (!center || !inside)
            {
                puzzle.blocked.push_back(std::format("object {} must stay out of an area",
                                                     piece.object->PuzzleObjectID));
                return;
            }
            moveTo(puzzle, piece, *center);
        }

        void solveRule(Puzzle& puzzle, const SDK::FSPPuzzleRule& rule, int depth)
        {
            for (const std::int32_t id : rule.ConditionIDs)
            {
                if (id == alwaysMetCondition) continue;
                const Condition condition = findCondition(puzzle, id);
                if (condition.data)
                    satisfy(puzzle, condition, depth);
                else
                    puzzle.blocked.push_back(std::format("condition {} is not in the puzzle", id));
            }
        }

        std::string describeCondition(const SDK::FInstancedStruct& data)
        {
            const std::string kind = kindOf(data);
            std::string detail;
            if (kind == "SPPuzzleCondition_Message")
                detail = as<SDK::FSPPuzzleCondition_Message>(data).ConditionName.ToString();
            else if (kind == "SPPuzzleCondition_State")
                detail = std::format("{}", as<SDK::FSPPuzzleCondition_State>(data).TargetState);
            else if (kind == "SPPuzzleCondition_PuzzleState")
                detail =
                    std::format("{}", as<SDK::FSPPuzzleCondition_PuzzleState>(data).TargetState);
            else if (kind == "SPPuzzleCondition_Range")
            {
                const auto& range = as<SDK::FSPPuzzleCondition_Range>(data);
                detail = std::format("center {} extent {} inside {}",
                                     text(range.Center),
                                     text(range.BoxExtent),
                                     range.CheckInsideOrOutside);
            }
            else if (kind == "SPPuzzleCondition_Sphere")
            {
                const auto& sphere = as<SDK::FSPPuzzleCondition_Sphere>(data);
                detail = std::format("center {} radius {:.0f} inside {}",
                                     text(sphere.Center),
                                     sphere.Radius,
                                     sphere.CheckInsideOrOutside);
            }
            else if (kind == "SPPuzzleCondition_Rotation")
            {
                const auto& rotation = as<SDK::FSPPuzzleCondition_Rotation>(data);
                detail = std::format("quat ({:.3f} {:.3f} {:.3f} {:.3f}) within {:.1f} inside {}",
                                     rotation.TargetQuat.X,
                                     rotation.TargetQuat.Y,
                                     rotation.TargetQuat.Z,
                                     rotation.TargetQuat.W,
                                     rotation.Threshold,
                                     rotation.CheckInsideOrOutside);
            }
            return std::format(
                "condition {} {} {}", as<SDK::FSPPuzzleCondition>(data).ConditionID, kind, detail);
        }

        std::string describeAction(const SDK::FInstancedStruct& data)
        {
            const std::string kind = kindOf(data);
            std::string detail;
            if (sendsLogicEvent(kind))
                detail = as<SDK::FSPPuzzleAction_LogicKey>(data).LogicKey.ToString();
            else if (kind == "SPPuzzleAction_SetPuzzleState")
                detail =
                    std::format("{}", as<SDK::FSPPuzzleAction_SetPuzzleState>(data).TargetState);
            else if (kind == "SPPuzzleAction_CustomEvent")
            {
                const auto& event = as<SDK::FSPPuzzleAction_CustomEvent>(data);
                detail =
                    std::format("{} {}", event.EventName.ToString(), event.EventParam.ToString());
            }
            return std::format(
                "action {} {} {}", as<SDK::FSPPuzzleAction>(data).ActionID, kind, detail);
        }

        void describeFlows(const Piece& piece)
        {
            for (const Flow& flow : piece.flows)
                LOG_INFO("Auto Puzzle:     flow {} to {}: {}", flow.from, flow.to, flow.conditions);
        }

        // Everything a solver needs to know about a puzzle the code has no case for.
        void describe(const Puzzle& puzzle, std::string_view luaState)
        {
            const SDK::USPPuzzleContainer& container = *puzzle.instance.ContainerData;
            LOG_INFO("Auto Puzzle: puzzle {} is {} ({}), {} s limit, Lua {}",
                     puzzle.instance.InstanceUID,
                     container.GetName(),
                     container.InstanceID,
                     container.LimitTime,
                     luaState);
            for (const SDK::FSPPuzzleRule& rule : container.Rules)
            {
                LOG_INFO("Auto Puzzle:   rule {}{}: if [{}] then [{}]",
                         rule.RuleID,
                         rule.Once ? " once" : "",
                         join(rule.ConditionIDs),
                         join(rule.ActionIDs));
            }
            std::unordered_set<const SDK::UClass*> flows;
            for (const Piece& piece : puzzle.pieces)
            {
                const SDK::FSPPuzzleObject& object = *piece.object;
                LOG_INFO("Auto Puzzle:   object {} entry {} states {} to {} at {}: {}",
                         object.PuzzleObjectID,
                         object.InteractingObjectID,
                         object.ActivateState,
                         object.FinishState,
                         text(object.ObjectRelativeLocation),
                         piece.actor ? std::format("{} instance {} type {} state {} at {}",
                                                   piece.actor->Class->GetName(),
                                                   piece.handle,
                                                   piece.actor->InteractingObjectTypeID,
                                                   piece.actor->InteractingObjectCurrentStateIndex,
                                                   text(piece.actor->K2_GetActorLocation()))
                                     : std::format("no actor, instance {}", piece.handle));
                for (const SDK::FInstancedStruct& condition : object.Conditions)
                {
                    if (isSet(condition))
                        LOG_INFO("Auto Puzzle:     {}", describeCondition(condition));
                }
                for (const SDK::FInstancedStruct& action : object.Actions)
                {
                    if (isSet(action)) LOG_INFO("Auto Puzzle:     {}", describeAction(action));
                }
                if (piece.actor && flows.insert(piece.actor->Class).second) describeFlows(piece);
            }
        }

        // Finished in this session, or created as finished because it was solved in an earlier one
        // and not started again since.
        bool isSolved(std::uintptr_t livePuzzle)
        {
            const auto state = sdk::lua::field(livePuzzle, "PuzzleState").number();
            if (state == finishedState || state == finishingState) return true;
            return state != playingState &&
                   sdk::lua::field(livePuzzle, "PuzzleInitState").integer() == loadedFinished;
        }

        std::string joined(const std::vector<std::string>& lines)
        {
            std::string text;
            for (const std::string& line : lines)
                text += (text.empty() ? "" : "; ") + line;
            return text;
        }

    } // namespace

    AutoPuzzle::AutoPuzzle()
        : Feature({
              .id = "auto_puzzle",
              .name = "自动解谜",
              .section = sections::world,
              .description = "显示保险箱密码、对齐开锁器、引导迷宫球，并完成遵循游戏规则集的"
                             "谜题，例如接线环。",
          })
    {
    }

    void AutoPuzzle::drawMenu()
    {
        core::ui::sliderFloat("范围", m_radius, 1.0f, 20.0f, "%.0f m");
        core::ui::toggle("显示保险箱密码", m_safes);
        if (m_safes) core::ui::sliderInt("密码字号", m_safeTextSize, 20, 64, "%d px");
        core::ui::toggle("对齐开锁器", m_locks);
        core::ui::toggle("解开 Wallborne 迷宫", m_mazes);
        core::ui::toggle("解开规则谜题", m_rules);
        if (core::ui::actionButton(ICON_FA_PUZZLE_PIECE "  尝试最近的谜题", m_tryKey))
            request();
    }

    void AutoPuzzle::drawOverlay()
    {
        const int code = m_code.load();
        if (code < 0) return;
        const std::string text = std::format("Safe   {:04}", code);
        core::ui::overlay::banner(
            text.c_str(), 0.18f, static_cast<float>(std::clamp(m_safeTextSize.get(), 20, 64)));
    }

    void AutoPuzzle::request()
    {
        core::features::post([this] { attempt(true); });
    }

    void AutoPuzzle::onIdle()
    {
        if (m_pendingSafe) finishLookup();
    }

    void AutoPuzzle::finishLookup()
    {
        m_names->update();
        if (const auto names = m_names->names())
        {
            const auto code = names->safeCode(m_pendingSafe / 100);
            notify::push(notify::Type::info,
                         code.empty() ? "No safe combination for that puzzle"
                                      : "Safe combination: " + code);
            m_pendingSafe = 0;
        }
        else if (std::chrono::steady_clock::now() >= m_deadline ||
                 m_names->state() == esp::NameLoader::State::failed)
        {
            m_pendingSafe = 0;
            notify::push(notify::Type::warning, "Safe combinations were unavailable");
        }
    }

    void AutoPuzzle::onTick(float)
    {
        turnLock();
        if (m_pendingSafe)
            finishLookup();
        else if (m_safes)
            m_names->update();
        const auto now = std::chrono::steady_clock::now();
        if (now < m_scan) return;
        m_scan = now + std::chrono::milliseconds(250);
        attempt(false);
    }

    void AutoPuzzle::onDisable()
    {
        if (m_turning) holdTurn(false);
        m_code = -1;
        m_lock = {};
        m_rulePuzzle = 0;
        m_ball = {};
        m_scan = {};
        m_loggedId = 0;
        m_pendingSafe = 0;
    }

    void AutoPuzzle::attempt(bool manual)
    {
        if (manual) m_pendingSafe = 0;
        const auto report = [manual](std::string message)
        {
            if (manual) notify::push(notify::Type::info, std::move(message));
        };
        auto* roles = sdk::getSystem<SDK::USPRoleManagerSystem>();
        auto* player = roles ? roles->Ca_GetCurrentCharacter() : nullptr;
        if (!player || roles->IsInFight())
        {
            m_code = -1;
            return report("Puzzle unavailable here or during combat");
        }
        const auto origin = player->K2_GetActorLocation();
        const double range = std::clamp(m_radius.get(), 1.0f, 20.0f) * 100.0;
        auto* puzzles = sdk::getSystem<SDK::USPPuzzleSystem>();
        auto* objects = sdk::getSystem<SDK::UInteractingObjectManager>();
        const auto names = m_names->names();
        std::string code;
        double best = range;
        std::int64_t id = 0;
        const SDK::USPPuzzleInstance* nearest = nullptr;
        if (puzzles)
        {
            for (const auto& entry : puzzles->PuzzleInstances)
            {
                const auto* instance = entry.Value();
                if (!instance || !instance->ContainerData || instance->InstanceUID <= 0 ||
                    entry.Key().InstanceUID != instance->InstanceUID)
                    continue;
                const auto distance =
                    (instance->InstanceTransform.Translation - origin).Magnitude();
                if (!(distance <= best)) continue;
                best = distance;
                id = instance->InstanceUID;
                nearest = instance;
                if (names && m_safes)
                {
                    code = names->safeCode(instance->ContainerData->InstanceID);
                    if (code.empty()) code = names->safeCode(id / 100);
                }
            }
        }
        const bool solved = !code.empty() && isSolved(livePuzzle(id));
        if (id != std::exchange(m_loggedId, id) && id)
            LOG_INFO(
                "Auto Puzzle: instance {}, safe match {}, solved {}", id, !code.empty(), solved);
        m_code = code.empty() || solved ? -1 : std::stoi(code);

        SDK::ASPLockpickingActor* lock = nullptr;
        SDK::AInteractingActor* ball = nullptr;
        SDK::AInteractingActor* goal = nullptr;
        int balls = 0, goals = 0;
        if (objects)
        {
            for (const auto& entry : objects->InteractingObjectInfoMap)
            {
                auto* actor = entry.Value().InteractingObjectActor;
                if (!actor || actor->bInDestroyState || actor->bHidden) continue;
                const auto type = actor->InteractingObjectTypeID;
                if (m_locks && type >= 1234 && type <= 1237)
                {
                    auto* pick = sdk::cast<SDK::ASPLockpickingActor>(actor);
                    if (pick && pick->CurrentLockpickDurability > 0 && pick->PerfectMargin > 0 &&
                        pick->LockpickRotation_Root)
                        lock = pick;
                }
                if (!m_mazes || (type != 101202001 && type != 101202003)) continue;
                if (!((actor->K2_GetActorLocation() - origin).Magnitude() <= range)) continue;
                if (type == 101202001)
                {
                    ball = actor;
                    ++balls;
                }
                else
                {
                    goal = actor;
                    ++goals;
                }
            }
        }

        if (lock)
        {
            if (!(m_lock == lock))
                LOG_INFO("Auto Puzzle: lock {} found", lock->InteractingObjectInstanceID);
            m_lock = lock;
            return report(m_turning ? "Turning the lock" : "Aligning the lockpick");
        }
        m_lock = {};
        if (balls == 1 && goals == 1 && puzzles)
        {
            if (!manual && m_ball == ball) return;
            SDK::USPPuzzleInstance *a = nullptr, *b = nullptr;
            puzzles->GetPuzzleInstanceByInteractingObjectUID(ball->InteractingObjectInstanceID, &a);
            puzzles->GetPuzzleInstanceByInteractingObjectUID(goal->InteractingObjectInstanceID, &b);
            if (!a || a != b) return report("Could not match the ball and goal to one maze");
            const auto destination = goal->K2_GetActorLocation();
            const auto uid = a->InstanceUID;
            m_ball = ball;
            const bool moved = ball->K2_SetActorLocation(destination, false, nullptr, true);
            LOG_INFO("Auto Puzzle: maze {} ball moved {}", uid, moved);
            return report(moved ? "Moved the maze ball to the goal"
                                : "The maze ball could not move");
        }
        m_ball = {};
        if (m_rules && nearest)
        {
            if (std::string result = solveRules(*puzzles, *nearest, manual); !result.empty())
                return report(std::move(result));
        }
        if (!code.empty()) return report("Safe combination: " + code);
        if (balls || goals) return report("Move closer to one maze or adjust the range");
        if (manual && id && m_safes && !names)
        {
            m_pendingSafe = id;
            m_deadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
            return report("Looking up the safe combination...");
        }
        report(id ? "No supported puzzle action for this instance"
                  : "No supported puzzle in range");
    }

    void AutoPuzzle::turnLock()
    {
        SDK::ASPLockpickingActor* lock = m_locks ? m_lock.get() : nullptr;
        if (!lock || lock->bInDestroyState || !(lock->CurrentLockpickDurability > 0))
        {
            if (m_turning) holdTurn(false);
            return;
        }
        const double angle = lock->CorrectLockpickAngle;
        if (!(angle >= lock->LockpickRotationAngleMin && angle <= lock->LockpickRotationAngleMax))
            return;

        // The game steers the pick toward the cursor every tick until the lock starts turning,
        // so the pick is set and the turn started in the same tick.
        lock->LockpickPitch = angle;
        lock->SyncLockpickTargetRotation();
        const bool perfect = lock->CheckUnlockStatus() == SDK::ESPLockpickStatus::Perfect;
        const auto now = Clock::now();
        if (!m_turning)
        {
            if (!perfect || now < m_nextPress) return;
            m_nextPress = now + turnRetry;
            if (!holdTurn(true)) return;
            m_pressed = now;
            m_turnStart = lock->LockRotationY;
            return;
        }
        const bool turned = std::abs(lock->LockRotationY - m_turnStart) > turnedDegrees;
        if (perfect && (turned || now - m_pressed < turnGrace)) return;
        holdTurn(false);
        // A panel left over from an earlier lock takes the key without turning anything.
        m_lockPanel = {};
        m_nextPress = now + turnRetry;
    }

    // The panel's Lua turns the cylinder while its turn key is held. The key goes in where the
    // game's UI input does, so durability, success and the reward follow the game's own path.
    bool AutoPuzzle::holdTurn(bool pressed)
    {
        m_turning = false;
        SDK::USPGameMVVMViewModel* model = m_lockModel.get();
        if (!model || !m_lockPanel.get())
        {
            if (!pressed) return false;
            const Controller found = findController(lockPanelClass);
            m_lockModel = found.model;
            m_lockPanel = found.widget;
            m_lockController = found.id;
            model = found.model;
            if (!model)
            {
                LOG_WARNING("Auto Puzzle: the lockpick panel was not found");
                return false;
            }
        }
        SDK::FSPUIInputEvent event{};
        event.InputLogicKey = SDK::ELogicKey::LK_Key_Space;
        bool handled = model->OnUIInputHappened(m_lockController, pressed, event);
        if (!handled)
        {
            event.InputLogicKey = SDK::ELogicKey::LK_Gamepad_A;
            handled = model->OnUIInputHappened(m_lockController, pressed, event);
        }
        m_turning = pressed && handled;
        return handled;
    }

    std::uintptr_t AutoPuzzle::stateFlowMap()
    {
        constexpr std::string_view map = "InterActingObjectStateMap";
        return lua_modules::follow(
            m_stateFlows.get(*m_lua, "InteractingObjectSubModule", "StateFlowSystem", map), {map});
    }

    // Lua's entry for a puzzle, started or not, or 0.
    std::uintptr_t AutoPuzzle::livePuzzle(std::int64_t uid)
    {
        const std::uintptr_t manager =
            m_manager.get(*m_lua, "PuzzleModule", "PuzzleManager", "ActivePuzzles");
        for (const std::string_view list : {"ActivePuzzles", "CurrentPuzzleInstanceList"})
        {
            for (const sdk::lua::Entry& entry :
                 sdk::lua::entries(lua_modules::follow(manager, {list})))
            {
                if (entry.value.tag == sdk::lua::Tag::table &&
                    sdk::lua::field(entry.value.object(), "InstanceUID").integer() == uid)
                    return entry.value.object();
            }
        }
        return 0;
    }

    // A puzzle finishes when one of its rules runs the finish action. The rules, their
    // conditions and the objects they watch are data on the puzzle, so the solver brings about
    // what a finishing rule waits for and lets the game's own evaluation finish the puzzle.
    std::string AutoPuzzle::solveRules(SDK::USPPuzzleSystem& puzzles,
                                       const SDK::USPPuzzleInstance& instance, bool manual)
    {
        const auto now = Clock::now();
        const std::int64_t uid = instance.InstanceUID;
        if (uid != std::exchange(m_rulePuzzle, uid)) m_ruleTries = 0;
        if (!manual && (now < m_nextRules || m_ruleTries >= ruleTriesPerPuzzle)) return {};
        m_nextRules = now + rulePacing;

        const std::uintptr_t live = livePuzzle(uid);
        const bool playing = live &&
                             sdk::lua::field(live, "PuzzleState").number() == playingState &&
                             sdk::lua::field(live, "PauseReasons").number() == 0.0;
        Puzzle puzzle{.system = puzzles, .instance = instance};
        std::unordered_map<std::int64_t, std::int32_t> handles;
        if (live)
        {
            puzzle.gameplayState = sdk::lua::field(live, "GameplayState").number();
            for (const sdk::lua::Entry& entry :
                 sdk::lua::entries(lua_modules::tableField(live, "PuzzleObjects")))
            {
                const std::optional<std::int64_t> object = entry.key.integer();
                if (!object || entry.value.tag != sdk::lua::Tag::table) continue;
                const std::uintptr_t handle =
                    lua_modules::tableField(entry.value.object(), "ObjectHandle");
                if (!handle) continue;
                if (const auto spawned =
                        sdk::lua::field(handle, "InteractingObjectInstanceID").integer())
                    handles[*object] = static_cast<std::int32_t>(*spawned);
            }
        }
        const auto* objects = sdk::getSystem<SDK::UInteractingObjectManager>();
        for (const SDK::FSPPuzzleObject& object : instance.ContainerData->PuzzleObjects)
        {
            Piece piece{.object = &object};
            if (const auto handle = handles.find(object.PuzzleObjectID); handle != handles.end())
                piece.handle = handle->second;
            if (objects && piece.handle)
            {
                for (const auto& entry : objects->InteractingObjectInfoMap)
                {
                    const SDK::FInterActingObjectInfo& info = entry.Value();
                    if (info.InteractingObjectInstanceID != piece.handle) continue;
                    piece.actor = info.InteractingObjectActor;
                    break;
                }
            }
            puzzle.pieces.push_back(std::move(piece));
        }
        loadFlows(stateFlowMap(), puzzle.pieces);

        if (manual)
            describe(puzzle,
                     !live     ? "missing"
                     : playing ? "playing"
                               : std::format("state {}, paused {}",
                                             text(sdk::lua::field(live, "PuzzleState")),
                                             text(sdk::lua::field(live, "PauseReasons"))));
        if (!playing)
            return manual ? "This puzzle has not started: use its prompt once" : std::string{};
        // The safe view only closes itself after a combination entered through it.
        if (m_code >= 0 && safeViewOpen())
            return manual ? "Enter the combination or leave the safe view" : std::string{};

        const SDK::FSPPuzzleRule* finish = nullptr;
        for (const SDK::FSPPuzzleRule& rule : instance.ContainerData->Rules)
        {
            if (!contains(rule.ActionIDs, finishAction)) continue;
            finish = &rule;
            break;
        }
        if (!finish) return manual ? "This puzzle has no finishing rule" : std::string{};

        ++m_ruleTries;
        solveRule(puzzle, *finish, 0);
        LOG_INFO("Auto Puzzle: puzzle {} rule {} try {}: did [{}], left [{}]",
                 uid,
                 finish->RuleID,
                 m_ruleTries,
                 joined(puzzle.done),
                 joined(puzzle.blocked));
        if (!puzzle.done.empty()) return std::format("Solving the puzzle: {}", joined(puzzle.done));
        return puzzle.blocked.empty() ? "The puzzle only waits for the game"
                                      : std::format("Cannot solve: {}", joined(puzzle.blocked));
    }

} // namespace cheat::features
