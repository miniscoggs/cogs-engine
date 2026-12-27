#include "cogs/assets/vfs.h"
#include "cogs/core/memory.h"

#include <SDL3/SDL_timer.h>

#include <doctest/doctest.h>

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

using namespace cogs::literals;
using cogs::assets::ReadHandle;
using cogs::assets::ReadStatus;
using cogs::assets::Vfs;
using cogs::assets::VfsOptions;

namespace {

// natively the source tree; on web the preloaded copy (tests/CMakeLists.txt)
const std::string fixtures = std::string(COGS_TEST_FIXTURES_DIR) + "/vfs";
const std::string base_dir = fixtures + "/base";
const std::string override_dir = fixtures + "/override";

constexpr std::uint64_t pump_timeout_ms = 10000;

// pumps as a frame loop would until nothing is pending; false if that took too long
bool pump_until_idle(Vfs &vfs) {
    std::uint64_t deadline = SDL_GetTicks() + pump_timeout_ms;
    vfs.pump();
    while (vfs.pending_count() > 0 && SDL_GetTicks() < deadline) {
        SDL_Delay(1);
        vfs.pump();
    }
    return vfs.pending_count() == 0;
}

doctest::String text_of(const ReadHandle &handle) {
    std::string text(handle.bytes().begin(), handle.bytes().end());
    return doctest::String(text.c_str());
}

bool error_mentions(const ReadHandle &handle, std::string_view text) {
    return handle.error().find(text) != std::string_view::npos;
}

bool holds_every_byte_value(const ReadHandle &handle) {
    if (handle.bytes().size() != 256) {
        return false;
    }
    for (std::size_t index = 0; index < 256; ++index) {
        if (handle.bytes()[index] != index) {
            return false;
        }
    }
    return true;
}

} // namespace

TEST_CASE("a read returns the file's bytes, and only after a pump") {
    for (std::uint32_t workers : {0u, 2u}) {
        CAPTURE(workers);
        Vfs vfs(VfsOptions{workers});
        REQUIRE(vfs.mount(base_dir));

        ReadHandle text = vfs.read_async("hello.txt");
        ReadHandle binary = vfs.read_async("data/bytes.bin");
        CHECK(text.poll() == ReadStatus::Pending); // even an inline read waits for pump
        CHECK(vfs.pending_count() == 2);
        REQUIRE(pump_until_idle(vfs));

        REQUIRE(text.poll() == ReadStatus::Done);
        CHECK(text_of(text) == "hello from base\n");
        CHECK(text.error().empty());
        REQUIRE(binary.poll() == ReadStatus::Done);
        CHECK(holds_every_byte_value(binary));
    }
}

TEST_CASE("paths match whatever their slashes and ASCII case") {
    Vfs vfs;
    REQUIRE(vfs.mount(base_dir + "/"));
    ReadHandle handle = vfs.read_async("DATA\\Bytes.BIN");
    REQUIRE(pump_until_idle(vfs));
    REQUIRE(handle.poll() == ReadStatus::Done);
    CHECK(holds_every_byte_value(handle));
    CHECK(doctest::String(std::string(handle.path()).c_str()) == "DATA\\Bytes.BIN");
}

TEST_CASE("a read by asset id finds the file without its extension") {
    Vfs vfs;
    REQUIRE(vfs.mount(base_dir));
    ReadHandle by_id = vfs.read_async("data/bytes"_asset);
    ReadHandle by_runtime_id = vfs.read_async(cogs::AssetId("Data/Bytes.bin"));
    REQUIRE(pump_until_idle(vfs));
    REQUIRE(by_id.poll() == ReadStatus::Done);
    CHECK(holds_every_byte_value(by_id));
    REQUIRE(by_runtime_id.poll() == ReadStatus::Done);
    CHECK(holds_every_byte_value(by_runtime_id));
}

