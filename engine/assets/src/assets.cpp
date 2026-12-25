#include "cogs/assets/assets.h"

#include "cogs/core/slot_map.h"

#include <SDL3/SDL.h>

#include <stb_image.h>

#include <algorithm>
#include <array>
#include <cinttypes>
#include <climits>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <new>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

namespace cogs::assets {

namespace {

using SlotHandle = Handle<AssetSlotTag>;

// Uploading is also a font's last phase: parsed, waiting for its atlas texture to be Ready
enum class LoadPhase { Reading, Decoding, Uploading };

// a .png and a .json of one name share an id, so the kind is part of an asset's identity
struct AssetKey {
    AssetId id;
    AssetKind kind;

    bool operator==(const AssetKey &) const = default;
};

struct AssetKeyHash {
    std::size_t operator()(const AssetKey &key) const {
        return std::hash<AssetId>()(key.id) ^ static_cast<std::size_t>(key.kind);
    }
};

struct Entry {
    AssetId id;
    AssetKind kind = AssetKind::Texture;
    AssetState state = AssetState::Loading;
    LoadPhase phase = LoadPhase::Reading;
    std::uint32_t references = 0; // across every scope
    ReadHandle read;              // until decoded
    DecodedImage decoded;         // until uploaded
    Texture texture;
    Font font;
    Sound sound;
    SlotHandle atlas; // a font's atlas texture entry
    std::string error;
};

// One file's decode, owned by the main thread except while a worker runs decode().
struct DecodeJob {
    SlotHandle slot;
    AssetKind kind = AssetKind::Texture; // a texture's or a sound's
    ReadHandle read;                     // keeps `file` alive
    std::span<const std::uint8_t> file;
    DecodedImage image;
    Sound sound;
    std::string error;
    bool decoded = false;
};

using JobPtr = std::unique_ptr<DecodeJob>;

using ScopeReferences =
    std::unordered_map<SlotHandle, std::uint32_t, std::hash<SlotHandle>, std::equal_to<SlotHandle>,
                       StdAllocator<std::pair<const SlotHandle, std::uint32_t>>>;

// the assets one scope holds, with how many references it holds to each
struct Scope {
    ScopeReferences references{
        StdAllocator<std::pair<const SlotHandle, std::uint32_t>>(MemCategory::assets)};
};

// the files each kind is read from, as other kinds' files can share the id
constexpr std::array<std::string_view, 1> texture_extensions = {"png"};
constexpr std::array<std::string_view, 1> font_extensions = {"json"};
constexpr std::array<std::string_view, 2> sound_extensions = {"wav", "ogg"};

std::span<const std::string_view> extensions_of(AssetKind kind) {
    switch (kind) {
    case AssetKind::Font:
        return font_extensions;
    case AssetKind::Sound:
        return sound_extensions;
    case AssetKind::Texture:
        break;
    }
    return texture_extensions;
}

void run_decode(const TextureLoader &loader, DecodeJob &job) {
    job.decoded = job.kind == AssetKind::Sound ? audio::decode_sound(job.file, job.sound, job.error)
                                               : loader.decode(job.file, job.image, job.error);
}

} // namespace

bool decode_png(std::span<const std::uint8_t> file, DecodedImage &image, std::string &error) {
    if (file.size() > static_cast<std::size_t>(INT_MAX)) {
        error = "the file is too large to decode";
        return false;
    }
    int width = 0;
    int height = 0;
    int channels_in_file = 0;
    stbi_uc *pixels = stbi_load_from_memory(file.data(), static_cast<int>(file.size()), &width,
                                            &height, &channels_in_file, 4);
    if (pixels == nullptr) {
        error = std::string("cannot decode the PNG: ") + stbi_failure_reason();
        return false;
    }
    std::size_t byte_count = static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4;
    bool copied = true;
    try {
        image.pixels.assign(pixels, pixels + byte_count);
    } catch (const std::bad_alloc &) {
        error = "out of memory decoding the PNG";
        copied = false;
    }
    stbi_image_free(pixels);
    if (copied) {
        image.width = static_cast<std::uint32_t>(width);
        image.height = static_cast<std::uint32_t>(height);
    }
    return copied;
}

DecodedImage placeholder_image() {
    constexpr std::array<std::uint8_t, 4> magenta = {255, 0, 255, 255};
    constexpr std::array<std::uint8_t, 4> black = {0, 0, 0, 255};
    DecodedImage image;
    image.width = 2;
    image.height = 2;
    for (const auto *texel : {&magenta, &black, &black, &magenta}) {
        image.pixels.insert(image.pixels.end(), texel->begin(), texel->end());
    }
    return image;
}

struct Assets::Impl {
    Vfs &vfs;
    TextureLoader &textures;
    SlotMap<Entry, AssetSlotTag> entries{memory::allocator(MemCategory::assets)};
    std::unordered_map<AssetKey, SlotHandle, AssetKeyHash, std::equal_to<AssetKey>,
                       StdAllocator<std::pair<const AssetKey, SlotHandle>>>
        by_key{StdAllocator<std::pair<const AssetKey, SlotHandle>>(MemCategory::assets)};
    SlotMap<Scope, AssetScopeTag> scopes{memory::allocator(MemCategory::assets)};
    Texture placeholder;
    bool placeholder_tried = false;
    Font empty_font;
    Sound empty_sound;

