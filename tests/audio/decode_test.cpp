#include "cogs/audio/sound.h"
#include "cogs/core/memory.h"

#include <SDL3/SDL_iostream.h>
#include <SDL3/SDL_stdinc.h>

#include <doctest/doctest.h>

#include <cstdint>
#include <string>
#include <vector>

using cogs::audio::decode_sound;
using cogs::audio::SampleFormat;
using cogs::audio::Sound;

namespace {

// natively the source tree; on web the preloaded copies (tests/CMakeLists.txt)
const std::string project_audio = std::string(COGS_PROJECT_ASSETS_DIR) + "/audio";
const std::string engine_audio = std::string(COGS_ENGINE_ASSETS_DIR) + "/audio";
const std::string fixtures = std::string(COGS_TEST_FIXTURES_DIR) + "/audio";

std::vector<std::uint8_t> read_file(const std::string &path) {
    std::size_t size = 0;
    void *data = SDL_LoadFile(path.c_str(), &size);
    REQUIRE_MESSAGE(data != nullptr, path.c_str());
    const auto *bytes = static_cast<const std::uint8_t *>(data);
    std::vector<std::uint8_t> file(bytes, bytes + size);
    SDL_free(data);
    return file;
}

Sound decode(const std::vector<std::uint8_t> &file) {
    Sound sound;
    std::string error;
    CHECK_MESSAGE(decode_sound(file, sound, error), error.c_str());
    return sound;
}

void check_fails(const char *name, const std::vector<std::uint8_t> &file) {
    INFO(doctest::String(name));
    Sound sound;
    std::string error;
    CHECK_FALSE(decode_sound(file, sound, error));
    CHECK_FALSE(error.empty());
    CHECK(sound.empty());
    CHECK(sound.frame_count() == 0);
}

std::uint64_t audio_bytes() {
    return cogs::memory::stats()
        .categories[static_cast<std::size_t>(cogs::MemCategory::audio)]
        .current_bytes;
}

} // namespace

TEST_CASE("a WAV decodes to its sample count, rate and channels") {
    // tools/assets/gen_test_assets.py: 60 ms of 48 kHz mono 16-bit
    Sound click = decode(read_file(engine_audio + "/click.wav"));
    CHECK(click.format == SampleFormat::S16);
    CHECK(click.channels == 1);
    CHECK(click.sample_rate == 48000);
    CHECK(click.frame_count() == 2880);

    Sound stereo = decode(read_file(fixtures + "/stereo_u8.wav"));
    CHECK(stereo.format == SampleFormat::U8);
    CHECK(stereo.channels == 2);
    CHECK(stereo.sample_rate == 22050);
    REQUIRE(stereo.frame_count() == 100);
    const cogs::Bytes &samples = *stereo.samples;
    CHECK(samples[0] == 0); // interleaved: left ramps up, right down
    CHECK(samples[1] == 255);
    CHECK(samples[198] == 99);
    CHECK(samples[199] == 156);
}

TEST_CASE("an OGG decodes to its sample count, rate and channels") {
    // Kenney's Interface Sounds: the last Ogg page's granule position is 12782
    Sound chime = decode(read_file(project_audio + "/confirmation_001.ogg"));
    CHECK(chime.format == SampleFormat::S16);
    CHECK(chime.channels == 1);
    CHECK(chime.sample_rate == 44100);
    CHECK(chime.frame_count() == 12782);
    bool any_sound = false;
    for (std::uint8_t byte : *chime.samples) {
        any_sound = any_sound || byte != 0;
    }
    CHECK(any_sound);
}

TEST_CASE("a corrupt or unknown file fails to decode without crashing") {
    check_fails("corrupt ogg", read_file(fixtures + "/corrupt.ogg"));
    check_fails("corrupt wav", read_file(fixtures + "/corrupt.wav"));
    check_fails("unknown", {'n', 'o', 't', ' ', 'a', 'u', 'd', 'i', 'o'});
    check_fails("empty", {});
    std::vector<std::uint8_t> half_ogg = read_file(project_audio + "/confirmation_001.ogg");
    half_ogg.resize(half_ogg.size() / 2);
    check_fails("half an ogg", half_ogg);
    std::vector<std::uint8_t> wav_header_only = read_file(engine_audio + "/click.wav");
    wav_header_only.resize(44);
    check_fails("wav header only", wav_header_only);
}

TEST_CASE("decoded samples count as audio memory and are shared by copies") {
    const std::uint64_t baseline = audio_bytes();
    {
        Sound click = decode(read_file(engine_audio + "/click.wav"));
        CHECK(audio_bytes() >= baseline + click.samples->size());
        Sound copy = click;
        CHECK(copy.samples.get() == click.samples.get());
        click = Sound();
        CHECK(copy.frame_count() == 2880);
    }
    CHECK(audio_bytes() == baseline);
}
