#include "pch.h"

#include "cheat/features/visual/camera_fov.h"

#include "cheat/features/register.h"

#include <cmath>

namespace cheat::features
{
    namespace
    {

        constexpr float minFov = 10.0f;
        constexpr float maxFov = 160.0f;
        constexpr float tolerance = 0.05f;

    } // namespace

    CameraFov::CameraFov()
        : Feature({
              .id = "camera_fov",
              .name = "镜头视野",
              .section = sections::visual,
              .description = "以角度为单位偏移镜头缩放。",
          })
    {
    }

    void CameraFov::drawMenu()
    {
        core::ui::sliderFloat("偏移", m_offset, -30.0f, 60.0f, "%+.0f deg");
    }

    std::string CameraFov::statusText() const
    {
        return std::format("Camera FOV {:+.0f}", m_offset.get());
    }

    void CameraFov::onTick(float)
    {
        SDK::APlayerController* controller = sdk::getLocalPlayerController();
        const SDK::APlayerCameraManager* camera =
            controller ? controller->PlayerCameraManager : nullptr;
        if (!camera) return;
        if (std::exchange(m_camera, camera) != camera) m_locked = 0.0f;

        // The lock replaces the FOV after the camera cache is filled, so the cache stays the
        // game's own FOV.
        const float gameFov = camera->CameraCachePrivate.POV.FOV;
        if (gameFov <= 0.0f) return;
        const float wanted = std::clamp(gameFov + m_offset, minFov, maxFov);
        if (std::abs(wanted - m_locked) < tolerance) return;

        controller->FOV(wanted);
        m_locked = wanted;
        if (!std::exchange(m_logged, true))
            LOG_INFO("Camera FOV: game {:.1f}, locked {:.1f}, view reports {:.1f}",
                     gameFov,
                     wanted,
                     camera->GetFOVAngle());
    }

    void CameraFov::onDisable()
    {
        SDK::APlayerController* controller = sdk::getLocalPlayerController();
        if (controller && m_locked > 0.0f) controller->FOV(0.0f);
        m_camera = nullptr;
        m_locked = 0.0f;
        m_logged = false;
    }

} // namespace cheat::features
