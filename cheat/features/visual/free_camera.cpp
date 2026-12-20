#include "pch.h"

#include "cheat/features/visual/free_camera.h"

#include "cheat/features/register.h"
#include "core/input.h"
#include "core/ui/menu.h"
#include "core/ui/notify.h"

#include <cmath>
#include <numbers>

namespace cheat::features
{
    namespace
    {

        constexpr double degreesToRadians = std::numbers::pi / 180.0;
        constexpr double maxPitch = 89.0;
        constexpr int targetLogLimit = 10;
        constexpr double groundProbeUp = 50.0;
        constexpr double groundProbeDown = 100000.0;
        constexpr const wchar_t* debugCaller = L"AkebiSilverFreeCamera";

        double axis(int positiveKey, int negativeKey)
        {
            return (core::input::isKeyDown(positiveKey) ? 1.0 : 0.0) -
                   (core::input::isKeyDown(negativeKey) ? 1.0 : 0.0);
        }

        void setViewTarget(SDK::APlayerController& controller, SDK::AActor* target)
        {
            controller.SetViewTargetWithBlend(
                target, 0.0f, SDK::EViewTargetBlendFunction::VTBlend_Linear, 0.0f, false);
        }

        std::string className(const SDK::UObject* object)
        {
            return object ? object->Class->GetName() : "none";
        }

        bool hasGroundBelow(const SDK::AActor& character, const SDK::FVector& feet)
        {
            SDK::FHitResult hit{};
            return SDK::UKismetSystemLibrary::LineTraceSingle(
                &character,
                feet + SDK::FVector{0.0, 0.0, groundProbeUp},
                feet - SDK::FVector{0.0, 0.0, groundProbeDown},
                SDK::ETraceTypeQuery::TraceTypeQuery1,
                false,
                {},
                SDK::EDrawDebugTrace::None,
                &hit,
                true,
                {},
                {},
                0.0f);
        }

    } // namespace

    FreeCamera::FreeCamera()
        : Feature({
              .id = "free_camera",
              .name = "自由相机",
              .section = sections::visual,
              .description = "分离相机并自由飞行。WASD 移动，空格上升，Ctrl "
                             "下降，Shift 加速。开启时游戏不会收到输入。",
          })
    {
    }

    void FreeCamera::drawMenu()
    {
        core::ui::sliderFloat("速度", m_speed, 100.0f, 10000.0f, "%.0f cm/s");
        core::ui::sliderFloat("Shift 加速", m_boost, 1.0f, 10.0f, "%.1fx");
        core::ui::sliderFloat("视角灵敏度", m_sensitivity, 0.02f, 0.5f, "%.2f deg/px");
        core::ui::sliderFloat("视角平滑", m_smoothing, 0.0f, 0.3f, "%.2f s");
    }

    void FreeCamera::onTick(float deltaSeconds)
    {
        SDK::APlayerController* controller = sdk::getLocalPlayerController();
        if (!controller || !controller->PlayerCameraManager) return;

        SDK::ACameraActor* camera = m_camera.get();
        if (!camera)
        {
            camera = spawn(*controller);
            if (!camera)
            {
                LOG_WARNING("Free Camera: the camera actor could not be spawned");
                core::ui::notify::push(core::ui::notify::Type::warning,
                                       "Free Camera: could not create the camera");
                setEnabled(false);
                return;
            }
            m_camera = camera;
            core::input::captureInput(true);
            watchCharacter();
        }
        holdCharacter();

        // The game moves the view target on its own events; the last one it chose is the one
        // given back.
        if (SDK::AActor* target = controller->GetViewTarget(); target != camera)
        {
            m_gameTarget = target;
            setViewTarget(*controller, camera);
            if (m_targetLogs++ < targetLogLimit)
                LOG_INFO("Free Camera: view target was {}, now {}",
                         className(target),
                         className(controller->GetViewTarget()));
        }

        steer(deltaSeconds);
        camera->K2_SetActorLocationAndRotation(m_location, m_rotation, false, nullptr, true);
    }

    void FreeCamera::onDisable()
    {
        core::input::captureInput(false);

        SDK::ACameraActor* camera = m_camera.get();
        SDK::APlayerController* controller = sdk::getLocalPlayerController();
        if (camera && controller && controller->GetViewTarget() == camera)
        {
            SDK::AActor* target = m_gameTarget.get();
            if (!target) target = controller->K2_GetPawn();
            if (target) setViewTarget(*controller, target);
            LOG_INFO("Free Camera: view target back to {}", className(controller->GetViewTarget()));
        }
        if (camera) camera->K2_DestroyActor();
        m_camera = {};
        m_gameTarget = {};
        m_targetLogs = 0;
    }

