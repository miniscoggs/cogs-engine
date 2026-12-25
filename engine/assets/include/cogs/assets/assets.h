#pragma once

#include "cogs/assets/vfs.h"
#include "cogs/audio/sound.h"
#include "cogs/core/asset_id.h"
#include "cogs/core/handle.h"
#include "cogs/render/resources.h"
#include "cogs/render/text.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace cogs::assets {

struct AssetScopeTag;

// Who holds an asset. An asset stays loaded while any scope holds a reference to it. Global and
// Scene always exist; more come from Assets::create_scope, eg one per scene while two crossfade.
class AssetScope {
  public:
    static const AssetScope Global;
    static const AssetScope Scene;

    constexpr AssetScope() = default; // null: no scope
    constexpr explicit AssetScope(Handle<AssetScopeTag> handle) : handle_(handle) {}

    constexpr Handle<AssetScopeTag> handle() const { return handle_; }
    constexpr bool is_null() const { return handle_.is_null(); }
    friend constexpr bool operator==(AssetScope, AssetScope) = default;

  private:
    Handle<AssetScopeTag> handle_;
};

// the first two slots of every Assets' scope pool, never released for good
inline constexpr AssetScope AssetScope::Global{Handle<AssetScopeTag>::from_parts(0, 1)};
inline constexpr AssetScope AssetScope::Scene{Handle<AssetScopeTag>::from_parts(1, 1)};

// How far a scope's loads have got, counting each asset it holds once; a font's atlas counts as
// an asset of its own.
struct ScopeProgress {
    std::size_t total = 0;
    std::size_t ready = 0;
    std::size_t failed = 0;
    std::size_t loading = 0;

    bool settled() const { return loading == 0; } // everything Ready or Failed
};

enum class AssetState {
    Loading, // reading, decoding or waiting to upload; the placeholder stands in
    Ready,
    Failed,   // logged once; the placeholder stands in for good
    Unloaded, // every scope released it, or the handle is null
};

enum class AssetKind : std::uint8_t { Texture, Font, Sound };

// One asset as a scope holds it.
struct AssetInfo {
    AssetId id;
    AssetKind kind = AssetKind::Texture;
    std::string path; // its file's, relative to the mounts, or the id in hex when there is none
    AssetState state = AssetState::Loading;
    std::uint32_t references = 0; // the scope's own
    std::string error;            // empty unless Failed
};

struct AssetSlotTag;

// A weak, copyable reference to an asset of type T in an Assets. It does not hold the asset
// loaded; scopes do (Assets::load, Assets::release_scope).
template <typename T> class AssetHandle {
  public:
    AssetHandle() = default; // null: Unloaded

    bool is_null() const { return slot_.is_null(); }
    friend bool operator==(AssetHandle, AssetHandle) = default;

    // The slot as a plain handle and back, eg to cross into a script as an integer. from_slot()
    // only for a slot that slot() gave on a handle of the same asset type.
    Handle<AssetSlotTag> slot() const { return slot_; }
    static AssetHandle from_slot(Handle<AssetSlotTag> slot) { return AssetHandle(slot); }

  private:
    friend class Assets;
    explicit AssetHandle(Handle<AssetSlotTag> slot) : slot_(slot) {}

    Handle<AssetSlotTag> slot_;
};

// RGBA8 pixels, top row first, counted against the assets memory category.
struct DecodedImage {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    Bytes pixels{StdAllocator<std::uint8_t>(MemCategory::assets)};
};

// An image asset.
struct Texture {
    render::Texture gpu; // empty when the loader makes no GPU texture, eg in tests
    std::uint32_t width = 0;
    std::uint32_t height = 0;
};

// An MSDF font: the layout metrics from the id's .json and the atlas texture from its .png. The
// atlas is a texture asset in its own right, held in the same scopes as the font.
struct Font {
    render::FontMetrics metrics; // empty unless the font is Ready
    AssetHandle<Texture> atlas;
};

// Decoded PCM from the id's .wav or .ogg file (one of them, or the id is ambiguous).
using Sound = audio::Sound;

// How texture files become textures, so the scope logic can be tested without a GPU.
class TextureLoader {
  public:
    virtual ~TextureLoader() = default;

    // On a worker thread natively, so it must not touch shared state. False sets `error`.
    virtual bool decode(std::span<const std::uint8_t> file, DecodedImage &image,
                        std::string &error) const = 0;
    // Main thread. False until upload() can work, eg while the renderer is Pending on web.
    virtual bool can_upload() const { return true; }
    // Main thread. False sets `error`.
    virtual bool upload(const DecodedImage &image, Texture &texture, std::string &error) = 0;
};