TEST_CASE("an id shared by two files needs an extension") {
    Vfs vfs;
    REQUIRE(vfs.mount(base_dir));
    ReadHandle ambiguous = vfs.read_async("pair"_asset);
    ReadHandle json = vfs.read_async("pair"_asset, "json");
    ReadHandle text = vfs.read_async("pair"_asset, ".TXT");
    ReadHandle wrong = vfs.read_async("pair"_asset, "png");
    REQUIRE(pump_until_idle(vfs));

    REQUIRE(ambiguous.poll() == ReadStatus::Failed);
    CHECK(error_mentions(ambiguous, "pair.json, pair.txt"));
    REQUIRE(json.poll() == ReadStatus::Done);
    CHECK(text_of(json) == "{\"pair\": true}\n");
    REQUIRE(text.poll() == ReadStatus::Done);
    CHECK(text_of(text) == "pair text\n");
    CHECK(wrong.poll() == ReadStatus::Failed);
}

TEST_CASE("an id read with several extensions takes its one file that has any of them") {
    Vfs vfs;
    REQUIRE(vfs.mount(base_dir));
    const std::array<std::string_view, 2> text_or_image = {"png", ".TXT"};
    const std::array<std::string_view, 2> json_or_text = {"json", "txt"};
    const std::array<std::string_view, 2> image_or_sound = {"png", "wav"};
    ReadHandle one = vfs.read_async("pair"_asset, text_or_image);
    ReadHandle both = vfs.read_async("pair"_asset, json_or_text);
    ReadHandle neither = vfs.read_async("pair"_asset, image_or_sound);
    REQUIRE(pump_until_idle(vfs));

    REQUIRE(one.poll() == ReadStatus::Done); // pair.json shares the id and is passed over
    CHECK(text_of(one) == "pair text\n");
    REQUIRE(both.poll() == ReadStatus::Failed);
    CHECK(error_mentions(both, "pair.json, pair.txt"));
    REQUIRE(neither.poll() == ReadStatus::Failed);
    CHECK(error_mentions(neither, "png or wav"));
}

TEST_CASE("a missing file reports an error") {
    Vfs vfs;
    REQUIRE(vfs.mount(base_dir));
    ReadHandle by_path = vfs.read_async("no/such/file.txt");
    ReadHandle by_id = vfs.read_async("no/such/file"_asset);
    CHECK(by_path.poll() == ReadStatus::Pending);
    REQUIRE(pump_until_idle(vfs));

    REQUIRE(by_path.poll() == ReadStatus::Failed);
    CHECK(error_mentions(by_path, "no/such/file.txt"));
    CHECK(by_path.bytes().empty());
    REQUIRE(by_id.poll() == ReadStatus::Failed);
    CHECK_FALSE(by_id.error().empty());

    ReadHandle empty;
    CHECK(empty.poll() == ReadStatus::Failed);
    CHECK_FALSE(empty.error().empty());
}

TEST_CASE("a directory that does not exist cannot be mounted") {
    Vfs vfs;
    CHECK_FALSE(vfs.mount(fixtures + "/missing"));
    CHECK_FALSE(vfs.mount(base_dir + "/hello.txt")); // a file, not a directory
    CHECK_FALSE(vfs.mount(""));
}

TEST_CASE("a directory with nothing to preload can still be mounted") {
    Vfs vfs;
    CHECK(vfs.mount(COGS_TEST_NOTES_ONLY_DIR)); // on web the packer leaves it out
}

TEST_CASE("a later mount overrides an earlier one, and a higher priority beats both") {
    SUBCASE("later wins at equal priority") {
        Vfs vfs;
        REQUIRE(vfs.mount(base_dir));
        REQUIRE(vfs.mount(override_dir));
        ReadHandle hello = vfs.read_async("hello.txt");
        ReadHandle base_only = vfs.read_async("data/bytes.bin");
        REQUIRE(pump_until_idle(vfs));
        REQUIRE(hello.poll() == ReadStatus::Done);
        CHECK(text_of(hello) == "hello from override\n");
        REQUIRE(base_only.poll() == ReadStatus::Done); // files the override lacks still show
        CHECK(holds_every_byte_value(base_only));
    }
    SUBCASE("higher priority wins over a later mount") {
        Vfs vfs;
        REQUIRE(vfs.mount(override_dir, 1));
        REQUIRE(vfs.mount(base_dir, 0));
        ReadHandle hello = vfs.read_async("hello"_asset);
        REQUIRE(pump_until_idle(vfs));
        REQUIRE(hello.poll() == ReadStatus::Done);
        CHECK(text_of(hello) == "hello from override\n");
    }
}

