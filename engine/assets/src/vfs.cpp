#include "cogs/assets/vfs.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cinttypes>
#include <condition_variable>
#include <cstdio>
#include <deque>
#include <mutex>
#include <new>
#include <string>
#include <thread>
#include <unordered_map>
#include <utility>

namespace cogs::assets {

namespace detail {

struct ReadRequest {
    std::string path;      // as asked for
    std::string real_path; // empty when nothing matched, and `error` says why
    Bytes bytes{StdAllocator<std::uint8_t>(MemCategory::assets)};
    std::string error;
    ReadStatus status = ReadStatus::Pending; // written only by Vfs::pump, so workers never race it
};

} // namespace detail

using detail::ReadRequest;

namespace {

using RequestPtr = std::shared_ptr<ReadRequest>;

// the index key: as an AssetId hashes it, but keeping the extension
std::string normalised_path(std::string_view path) {
    std::string key(path);
    for (char &character : key) {
        character = cogs::detail::normalise_path_char(character);
    }
    return key;
}

std::string_view extension_of(std::string_view key) {
    std::string_view stem = cogs::detail::path_stem(key);
    return stem.size() < key.size() ? key.substr(stem.size() + 1) : std::string_view();
}

// extensions as index keys spell them: no dot, ASCII lower-case
std::vector<std::string> normalised_extensions(std::span<const std::string_view> extensions) {
    std::vector<std::string> normalised;
    for (std::string_view extension : extensions) {
        if (!extension.empty() && extension.front() == '.') {
            extension.remove_prefix(1);
        }
        normalised.push_back(normalised_path(extension));
    }
    return normalised;
}

std::string id_text(AssetId id) {
    char text[24];
    std::snprintf(text, sizeof(text), "asset %016" PRIx64, id.value());
    return text;
}

void read_file(ReadRequest &request) {
    SDL_IOStream *stream = SDL_IOFromFile(request.real_path.c_str(), "rb");
    if (stream == nullptr) {
        request.error = "cannot open " + request.real_path + ": " + SDL_GetError();
        return;
    }
    Sint64 size = SDL_GetIOSize(stream);
    if (size < 0) {
        request.error = "cannot size " + request.real_path + ": " + SDL_GetError();
    } else {
        try {
            request.bytes.resize(static_cast<std::size_t>(size));
            if (SDL_ReadIO(stream, request.bytes.data(), request.bytes.size()) !=
                request.bytes.size()) {
                request.error = "cannot read " + request.real_path + ": " + SDL_GetError();
            }
        } catch (const std::bad_alloc &) {
            request.error = "out of memory reading " + request.real_path;
        }
    }
    SDL_CloseIO(stream);
    if (!request.error.empty()) {
        request.bytes = Bytes(request.bytes.get_allocator()); // frees what a failed read held
    }
}

struct MountedFile {
    std::string key;       // normalised path relative to the mount
    std::string real_path; // what SDL opens
};

struct Mount {
    int priority;
    std::uint64_t order; // mount() calls so far, so a later mount wins a priority tie
    std::vector<MountedFile> files;
};

// a mounted file that no higher mount hides
struct IndexedFile {
    std::string real_path;
    std::size_t rank; // its mount's place, the lowest priority first
};

struct ListContext {
    std::string root;
    std::string relative; // the folder being listed, with a trailing '/' unless it is the root
    std::vector<MountedFile> *files;
};

SDL_EnumerationResult SDLCALL list_entry(void *userdata, const char *, const char *name) {
    ListContext &context = *static_cast<ListContext *>(userdata);
    std::string relative = context.relative + name;
    std::string real_path = context.root + "/" + relative;
    SDL_PathInfo info;
    if (!SDL_GetPathInfo(real_path.c_str(), &info)) {
        return SDL_ENUM_CONTINUE;
    }
    if (info.type == SDL_PATHTYPE_DIRECTORY) {
        ListContext child{context.root, relative + "/", context.files};
        SDL_EnumerateDirectory(real_path.c_str(), list_entry, &child);
    } else if (info.type == SDL_PATHTYPE_FILE) {
        context.files->push_back({normalised_path(relative), std::move(real_path)});
    }
    return SDL_ENUM_CONTINUE;
}

} // namespace

ReadHandle::ReadHandle(std::shared_ptr<ReadRequest> request) : request_(std::move(request)) {}

ReadStatus ReadHandle::poll() const { return request_ ? request_->status : ReadStatus::Failed; }

std::span<const std::uint8_t> ReadHandle::bytes() const {
    if (poll() != ReadStatus::Done) {
        return {};
    }
    return {request_->bytes.data(), request_->bytes.size()};
}

std::string_view ReadHandle::error() const {
    if (!request_) {
        return "empty read handle";
    }
    return request_->status == ReadStatus::Failed ? std::string_view(request_->error)
                                                  : std::string_view();
}

std::string_view ReadHandle::path() const {
    return request_ ? std::string_view(request_->path) : std::string_view();
}

struct Vfs::Impl {
    std::vector<Mount> mounts;
    std::uint64_t mount_count = 0;
    std::unordered_map<std::string, IndexedFile> files;          // by key, winners only
    std::unordered_map<AssetId, std::vector<std::string>> by_id; // id -> keys sharing it

