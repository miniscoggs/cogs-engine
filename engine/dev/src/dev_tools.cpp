#include "cogs/dev/dev_tools.h"

#include "cogs/debug/debug_host.h"
#include "replay.h"

#include <SDL3/SDL_log.h>
#include <SDL3/SDL_platform_defines.h>

#ifndef SDL_PLATFORM_EMSCRIPTEN
#include "cogs/dev/hot_reload.h"

#include <SDL3/SDL_timer.h>

#include <memory>
#endif

namespace cogs::dev {

#ifndef SDL_PLATFORM_EMSCRIPTEN
namespace {

void add_hot_reload(const game::DebugTarget &target) {
    const auto hot_reload =
        std::make_shared<HotReload>(target.assets, target.audio, target.bundle_path);
    target.before_frame.push_back([target, hot_reload] {
        const ReloadResult reload = hot_reload->update(target.runtime, SDL_GetTicksNS());
        if (reload == ReloadResult::Reloaded) {
            target.host.hide_error(); // the new version may have fixed it
            target.adopt_runtime();
        } else if (reload == ReloadResult::Failed) {
            const script::ScriptError &failure = hot_reload->failure();
            target.host.show_error({failure.label, failure.message, failure.traceback});
        }
    });
}

} // namespace
#endif

void register_dev_tools(const game::DebugTarget &target) {
    SDL_Log("cogs-dev: tools");
    target.host.commands().allow_dev_tier();
    add_replay(target);
#ifndef SDL_PLATFORM_EMSCRIPTEN // a page has no files to watch
    add_hot_reload(target);
#endif
}

} // namespace cogs::dev