    // The ground comes back some time after the camera does.
    void FreeCamera::onIdle()
    {
        if (m_holding) holdCharacter();
    }

    SDK::ACameraActor* FreeCamera::spawn(SDK::APlayerController& controller)
    {
        const SDK::APlayerCameraManager& manager = *controller.PlayerCameraManager;
        m_location = manager.GetCameraLocation();
        m_rotation = manager.GetCameraRotation();
        m_rotation.Roll = 0.0;
        m_aim = m_rotation;

        const SDK::FTransform transform =
            SDK::UKismetMathLibrary::MakeTransform(m_location, m_rotation, {1.0, 1.0, 1.0});
        const auto scale = SDK::ESpawnActorScaleMethod::SelectDefaultAtRuntime;
        SDK::AActor* actor = SDK::UGameplayStatics::BeginDeferredActorSpawnFromClass(
            &controller,
            SDK::ACameraActor::StaticClass(),
            transform,
            SDK::ESpawnActorCollisionHandlingMethod::AlwaysSpawn,
            nullptr,
            scale);
        if (actor) SDK::UGameplayStatics::FinishSpawningActor(actor, transform, scale);

        auto* camera = sdk::cast<SDK::ACameraActor>(actor);
        if (!camera || !camera->CameraComponent) return nullptr;
        // A camera actor letterboxes to its own aspect ratio unless told otherwise.
        camera->CameraComponent->SetConstraintAspectRatio(false);
        camera->CameraComponent->SetFieldOfView(manager.GetFOVAngle());
        return camera;
    }

    void FreeCamera::steer(float deltaSeconds)
    {
        const POINT mouse = core::input::takeMouseDelta();
        const double sensitivity = m_sensitivity.get();
        m_aim.Yaw += mouse.x * sensitivity;
        m_aim.Pitch = std::clamp(m_aim.Pitch - mouse.y * sensitivity, -maxPitch, maxPitch);

        const float smoothing = m_smoothing;
        const double blend = smoothing > 0.0f ? 1.0 - std::exp(-deltaSeconds / smoothing) : 1.0;
        m_rotation.Yaw += (m_aim.Yaw - m_rotation.Yaw) * blend;
        m_rotation.Pitch += (m_aim.Pitch - m_rotation.Pitch) * blend;
        if (core::ui::menu::isOpen()) return;

        const double pitch = m_rotation.Pitch * degreesToRadians;
        const double yaw = m_rotation.Yaw * degreesToRadians;
        const SDK::FVector forward{
            std::cos(pitch) * std::cos(yaw), std::cos(pitch) * std::sin(yaw), std::sin(pitch)};
        const SDK::FVector right{-std::sin(yaw), std::cos(yaw), 0.0};

        SDK::FVector direction = forward * axis('W', 'S') + right * axis('D', 'A');
        direction.Z += axis(VK_SPACE, VK_CONTROL);
        const double length = direction.Magnitude();
        if (length > 1.0) direction = direction * (1.0 / length);

        const float speed = m_speed * (core::input::isKeyDown(VK_SHIFT) ? m_boost.get() : 1.0f);
        m_location = m_location + direction * (speed * deltaSeconds);
    }

    void FreeCamera::watchCharacter()
    {
        m_character = {};
        m_movement = {};
        m_holding = false;

        auto* roles = sdk::getSystem<SDK::USPRoleManagerSystem>();
        if (!roles || roles->Vr_IsRidingState()) return;
        SDK::AActor* character = roles->Ca_GetCurrentCharacter();
        auto* movement = sdk::findComponent<SDK::USPCommonMoveComponent>(character);
        if (!movement) return;

        // Only a probe that finds the ground now can tell later that the ground is gone.
        const SDK::FVector feet = movement->GetCharacterFeetLocation();
        if (!hasGroundBelow(*character, feet))
        {
            LOG_INFO("Free Camera: no ground found under the character, it is not held");
            return;
        }
        m_character = character;
        m_movement = movement;
        m_feet = feet;
    }

    // The world streams around the camera, so the ground under the character can unload and let
    // it fall. While the ground is gone the character is kept where it last stood.
    void FreeCamera::holdCharacter()
    {
        SDK::AActor* character = m_character.get();
        SDK::USPCommonMoveComponent* movement = m_movement.get();
        if (!character || !movement)
        {
            m_holding = false;
            return;
        }

        const bool grounded = hasGroundBelow(*character, m_feet);
        if (grounded)
            m_feet = movement->GetCharacterFeetLocation();
        else
            movement->CorrectionLocation(debugCaller, m_feet, true, false, true);
        if (std::exchange(m_holding, !grounded) == grounded)
            LOG_INFO("Free Camera: ground under the character {}",
                     grounded ? "is back, character released" : "unloaded, holding the character");
    }

} // namespace cheat::features
