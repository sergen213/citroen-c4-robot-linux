#include "Audio.hpp"
#include "Resources.hpp"

#include <SDL3/SDL.h>
#include <sndfile.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <limits>
#include <mutex>
#include <stdexcept>
#include <utility>

namespace c4::audio {
namespace {
constexpr std::uint64_t max_pcm_bytes = 256ULL * 1024 * 1024;
struct Memory {
    std::span<const std::uint8_t> bytes;
    sf_count_t position = 0;
};
sf_count_t length(void* data) { return static_cast<sf_count_t>(static_cast<Memory*>(data)->bytes.size()); }
sf_count_t seek(sf_count_t offset, int origin, void* data) {
    auto& memory = *static_cast<Memory*>(data);
    const sf_count_t end = length(data);
    sf_count_t base = 0;
    if (origin == SEEK_CUR) base = memory.position;
    else if (origin == SEEK_END) base = end;
    else if (origin != SEEK_SET) return -1;
    if (offset < -base || offset > end - base) return -1;
    memory.position = base + offset;
    return memory.position;
}
sf_count_t read(void* destination, sf_count_t count, void* data) {
    auto& memory = *static_cast<Memory*>(data);
    if (count <= 0) return 0;
    const auto size = std::min(count, length(data) - memory.position);
    if (size) std::memcpy(destination, memory.bytes.data() + memory.position, static_cast<std::size_t>(size));
    memory.position += size;
    return size;
}
sf_count_t tell(void* data) { return static_cast<Memory*>(data)->position; }
void range(float value, float low, float high, const char* name) {
    if (!std::isfinite(value) || value < low || value > high)
        throw std::runtime_error(std::string("audio ") + name + " is outside its supported range");
}
void valid_clip(const Clip& clip) {
    if (clip.sample_rate < 1000 || clip.sample_rate > 384000 ||
        (clip.channels != 1 && clip.channels != 2) || clip.samples.empty() ||
        clip.samples.size() % clip.channels || clip.samples.size() > max_pcm_bytes / sizeof(float))
        throw std::runtime_error("invalid mono/stereo audio clip");
}
}

void validate_clip(const Clip& clip) {
    valid_clip(clip);
    for (const float sample : clip.samples)
        if (!std::isfinite(sample)) throw std::runtime_error("non-finite audio sample");
}

std::shared_ptr<const Clip> load_clip(const std::filesystem::path& resource) {
    const auto bytes = assets::read_resource(resource);
    Memory memory{bytes};
    SF_VIRTUAL_IO io{length, seek, read, nullptr, tell};
    SF_INFO info{};
    std::unique_ptr<SNDFILE, decltype(&sf_close)> file(sf_open_virtual(&io, SFM_READ, &info, &memory), sf_close);
    if (!file) throw std::runtime_error(resource.string() + ": audio decode: " + sf_strerror(nullptr));
    const int format = info.format & SF_FORMAT_TYPEMASK;
    if ((format != SF_FORMAT_WAV && format != SF_FORMAT_WAVEX &&
         !(format == SF_FORMAT_OGG && (info.format & SF_FORMAT_SUBMASK) == SF_FORMAT_VORBIS)) ||
        (info.channels != 1 && info.channels != 2) || info.samplerate < 1000 || info.samplerate > 384000 ||
        info.frames <= 0 || static_cast<std::uint64_t>(info.frames) > max_pcm_bytes / sizeof(float) / info.channels)
        throw std::runtime_error(resource.string() + ": unsupported or oversized WAV/Ogg audio");
    auto clip = std::make_shared<Clip>();
    clip->sample_rate = info.samplerate;
    clip->channels = info.channels;
    clip->samples.resize(static_cast<std::size_t>(info.frames) * info.channels);
    const auto frames = sf_readf_float(file.get(), clip->samples.data(), info.frames);
    if (frames != info.frames || sf_error(file.get()) != SF_ERR_NO_ERROR)
        throw std::runtime_error(resource.string() + ": truncated or corrupt audio frames");
    validate_clip(*clip);
    return clip;
}

struct Audio::Impl {
    // state is the deterministic source-clock voice that playing()/state() report; it advances
    // only with the game's ticks (render in offline mode, advance in device mode). The audible
    // cursor follows the device callback's wall clock and never feeds gameplay.
    struct Voice {
        Handle handle = 0;
        std::shared_ptr<const Clip> clip;
        State state;
        Category category = Category::Effects;
        bool audible = false;
        double audible_frame = 0;
    };
    // Acknex voice limit applies to source-clock voices; spare slots let a device-mode
    // voice finish its audible tail after its source clock ended without being cut.
    static constexpr std::size_t source_voices = 32;
    std::array<Voice, source_voices * 2> voices;
    mutable std::mutex mutex;
    Handle next_handle = 1;
    int output_rate;
    Mode mode;
    SDL_AudioStream* stream = nullptr;
    bool initialized = false;
    std::string driver_name;
    std::string device_name;
    std::array<char, 256> failure{};
    std::uint64_t frames = 0; // mixed output frames
    std::uint64_t clock = 0;  // source-clock output frames
    float master = 100;
    std::array<float, 2> category_volume{100, 100};
    bool recording = false;
    std::vector<Event> events;

