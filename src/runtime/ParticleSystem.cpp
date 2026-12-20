#include "runtime/ParticleSystem.h"
#include "runtime/Profiler.h"

#include <algorithm>
#include <cmath>

namespace irrcry::runtime {

ParticleEmitter::ParticleEmitter(ParticleEmitterConfig config) { setConfig(config); }

void ParticleEmitter::setConfig(ParticleEmitterConfig config) {
    config.maxParticles = std::clamp<std::size_t>(config.maxParticles, 1u, 1'000'000u);
    config.particlesPerSecond = std::clamp(std::isfinite(config.particlesPerSecond) ? config.particlesPerSecond : 0.0f, 0.0f, 100000.0f);
    config.particleLifetimeSec = std::clamp(std::isfinite(config.particleLifetimeSec) ? config.particleLifetimeSec : 1.0f, 0.001f, 3600.0f);
    config.speedMin = std::max(0.0f, std::isfinite(config.speedMin) ? config.speedMin : 0.0f);
    config.speedMax = std::max(config.speedMin, std::isfinite(config.speedMax) ? config.speedMax : config.speedMin);
    config.spreadRadians = std::clamp(std::isfinite(config.spreadRadians) ? config.spreadRadians : 0.0f, 0.0f, 3.1415926f);
    m_config = config;
    m_rng = config.seed == 0u ? 1u : config.seed;
    m_particles.reserve(m_config.maxParticles);
    if (m_particles.size() > m_config.maxParticles) m_particles.resize(m_config.maxParticles);
}

float ParticleEmitter::random01() noexcept {
    // xorshift32: compact deterministic PRNG, not intended for cryptography.
    std::uint32_t x = m_rng;
    x ^= x << 13u; x ^= x >> 17u; x ^= x << 5u;
    m_rng = x == 0u ? 1u : x;
    return static_cast<float>(m_rng >> 8u) / 16777215.0f;
}

void ParticleEmitter::spawnOne() {
    if (m_particles.size() >= m_config.maxParticles) return;
    const float angle = (random01() * 2.0f - 1.0f) * m_config.spreadRadians;
    const float speed = m_config.speedMin + (m_config.speedMax - m_config.speedMin) * random01();
    Particle p;
    p.position = m_origin;
    p.velocity = {std::sin(angle) * speed, std::cos(angle) * speed, (random01() * 2.0f - 1.0f) * speed * 0.25f};
    p.lifetimeSec = m_config.particleLifetimeSec;
    p.startSize = 1.0f;
    p.endSize = 0.0f;
    m_particles.push_back(p);
}

void ParticleEmitter::burst(std::size_t count) {
    const auto allowed = std::min(count, m_config.maxParticles - std::min(m_particles.size(), m_config.maxParticles));
    for (std::size_t i = 0; i < allowed; ++i) spawnOne();
}

void ParticleEmitter::update(float deltaSec) {
    Profiler::Scope profile(Profiler::global(), "VFX.ParticleEmitter.Update");
    if (!std::isfinite(deltaSec) || deltaSec <= 0.0f) return;
    const float dt = std::min(deltaSec, 0.1f);
    if (m_emitting && m_config.particlesPerSecond > 0.0f) {
        m_emitAccumulator += dt * m_config.particlesPerSecond;
        const auto count = static_cast<std::size_t>(m_emitAccumulator);
        m_emitAccumulator -= static_cast<float>(count);
        burst(count);
    }
    for (auto& p : m_particles) {
        p.ageSec += dt;
        p.velocity = p.velocity + m_config.gravity * dt;
        p.position = p.position + p.velocity * dt;
    }
    std::erase_if(m_particles, [](const Particle& p) { return p.ageSec >= p.lifetimeSec; });
}

void ParticleEmitter::clear() noexcept { m_particles.clear(); m_emitAccumulator = 0.0f; }

} // namespace irrcry::runtime
