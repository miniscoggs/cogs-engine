#include "cogs/dev/hot_reload.h"

#include <SDL3/SDL_filesystem.h>
#include <SDL3/SDL_log.h>

#include <utility>

namespace cogs::dev {

bool reload_game(std::unique_ptr<game::GameRuntime> &runtime, assets::Assets &assets,
                 audio::Audio &audio, const std::string &bundle_path, assets::AssetScope hold,
                 script::ScriptError &failure) {
    std::optional<std::string> saved = runtime->save_state();
    if (!saved) {
        SDL_Log("cogs-dev: hot reload: the running game could not be saved; it keeps running");
        failure = runtime->last_error().value_or(script::ScriptError{});
        failure.label = "hot reload: " + failure.label;
        return false;
    }
    runtime->share_assets(hold);
    auto fresh = std::make_unique<game::GameRuntime>(assets, audio, runtime->options());
    fresh->tree().set_metrics(runtime->tree().metrics()); // the script may lay out as it loads
    if (input::Input *input = runtime->connected_input()) {
        fresh->connect_input(*input);
    }
    fresh->carry_state(std::move(*saved));
    if (!fresh->load_file(bundle_path)) {
        SDL_Log("cogs-dev: hot reload: %s did not load; the old version keeps running",
                bundle_path.c_str());
        failure = fresh->last_error().value_or(script::ScriptError{});
        failure.label = "hot reload: " + failure.label;
        return false;
    }
    fresh->continue_from(*runtime);
    runtime = std::move(fresh);
    SDL_Log("cogs-dev: hot reload: reloaded %s", bundle_path.c_str());
    return true;
}

HotReload::HotReload(assets::Assets &assets, audio::Audio &audio, std::string bundle_path,
                     const HotReloadOptions &options)
    : assets_(assets), audio_(audio), bundle_path_(std::move(bundle_path)), options_(options) {
    loaded_ = stamp();
    seen_ = loaded_;
    SDL_Log("cogs-dev: hot reload: watching %s", bundle_path_.c_str());
}

HotReload::~HotReload() { release_hold(); }

void HotReload::release_hold() {
    if (hold_ != assets::AssetScope()) {
        assets_.release_scope(hold_);
        hold_ = assets::AssetScope();
    }
}

HotReload::BundleStamp HotReload::stamp() const {
    auto file_stamp = [](const std::string &path) {
        FileStamp result;
        SDL_PathInfo info;
        if (SDL_GetPathInfo(path.c_str(), &info) && info.type == SDL_PATHTYPE_FILE) {
            result = {true, static_cast<std::int64_t>(info.size), info.modify_time};
        }
        return result;
    };
    return {file_stamp(bundle_path_), file_stamp(bundle_path_ + ".map")};
}

ReloadResult HotReload::update(std::unique_ptr<game::GameRuntime> &runtime, std::uint64_t now_ns) {
    release_hold();
    if (polled_ && now_ns - polled_at_ns_ < options_.poll_interval_ns) {
        return ReloadResult::Unchanged;
    }
    polled_ = true;
    polled_at_ns_ = now_ns;
    BundleStamp current = stamp();
    if (current != seen_) { // still being written, eg the map after the bundle
        seen_ = current;
        seen_at_ns_ = now_ns;
        return ReloadResult::Unchanged;
    }
    if (current == loaded_ || !current.bundle.exists || now_ns - seen_at_ns_ < options_.settle_ns) {
        return ReloadResult::Unchanged;
    }
    loaded_ = current;
    hold_ = assets_.create_scope();
    if (!reload_game(runtime, assets_, audio_, bundle_path_, hold_, failure_)) {
        release_hold();
        return ReloadResult::Failed;
    }
    ++reload_count_;
    return ReloadResult::Reloaded;
}

} // namespace cogs::dev
