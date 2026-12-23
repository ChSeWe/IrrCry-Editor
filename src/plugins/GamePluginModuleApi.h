#pragma once

#include "plugins/PluginRuntime.h"

#include <cstdint>

/**
 * Stable exported entry-point names for native game-plugin modules.
 *
 * The exported functions use C linkage so symbol lookup is deterministic on
 * Windows, Linux and macOS. EngineGamePlugin remains a C++ interface; the
 * manifest's ABI SHA-256 and this versioned entry point are checked before the
 * factory is called. Plugins must be built with the exact IrrCry SDK/compiler
 * ABI described by the manifest.
 */
#define IRRCRY_GAME_PLUGIN_ABI_SYMBOL "irrcryGamePluginAbiVersion"
#define IRRCRY_GAME_PLUGIN_HASH_SYMBOL "irrcryGamePluginAbiHash"
#define IRRCRY_GAME_PLUGIN_CREATE_SYMBOL "irrcryCreateGamePlugin"
#define IRRCRY_GAME_PLUGIN_DESTROY_SYMBOL "irrcryDestroyGamePlugin"

inline constexpr std::uint32_t kIrrCryGamePluginModuleAbi = 1;

#ifdef _WIN32
#  if defined(IRRCRY_GAME_PLUGIN_BUILD)
#    define IRRCRY_GAME_PLUGIN_EXPORT __declspec(dllexport)
#  else
#    define IRRCRY_GAME_PLUGIN_EXPORT __declspec(dllimport)
#  endif
#else
#  define IRRCRY_GAME_PLUGIN_EXPORT __attribute__((visibility("default")))
#endif

extern "C" {
using IrrCryGamePluginAbiVersionFn = std::uint32_t (*)() noexcept;
using IrrCryGamePluginAbiHashFn = const char* (*)() noexcept;
using IrrCryCreateGamePluginFn = irrcry::plugins::EngineGamePlugin* (*)() noexcept;
using IrrCryDestroyGamePluginFn = void (*)(irrcry::plugins::EngineGamePlugin*) noexcept;
}
