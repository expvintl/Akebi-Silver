#include "pch.h"

#include "cheat/features/movement/no_clip.h"

#include "cheat/features/register.h"
#include "core/input.h"
#include "core/ui/menu.h"
#include "core/ui/notify.h"
#include "sdk/hooks.h"

#include <cmath>
#include <numbers>

namespace cheat::features
{
    namespace
    {

        constexpr double degreesToRadians = std::numbers::pi / 180.0;
        constexpr const wchar_t* debugCaller = L"AkebiSilverNoClip";

        // Lua reads Vr_IsFalling through the reflected thunk and refuses interaction while it is
        // true. Native callers bypass the thunk and keep the real value.
        SDK::UFunction::FNativeFuncPtr s_isFalling = nullptr;

        void reportNotFalling(void* context, void* stack, void* result)
        {
            s_isFalling(context, stack, result);
            *static_cast<bool*>(result) = false;
        }

        void overrideFalling(bool enable)
        {
            SDK::UFunction* function = sdk::hooks::findFunction<SDK::USPRoleManagerSystem>(
                "SPRoleManagerSystem", "Vr_IsFalling");
            if (!function || !function->ExecFunction) return;
            const bool installed = function->ExecFunction == &reportNotFalling;
            if (enable && !installed)
            {
                s_isFalling = function->ExecFunction;
                function->ExecFunction = &reportNotFalling;
            }
            else if (!enable && installed)
            {
                function->ExecFunction = s_isFalling;
            }
        }

        // One InputAction per key, so the move axis is the pawn's consumed world-space input
        // (camera-relative, analog), projected back onto the camera so pitch flies up or down.
        SDK::FVector inputDirection(const SDK::APawn& pawn, const SDK::FRotator& view)
        {
            if (core::ui::menu::isOpen()) return {};

            const double pitch = view.Pitch * degreesToRadians;
            const double yaw = view.Yaw * degreesToRadians;
            const SDK::FVector forward{
                std::cos(pitch) * std::cos(yaw), std::cos(pitch) * std::sin(yaw), std::sin(pitch)};
            const SDK::FVector right{-std::sin(yaw), std::cos(yaw), 0.0};

            const SDK::FVector move = pawn.GetLastMovementInputVector();
            const double ahead = move.X * std::cos(yaw) + move.Y * std::sin(yaw);
            const double side = move.X * right.X + move.Y * right.Y;
            SDK::FVector direction = forward * ahead + right * side;
            if (core::input::isKeyDown(VK_SPACE)) direction.Z += 1.0;
            if (core::input::isKeyDown(VK_CONTROL)) direction.Z -= 1.0;

            const double length = direction.Magnitude();
            return length > 1.0 ? direction * (1.0 / length) : direction;
        }

    } // namespace

    NoClip::NoClip()
        : Feature({
              .id = "no_clip",
              .name = "穿墙",
              .section = sections::movement,
              .description = "穿墙飞行。空格上升，Ctrl 下降，Shift 加速。飞行时无法骑乘。",
          })
    {
    }

    void NoClip::drawMenu()
    {
        core::ui::sliderFloat("速度", m_speed, 100.0f, 10000.0f, "%.0f cm/s");
        core::ui::sliderFloat("Shift 加速", m_boost, 1.0f, 10.0f, "%.1fx");
        core::ui::toggle("禁用碰撞", m_disableCollision);
    }

    void NoClip::onTick(float deltaSeconds)
    {
        auto* roleManager = sdk::getSystem<SDK::USPRoleManagerSystem>();
        if (!roleManager)
        {
            release();
            return;
        }
        if (roleManager->Vr_IsRidingState())
        {
            setEnabled(false);
            core::ui::notify::push(core::ui::notify::Type::warning,
                                   "骑乘时已关闭穿墙");
            return;
        }

        SDK::AActor* character = roleManager->Ca_GetCurrentCharacter();
        if (!(m_character == character) && !attach(*roleManager, character)) return;
        SDK::USPCommonMoveComponent* movement = m_movement.get();
        if (!movement)
        {
            release();
            return;
        }
        updateCollision();

        SDK::APlayerController* controller = sdk::getLocalPlayerController();
        SDK::APlayerCameraManager* camera = controller ? controller->PlayerCameraManager : nullptr;
        if (auto* pawn = sdk::cast<SDK::APawn>(character); pawn && camera)
        {
            const float speed = m_speed * (core::input::isKeyDown(VK_SHIFT) ? m_boost.get() : 1.0f);
            m_position = m_position + inputDirection(*pawn, camera->GetCameraRotation()) *
                                          (speed * deltaSeconds);
        }

        // Gravity is left on and overridden by re-placing every tick.
        movement->CorrectionLocation(debugCaller, m_position, true, false, true);
    }

    void NoClip::onDisable()
    {
        release();
    }

    bool NoClip::attach(SDK::USPRoleManagerSystem& roleManager, SDK::AActor* character)
    {
        release();
        auto* movement = sdk::findComponent<SDK::USPCommonMoveComponent>(character);
        if (!movement) return false;
        m_character = character;
        m_movement = movement;
        m_position = movement->GetCharacterFeetLocation();

        // Space also summons the mount in mid-air, and riding ends the flight.
        roleManager.SetVehicleForbidden(true, debugCaller);
        m_ridingForbidden = true;
        overrideFalling(true);
        return true;
    }

    void NoClip::updateCollision()
    {
        SDK::AActor* character = m_character.get();
        const bool wanted = m_disableCollision;
        if (!character || wanted == m_collisionDisabled) return;
        if (wanted)
        {
            m_collisionWasEnabled = character->GetActorEnableCollision();
            character->SetActorEnableCollision(false);
        }
        else
        {
            character->SetActorEnableCollision(m_collisionWasEnabled);
        }
        m_collisionDisabled = wanted;
    }

    // The character drops from where it stops.
    void NoClip::release()
    {
        if (SDK::AActor* character = m_character.get(); character && m_collisionDisabled)
            character->SetActorEnableCollision(m_collisionWasEnabled);
        m_collisionDisabled = false;
        if (m_ridingForbidden)
        {
            if (auto* roleManager = sdk::getSystem<SDK::USPRoleManagerSystem>())
                roleManager->SetVehicleForbidden(false, debugCaller);
            m_ridingForbidden = false;
        }
        overrideFalling(false);
        m_character = {};
        m_movement = {};
    }

} // namespace cheat::features
