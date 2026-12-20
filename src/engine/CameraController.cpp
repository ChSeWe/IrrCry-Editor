#include "engine/CameraController.h"

#include <irrlicht.h>

#include <algorithm>
#include <cmath>

namespace irrcry::engine {

namespace {
constexpr float kDegToRad = 3.14159265358979323846f / 180.0f;
} // namespace

void CameraController::attachCamera(irr::scene::ICameraSceneNode* camera) {
    m_camera = camera;
    updateCamera();
}

void CameraController::reset() {
    m_target = {0.0f, 1.0f, 0.0f};
    m_yawDeg = -40.0f;
    m_pitchDeg = 26.0f;
    m_distance = 9.5f;
    updateCamera();
}

void CameraController::focusOn(const core::Vec3& target, float distance) {
    m_target = target;
    m_distance = std::clamp(distance, 2.0f, 250.0f);
    updateCamera();
}

void CameraController::orbit(float deltaX, float deltaY) {
    m_yawDeg += deltaX * 0.35f;
    m_pitchDeg = std::clamp(m_pitchDeg + deltaY * 0.35f, -85.0f, 85.0f);
    updateCamera();
}

void CameraController::pan(float deltaX, float deltaY) {
    const float yawRad = m_yawDeg * kDegToRad;
    const float rightX = std::cos(yawRad);
    const float rightZ = -std::sin(yawRad);
    const float panScale = m_distance * 0.0018f;

    m_target.x -= rightX * deltaX * panScale;
    m_target.z -= rightZ * deltaX * panScale;
    m_target.y += deltaY * panScale;
    updateCamera();
}

void CameraController::zoom(int wheelDeltaY) {
    if (wheelDeltaY == 0) {
        return;
    }
    const float factor = (wheelDeltaY > 0) ? 0.88f : 1.12f;
    m_distance = std::clamp(m_distance * factor, 1.5f, 250.0f);
    updateCamera();
}

void CameraController::moveFly(
    float forwardAxis,
    float rightAxis,
    float upAxis,
    float deltaSec,
    bool boost
) {
    if (forwardAxis == 0.0f && rightAxis == 0.0f && upAxis == 0.0f) {
        return;
    }

    const float yawRad = m_yawDeg * kDegToRad;
    const float pitchRad = m_pitchDeg * kDegToRad;
    const float cosPitch = std::cos(pitchRad);

    // Direction from camera toward target
    const core::Vec3 forward{
        -cosPitch * std::sin(yawRad),
        -std::sin(pitchRad),
        -cosPitch * std::cos(yawRad)
    };
    const core::Vec3 right{
        std::cos(yawRad),
        0.0f,
        -std::sin(yawRad)
    };

    const float speed = (boost ? 22.0f : 9.0f) * deltaSec;
    const core::Vec3 moveDelta{
        (forward.x * forwardAxis + right.x * rightAxis) * speed,
        (forward.y * forwardAxis + upAxis) * speed,
        (forward.z * forwardAxis + right.z * rightAxis) * speed
    };

    m_target = m_target + moveDelta;
    updateCamera();
}

core::Vec3 CameraController::cameraPosition() const noexcept {
    const float yawRad = m_yawDeg * kDegToRad;
    const float pitchRad = m_pitchDeg * kDegToRad;
    const float cosPitch = std::cos(pitchRad);

    return {
        m_target.x + m_distance * cosPitch * std::sin(yawRad),
        m_target.y + m_distance * std::sin(pitchRad),
        m_target.z + m_distance * cosPitch * std::cos(yawRad)
    };
}

void CameraController::updateCamera() {
    if (m_camera == nullptr) {
        return;
    }

    const core::Vec3 pos = cameraPosition();
    m_camera->setPosition({pos.x, pos.y, pos.z});
    m_camera->setTarget({m_target.x, m_target.y, m_target.z});
    m_camera->updateAbsolutePosition();
}

} // namespace irrcry::engine