    // shared with the workers
    std::mutex mutex;
    std::condition_variable work_ready;
    std::deque<JobPtr> queued;
    std::vector<JobPtr> finished;
    bool stopping = false;
    std::vector<std::thread> workers;

    Impl(Vfs &vfs, TextureLoader &textures) : vfs(vfs), textures(textures) {
        // the fixed scopes take the pool's first slots, which AssetScope's constants name
        scopes.emplace();
        scopes.emplace();
    }

    Entry *find(SlotHandle slot) { return entries.contains(slot) ? entries.get(slot) : nullptr; }
    const Entry *find(SlotHandle slot) const {
        return entries.contains(slot) ? entries.get(slot) : nullptr;
    }

    std::string path_of(const Entry &entry) const {
        return vfs.path_of(entry.id, extensions_of(entry.kind));
    }

    SlotHandle load(AssetId id, AssetKind kind, AssetScope scope);
    void fail(Entry &entry, std::string message);
    void parse_font(Entry &entry);
    void finish_font(Entry &entry);
    void ensure_placeholder();
    void start_decode(SlotHandle slot, Entry &entry);
    void finish_decode(DecodeJob &job);
    void upload(Entry &entry);
    void work();
};

void Assets::Impl::fail(Entry &entry, std::string message) {
    SDL_Log("cogs: assets: cannot load asset %016" PRIx64 ": %s", entry.id.value(),
            message.c_str());
    entry.state = AssetState::Failed;
    entry.error = std::move(message);
    entry.read = ReadHandle();
    entry.decoded = DecodedImage();
    entry.font.metrics = render::FontMetrics();
    entry.sound = Sound();
}

SlotHandle Assets::Impl::load(AssetId id, AssetKind kind, AssetScope scope) {
    Scope *holder = scopes.get(scope.handle()); // reports a stale scope
    if (holder == nullptr) {
        SDL_Log("cogs: assets: cannot load asset %016" PRIx64 " into a released scope", id.value());
        return {};
    }
    SlotHandle slot;
    auto found = by_key.find({id, kind});
    if (found != by_key.end()) {
        slot = found->second;
    } else {
        slot = entries.emplace();
        Entry &entry = *entries.get(slot);
        entry.id = id;
        entry.kind = kind;
        entry.read = vfs.read_async(id, extensions_of(kind));
        by_key.emplace(AssetKey{id, kind}, slot);
    }
    ++entries.get(slot)->references;
    ++holder->references[slot];
    return slot;
}

// small enough to parse on the main thread, unlike an image's decode
void Assets::Impl::parse_font(Entry &entry) {
    std::string error;
    if (!entry.font.metrics.parse(entry.read.bytes(), error)) {
        fail(entry, std::move(error));
        return;
    }
    entry.read = ReadHandle();
    entry.phase = LoadPhase::Uploading;
}

void Assets::Impl::finish_font(Entry &entry) {
    const Entry *atlas = find(entry.atlas);
    if (atlas == nullptr) {
        fail(entry, "its atlas texture was unloaded");
    } else if (atlas->state == AssetState::Failed) {
        fail(entry, "its atlas texture failed: " + atlas->error);
    } else if (atlas->state == AssetState::Ready) {
        entry.state = AssetState::Ready;
    }
}

void Assets::Impl::ensure_placeholder() {
    if (placeholder_tried || !textures.can_upload()) {
        return;
    }
    placeholder_tried = true;
    std::string error;
    if (!textures.upload(placeholder_image(), placeholder, error)) {
        SDL_Log("cogs: assets: cannot make the placeholder texture: %s", error.c_str());
    }
}

void Assets::Impl::start_decode(SlotHandle slot, Entry &entry) {
    entry.phase = LoadPhase::Decoding;
    auto job = std::make_unique<DecodeJob>();
    job->slot = slot;
    job->kind = entry.kind;
    job->file = entry.read.bytes();
    job->read = std::move(entry.read);
    if (workers.empty()) {
        run_decode(textures, *job);
        finish_decode(*job);
        return;
    }
    {
        std::lock_guard<std::mutex> lock(mutex);
        queued.push_back(std::move(job));
    }
    work_ready.notify_one();
}

void Assets::Impl::finish_decode(DecodeJob &job) {
    Entry *entry = find(job.slot);
    if (entry == nullptr) {
        return; // released while it decoded
    }
    if (!job.decoded) {
        fail(*entry, std::move(job.error));
        return;
    }
    if (job.kind == AssetKind::Sound) {
        entry->sound = std::move(job.sound);
        entry->state = AssetState::Ready;
        return;
    }
    entry->decoded = std::move(job.image);
    entry->phase = LoadPhase::Uploading;
}

void Assets::Impl::upload(Entry &entry) {
    std::string error;
    if (!textures.upload(entry.decoded, entry.texture, error)) {
        fail(entry, std::move(error));
        return;
    }
    entry.decoded = DecodedImage();
    entry.state = AssetState::Ready;
}

void Assets::Impl::work() {
    for (;;) {
        JobPtr job;
        {
            std::unique_lock<std::mutex> lock(mutex);
            work_ready.wait(lock, [this] { return stopping || !queued.empty(); });
            if (stopping) {
                return;
            }
            job = std::move(queued.front());
            queued.pop_front();
        }
        run_decode(textures, *job);
        std::lock_guard<std::mutex> lock(mutex);
        finished.push_back(std::move(job));
    }
}

Assets::Assets(Vfs &vfs, TextureLoader &textures, const AssetsOptions &options)
    : impl_(std::make_unique<Impl>(vfs, textures)) {
#ifndef __EMSCRIPTEN__
    for (std::uint32_t index = 0; index < options.worker_count; ++index) {
        impl_->workers.emplace_back([impl = impl_.get()] { impl->work(); });
    }
#else
    (void)options;
#endif
}

Assets::~Assets() {
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        impl_->stopping = true;
    }
    impl_->work_ready.notify_all();
    for (std::thread &worker : impl_->workers) {
        worker.join();
    }
}

