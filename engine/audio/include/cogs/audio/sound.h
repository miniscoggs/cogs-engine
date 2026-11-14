#pragma once

#include "cogs/core/memory.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>

namespace cogs::audio {

// The sample types a Sound can hold, in the host's byte order (little-endian on every target).
enum class SampleFormat : std::uint8_t { U8, S16, S32, F32 };

std::uint32_t bytes_per_sample(SampleFormat format);

// Decoded PCM in memory, interleaved by channel and counted against the audio memory category.
// Copies share the samples, as do the voices playing it, so a sound unloaded mid-play keeps
// sounding until its voices end.
struct Sound {
    SampleFormat format = SampleFormat::S16;
    std::uint32_t channels = 0;
    std::uint32_t sample_rate = 0; // frames per second
    std::shared_ptr<const Bytes> samples;

    bool empty() const { return samples == nullptr || samples->empty(); }
    std::uint64_t frame_count() const;
};

// A WAV (through SDL_LoadWAV_IO) or an Ogg Vorbis file (through stb_vorbis), told apart by its
// first bytes. Any thread. False sets `error` and leaves `sound` empty.
bool decode_sound(std::span<const std::uint8_t> file, Sound &sound, std::string &error);

} // namespace cogs::audio
