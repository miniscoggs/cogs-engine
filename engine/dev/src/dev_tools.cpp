#include "cogs/dev/dev_tools.h"

#include "cogs/debug/debug_host.h"
#include "cogs/dev/resume.h"
#include "replay.h"

#include <SDL3/SDL_log.h>
#include <SDL3/SDL_platform_defines.h>

#include <memory>
#include <utility>

#ifdef SDL_PLATFORM_EMSCRIPTEN
#include <emscripten/html5.h>
#else
#include "cogs/dev/hot_reload.h"

#include <SDL3/SDL_timer.h>
#endif

namespace cogs::dev {

namespace {

void add_resume(const game::DebugTarget &target, bool is_replaying) {
    std::unique_ptr<game::GameRuntime> &runtime = target.runtime;
    if (std::exchange(target.resume, false)) {
        if (is_replaying) {
            SDL_Log("cogs-dev: resume skipped: --replay plays a game of its own");
        } else {
            target.before_load.push_back([&runtime] { resume_game(*runtime); });
        }
    }
    const auto save = [&runtime] {
        if (runtime != nullptr) {
            save_resume(*runtime);
        }
    };
    target.before_close.push_back(save);
#ifdef SDL_PLATFORM_EMSCRIPTEN
    // SDL's own event for this waits for a frame, which a page being closed never gets. SDL takes
    // every such callback off the document with the window, before `runtime` goes.
    emscripten_set_visibilitychange_callback(
        &runtime, false,
        [](int, const EmscriptenVisibilityChangeEvent *change, void *user_data) {
            auto &hidden_runtime = *static_cast<std::unique_ptr<game::GameRuntime> *>(user_data);
            if (change->hidden && hidden_runtime != nullptr) {
                save_resume(*hidden_runtime);
            }
            return false;
        });
#endif
}

#ifndef SDL_PLATFORM_EMSCRIPTEN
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
#endif

} // namespace

void register_dev_tools(const game::DebugTarget &target) {
    SDL_Log("cogs-dev: tools");
    target.host.commands().allow_dev_tier();
    const bool is_replaying = !target.replay_path.empty();
    add_replay(target);
    add_resume(target, is_replaying);
#ifndef SDL_PLATFORM_EMSCRIPTEN // a page has no files to watch
    add_hot_reload(target);
#endif
}

} // namespace cogs::dev