// PNG bytes to RGBA8 through stb_image; any thread.
bool decode_png(std::span<const std::uint8_t> file, DecodedImage &image, std::string &error);

// The 2x2 magenta and black checker drawn in place of a texture that is loading or failed.
DecodedImage placeholder_image();

struct AssetsOptions {
    // decoding threads; 0 decodes inside pump(), which web always does (no pthreads)
    std::uint32_t worker_count = 1;
};

// Loads assets by id through a Vfs and keeps each one while any scope holds a reference to it.
// Every result reaches the caller in pump(). All members are main thread only.
class Assets {
  public:
    Assets(Vfs &vfs, TextureLoader &textures, const AssetsOptions &options = {});
    ~Assets(); // stops the workers and unloads everything
    Assets(const Assets &) = delete;
    Assets &operator=(const Assets &) = delete;

    // Adds one reference in `scope` and returns at once; an asset already loaded or loading is
    // shared, not read again. A null handle, having logged, when the scope was released. Textures
    // are read from the id's .png file; fonts from its .json and .png, and are Ready once both are
    // (the JSON is parsed in pump()); sounds from its .wav or .ogg, decoded like images and Ready
    // with no upload.
    template <typename T> AssetHandle<T> load(AssetId id, AssetScope scope);

    // A new, empty scope, held until release_scope().
    AssetScope create_scope();
    // Drops every reference `scope` holds and unloads the assets no scope holds any more; an
    // asset another scope holds stays as it is, loaded or loading. Global and Scene stay usable,
    // empty; any other scope is gone and its handle stale. False, having reported, when stale.
    bool release_scope(AssetScope scope);
    // Adds to `into` one reference to every asset `from` holds, so they outlive `from`'s
    // release, eg across a script reload. False, having reported, when either scope is stale.
    bool share_scope(AssetScope from, AssetScope into);
    bool has_scope(AssetScope scope) const;
    // Zeros, having reported, for a stale scope.
    ScopeProgress progress(AssetScope scope) const;

    // Every scope there is: Global, Scene, then the rest in the order of their handles' slots.
    std::vector<AssetScope> scopes() const;
    // What the scope holds, by path; empty, having reported, for a stale scope.
    std::vector<AssetInfo> scope_assets(AssetScope scope) const;

    // Pumps the Vfs, then moves loads on: read files go to decoding, decoded images upload.
    void pump();

    template <typename T> AssetState state(AssetHandle<T> handle) const {
        return slot_state(handle.slot_);
    }
    // The texture when Ready, else the placeholder (whose `gpu` is empty until the loader could
    // first upload). The reference lasts until the next load, pump or release_scope.
    const Texture &get(AssetHandle<Texture> handle) const;
    // The font when Ready, else one with empty metrics; lasts as long as get() of a texture.
    const Font &get(AssetHandle<Font> handle) const;
    // The sound when Ready, else an empty one (which plays nothing); lasts as long as get() of a
    // texture, though a copy keeps the samples.
    const Sound &get(AssetHandle<Sound> handle) const;
    template <typename T>
    std::string_view error(AssetHandle<T> handle) const { // empty unless Failed
        return slot_error(handle.slot_);
    }
    template <typename T>
    std::uint32_t reference_count(AssetHandle<T> handle, AssetScope scope) const {
        return slot_reference_count(handle.slot_, scope);
    }

    // As AssetInfo::path; empty when Unloaded.
    template <typename T> std::string path(AssetHandle<T> handle) const {
        return slot_path(handle.slot_);
    }

    std::size_t loaded_count() const;  // assets held by any scope, in any state but Unloaded
    std::size_t loading_count() const; // of those, the ones still Loading

  private:
    struct Impl;

    AssetState slot_state(Handle<AssetSlotTag> slot) const;
    std::string slot_path(Handle<AssetSlotTag> slot) const;
    std::string_view slot_error(Handle<AssetSlotTag> slot) const;
    std::uint32_t slot_reference_count(Handle<AssetSlotTag> slot, AssetScope scope) const;

    std::unique_ptr<Impl> impl_;
};

template <> AssetHandle<Texture> Assets::load<Texture>(AssetId id, AssetScope scope);
template <> AssetHandle<Font> Assets::load<Font>(AssetId id, AssetScope scope);
template <> AssetHandle<Sound> Assets::load<Sound>(AssetId id, AssetScope scope);

} // namespace cogs::assets
