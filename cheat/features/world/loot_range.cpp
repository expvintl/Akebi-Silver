#include "pch.h"

#include "cheat/features/world/loot_range.h"
#include "cheat/features/register.h"
#include <cppsdk/SDK/BP_InteractableActorCollectableBase_classes.hpp>
#include <cmath>

namespace cheat::features
{
    namespace
    {
        constexpr float minMeters = 3.0f;
        constexpr float maxMeters = 100.0f;
        constexpr float defaultReach = minMeters * 100.0f;

        float reachCm(float meters)
        {
            return std::isfinite(meters) ? std::clamp(meters, minMeters, maxMeters) * 100.0f
                                         : defaultReach;
        }

        // Keep the ordering of nearby pickups. The edge of the selected radius
        // should read as a normal close pickup, regardless of the prompt template.
        float pickupScale(float distance, float reach)
        {
            if (!(distance >= 0 && distance <= reach)) return 0;
            return std::min(1.0f, 95.0f / reach);
        }
    } // namespace

    LootRange::LootRange()
        : Feature({.id = "loot_range",
                   .name = "拾取范围",
                   .section = sections::world,
                   .description =
                       "扩大步行时的拾取范围。其他交互提示保持正常范围。"})
    {
    }

    void LootRange::drawMenu()
    {
        core::ui::sliderFloat("拾取半径", m_meters, minMeters, maxMeters, "%.1f m");
        if (isEnabled()) ImGui::TextDisabled("范围内可拾取：%d", m_count.load());
    }

    bool LootRange::isCollectable(SDK::AInteractingActor* actor)
    {
        return actor && actor->Class &&
               actor->IsA(SDK::ABP_InteractableActorCollectableBase_C::StaticName());
    }

    void LootRange::Distance::update(float& value, float requested)
    {
        // The game may recalculate these on any frame. Keep its latest value for restore.
        if (!changed || value != written) original = value;
        value = written = requested;
        changed = true;
    }

    void LootRange::Distance::restore(float& value) const
    {
        if (changed && value == written) value = original;
    }

    void LootRange::Pickup::restorePrompt()
    {
        if (auto* action = prompt.get()) showDistance.restore(action->ShowDistance);
        prompt = {};
        showDistance = {};
    }

    void LootRange::Pickup::updatePrompt(SDK::UInteractingObjectStateFlowLoader* loader,
                                         float reach)
    {
        // Distance caches can be refreshed between ticks. Keep the real distance
        // inside the display threshold too, but never edit shared or quest rules.
        SDK::UInteractingCondition_UIAction_Angle* action = nullptr;
        if (loader && !loader->IsDefaultObject() && loader->Outer == actor.get())
        {
            for (const auto& flow : loader->StateFlowConfig)
            {
                if (flow.FromStateIndex != 0) continue;
                for (auto* condition : flow.ConditionGroup)
                {
                    if (!condition || condition->Outer != loader || condition->IsDefaultObject() ||
                        condition->Class !=
                            SDK::UInteractingCondition_UIAction_Angle::StaticClass())
                        continue;
                    auto* candidate =
                        static_cast<SDK::UInteractingCondition_UIAction_Angle*>(condition);
                    if (candidate->bUseBoxCheck || !(candidate->ShowDistance > 0.0f)) continue;
                    action = candidate;
                    break;
                }
                if (action) break;
            }
        }
        if (!(prompt == action) || (action && !prompt)) restorePrompt();
        if (!action) return;
        prompt = action;
        const float base = showDistance.changed && action->ShowDistance == showDistance.written
                               ? showDistance.original
                               : action->ShowDistance;
        showDistance.update(action->ShowDistance, std::max(base, reach));
    }

    void LootRange::Pickup::restore(SDK::FInterActingObjectInfo* info)
    {
        restorePrompt();
        auto* live = actor.get();
        if (!live) return;
        radial.restore(live->CachedDistanceToPlayer);
        horizontal.restore(live->CachedHorizontalDistanceToPlayer);
        if (!cacheEnabled) live->bEnablePlayerDistanceCache = false;
        if (info && info->InteractingObjectActor == live)
        {
            managerRadial.restore(info->DistanceToPlayer);
            managerHorizontal.restore(info->HorizontalDistanceToPlayer);
            if (resumeDistanceTick) info->bNeedTickDistanceToPlayer = true;
        }
    }

    bool LootRange::isLoot(const SDK::AInteractingActor& actor, const SDK::FVector& location,
                           const esp::Names* names)
    {
        auto type = m_classes.find(actor.Class);
        if (type == m_classes.end())
        {
            std::string name = actor.Class->GetName();
            esp::ObjectClass object = esp::classifyObject(name);
            type =
                m_classes.emplace(actor.Class, ClassInfo{std::move(name), std::move(object)}).first;
        }
        const ClassInfo& info = type->second;
        if (info.object.isLore || info.object.isManual) return false;
        return esp::describe(info.object, info.name, actor.InteractingObjectTypeID, location, names)
            .isLoot;
    }