template <> AssetHandle<Texture> Assets::load<Texture>(AssetId id, AssetScope scope) {
    return AssetHandle<Texture>(impl_->load(id, AssetKind::Texture, scope));
}

template <> AssetHandle<Font> Assets::load<Font>(AssetId id, AssetScope scope) {
    AssetHandle<Texture> atlas = load<Texture>(id, scope); // one more reference in `scope`
    SlotHandle slot = impl_->load(id, AssetKind::Font, scope);
    if (slot.is_null()) {
        return {};
    }
    Entry &entry = *impl_->entries.get(slot);
    entry.font.atlas = atlas;
    entry.atlas = atlas.slot_;
    return AssetHandle<Font>(slot);
}

template <> AssetHandle<Sound> Assets::load<Sound>(AssetId id, AssetScope scope) {
    return AssetHandle<Sound>(impl_->load(id, AssetKind::Sound, scope));
}

AssetScope Assets::create_scope() { return AssetScope(impl_->scopes.emplace()); }

bool Assets::release_scope(AssetScope scope) {
    Scope *holder = impl_->scopes.get(scope.handle()); // reports a stale scope
    if (holder == nullptr) {
        return false;
    }
    for (const auto &[slot, count] : holder->references) {
        Entry &entry = *impl_->entries.get(slot);
        entry.references -= count;
        if (entry.references == 0) {
            impl_->by_key.erase({entry.id, entry.kind});
            impl_->entries.erase(slot);
        }
    }
    if (scope == AssetScope::Global || scope == AssetScope::Scene) {
        holder->references.clear();
    } else {
        impl_->scopes.erase(scope.handle());
    }
    return true;
}

bool Assets::share_scope(AssetScope from, AssetScope into) {
    const Scope *source = impl_->scopes.get(from.handle()); // reports a stale scope
    Scope *target = impl_->scopes.get(into.handle());
    if (source == nullptr || target == nullptr) {
        return false;
    }
    for (const auto &[slot, count] : source->references) {
        ++impl_->entries.get(slot)->references;
        ++target->references[slot];
    }
    return true;
}

bool Assets::has_scope(AssetScope scope) const { return impl_->scopes.contains(scope.handle()); }

ScopeProgress Assets::progress(AssetScope scope) const {
    ScopeProgress result;
    const Scope *holder = impl_->scopes.get(scope.handle()); // reports a stale scope
    if (holder == nullptr) {
        return result;
    }
    for (const auto &[slot, count] : holder->references) {
        ++result.total;
        switch (impl_->entries.get(slot)->state) {
        case AssetState::Ready:
            ++result.ready;
            break;
        case AssetState::Failed:
            ++result.failed;
            break;
        case AssetState::Loading:
        case AssetState::Unloaded:
            ++result.loading;
            break;
        }
    }
    return result;
}

