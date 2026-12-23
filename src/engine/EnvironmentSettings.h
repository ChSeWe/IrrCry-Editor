#pragma once

#include "core/Types.h"

#include <string>

namespace irrcry::engine {

/**
 * @brief Renderer-independent authoring values for a level environment.
 *
 * Values remain available on every hardware tier. The renderer must decide which
 * effects it can execute; authoring data is never discarded when a low tier is active.
 */
struct EnvironmentSettings {
    float timeOfDay{13.5f}; // 0..24h
    float fogStart{35.0f};
    float fogEnd{140.0f};
    float fogDensity{0.01f};
    bool fogEnabled{true};
    int fogR{30}, fogG{36}, fogB{46};
    core::Vec3 wind{1.5f, 0.0f, 0.5f};
};

} // namespace irrcry::engine