    Impl(int rate, Mode selected) : output_rate(rate), mode(selected) {}
    ~Impl() {
        if (stream) SDL_DestroyAudioStream(stream);
        if (initialized) SDL_QuitSubSystem(SDL_INIT_AUDIO);
    }
    Voice* find(Handle handle) {
        if (!handle) return nullptr;
        for (auto& voice : voices) if (voice.handle == handle) return &voice;
        return nullptr;
    }
    void note(Event::Kind kind, const Voice& voice, std::uint64_t frame) {
        if (recording) events.push_back({kind, voice.handle, voice.clip.get(), frame, voice.state, voice.category});
    }
    double step(const Voice& voice) const {
        return static_cast<double>(voice.clip->sample_rate) / output_rate * voice.state.frequency / 100.;
    }
    // Source clock: the same per-output-frame cursor arithmetic as mix(), so offline
    // rendering and device-mode ticks end each one-shot on the identical output frame.
    void advance(std::uint64_t count) {
        for (auto& voice : voices) {
            auto& state = voice.state;
            if (!state.playing) continue;
            const auto source_frames = voice.clip->frames();
            const double increment = step(voice);
            for (std::uint64_t frame = 0; frame < count; ++frame) {
                state.frame += increment;
                if (state.frame < source_frames) continue;
                if (state.loop) state.frame = std::fmod(state.frame, static_cast<double>(source_frames));
                else {
                    state.frame = static_cast<double>(source_frames);
                    state.playing = false;
                    note(Event::Kind::end, voice, clock + frame + 1);
                    break;
                }
            }
        }
        clock += count;
    }
    void mix(std::span<float> stereo) {
        std::fill(stereo.begin(), stereo.end(), 0.f);
        const std::size_t count = stereo.size() / 2;
        for (auto& voice : voices) {
            if (!voice.audible) continue;
            const auto& state = voice.state;
            auto& position = voice.audible_frame;
            const auto& clip = *voice.clip;
            const auto source_frames = clip.frames();
            const double step = this->step(voice);
            // x * 1.0f is exact, so a 100% group gain keeps the mixed samples bit-identical.
            const float gain = state.volume / 100.f *
                (category_volume[static_cast<std::size_t>(voice.category)] / 100.f);
            const float left = gain * (state.balance > 0 ? 1 - state.balance / 100.f : 1);
            const float right = gain * (state.balance < 0 ? 1 + state.balance / 100.f : 1);
            for (std::size_t frame = 0; frame < count; ++frame) {
                const auto index = static_cast<std::uint64_t>(position);
                const auto next = index + 1 < source_frames ? index + 1 : (state.loop ? 0 : index);
                const float fraction = static_cast<float>(position - index);
                for (int channel = 0; channel < 2; ++channel) {
                    const int source_channel = clip.channels == 1 ? 0 : channel;
                    const float a = clip.samples[index * clip.channels + source_channel];
                    const float b = clip.samples[next * clip.channels + source_channel];
                    stereo[frame * 2 + channel] += (a + (b - a) * fraction) * (channel ? right : left);
                }
                position += step;
                if (position >= source_frames) {
                    if (state.loop) position = std::fmod(position, static_cast<double>(source_frames));
                    else {
                        position = static_cast<double>(source_frames);
                        voice.audible = false;
                        break;
                    }
                }
            }
        }
        const float master_gain = master / 100.f;
        for (auto& sample : stereo) sample = std::clamp(sample * master_gain, -1.f, 1.f);
        frames += count;
    }
    static void SDLCALL callback(void* data, SDL_AudioStream* destination, int additional, int) {
        auto& self = *static_cast<Impl*>(data);
        std::array<float, 2048> buffer;
        std::lock_guard lock(self.mutex);
        while (additional > 0 && !self.failure[0]) {
            const auto needed_frames = (static_cast<std::size_t>(additional) + 2 * sizeof(float) - 1) / (2 * sizeof(float));
            const auto sample_count = std::min(buffer.size() / 2, needed_frames) * 2;
            self.mix(std::span<float>(buffer.data(), sample_count));
            const auto bytes = static_cast<int>(sample_count * sizeof(float));
            if (!SDL_PutAudioStreamData(destination, buffer.data(), bytes)) {
                SDL_strlcpy(self.failure.data(), SDL_GetError(), self.failure.size());
                for (auto& voice : self.voices) voice.state.playing = voice.audible = false;
                return;
            }
            additional -= bytes;
        }
    }
};

Audio::Audio(int output_rate, Mode mode) : impl_(std::make_unique<Impl>(output_rate, mode)) {
    if (output_rate < 1000 || output_rate > 384000) throw std::runtime_error("invalid audio output sample rate");
    if (mode == Mode::Offline) return;
    if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) throw AudioDeviceError(std::string("audio initialization: ") + SDL_GetError());
    impl_->initialized = true;
    const SDL_AudioSpec spec{SDL_AUDIO_F32, 2, output_rate};
    impl_->stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, Impl::callback, impl_.get());
    if (!impl_->stream) throw AudioDeviceError(std::string("audio output unavailable: ") + SDL_GetError());
    const auto* driver_name = SDL_GetCurrentAudioDriver();
    const auto* device_name = SDL_GetAudioDeviceName(SDL_GetAudioStreamDevice(impl_->stream));
    impl_->driver_name = driver_name ? driver_name : "unknown";
    impl_->device_name = device_name ? device_name : "unknown";
    if (!SDL_ResumeAudioStreamDevice(impl_->stream)) throw AudioDeviceError(std::string("audio output resume: ") + SDL_GetError());
}
Audio::~Audio() = default;
Mode Audio::mode() const { return impl_->mode; }
int Audio::output_rate() const { return impl_->output_rate; }

