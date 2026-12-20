#pragma once

#include "core/Types.h"

namespace irr::scene {
class ICameraSceneNode;
} // namespace irr::scene

namespace irrcry::engine {

/**
 * @brief Qt-free Orbit/Pan/Zoom + CryEngine-style Right-Mouse WASD Fly camera controller.
 */
class CameraController final {
public:
    CameraController() = default;

    void attachCamera(irr::scene::ICameraSceneNode* camera);
    void detachCamera() noexcept { m_camera = nullptr; }

    void reset();
    void focusOn(const core::Vec3& target, float distance = 6.5f);

    void orbit(float deltaX, float deltaY);
    void pan(float deltaX, float deltaY);
    void zoom(int wheelDeltaY);

    void moveFly(float forwardAxis, float rightAxis, float upAxis, float deltaSec, bool boost);
    void updateCamera();

    [[nodiscard]] core::Vec3 cameraPosition() const noexcept;
    [[nodiscard]] core::Vec3 targetPosition() const noexcept { return m_target; }

private:
    irr::scene::ICameraSceneNode* m_camera{nullptr};

    core::Vec3 m_target{0.0f, 1.0f, 0.0f};
    float m_yawDeg{-40.0f};
    float m_pitchDeg{26.0f};
    float m_distance{9.5f};
};

} // namespace irrcry::engine
