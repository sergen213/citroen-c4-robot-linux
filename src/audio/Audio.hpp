#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace c4::audio {

class AudioDeviceError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

struct Clip {
    int sample_rate = 0;
    int channels = 0;
    std::vector<float> samples;
    std::uint64_t frames() const { return channels > 0 ? samples.size() / channels : 0; }
    double seconds() const { return sample_rate > 0 ? static_cast<double>(frames()) / sample_rate : 0; }
};

// Bounded original loose/WRS3 WAV or Ogg/Vorbis, decoded by libsndfile.
std::shared_ptr<const Clip> load_clip(const std::filesystem::path& resource);
// Validate decoded PCM once before retaining a caller-created clip; play only rechecks its shape.
void validate_clip(const Clip& clip);

using Handle = std::uint64_t;
enum class Mode { Device, Offline };
// Native settings mixer groups; the original engine had only master_vol.
enum class Category : std::uint8_t { Effects, Music };
struct State {
    bool playing = false;
    bool loop = false;
    double frame = 0;
    float volume = 0;
    float frequency = 100;
    float balance = 0;
};
// Validation record of one mixer call or natural one-shot end; recording is off by default.
struct Event {
    enum class Kind : std::uint8_t { play, tune, stop, end };
    Kind kind = Kind::play;
    Handle handle = 0;          // play: zero on 32-voice exhaustion
    const Clip* clip = nullptr; // identity only; the caller owns clip lifetime
    std::uint64_t frame = 0;    // source-clock output frames before the event (end: through the last sample)
    State state;                // voice state after the call
    Category category = Category::Effects;
};

class Audio {
public:
    explicit Audio(int output_rate = 48000, Mode mode = Mode::Device);
    ~Audio();
    Audio(const Audio&) = delete;
    Audio& operator=(const Audio&) = delete;

    Mode mode() const;
    int output_rate() const;

    // Acknex snd_play/snd_loop: independent positive handle per voice; zero on 32-voice exhaustion.
    Handle play(std::shared_ptr<const Clip> clip, float volume = 100, float balance = 0, bool loop = false,
                Category category = Category::Effects);
    // Acknex snd_tune: each zero parameter leaves that property unchanged.
    void tune(Handle handle, float volume, float frequency, float balance);
    // Acknex snd_playing on the deterministic source clock: a one-shot ends when the
    // output frames advanced by render (offline) or advance (device) reach its end,
    // never by the device's wall-clock consumption, so gameplay that polls it replays
    // identically windowed and headless. What the device sounds is unchanged.
    bool playing(Handle handle) const;
    // Counts playing voices, including muted voices.
    std::uint32_t active_voices() const;
    State state(Handle handle) const;
    void stop(Handle handle);
    void stop_all();
    // Global 0..100 output gain; zero mutes without pausing voices.
    void set_master_volume(float volume);
    float master_volume() const;
    // Per-group 0..100 gain applied to that group's voices; 100 leaves samples bit-identical.
    void set_category_volume(Category category, float volume);
    float category_volume(Category category) const;

    // Offline mode only: deterministic interleaved stereo output, same mixer as the SDL device;
    // also advances the source clock by the rendered frames.
    void render(std::span<float> stereo);
    // Device mode only: advance the source clock by output frames (the game's per-tick share).
    void advance(std::uint64_t frames);
    // Output frames the source clock has advanced.
    std::uint64_t source_frames() const;
    std::string driver() const;
    std::string device() const;
    std::string error() const;
    std::uint64_t rendered_frames() const;
    // Validation only: record play/tune/stop/end of playing voices until disabled.
    // tune/stop of a handle that is not playing change nothing and are not recorded.
    void record_events(bool enabled);
    // Returns and clears the recorded events in call order.
    std::vector<Event> take_events();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace c4::audio