Handle Audio::play(std::shared_ptr<const Clip> clip, float volume, float balance, bool loop,
                   Category category) {
    if (!clip) throw std::runtime_error("null audio clip");
    valid_clip(*clip);
    range(volume, 0, 100, "volume"); range(balance, -100, 100, "balance");
    std::lock_guard lock(impl_->mutex);
    if (impl_->failure[0]) throw AudioDeviceError(std::string("audio output: ") + impl_->failure.data());
    if (!impl_->next_handle) throw std::runtime_error("audio handle space exhausted");
    const Handle handle = impl_->next_handle++;
    const auto live = std::count_if(impl_->voices.begin(), impl_->voices.end(),
                                    [](const Impl::Voice& voice) { return voice.state.playing; });
    if (static_cast<std::size_t>(live) >= Impl::source_voices) {
        if (impl_->recording)
            impl_->events.push_back({Event::Kind::play, 0, clip.get(), impl_->clock, {false, loop, 0, volume, 100, balance}, category});
        return 0;
    }
    // Prefer a fully silent slot; otherwise cut the first device-mode tail.
    auto found = std::find_if(impl_->voices.begin(), impl_->voices.end(),
                              [](const Impl::Voice& voice) { return !voice.state.playing && !voice.audible; });
    if (found == impl_->voices.end())
        found = std::find_if(impl_->voices.begin(), impl_->voices.end(),
                             [](const Impl::Voice& voice) { return !voice.state.playing; });
    auto* slot = &*found;
    slot->handle = handle;
    slot->clip = std::move(clip);
    slot->state = {true, loop, 0, volume, 100, balance};
    slot->category = category;
    slot->audible = true;
    slot->audible_frame = 0;
    impl_->note(Event::Kind::play, *slot, impl_->clock);
    return handle;
}
void Audio::tune(Handle handle, float volume, float frequency, float balance) {
    range(volume, 0, 100, "volume"); range(balance, -100, 100, "balance");
    if (frequency != 0) range(frequency, 10, 1000, "frequency");
    std::lock_guard lock(impl_->mutex);
    auto* voice = impl_->find(handle);
    if (!voice || !voice->state.playing) return;
    if (volume) voice->state.volume = volume;
    if (frequency) voice->state.frequency = frequency;
    if (balance) voice->state.balance = balance;
    impl_->note(Event::Kind::tune, *voice, impl_->clock);
}
bool Audio::playing(Handle handle) const { return state(handle).playing; }
std::uint32_t Audio::active_voices() const {
    std::lock_guard lock(impl_->mutex);
    std::uint32_t count = 0;
    for (const auto& voice : impl_->voices)
        if (voice.state.playing) ++count;
    return count;
}
State Audio::state(Handle handle) const {
    std::lock_guard lock(impl_->mutex);
    const auto* voice = impl_->find(handle);
    return voice ? voice->state : State{};
}
void Audio::stop(Handle handle) {
    std::lock_guard lock(impl_->mutex);
    auto* voice = impl_->find(handle);
    if (!voice || !voice->state.playing) return;
    voice->state.playing = voice->audible = false;
    impl_->note(Event::Kind::stop, *voice, impl_->clock);
}
void Audio::stop_all() {
    std::lock_guard lock(impl_->mutex);
    for (auto& voice : impl_->voices) {
        if (!voice.state.playing) {
            voice.audible = false; // ended source voices still sounding their device tail
            continue;
        }
        voice.state.playing = voice.audible = false;
        impl_->note(Event::Kind::stop, voice, impl_->clock);
    }
}
void Audio::set_master_volume(float volume) {
    range(volume, 0, 100, "master volume");
    std::lock_guard lock(impl_->mutex);
    impl_->master = volume;
}
float Audio::master_volume() const {
    std::lock_guard lock(impl_->mutex);
    return impl_->master;
}
void Audio::set_category_volume(Category category, float volume) {
    range(volume, 0, 100, "category volume");
    std::lock_guard lock(impl_->mutex);
    impl_->category_volume.at(static_cast<std::size_t>(category)) = volume;
}
float Audio::category_volume(Category category) const {
    std::lock_guard lock(impl_->mutex);
    return impl_->category_volume.at(static_cast<std::size_t>(category));
}
void Audio::render(std::span<float> stereo) {
    if (impl_->mode != Mode::Offline) throw std::runtime_error("manual audio render requires offline mode");
    if (stereo.size() % 2) throw std::runtime_error("audio output requires complete stereo frames");
    std::lock_guard lock(impl_->mutex);
    impl_->mix(stereo);
    impl_->advance(stereo.size() / 2);
}
void Audio::advance(std::uint64_t frames) {
    if (impl_->mode != Mode::Device) throw std::runtime_error("offline audio advances its source clock in render");
    std::lock_guard lock(impl_->mutex);
    impl_->advance(frames);
}
std::uint64_t Audio::source_frames() const {
    std::lock_guard lock(impl_->mutex);
    return impl_->clock;
}
std::string Audio::driver() const { return impl_->driver_name; }
std::string Audio::device() const { return impl_->device_name; }
std::string Audio::error() const {
    std::lock_guard lock(impl_->mutex);
    return impl_->failure.data();
}
std::uint64_t Audio::rendered_frames() const {
    std::lock_guard lock(impl_->mutex);
    return impl_->frames;
}
void Audio::record_events(bool enabled) {
    std::lock_guard lock(impl_->mutex);
    impl_->recording = enabled;
}
std::vector<Event> Audio::take_events() {
    std::lock_guard lock(impl_->mutex);
    return std::exchange(impl_->events, {});
}
} // namespace c4::audio