    void LootRange::onTick(float)
    {
        auto* objects = sdk::getSystem<SDK::UInteractingObjectManager>();
        if (m_manager.get() != objects) onDisable();
        auto* roles = sdk::getSystem<SDK::USPRoleManagerSystem>();
        auto* player = roles ? roles->Ca_GetCurrentCharacter() : nullptr;
        if (!objects || !player || roles->IsInFight() || roles->Vr_IsRidingState())
            return onDisable();

        m_manager = objects;
        m_names->update();
        const std::shared_ptr<const esp::Names> names = m_names->names();
        const float reach = reachCm(m_meters.get());
        if (reach != m_reach)
        {
            m_reach = reach;
            LOG_INFO("Loot Range: enabled at {:.1f} m", reach / 100.0f);
            m_logged = m_checked = 0;
        }

        const auto origin = player->K2_GetActorLocation();
        for (auto& [actor, pickup] : m_pickups)
            pickup.seen = false;

        // The manager can reallocate the map and reuse an ID after travel. Only
        // retain weak actors and scalar snapshots, never pointers to map values.
        for (auto& entry : objects->InteractingObjectInfoMap)
        {
            auto& info = entry.Value();
            auto* actor = info.InteractingObjectActor;
            if (!actor) continue;
            auto it = m_pickups.find(actor);
            if (it != m_pickups.end() &&
                (it->second.actor.get() != actor || it->second.key != entry.Key()))
            {
                it->second.restore(nullptr);
                m_pickups.erase(it);
                it = m_pickups.end();
            }
            const bool ready =
                info.InteractingObjectState != SDK::EInteractingObjectState::Closed &&
                !actor->bHidden && !actor->bInDestroyState &&
                actor->InteractingObjectCurrentStateIndex == 0 && isCollectable(actor);
            // Range membership must use world coordinates, never the altered cache.
            const auto delta = ready ? actor->K2_GetActorLocation() - origin : SDK::FVector{};
            const float distance = static_cast<float>(delta.Magnitude());
            const float scale = ready ? pickupScale(distance, reach) : 0;
            if (!scale)
            {
                if (it != m_pickups.end())
                {
                    it->second.restore(&info);
                    m_pickups.erase(it);
                }
                continue;
            }
            const bool added = it == m_pickups.end();
            if (added)
            {
                // Classify once on entry, before writing either distance cache.
                if (!isLoot(*actor, origin + delta, names.get())) continue;
                it = m_pickups
                         .emplace(actor,
                                  Pickup{actor, entry.Key(), actor->bEnablePlayerDistanceCache})
                         .first;
            }
            auto& pickup = it->second;
            pickup.updatePrompt(info.StateFlowLoader, reach);
            if (!added && !pickup.checked && m_checked < 8)
            {
                ++m_checked;
                pickup.checked = true;
                LOG_INFO("Loot Range: instance {} next frame, actor {:.0f} cm, manager {:.0f} cm, "
                         "previous write {:.0f} cm, distance tick {}",
                         actor->InteractingObjectInstanceID,
                         actor->CachedDistanceToPlayer,
                         info.DistanceToPlayer,
                         pickup.radial.written,
                         info.bNeedTickDistanceToPlayer);
            }
            // Keep the cache path for items whose prompt has no private distance setting.
            pickup.seen = true;
            if (info.bNeedTickDistanceToPlayer)
            {
                pickup.resumeDistanceTick = true;
                info.bNeedTickDistanceToPlayer = false;
            }
            const float radial = distance * scale;
            const float horizontal = static_cast<float>(std::hypot(delta.X, delta.Y)) * scale;
            pickup.radial.update(actor->CachedDistanceToPlayer, radial);
            pickup.horizontal.update(actor->CachedHorizontalDistanceToPlayer, horizontal);
            actor->bEnablePlayerDistanceCache = true;
            pickup.managerRadial.update(info.DistanceToPlayer, radial);
            pickup.managerHorizontal.update(info.HorizontalDistanceToPlayer, horizontal);
            if (added && m_logged < 12)
            {
                ++m_logged;
                LOG_INFO("Loot Range: instance {} at {:.1f} m, cached {:.0f} cm, paused distance "
                         "tick {}, private prompt {}",
                         actor->InteractingObjectInstanceID,
                         distance / 100.0f,
                         radial,
                         pickup.resumeDistanceTick,
                         static_cast<bool>(pickup.prompt));
            }
        }
        for (auto it = m_pickups.begin(); it != m_pickups.end();)
        {
            if (it->second.seen)
                ++it;
            else
            {
                it->second.restore(nullptr);
                it = m_pickups.erase(it);
            }
        }
        m_count = static_cast<int>(m_pickups.size());
    }

    void LootRange::onDisable()
    {
        if (auto* manager = m_manager.get(); manager && !m_pickups.empty())
        {
            for (auto& entry : manager->InteractingObjectInfoMap)
            {
                auto it = m_pickups.find(entry.Value().InteractingObjectActor);
                if (it == m_pickups.end() || it->second.key != entry.Key()) continue;
                it->second.restore(&entry.Value());
                m_pickups.erase(it);
            }
        }
        for (auto& [actor, pickup] : m_pickups)
            pickup.restore(nullptr);
        m_pickups.clear();
        m_classes.clear();
        m_manager = {};
        m_count = 0;
        m_reach = 0;
    }
} // namespace cheat::features