    std::size_t pending = 0;

    // shared with the workers
    std::mutex mutex;
    std::condition_variable work_ready;
    std::deque<RequestPtr> queued;
    std::vector<RequestPtr> finished;
    bool stopping = false;
    std::vector<std::thread> workers;

    void rebuild_index();
    // The index keys with this id and any of the extensions, which are spelt as keys spell them, in
    // the highest mount that has one.
    std::vector<const std::string *> find(AssetId id, const std::vector<std::string> &wanted) const;
    RequestPtr start(std::string path);
    void submit(RequestPtr request);
    void work();
};

void Vfs::Impl::rebuild_index() {
    std::vector<const Mount *> ordered;
    for (const Mount &mount : mounts) {
        ordered.push_back(&mount);
    }
    std::sort(ordered.begin(), ordered.end(), [](const Mount *left, const Mount *right) {
        return left->priority != right->priority ? left->priority < right->priority
                                                 : left->order < right->order;
    });
    files.clear();
    for (std::size_t rank = 0; rank < ordered.size(); ++rank) { // so each winner overwrites
        for (const MountedFile &file : ordered[rank]->files) {
            files[file.key] = {file.real_path, rank};
        }
    }
    by_id.clear();
    for (const auto &[key, file] : files) {
        std::vector<std::string> &keys = by_id[AssetId(key)];
        if (!keys.empty() &&
            cogs::detail::path_stem(keys.front()) != cogs::detail::path_stem(key)) {
            SDL_Log("cogs: vfs: %s and %s have the same asset id; rename one", keys.front().c_str(),
                    key.c_str());
        }
        keys.push_back(key);
    }
    for (auto &[id, keys] : by_id) {
        std::sort(keys.begin(), keys.end()); // a stable order for error messages
    }
}

std::vector<const std::string *>
Vfs::Impl::find(AssetId id, const std::vector<std::string> &wanted) const {
    std::vector<const std::string *> matches;
    const auto found = by_id.find(id);
    if (found == by_id.end()) {
        return matches;
    }
    std::size_t highest_rank = 0;
    for (const std::string &key : found->second) {
        if (!wanted.empty() &&
            std::find(wanted.begin(), wanted.end(), extension_of(key)) == wanted.end()) {
            continue;
        }
        const std::size_t rank = files.at(key).rank;
        if (rank > highest_rank) {
            matches.clear();
            highest_rank = rank;
        }
        if (rank == highest_rank) {
            matches.push_back(&key);
        }
    }
    return matches;
}

RequestPtr Vfs::Impl::start(std::string path) {
    RequestPtr request =
        std::allocate_shared<ReadRequest>(StdAllocator<ReadRequest>(MemCategory::assets));
    request->path = std::move(path);
    ++pending;
    return request;
}

void Vfs::Impl::submit(RequestPtr request) {
    if (!request->real_path.empty() && workers.empty()) {
        read_file(*request);
    }
    {
        std::lock_guard<std::mutex> lock(mutex);
        if (request->real_path.empty() || workers.empty()) {
            finished.push_back(std::move(request));
            return;
        }
        queued.push_back(std::move(request));
    }
    work_ready.notify_one();
}

void Vfs::Impl::work() {
    for (;;) {
        RequestPtr request;
        {
            std::unique_lock<std::mutex> lock(mutex);
            work_ready.wait(lock, [this] { return stopping || !queued.empty(); });
            if (stopping) {
                return; // the destructor fails what is still queued
            }
            request = std::move(queued.front());
            queued.pop_front();
        }
        read_file(*request);
        std::lock_guard<std::mutex> lock(mutex);
        finished.push_back(std::move(request));
    }
}

Vfs::Vfs(const VfsOptions &options) : impl_(std::make_unique<Impl>()) {
#ifndef __EMSCRIPTEN__
    for (std::uint32_t index = 0; index < options.worker_count; ++index) {
        impl_->workers.emplace_back([impl = impl_.get()] { impl->work(); });
    }
#else
    (void)options;
#endif
}

Vfs::~Vfs() {
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        impl_->stopping = true;
    }
    impl_->work_ready.notify_all();
    for (std::thread &worker : impl_->workers) {
        worker.join();
    }
    for (RequestPtr &request : impl_->queued) {
        request->error = "the vfs was destroyed before " + request->path + " was read";
        impl_->finished.push_back(std::move(request));
    }
    impl_->queued.clear();
    pump();
}

