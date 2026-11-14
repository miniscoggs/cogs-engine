#include "cogs/audio/sound.h"

#include <SDL3/SDL_audio.h>
#include <SDL3/SDL_iostream.h>

#define STB_VORBIS_HEADER_ONLY
#include <stb_vorbis.c>

#include <array>
#include <climits>
#include <cstring>
#include <new>
#include <string_view>
#include <utility>

namespace cogs::audio {

namespace {

bool starts_with(std::span<const std::uint8_t> file, std::size_t offset, std::string_view magic) {
    return file.size() >= offset + magic.size() &&
           std::memcmp(file.data() + offset, magic.data(), magic.size()) == 0;
}

bool sample_format_from_sdl(SDL_AudioFormat sdl_format, SampleFormat &format) {
    switch (sdl_format) {
    case SDL_AUDIO_U8:
        format = SampleFormat::U8;
        return true;
    case SDL_AUDIO_S16:
        format = SampleFormat::S16;
        return true;
    case SDL_AUDIO_S32:
        format = SampleFormat::S32;
        return true;
    case SDL_AUDIO_F32:
        format = SampleFormat::F32;
        return true;
    default:
        return false;
    }
}

std::shared_ptr<Bytes> make_samples() {
    StdAllocator<Bytes> allocator(MemCategory::audio);
    return std::allocate_shared<Bytes>(allocator, StdAllocator<std::uint8_t>(MemCategory::audio));
}

// a voice hands the whole buffer to SDL, which takes an int length
bool fits_one_stream(std::size_t byte_count, std::string &error) {
    if (byte_count > static_cast<std::size_t>(INT_MAX)) {
        error = "the decoded sound is too large to play";
        return false;
    }
    return true;
}

bool decode_wav(std::span<const std::uint8_t> file, Sound &sound, std::string &error) {
    SDL_IOStream *stream = SDL_IOFromConstMem(file.data(), file.size());
    SDL_AudioSpec spec{};
    Uint8 *buffer = nullptr;
    Uint32 length = 0;
    if (stream == nullptr || !SDL_LoadWAV_IO(stream, true, &spec, &buffer, &length)) {
        error = std::string("cannot decode the WAV: ") + SDL_GetError();
        return false;
    }
    SampleFormat format = SampleFormat::S16;
    std::shared_ptr<Bytes> samples;
    if (!sample_format_from_sdl(spec.format, format)) {
        error = "the WAV's sample format is not supported";
    } else if (length == 0) {
        error = "the WAV holds no samples";
    } else if (fits_one_stream(length, error)) {
        try {
            samples = make_samples();
            samples->assign(buffer, buffer + length);
        } catch (const std::bad_alloc &) {
            error = "out of memory decoding the WAV";
            samples.reset();
        }
    }
    SDL_free(buffer);
    if (samples == nullptr) {
        return false;
    }
    sound.format = format;
    sound.channels = static_cast<std::uint32_t>(spec.channels);
    sound.sample_rate = static_cast<std::uint32_t>(spec.freq);
    sound.samples = std::move(samples);
    return true;
}

// whether the last Ogg page carries the end-of-stream flag, as a whole stream's does; stb_vorbis
// decodes a file cut short without complaint
bool has_end_of_stream_page(std::span<const std::uint8_t> file) {
    constexpr std::size_t header_type_offset = 5;
    constexpr std::uint8_t end_of_stream_flag = 0x04;
    for (std::size_t offset = file.size(); offset-- > 0;) {
        if (starts_with(file, offset, "OggS")) {
            return offset + header_type_offset < file.size() &&
                   (file[offset + header_type_offset] & end_of_stream_flag) != 0;
        }
    }
    return false;
}

bool decode_ogg(std::span<const std::uint8_t> file, Sound &sound, std::string &error) {
    if (file.size() > static_cast<std::size_t>(INT_MAX)) {
        error = "the file is too large to decode";
        return false;
    }
    if (!has_end_of_stream_page(file)) {
        error = "the OGG is cut short: it has no end-of-stream page";
        return false;
    }
    int vorbis_error = 0;
    stb_vorbis *vorbis =
        stb_vorbis_open_memory(file.data(), static_cast<int>(file.size()), &vorbis_error, nullptr);
    if (vorbis == nullptr) {
        error = "cannot decode the OGG: stb_vorbis error " + std::to_string(vorbis_error);
        return false;
    }
    const stb_vorbis_info info = stb_vorbis_get_info(vorbis);
    // from the last page's granule position, so a stream corrupt inside decodes fewer frames
    const unsigned int expected_frames = stb_vorbis_stream_length_in_samples(vorbis);
    const auto channels = static_cast<std::size_t>(info.channels);
    std::shared_ptr<Bytes> samples;
    try {
        samples = make_samples();
        samples->reserve(static_cast<std::size_t>(expected_frames) * channels * sizeof(short));
        std::array<short, 4096> chunk;
        for (;;) {
            const int frames = stb_vorbis_get_samples_short_interleaved(
                vorbis, info.channels, chunk.data(), static_cast<int>(chunk.size()));
            if (frames <= 0) {
                break;
            }
            const auto *bytes = reinterpret_cast<const std::uint8_t *>(chunk.data());
            samples->insert(samples->end(), bytes,
                            bytes + static_cast<std::size_t>(frames) * channels * sizeof(short));
        }
    } catch (const std::bad_alloc &) {
        error = "out of memory decoding the OGG";
        samples.reset();
    }
    stb_vorbis_close(vorbis);
    if (samples == nullptr) {
        return false;
    }
    const std::size_t frames = samples->size() / (channels * sizeof(short));
    if (frames == 0 || frames < expected_frames) {
        error = "the OGG's audio is corrupt";
        return false;
    }
    if (!fits_one_stream(samples->size(), error)) {
        return false;
    }
    sound.format = SampleFormat::S16;
    sound.channels = static_cast<std::uint32_t>(info.channels);
    sound.sample_rate = info.sample_rate;
    sound.samples = std::move(samples);
    return true;
}

} // namespace

std::uint32_t bytes_per_sample(SampleFormat format) {
    switch (format) {
    case SampleFormat::U8:
        return 1;
    case SampleFormat::S16:
        return 2;
    case SampleFormat::S32:
    case SampleFormat::F32:
        break;
    }
    return 4;
}

std::uint64_t Sound::frame_count() const {
    const std::uint64_t frame_bytes =
        static_cast<std::uint64_t>(channels) * bytes_per_sample(format);
    return empty() || frame_bytes == 0 ? 0 : samples->size() / frame_bytes;
}

bool decode_sound(std::span<const std::uint8_t> file, Sound &sound, std::string &error) {
    sound = Sound();
    if (starts_with(file, 0, "RIFF") && starts_with(file, 8, "WAVE")) {
        return decode_wav(file, sound, error);
    }
    if (starts_with(file, 0, "OggS")) {
        return decode_ogg(file, sound, error);
    }
    error = "not a WAV or Ogg Vorbis file";
    return false;
}

} // namespace cogs::audio
