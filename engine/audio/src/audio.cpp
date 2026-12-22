#include "cogs/audio/audio.h"

#include <SDL3/SDL.h>

#include <algorithm>

namespace cogs::audio {

namespace {

SDL_AudioFormat sdl_format(SampleFormat format) {
    switch (format) {
    case SampleFormat::U8:
        return SDL_AUDIO_U8;
    case SampleFormat::S16:
        return SDL_AUDIO_S16;
    case SampleFormat::S32:
        return SDL_AUDIO_S32;
    case SampleFormat::F32:
        break;
    }
    return SDL_AUDIO_F32;
}

} // namespace

Audio::~Audio() { shutdown(); }

bool Audio::init() {
    if (is_open()) {
        return true;
    }
    if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) {
        SDL_Log("cogs: audio: cannot start SDL audio: %s", SDL_GetError());
        return false;
    }
    device_ = SDL_OpenAudioDevice(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, nullptr);
    if (device_ == 0) {
        SDL_Log("cogs: audio: cannot open the playback device: %s", SDL_GetError());
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
        return false;
    }
    set_master_volume(master_volume_);
    return true;
}

void Audio::shutdown() {
    while (voices_.size() > 0) {
        release(voices_.handle_at(voices_.size() - 1));
    }
    if (is_open()) {
        SDL_CloseAudioDevice(device_);
        device_ = 0;
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
    }
}

const char *Audio::driver_name() const {
    const char *name = is_open() ? SDL_GetCurrentAudioDriver() : nullptr;
    return name != nullptr ? name : "";
}

void Audio::set_master_volume(float volume) {
    master_volume_ = volume > 0.0f ? std::min(volume, 1.0f) : 0.0f; // NaN is silent too
    if (is_open() && !SDL_SetAudioDeviceGain(device_, master_volume_)) {
        SDL_Log("cogs: audio: cannot set the volume: %s", SDL_GetError());
    }
}

float Audio::master_volume() const {
    return is_open() ? SDL_GetAudioDeviceGain(device_) : master_volume_;
}

VoiceHandle Audio::play(const Sound &sound, float volume) {
    if (!is_open() || sound.empty()) {
        return {};
    }
    const SDL_AudioSpec spec = {sdl_format(sound.format), static_cast<int>(sound.channels),
                                static_cast<int>(sound.sample_rate)};
    SDL_AudioStream *stream = SDL_CreateAudioStream(&spec, nullptr);
    // bound first, as binding gives the stream its output format; flushed, so the last frames
    // come out without waiting for more data
    const bool started =
        stream != nullptr && SDL_SetAudioStreamGain(stream, volume) &&
        SDL_BindAudioStream(device_, stream) &&
        SDL_PutAudioStreamDataNoCopy(stream, sound.samples->data(),
                                     static_cast<int>(sound.samples->size()), nullptr, nullptr) &&
        SDL_FlushAudioStream(stream);
    if (!started) {
        SDL_Log("cogs: audio: cannot play a sound: %s", SDL_GetError());
        SDL_DestroyAudioStream(stream);
        return {};
    }
    return voices_.emplace(Voice{stream, sound.samples});
}

bool Audio::stop(VoiceHandle voice) {
    if (!voices_.contains(voice)) {
        return false;
    }
    release(voice);
    return true;
}

bool Audio::is_playing(VoiceHandle voice) const { return voices_.contains(voice); }

void Audio::pump() {
    // backwards, as erasing moves the last voice into the gap
    for (std::size_t index = voices_.size(); index-- > 0;) {
        if (SDL_GetAudioStreamAvailable(voices_.begin()[index].stream) <= 0) {
            release(voices_.handle_at(index));
        }
    }
}

void Audio::release(VoiceHandle voice) {
    SDL_DestroyAudioStream(voices_.get(voice)->stream); // first: it reads the samples in place
    voices_.erase(voice);
}

} // namespace cogs::audio
