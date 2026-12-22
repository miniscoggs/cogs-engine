#pragma once

#include "cogs/audio/sound.h"
#include "cogs/core/handle.h"
#include "cogs/core/memory.h"
#include "cogs/core/slot_map.h"

#include <cstddef>
#include <cstdint>
#include <memory>

struct SDL_AudioStream;

namespace cogs::audio {

struct VoiceTag;
// One playing sound. Stale once the sound ends and pump() releases it, or after stop().
using VoiceHandle = Handle<VoiceTag>;

// The default playback device and the sounds playing on it, each on its own SDL_AudioStream.
// Main thread only. Without init(), or when it failed, play() returns null handles.
class Audio {
  public:
    Audio() = default;
    ~Audio(); // shutdown()
    Audio(const Audio &) = delete;
    Audio &operator=(const Audio &) = delete;

    // Opens the default playback device on SDL's audio driver (SDL_AUDIO_DRIVER picks one, eg
    // `dummy` in tests). False logs once.
    bool init();
    // Stops every voice and closes the device; init() may be called again.
    void shutdown();
    bool is_open() const { return device_ != 0; }
    const char *driver_name() const; // "" when closed

    // Scales every voice, playing or to come: 0 is silent, 1 (the most) as each was played. Kept
    // while closed, for the next init().
    void set_master_volume(float volume);
    float master_volume() const; // the open device's own, else the one it will open with

    // Starts `sound` at `volume` (1 = as decoded). Null when closed, the sound is empty or SDL
    // refused, which logs.
    VoiceHandle play(const Sound &sound, float volume = 1.0f);
    bool stop(VoiceHandle voice);             // false when already stale
    bool is_playing(VoiceHandle voice) const; // true until stop() or the pump() after it ends
    std::size_t voice_count() const { return voices_.size(); }

    // Releases the voices whose sound has finished. Call once a frame.
    void pump();

  private:
    struct Voice {
        SDL_AudioStream *stream = nullptr;
        std::shared_ptr<const Bytes> samples; // the stream reads them in place
    };

    void release(VoiceHandle voice);

    std::uint32_t device_ = 0; // SDL_AudioDeviceID
    float master_volume_ = 1.0f;
    SlotMap<Voice, VoiceTag> voices_{memory::allocator(MemCategory::audio)};
};

} // namespace cogs::audio
