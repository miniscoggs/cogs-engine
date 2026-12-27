#pragma once

#include "cogs/core/asset_id.h"
#include "cogs/core/memory.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace cogs::assets {

enum class ReadStatus {
    Pending, // until a Vfs::pump() after the read finished
    Done,
    Failed,
};

namespace detail {
struct ReadRequest;
}

// One read started by Vfs::read_async. Copies share the read; it completes even if every handle
// is dropped. Main thread only.
class ReadHandle {
  public:
    ReadHandle() = default; // empty: poll() is Failed

    bool valid() const { return request_ != nullptr; }
    ReadStatus poll() const;
    std::span<const std::uint8_t> bytes() const; // empty unless Done
    std::string_view error() const;              // empty unless Failed
    std::string_view path() const;               // as passed to read_async, or the id in hex

  private:
    friend class Vfs;
    explicit ReadHandle(std::shared_ptr<detail::ReadRequest> request);

    std::shared_ptr<detail::ReadRequest> request_;
};

struct VfsOptions {
    // reader threads; 0 reads inside read_async, which web always does (no pthreads)
    std::uint32_t worker_count = 2;
};

// One asynchronous way to read files, over mounted directories of loose files. Every result,
// even a missing file or a read done inline, reaches its handle only in pump(), so callers see
// the same order everywhere. All members are main thread only.
class Vfs {
  public:
    explicit Vfs(const VfsOptions &options = {});
    ~Vfs(); // stops the workers; reads that never ran end Failed
    Vfs(const Vfs &) = delete;
    Vfs &operator=(const Vfs &) = delete;

    // Adds a directory's files at paths relative to it, listed now, so files added later are not
    // seen. A path in two mounts comes from the higher priority, then the later mount. False if
    // `directory` is not a directory.
    bool mount(std::string_view directory, int priority = 0);
    // Mounts directories in the order they are to be searched: a file in the first hides those in
    // the rest. False, with none after it mounted, if one is not a directory.
    bool mount_all(std::span<const std::string> directories);

    // `path` is relative to the mounts, either slash and any ASCII case, eg "sprites/cog.png".
    ReadHandle read_async(std::string_view path);
    // The file with this id. A .png and .json of one name share an id, so pass `extension` (eg
    // "png") to choose; without one, an id naming several files fails. Of files in several mounts,
    // whatever their extensions, only those in the highest count.
    ReadHandle read_async(AssetId id, std::string_view extension = {});
    // The id's one file with any of `extensions`, eg a sound's "wav" or "ogg"; none means any.
    ReadHandle read_async(AssetId id, std::span<const std::string_view> extensions);

    // The path, in lower case, of the file read_async() would read for this id and these
    // extensions, or the id in hex when that is not one file.
    std::string path_of(AssetId id, std::span<const std::string_view> extensions) const;

    // Publishes finished reads to their handles; call once per frame.
    void pump();

    std::size_t pending_count() const; // started and not yet published

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace cogs::assets
