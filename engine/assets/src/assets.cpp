#include "cogs/assets/assets.h"

#include "cogs/core/slot_map.h"

#include <SDL3/SDL.h>

#include <stb_image.h>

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

enum class LoadPhase { Reading, Decoding, Uploading };

struct Entry {
    AssetId id;
    AssetState state = AssetState::Loading;
    LoadPhase phase = LoadPhase::Reading;
    std::array<std::uint32_t, asset_scope_count> references{};
    ReadHandle read;      // until decoded
    DecodedImage decoded; // until uploaded
    Texture texture;
    std::string error;
};

// One file's decode, owned by the main thread except while a worker runs decode().
struct DecodeJob {
    SlotHandle slot;
    ReadHandle read; // keeps `file` alive
    std::span<const std::uint8_t> file;
    DecodedImage image;
    std::string error;
    bool decoded = false;
};

using JobPtr = std::unique_ptr<DecodeJob>;

std::size_t scope_index(AssetScope scope) { return static_cast<std::size_t>(scope); }

void run_decode(const TextureLoader &loader, DecodeJob &job) {
    job.decoded = loader.decode(job.file, job.image, job.error);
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
    std::unordered_map<AssetId, SlotHandle, std::hash<AssetId>, std::equal_to<AssetId>,
                       StdAllocator<std::pair<const AssetId, SlotHandle>>>
        by_id{StdAllocator<std::pair<const AssetId, SlotHandle>>(MemCategory::assets)};
    Texture placeholder;
    bool placeholder_tried = false;

    // shared with the workers
    std::mutex mutex;
    std::condition_variable work_ready;
    std::deque<JobPtr> queued;
    std::vector<JobPtr> finished;
    bool stopping = false;
    std::vector<std::thread> workers;

    Impl(Vfs &vfs, TextureLoader &textures) : vfs(vfs), textures(textures) {}

    Entry *find(SlotHandle slot) { return entries.contains(slot) ? entries.get(slot) : nullptr; }
    const Entry *find(SlotHandle slot) const {
        return entries.contains(slot) ? entries.get(slot) : nullptr;
    }

    void fail(Entry &entry, std::string message);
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
    auto found = impl_->by_id.find(id);
    if (found != impl_->by_id.end()) {
        ++impl_->entries.get(found->second)->references[scope_index(scope)];
        return AssetHandle<Texture>(found->second);
    }
    SlotHandle slot = impl_->entries.emplace();
    Entry &entry = *impl_->entries.get(slot);
    entry.id = id;
    entry.references[scope_index(scope)] = 1;
    entry.read = impl_->vfs.read_async(id, "png");
    impl_->by_id.emplace(id, slot);
    return AssetHandle<Texture>(slot);
}

void Assets::release_scope(AssetScope scope) {
    std::vector<SlotHandle> unloaded;
    for (std::size_t index = 0; index < impl_->entries.size(); ++index) {
        Entry &entry = impl_->entries.begin()[index];
        entry.references[scope_index(scope)] = 0;
        bool held = false;
        for (std::uint32_t count : entry.references) {
            held = held || count > 0;
        }
        if (!held) {
            unloaded.push_back(impl_->entries.handle_at(index));
        }
    }
    for (SlotHandle slot : unloaded) {
        impl_->by_id.erase(impl_->entries.get(slot)->id);
        impl_->entries.erase(slot);
    }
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
        if (status == ReadStatus::Done) {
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
    if (!impl_->textures.can_upload()) {
        return;
    }
    for (Entry &entry : impl_->entries) {
        if (entry.state == AssetState::Loading && entry.phase == LoadPhase::Uploading) {
            impl_->upload(entry);
        }
    }
}

AssetState Assets::state(AssetHandle<Texture> handle) const {
    const Entry *entry = impl_->find(handle.slot_);
    return entry != nullptr ? entry->state : AssetState::Unloaded;
}

const Texture &Assets::get(AssetHandle<Texture> handle) const {
    const Entry *entry = impl_->find(handle.slot_);
    return entry != nullptr && entry->state == AssetState::Ready ? entry->texture
                                                                 : impl_->placeholder;
}

std::string_view Assets::error(AssetHandle<Texture> handle) const {
    const Entry *entry = impl_->find(handle.slot_);
    return entry != nullptr ? std::string_view(entry->error) : std::string_view();
}

std::uint32_t Assets::reference_count(AssetHandle<Texture> handle, AssetScope scope) const {
    const Entry *entry = impl_->find(handle.slot_);
    return entry != nullptr ? entry->references[scope_index(scope)] : 0;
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
