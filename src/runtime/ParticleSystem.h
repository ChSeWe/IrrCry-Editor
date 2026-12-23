#pragma once

#include "core/Types.h"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace irrcry::runtime {

struct Particle final {
    core::Vec3 position{};
    core::Vec3 velocity{};
    core::ColorRGBA color{};
    float ageSec{0.0f};
    float lifetimeSec{1.0f};
    float startSize{1.0f};
    float endSize{0.0f};
    core::Vec3 initialVelocity{};
    float rotationRadians{0.0f};
    float angularVelocity{0.0f};
    bool authoringInitialized{false};
};

struct ParticleEmitterConfig final {
    float particlesPerSecond{10.0f};
    float particleLifetimeSec{1.0f};
    float speedMin{0.5f};
    float speedMax{2.0f};
    float spreadRadians{0.5f};
    core::Vec3 gravity{0.0f, -9.81f, 0.0f};
    std::size_t maxParticles{256};
    std::uint32_t seed{0xC001D00Du};
};

/** Fixed-capacity CPU particle emitter intended for legacy-GPU-friendly batched rendering. */
class ParticleEmitter final {
public:
    explicit ParticleEmitter(ParticleEmitterConfig config = {});
    void setOrigin(core::Vec3 origin) noexcept { m_origin = origin; }
    void setConfig(ParticleEmitterConfig config);
    void setEmitting(bool enabled) noexcept { m_emitting = enabled; }
    void burst(std::size_t count);
    void update(float deltaSec);
    void clear() noexcept;
    [[nodiscard]] const std::vector<Particle>& particles() const noexcept { return m_particles; }
    /** Mutable access for deterministic editor preview modifiers; do not retain references across update(). */
    [[nodiscard]] std::vector<Particle>& particlesMutable() noexcept { return m_particles; }
    [[nodiscard]] std::size_t capacity() const noexcept { return m_config.maxParticles; }
    [[nodiscard]] std::size_t aliveCount() const noexcept { return m_particles.size(); }

private:
    [[nodiscard]] float random01() noexcept;
    void spawnOne();
    ParticleEmitterConfig m_config;
    core::Vec3 m_origin{};
    std::vector<Particle> m_particles;
    float m_emitAccumulator{0.0f};
    std::uint32_t m_rng{0xC001D00Du};
    bool m_emitting{true};
};

} // namespace irrcry::runtime
