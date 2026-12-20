#include "core/CpuFeatures.h"
#include "physics/Physics2DWorld.h"
#include "physics/Physics3DWorld.h"
#include "physics/PhysicsModule.h"

#include <chrono>
#include <cstdint>
#include <iostream>

int main() {
    using clock = std::chrono::steady_clock;
    using namespace irrcry;

    const auto cpu = core::CpuFeatures::detect();
    std::cout << "CPU features: SSE2=" << cpu.sse2
              << " SSE4.1=" << cpu.sse41
              << " SSE4.2=" << cpu.sse42
              << " AVX(OS-enabled)=" << cpu.avx
              << " AVX2(OS-enabled)=" << cpu.avx2 << '\n';

    physics::Physics3DWorld world3D;
    physics::Physics2DWorld world2D;
    physics::PhysicsModule physicsModule;
    physicsModule.attachWorlds(&world3D, &world2D);

    physics::Body3DDesc floor3D;
    floor3D.entityId = core::EntityId{1};
    floor3D.motionType = physics::MotionType::Static;
    floor3D.shape.halfExtents = {100.0f, 0.5f, 100.0f};
    floor3D.position = {0.0f, -0.5f, 0.0f};
    world3D.createOrUpdateBody(floor3D);

    for (std::uint64_t i = 0; i < 64; ++i) {
        physics::Body3DDesc body;
        body.entityId = core::EntityId{100u + i};
        body.motionType = physics::MotionType::Dynamic;
        body.position = {static_cast<float>(i % 8u), 1.0f + static_cast<float>(i / 8u), 0.0f};
        body.shape.halfExtents = {0.25f, 0.25f, 0.25f};
        world3D.createOrUpdateBody(body);
    }

    const auto start = clock::now();
    constexpr int kIterations = 600;
    for (int i = 0; i < kIterations; ++i) {
        physicsModule.step(1.0f / 60.0f);
    }
    const auto elapsed = std::chrono::duration<double, std::milli>(clock::now() - start).count();
    const double perStepMs = elapsed / static_cast<double>(kIterations);

    std::cout << "Physics benchmark: " << kIterations << " fixed steps, "
              << world3D.activeBodyCount() << " active 3D bodies, "
              << world2D.activeBodyCount() << " active 2D bodies\n"
              << "Elapsed: " << elapsed << " ms; average step: " << perStepMs << " ms\n"
              << "Backend 3D: " << world3D.backendName() << '\n'
              << "Backend 2D: " << world2D.backendName() << '\n';

    return 0;
}
