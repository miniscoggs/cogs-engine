#include "cogs/audio/audio.h"
#include "cogs/core/memory.h"

#include <SDL3/SDL_hints.h>
#include <SDL3/SDL_iostream.h>
#include <SDL3/SDL_stdinc.h>
#include <SDL3/SDL_timer.h>

#include <doctest/doctest.h>

#include <cstdint>
#include <string>

using cogs::audio::Audio;
using cogs::audio::Sound;
using cogs::audio::VoiceHandle;

namespace {

constexpr std::uint64_t voice_end_timeout_ms = 5000; // click.wav is 60 ms of audio

// SDL's silent driver, which still pulls samples in real time, so voices end as they would
// through speakers
void use_dummy_driver() { REQUIRE(SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "dummy")); }

Sound load_click() {
    const std::string path = std::string(COGS_PROJECT_ASSETS_DIR) + "/audio/click.wav";
    std::size_t size = 0;
    void *data = SDL_LoadFile(path.c_str(), &size);
    REQUIRE(data != nullptr);
    Sound sound;
    std::string error;
    const bool decoded =
        cogs::audio::decode_sound({static_cast<const std::uint8_t *>(data), size}, sound, error);
    SDL_free(data);
    REQUIRE_MESSAGE(decoded, error.c_str());
    return sound;
}

// pumps until the voice is released; false if it outlived the timeout
bool pump_until_released(Audio &audio, VoiceHandle voice) {
    const std::uint64_t start = SDL_GetTicks();
    while (audio.is_playing(voice) && SDL_GetTicks() - start < voice_end_timeout_ms) {
        SDL_Delay(5);
        audio.pump();
    }
    return !audio.is_playing(voice);
}

std::uint64_t audio_bytes() {
    return cogs::memory::stats()
        .categories[static_cast<std::size_t>(cogs::MemCategory::audio)]
        .current_bytes;
}

} // namespace

TEST_CASE("play returns a live voice that ends and is released by pump") {
    use_dummy_driver();
    Audio audio;
    REQUIRE(audio.init());
    CHECK(doctest::String(audio.driver_name()) == "dummy");
    VoiceHandle voice = audio.play(load_click(), 0.5f);
    REQUIRE_FALSE(voice.is_null());
    CHECK(audio.is_playing(voice));
    CHECK(audio.voice_count() == 1);
    CHECK(pump_until_released(audio, voice));
    CHECK(audio.voice_count() == 0);
    CHECK_FALSE(audio.stop(voice));
}

TEST_CASE("stop invalidates the voice at once") {
    use_dummy_driver();
    Audio audio;
    REQUIRE(audio.init());
    Sound click = load_click();
    VoiceHandle first = audio.play(click);
    VoiceHandle second = audio.play(click);
    REQUIRE(audio.voice_count() == 2);
    CHECK(audio.stop(first));
    CHECK_FALSE(audio.is_playing(first));
    CHECK(audio.is_playing(second));
    CHECK_FALSE(audio.stop(first));
    CHECK(audio.voice_count() == 1);
    VoiceHandle third = audio.play(click); // reuses the first's slot
    CHECK(third != first);
    CHECK_FALSE(audio.is_playing(first));
    audio.shutdown();
    CHECK(audio.voice_count() == 0);
    CHECK_FALSE(audio.is_playing(second));
}

TEST_CASE("the master volume reaches the device, and is kept while it is closed") {
    use_dummy_driver();
    Audio audio;
    CHECK(audio.master_volume() == 1.0f);
    audio.set_master_volume(0.25f);
    REQUIRE(audio.init());
    CHECK(audio.master_volume() == 0.25f); // read back from SDL while open
    CHECK(audio.is_playing(audio.play(load_click())));
    audio.set_master_volume(0.5f);
    CHECK(audio.master_volume() == 0.5f);
    audio.set_master_volume(2.0f);
    CHECK(audio.master_volume() == 1.0f);
    audio.set_master_volume(-1.0f);
    CHECK(audio.master_volume() == 0.0f);
    audio.shutdown();
    CHECK(audio.master_volume() == 0.0f);
}

TEST_CASE("audio memory returns to its baseline once a voice is released") {
    use_dummy_driver();
    Audio audio;
    REQUIRE(audio.init());
    // the voice pool keeps its storage, so grow it before the baseline
    CHECK(audio.stop(audio.play(load_click())));
    const std::uint64_t baseline = audio_bytes();
    VoiceHandle voice = audio.play(load_click()); // the voice alone holds the samples
    REQUIRE_FALSE(voice.is_null());
    CHECK(audio_bytes() > baseline);
    CHECK(pump_until_released(audio, voice));
    CHECK(audio_bytes() == baseline);
}

TEST_CASE("a closed device or an empty sound plays nothing") {
    Audio closed;
    CHECK_FALSE(closed.is_open());
    CHECK(doctest::String(closed.driver_name()) == "");
    CHECK(closed.play(load_click()).is_null());

    use_dummy_driver();
    Audio audio;
    REQUIRE(audio.init());
    CHECK(audio.play(Sound()).is_null());
    CHECK(audio.voice_count() == 0);
    audio.shutdown();
    CHECK_FALSE(audio.is_open());
    CHECK(audio.init()); // and opens again
}
