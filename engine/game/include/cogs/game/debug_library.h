#pragma once

#include "cogs/game/runtime_module.h"

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace cogs::assets {
class Assets;
}
namespace cogs::audio {
class Audio;
}
namespace cogs::debug {
class DebugHost;
}

namespace cogs::game {

class GameRuntime;

// The parts of a ScriptedApp that the debug libraries linked into it work on. All outlive them, so
// a copy may be kept.
struct DebugTarget {
    debug::DebugHost &host;
    std::unique_ptr<GameRuntime> &runtime; // null until the game loads; a hot reload replaces it
    assets::Assets &assets;
    audio::Audio &audio;
    const std::string &bundle_path;
    // run once, when `runtime` is about to load the game
    std::vector<std::function<void()>> &before_load;
    std::vector<std::function<void()>> &before_frame; // run each frame until the game has failed
    std::function<void()> adopt_runtime;              // to be called once `runtime` is another
    // run once `runtime` has loaded the game, before any command, and again after a hot reload
    std::vector<std::function<void()>> &after_load;
    // run once as the app closes, with `runtime` still there unless the app failed to start
    std::vector<std::function<void()>> &before_close;
    std::vector<RuntimeModuleFactory> &modules; // what every runtime is made with
    std::string &replay_path; // --replay's file; the library that plays it takes it, emptying this
    bool &resume;             // --resume, which its library takes in the same way
    std::map<std::string, std::string> &summary; // text fields to add to the exit report's JSON
};

// Each library's one entry point, called before the game loads.
using DebugRegistration = void (*)(const DebugTarget &target);

} // namespace cogs::game
