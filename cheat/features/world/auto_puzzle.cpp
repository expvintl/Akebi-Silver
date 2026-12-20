#include "pch.h"

#include "cheat/features/world/auto_puzzle.h"

#include "cheat/features/register.h"
#include "core/ui/notify.h"
#include "core/ui/overlay.h"

#include <fonts/IconsFontAwesome6.h>

namespace cheat::features
{
    namespace notify = core::ui::notify;

    AutoPuzzle::AutoPuzzle()
        : Feature({
              .id = "auto_puzzle",
              .name = "自动解谜",
              .section = sections::world,
              .description = "显示保险箱密码、对齐开锁器并引导迷宫球。进入 "
                             "密码和转动锁具仍需手动。",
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
        m_code = -1;
        m_lock = {};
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
                if (names && m_safes)
                {
                    code = names->safeCode(instance->ContainerData->InstanceID);
                    if (code.empty()) code = names->safeCode(id / 100);
                }
            }
        }
        if (id != std::exchange(m_loggedId, id) && id)
            LOG_INFO("Auto Puzzle: instance {}, safe match {}", id, !code.empty());
        m_code = code.empty() ? -1 : std::stoi(code);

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
            const double angle = lock->CorrectLockpickAngle;
            if (!(angle >= lock->LockpickRotationAngleMin &&
                  angle <= lock->LockpickRotationAngleMax))
                return report("Waiting for the lock to initialize");
            if (manual || !(m_lock == lock) || angle != m_angle)
            {
                m_lock = lock;
                m_angle = angle;
                lock->LockpickPitch = angle;
                lock->SyncLockpickTargetRotation();
                const bool perfect = lock->CheckUnlockStatus() == SDK::ESPLockpickStatus::Perfect;
                LOG_INFO(
                    "Auto Puzzle: lock {} aligned {}", lock->InteractingObjectInstanceID, perfect);
                report(perfect ? "Pick aligned. Turn the lock." : "Lock alignment unconfirmed");
            }
            return;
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

} // namespace cheat::features