bool Vfs::mount(std::string_view directory, int priority) {
    std::string root(directory);
    while (root.size() > 1 && (root.back() == '/' || root.back() == '\\')) {
        root.pop_back();
    }
    SDL_PathInfo info;
    if (root.empty() || !SDL_GetPathInfo(root.c_str(), &info) ||
        info.type != SDL_PATHTYPE_DIRECTORY) {
        SDL_Log("cogs: vfs: cannot mount %s: not a directory", root.c_str());
        return false;
    }
    Mount mount{priority, impl_->mount_count++, {}};
    ListContext context{root, "", &mount.files};
    if (!SDL_EnumerateDirectory(root.c_str(), list_entry, &context)) {
        SDL_Log("cogs: vfs: cannot list %s: %s", root.c_str(), SDL_GetError());
        return false;
    }
    impl_->mounts.push_back(std::move(mount));
    impl_->rebuild_index();
    return true;
}

bool Vfs::mount_all(std::span<const std::string> directories) {
    int priority = static_cast<int>(directories.size());
    return std::all_of(
        directories.begin(), directories.end(),
        [this, &priority](const std::string &directory) { return mount(directory, --priority); });
}

ReadHandle Vfs::read_async(std::string_view path) {
    RequestPtr request = impl_->start(std::string(path));
    auto found = impl_->files.find(normalised_path(path));
    if (found == impl_->files.end()) {
        request->error = "no file " + request->path + " in any mount";
    } else {
        request->real_path = found->second.real_path;
    }
    ReadHandle handle(request);
    impl_->submit(std::move(request));
    return handle;
}

ReadHandle Vfs::read_async(AssetId id, std::string_view extension) {
    return read_async(id, extension.empty() ? std::span<const std::string_view>()
                                            : std::span<const std::string_view>(&extension, 1));
}

ReadHandle Vfs::read_async(AssetId id, std::span<const std::string_view> extensions) {
    RequestPtr request = impl_->start(id_text(id));
    const std::vector<std::string> wanted = normalised_extensions(extensions);
    const std::vector<const std::string *> matches = impl_->find(id, wanted);
    if (matches.empty()) {
        request->error = "no file for " + request->path;
        for (std::size_t index = 0; index < wanted.size(); ++index) {
            request->error += (index == 0 ? " with extension " : " or ") + wanted[index];
        }
    } else if (matches.size() > 1) {
        std::string names;
        for (const std::string *key : matches) {
            names += (names.empty() ? "" : ", ") + *key;
        }
        request->error = request->path + " names several files (" + names + ")" +
                         (wanted.empty() ? "; pass an extension" : "; keep one");
    } else {
        request->real_path = impl_->files.at(*matches.front()).real_path;
    }
    ReadHandle handle(request);
    impl_->submit(std::move(request));
    return handle;
}

std::string Vfs::path_of(AssetId id, std::span<const std::string_view> extensions) const {
    const std::vector<const std::string *> matches =
        impl_->find(id, normalised_extensions(extensions));
    return matches.size() == 1 ? *matches.front() : id_text(id);
}

void Vfs::pump() {
    std::vector<RequestPtr> completed;
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        completed.swap(impl_->finished);
    }
    for (RequestPtr &request : completed) {
        request->status = request->error.empty() ? ReadStatus::Done : ReadStatus::Failed;
    }
    impl_->pending -= completed.size();
}

std::size_t Vfs::pending_count() const { return impl_->pending; }

} // namespace cogs::assets