std::vector<AssetScope> Assets::scopes() const {
    std::vector<AssetScope> result;
    for (std::size_t index = 0; index < impl_->scopes.size(); ++index) {
        result.emplace_back(impl_->scopes.handle_at(index));
    }
    std::sort(result.begin(), result.end(), [](AssetScope left, AssetScope right) {
        return left.handle().index() < right.handle().index();
    });
    return result;
}

std::vector<AssetInfo> Assets::scope_assets(AssetScope scope) const {
    std::vector<AssetInfo> result;
    const Scope *holder = impl_->scopes.get(scope.handle()); // reports a stale scope
    if (holder == nullptr) {
        return result;
    }
    for (const auto &[slot, count] : holder->references) {
        const Entry &entry = *impl_->entries.get(slot);
        result.push_back(
            {entry.id, entry.kind, impl_->path_of(entry), entry.state, count, entry.error});
    }
    std::sort(result.begin(), result.end(), [](const AssetInfo &left, const AssetInfo &right) {
        return left.path != right.path ? left.path < right.path : left.kind < right.kind;
    });
    return result;
}

void Assets::pump() {
    impl_->vfs.pump();
    impl_->ensure_placeholder();
    for (std::size_t index = 0; index < impl_->entries.size(); ++index) {
        Entry &entry = impl_->entries.begin()[index];
        if (entry.state != AssetState::Loading || entry.phase != LoadPhase::Reading) {
            continue;
        }
        ReadStatus status = entry.read.poll();
        if (status == ReadStatus::Done && entry.kind == AssetKind::Font) {
            impl_->parse_font(entry);
        } else if (status == ReadStatus::Done) {
            impl_->start_decode(impl_->entries.handle_at(index), entry);
        } else if (status == ReadStatus::Failed) {
            impl_->fail(entry, std::string(entry.read.error()));
        }
    }
    std::vector<JobPtr> decoded;
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        decoded.swap(impl_->finished);
    }
    for (JobPtr &job : decoded) {
        impl_->finish_decode(*job);
    }
    const bool can_upload = impl_->textures.can_upload();
    for (Entry &entry : impl_->entries) {
        if (entry.kind == AssetKind::Texture && can_upload && entry.state == AssetState::Loading &&
            entry.phase == LoadPhase::Uploading) {
            impl_->upload(entry);
        }
    }
    // after the uploads, so a font is Ready in the same pump as its atlas
    for (Entry &entry : impl_->entries) {
        if (entry.kind == AssetKind::Font && entry.state == AssetState::Loading &&
            entry.phase == LoadPhase::Uploading) {
            impl_->finish_font(entry);
        }
    }
}

AssetState Assets::slot_state(SlotHandle slot) const {
    const Entry *entry = impl_->find(slot);
    return entry != nullptr ? entry->state : AssetState::Unloaded;
}

const Texture &Assets::get(AssetHandle<Texture> handle) const {
    const Entry *entry = impl_->find(handle.slot_);
    return entry != nullptr && entry->state == AssetState::Ready ? entry->texture
                                                                 : impl_->placeholder;
}

const Font &Assets::get(AssetHandle<Font> handle) const {
    const Entry *entry = impl_->find(handle.slot_);
    return entry != nullptr && entry->state == AssetState::Ready ? entry->font : impl_->empty_font;
}

const Sound &Assets::get(AssetHandle<Sound> handle) const {
    const Entry *entry = impl_->find(handle.slot_);
    return entry != nullptr && entry->state == AssetState::Ready ? entry->sound
                                                                 : impl_->empty_sound;
}

std::string Assets::slot_path(SlotHandle slot) const {
    const Entry *entry = impl_->find(slot);
    return entry != nullptr ? impl_->path_of(*entry) : std::string();
}

std::string_view Assets::slot_error(SlotHandle slot) const {
    const Entry *entry = impl_->find(slot);
    return entry != nullptr ? std::string_view(entry->error) : std::string_view();
}

std::uint32_t Assets::slot_reference_count(SlotHandle slot, AssetScope scope) const {
    if (!impl_->scopes.contains(scope.handle())) {
        return 0;
    }
    const ScopeReferences &references = impl_->scopes.get(scope.handle())->references;
    auto found = references.find(slot);
    return found != references.end() ? found->second : 0;
}

std::size_t Assets::loaded_count() const { return impl_->entries.size(); }

std::size_t Assets::loading_count() const {
    std::size_t count = 0;
    for (const Entry &entry : impl_->entries) {
        count += entry.state == AssetState::Loading ? 1 : 0;
    }
    return count;
}

} // namespace cogs::assets
