#pragma once

// Development tools only: built when COGS_DEV_TOOLS is on (debug desktop presets), never in a
// release or web build.

#include "cogs/assets/assets.h"
#include "cogs/audio/audio.h"
#include "cogs/game/game_runtime.h"

#include <cstdint>
#include <memory>
#include <string>

namespace cogs::dev {

struct HotReloadOptions {
    std::uint64_t poll_interval_ns = 250'000'000; // how often the files are looked at
    std::uint64_t settle_ns = 300'000'000;        // how long both must stay unchanged first
};

enum class ReloadResult : std::uint8_t {
    Unchanged, // nothing new to load
    Reloaded,  // runtime is now a new one running the new bundle
    Failed,    // the new bundle did not load; runtime is the old one, still running
};

// Swaps `runtime` for a new one running `bundle_path`, with the game carried over: the old script
// saves the game as plain-data text, a new runtime loads the bundle with it while the old one is
// untouched, then takes over the old clock and the old runtime is destroyed with its nodes, tweens
// and Lua state. Every asset the old scopes held is referenced in `hold` first, so assets both
// versions use never unload. False, having logged and set `failure`, when saving or loading failed
// and the old runtime kept running.
bool reload_game(std::unique_ptr<game::GameRuntime> &runtime, assets::Assets &assets,
                 audio::Audio &audio, const std::string &bundle_path, assets::AssetScope hold,
                 script::ScriptError &failure);

// Watches a game's bundle and its source map and reloads the game when they change. Call update()
// once a frame, at the frame boundary. A change is loaded once both files have stopped changing;
// a bundle that fails to load is not tried again until the files change again.
class HotReload {
  public:
    HotReload(assets::Assets &assets, audio::Audio &audio, std::string bundle_path,
              const HotReloadOptions &options = {});
    ~HotReload();
    HotReload(const HotReload &) = delete;
    HotReload &operator=(const HotReload &) = delete;

    // Releases the assets held across the last swap, which the new runtime has had a frame to
    // take, then looks at the files if a poll is due and reloads when they have settled.
    ReloadResult update(std::unique_ptr<game::GameRuntime> &runtime, std::uint64_t now_ns);

    std::uint64_t reload_count() const { return reload_count_; }
    const script::ScriptError &failure() const { return failure_; } // why the last Failed one did

  private:
    struct FileStamp {
        bool exists = false;
        std::int64_t size = 0;
        std::int64_t modified = 0;

        friend bool operator==(const FileStamp &, const FileStamp &) = default;
    };
    struct BundleStamp {
        FileStamp bundle;
        FileStamp map;

        friend bool operator==(const BundleStamp &, const BundleStamp &) = default;
    };

    BundleStamp stamp() const;
    void release_hold();

    assets::Assets &assets_;
    audio::Audio &audio_;
    std::string bundle_path_;
    HotReloadOptions options_;
    BundleStamp loaded_; // what is running, or last failed to load
    BundleStamp seen_;   // what the last poll found
    std::uint64_t seen_at_ns_ = 0;
    std::uint64_t polled_at_ns_ = 0;
    bool polled_ = false;
    assets::AssetScope hold_; // null unless a swap just happened
    std::uint64_t reload_count_ = 0;
    script::ScriptError failure_;
};

} // namespace cogs::dev