TEST_CASE("directories mounted together are searched in their order") {
    Vfs vfs;
    const std::array<std::string, 2> directories = {override_dir, base_dir};
    REQUIRE(vfs.mount_all(directories));
    ReadHandle hello = vfs.read_async("hello.txt");
    ReadHandle base_only = vfs.read_async("data/bytes.bin");
    REQUIRE(pump_until_idle(vfs));
    REQUIRE(hello.poll() == ReadStatus::Done);
    CHECK(text_of(hello) == "hello from override\n");
    REQUIRE(base_only.poll() == ReadStatus::Done);
    CHECK(holds_every_byte_value(base_only));

    const std::array<std::string, 2> one_missing = {base_dir, fixtures + "/missing"};
    CHECK_FALSE(vfs.mount_all(one_missing));
}

TEST_CASE("an id's file in a higher mount hides those of other extensions below it") {
    Vfs vfs;
    REQUIRE(vfs.mount(base_dir));
    REQUIRE(vfs.mount(override_dir)); // has pair.txt, the base pair.json too
    const std::array<std::string_view, 2> json_or_text = {"json", "txt"};
    ReadHandle any = vfs.read_async("pair"_asset);
    ReadHandle either = vfs.read_async("pair"_asset, json_or_text);
    ReadHandle json = vfs.read_async("pair"_asset, "json");
    REQUIRE(pump_until_idle(vfs));
    REQUIRE(any.poll() == ReadStatus::Done);
    CHECK(text_of(any) == "pair override\n");
    REQUIRE(either.poll() == ReadStatus::Done);
    CHECK(text_of(either) == "pair override\n");
    CHECK(vfs.path_of("pair"_asset, json_or_text) == "pair.txt");
    REQUIRE(json.poll() == ReadStatus::Done); // the higher mount has none
    CHECK(text_of(json) == "{\"pair\": true}\n");
}

TEST_CASE("200 concurrent reads all complete") {
    Vfs vfs;
    REQUIRE(vfs.mount(base_dir));
    std::vector<ReadHandle> reads;
    for (int index = 0; index < 200; ++index) {
        reads.push_back(index % 2 == 0 ? vfs.read_async("hello.txt")
                                       : vfs.read_async("data/bytes"_asset));
    }
    CHECK(vfs.pending_count() == 200);
    REQUIRE(pump_until_idle(vfs));

    int done = 0;
    int correct = 0;
    for (std::size_t index = 0; index < reads.size(); ++index) {
        done += reads[index].poll() == ReadStatus::Done ? 1 : 0;
        bool right = index % 2 == 0 ? text_of(reads[index]) == "hello from base\n"
                                    : holds_every_byte_value(reads[index]);
        correct += right ? 1 : 0;
    }
    CHECK(done == 200);
    CHECK(correct == 200);
}

TEST_CASE("destroying the vfs settles every read it started") {
    std::vector<ReadHandle> reads;
    {
        Vfs vfs;
        REQUIRE(vfs.mount(base_dir));
        for (int index = 0; index < 100; ++index) {
            reads.push_back(vfs.read_async("data/bytes.bin"));
        }
    }
    int pending = 0;
    for (const ReadHandle &read : reads) {
        pending += read.poll() == ReadStatus::Pending ? 1 : 0;
        if (read.poll() == ReadStatus::Done) {
            CHECK(holds_every_byte_value(read));
        }
    }
    CHECK(pending == 0);
}

TEST_CASE("file contents count against the assets category") {
    std::uint64_t before = cogs::memory::stats()[cogs::MemCategory::assets].current_bytes;
    {
        Vfs vfs;
        REQUIRE(vfs.mount(base_dir));
        ReadHandle handle = vfs.read_async("data/bytes.bin");
        REQUIRE(pump_until_idle(vfs));
        REQUIRE(handle.poll() == ReadStatus::Done);
        CHECK(cogs::memory::stats()[cogs::MemCategory::assets].current_bytes >= before + 256);
    }
    CHECK(cogs::memory::stats()[cogs::MemCategory::assets].current_bytes == before);
}
