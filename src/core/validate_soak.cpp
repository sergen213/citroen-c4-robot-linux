// --soak: one long headless session of race restarts and menu round trips on
// the real original assets. After every cycle it samples process memory,
// descriptors, threads and the live object counts a leak would grow, then
// reports per-cycle growth. Private XDG dirs; ghost saving off.
#include "core/headless.hpp"

#include "core/game_session.hpp"
#include "core/private_xdg.hpp"
#include "core/source_clock.hpp"
#include "game/effects/EffectFrame.hpp"

#include <algorithm>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <system_error>
#include <vector>

#if defined(__SANITIZE_ADDRESS__)
#define C4_SOAK_ASAN 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define C4_SOAK_ASAN 1
#endif
#endif
#ifndef C4_SOAK_ASAN
#include <malloc.h>
#endif

namespace c4 {
namespace {
using game::GamePhase;
using game::InputSnapshot;
using game::UiCommand;

// Growth limit for the fitted RSS slope over the second half of each cycle kind.
constexpr double rss_slope_limit_kib = 64.0;
// A voice/particle trend above this per cycle means something outlives its cycle.
constexpr double voice_slope_limit = 0.25;
constexpr int race_wait_limit = 3000;

struct Sample {
    const char* kind{};
    int cycle{};
    bool transitions_ok{};
    std::uint64_t source_frame{};
    long rss_kib{}, heap_kib{-1};
    int fds{}, threads{};
    std::size_t entities{}, bodies{}, instances{}, visuals{}, gpu_textures{}, ui_images{}, frame_instances{};
    std::uint32_t voices{}, particles{};
    std::uint64_t particle_allocation_failures{};
    int sounds_started{};
};

struct ProcessStats {
    long rss_kib{};
    int threads{};
};

ProcessStats process_stats() {
    std::ifstream status("/proc/self/status");
    ProcessStats stats;
    for (std::string line; std::getline(status, line);) {
        if (line.starts_with("VmRSS:")) stats.rss_kib = std::stol(line.substr(6));
        else if (line.starts_with("Threads:")) stats.threads = std::stoi(line.substr(8));
    }
    if (!stats.rss_kib || !stats.threads) throw std::runtime_error("cannot read /proc/self/status");
    return stats;
}

int open_descriptors() {
    int count = 0;
    for ([[maybe_unused]] const auto& entry : std::filesystem::directory_iterator("/proc/self/fd")) ++count;
    return count - 1; // the iterator's own descriptor
}

long heap_in_use_kib() {
#ifdef C4_SOAK_ASAN
    return -1; // ASan replaces malloc; glibc arena statistics do not describe it
#else
    return static_cast<long>(mallinfo2().uordblks / 1024);
#endif
}

InputSnapshot up() { InputSnapshot input; input.key_cuu = true; return input; }

class Soak {
public:
    Soak(const Settings& settings, const assets::GpuImageRuntimeContext& context)
        : session_(settings, context, options()), width_(settings.width), height_(settings.height) {
        session_.set_viewport(settings.width, settings.height, settings.fullscreen);
        session_.observe_sounds([this](std::string_view) { ++sounds_; });
    }
    Soak(const Soak&) = delete;
    Soak& operator=(const Soak&) = delete;
    ~Soak() { session_.observe_sounds({}); }

    GamePhase phase() const { return session_.state().phase; }
    void tick(InputSnapshot input = {}) {
        session_.update(input, {}, clock_.next_tick_seconds());
        clock_.advance();
    }
    void command(UiCommand command) {
        InputSnapshot input;
        input.ui_command = command;
        tick(input);
    }
    void press_esc() {
        InputSnapshot input;
        input.key_esc = input.key_esc_pressed = true;
        tick(input);
        tick();
    }
    bool until_race() {
        for (int n = 0; phase() != GamePhase::race && n < race_wait_limit; ++n) tick(up());
        return phase() == GamePhase::race;
    }
    // Drive, transform to the robot, walk, return to the car, drive on.
    void drive() {
        for (int n = 0; n < 32; ++n) tick(up());
        InputSnapshot c = up();
        c.key_c = true;
        tick(c);
        for (int n = 0; n < 48; ++n) tick(up());
        InputSnapshot d = up();
        d.key_d = true;
        tick(d);
        for (int n = 0; n < 48; ++n) tick(up());
    }
    Sample sample(const char* kind, int cycle, bool transitions_ok) {
        const auto process = process_stats();
        const auto frame = session_.frame(width_, height_);
        Sample s;
        s.kind = kind;
        s.cycle = cycle;
        s.transitions_ok = transitions_ok;
        s.source_frame = session_.source_frames();
        s.rss_kib = process.rss_kib;
        s.heap_kib = heap_in_use_kib();
        s.fds = open_descriptors();
        s.threads = process.threads;
        s.entities = session_.scene().world->entities.size();
        s.bodies = session_.physics().size();
        s.instances = session_.scene().instances.size();
        s.visuals = session_.visuals().size();
        s.gpu_textures = session_.scene().gpu_textures.size();
        s.ui_images = session_.ui().frame().images.size();
        s.frame_instances = frame.instances.size();
        s.voices = session_.audio().active_voices();
        if (frame.effects) {
            s.particles = frame.effects->counts.active;
            s.particle_allocation_failures = frame.effects->counts.allocation_failures;
        }
        s.sounds_started = sounds_;
        sounds_ = 0;
        return s;
    }
    std::string audio_error() { return session_.audio().error(); }

private:
    static GameSessionOptions options() {
        GameSessionOptions result;
        result.offline_audio = true;
        result.persist_ghosts = false;
        return result;
    }
    GameSession session_;
    SourceClock clock_{0};
    int width_{}, height_{};
    int sounds_{};
};

// Least-squares slope (units per cycle) of one field over the second half of one kind's cycles.
template<class T>
double second_half_slope(const std::vector<const Sample*>& cycles, T Sample::* field) {
    const std::size_t first = cycles.size() / 2;
    const std::size_t n = cycles.size() - first;
    if (n < 2) return 0;
    double mean_x = 0, mean_y = 0;
    for (std::size_t i = first; i < cycles.size(); ++i) {
        mean_x += cycles[i]->cycle;
        mean_y += static_cast<double>(cycles[i]->*field);
    }
    mean_x /= n;
    mean_y /= n;
    double num = 0, den = 0;
    for (std::size_t i = first; i < cycles.size(); ++i) {
        num += (cycles[i]->cycle - mean_x) * (static_cast<double>(cycles[i]->*field) - mean_y);
        den += (cycles[i]->cycle - mean_x) * (cycles[i]->cycle - mean_x);
    }
    return den > 0 ? num / den : 0;
}

struct KindSummary {
    std::string json;
    bool passed{};
};

// Every structural count must stay exactly at its first-cycle value; RSS may
// settle early but must not keep climbing. Playing voices and particles vary
// with the moment sampled, but a voice or particle that outlives its cycle
// shows as a rising trend.
KindSummary summarize(const char* kind, const std::vector<Sample>& samples) {
    std::vector<const Sample*> cycles;
    for (const auto& s : samples) if (std::string_view(s.kind) == kind) cycles.push_back(&s);
    if (cycles.empty()) return {"{\"cycles\":0}", true};
    const Sample& a = *cycles.front();
    std::vector<std::string> changed;
    bool transitions = true;
    std::uint32_t max_voices = 0, max_particles = 0;
    std::uint64_t allocation_failures = 0;
    for (const auto* s : cycles) {
        transitions = transitions && s->transitions_ok;
        max_voices = std::max(max_voices, s->voices);
        max_particles = std::max(max_particles, s->particles);
        allocation_failures = std::max(allocation_failures, s->particle_allocation_failures);
        const auto check = [&](const char* name, auto Sample::* field) {
            if (s->*field != a.*field && std::find(changed.begin(), changed.end(), name) == changed.end())
                changed.emplace_back(name);
        };
        check("entities", &Sample::entities);
        check("bodies", &Sample::bodies);
        check("instances", &Sample::instances);
        check("visuals", &Sample::visuals);
        check("gpu_textures", &Sample::gpu_textures);
        check("ui_images", &Sample::ui_images);
        check("fds", &Sample::fds);
        check("threads", &Sample::threads);
    }
    const Sample& z = *cycles.back();
    const double slope = second_half_slope(cycles, &Sample::rss_kib);
    const double voice_slope = second_half_slope(cycles, &Sample::voices);
    const double particle_slope = second_half_slope(cycles, &Sample::particles);
    if (voice_slope > voice_slope_limit) changed.emplace_back("active_voices");
    if (particle_slope > voice_slope_limit) changed.emplace_back("active_particles");
    const double total_growth = static_cast<double>(z.rss_kib - a.rss_kib);
    const bool passed = transitions && changed.empty() && slope <= rss_slope_limit_kib && allocation_failures == 0;
    std::string json = "{\"cycles\":" + std::to_string(cycles.size()) + ",\"transitions_ok\":" +
                       (transitions ? "true" : "false") + ",\"rss_first_kib\":" + std::to_string(a.rss_kib) +
                       ",\"rss_last_kib\":" + std::to_string(z.rss_kib) + ",\"rss_growth_per_cycle_kib\":" +
                       std::to_string(cycles.size() > 1 ? total_growth / static_cast<double>(cycles.size() - 1) : 0.0) +
                       ",\"rss_second_half_slope_kib_per_cycle\":" + std::to_string(slope) +
                       ",\"rss_slope_limit_kib\":" + std::to_string(rss_slope_limit_kib) +
                       ",\"heap_first_kib\":" + std::to_string(a.heap_kib) +
                       ",\"heap_last_kib\":" + std::to_string(z.heap_kib) +
                       ",\"active_voices_first\":" + std::to_string(a.voices) +
                       ",\"active_voices_last\":" + std::to_string(z.voices) +
                       ",\"active_voices_second_half_slope_per_cycle\":" + std::to_string(voice_slope) +
                       ",\"max_active_voices\":" + std::to_string(max_voices) +
                       ",\"max_active_particles\":" + std::to_string(max_particles) +
                       ",\"particle_allocation_failures\":" + std::to_string(allocation_failures) +
                       ",\"changed_counts\":[";
    for (std::size_t i = 0; i < changed.size(); ++i) json += (i ? ",\"" : "\"") + changed[i] + '"';
    json += "],\"passed\":";
    json += passed ? "true" : "false";
    json += '}';
    return {json, passed};
}

std::string sample_json(const Sample& s) {
    return "{\"kind\":\"" + std::string(s.kind) + "\",\"cycle\":" + std::to_string(s.cycle) +
           ",\"transitions_ok\":" + (s.transitions_ok ? "true" : "false") +
           ",\"source_frame\":" + std::to_string(s.source_frame) + ",\"rss_kib\":" + std::to_string(s.rss_kib) +
           ",\"heap_kib\":" + std::to_string(s.heap_kib) + ",\"fds\":" + std::to_string(s.fds) +
           ",\"threads\":" + std::to_string(s.threads) + ",\"entities\":" + std::to_string(s.entities) +
           ",\"bodies\":" + std::to_string(s.bodies) + ",\"instances\":" + std::to_string(s.instances) +
           ",\"visuals\":" + std::to_string(s.visuals) + ",\"gpu_textures\":" + std::to_string(s.gpu_textures) +
           ",\"ui_images\":" + std::to_string(s.ui_images) + ",\"frame_instances\":" + std::to_string(s.frame_instances) +
           ",\"active_voices\":" + std::to_string(s.voices) + ",\"active_particles\":" + std::to_string(s.particles) +
           ",\"sounds_started\":" + std::to_string(s.sounds_started) + '}';
}
} // namespace

int run_soak(const Settings& base) {
    PrivateXdg xdg("citroen-soak");
    Settings settings = base;
    const auto context = headless_gpu_context();
    std::vector<Sample> samples;
    samples.reserve(static_cast<std::size_t>(settings.soak_restarts + settings.soak_menu_cycles) + 1);
    {
        Soak soak(settings, context);
        soak.command(UiCommand::play);
        bool ok = soak.until_race();
        soak.drive();
        samples.push_back(soak.sample("start", 0, ok));
        for (int cycle = 1; cycle <= settings.soak_restarts; ++cycle) {
            soak.press_esc();
            ok = soak.phase() == GamePhase::paused;
            soak.command(UiCommand::restart);
            ok = soak.until_race() && ok;
            soak.drive();
            samples.push_back(soak.sample("restart", cycle, ok));
        }
        for (int cycle = 1; cycle <= settings.soak_menu_cycles; ++cycle) {
            soak.press_esc();
            ok = soak.phase() == GamePhase::paused;
            soak.command(UiCommand::menu);
            ok = soak.phase() == GamePhase::menu && ok;
            soak.command(UiCommand::play);
            ok = soak.until_race() && ok;
            soak.drive();
            samples.push_back(soak.sample("menu_play", cycle, ok));
        }
        if (const auto error = soak.audio_error(); !error.empty())
            throw std::runtime_error("Native game offline audio: " + error);
    }
    // Session destroyed: what the process holds now is what a restart would keep.
    // Then a whole new session is built, raced and destroyed again, as the
    // in-process runtime restart does; each teardown must return to the first.
    struct Teardown { long rss_kib, heap_kib; int fds, threads; };
    const auto teardown = [] {
        const auto process = process_stats();
        return Teardown{process.rss_kib, heap_in_use_kib(), open_descriptors(), process.threads};
    };
    std::vector<Teardown> teardowns{teardown()};
    bool recreations_ok = true;
    for (int n = 0; n < 3; ++n) {
        {
            Soak soak(settings, context);
            soak.command(UiCommand::play);
            recreations_ok = soak.until_race() && recreations_ok;
            soak.drive();
        }
        teardowns.push_back(teardown());
    }
    const auto& after = teardowns.front();
    const int fds_after = after.fds;
    // Heap is exact in Release; under ASan only RSS exists, which its quarantine inflates.
    const bool teardown_stable = std::all_of(teardowns.begin(), teardowns.end(), [&](const Teardown& t) {
        return t.fds == after.fds && t.threads == after.threads &&
               (after.heap_kib < 0 || t.heap_kib <= after.heap_kib + 1024);
    });

    const auto restarts = summarize("restart", samples);
    const auto menus = summarize("menu_play", samples);
    const bool passed = restarts.passed && menus.passed && samples.front().transitions_ok && recreations_ok &&
                        teardown_stable && fds_after <= samples.front().fds && after.threads <= samples.front().threads;
    std::string json = "{\n\"version\":1,\n\"runtime_kind\":\"native-headless-soak\",\n";
#ifdef C4_SOAK_ASAN
    json += "\"address_sanitizer\":true,\n";
#else
    json += "\"address_sanitizer\":false,\n";
#endif
    json += "\"restart\":" + restarts.json + ",\n\"menu_play\":" + menus.json + ",\n";
    json += "\"session_teardowns\":{\"recreations_ok\":";
    json += recreations_ok ? "true" : "false";
    json += ",\"stable\":";
    json += teardown_stable ? "true" : "false";
    json += ",\"after_each\":[";
    for (std::size_t i = 0; i < teardowns.size(); ++i)
        json += (i ? ",{\"rss_kib\":" : "{\"rss_kib\":") + std::to_string(teardowns[i].rss_kib) +
                ",\"heap_kib\":" + std::to_string(teardowns[i].heap_kib) + ",\"fds\":" +
                std::to_string(teardowns[i].fds) + ",\"threads\":" + std::to_string(teardowns[i].threads) + '}';
    json += "]},\n";
    json += "\"samples\":[";
    for (std::size_t i = 0; i < samples.size(); ++i) json += (i ? ",\n" : "\n") + sample_json(samples[i]);
    json += "\n],\n\"passed\":";
    json += passed ? "true" : "false";
    json += "\n}\n";

    struct FileClose { void operator()(std::FILE* file) const noexcept { std::fclose(file); } };
    std::unique_ptr<std::FILE, FileClose> file(std::fopen(settings.soak.c_str(), "wbx"));
    if (!file || std::fwrite(json.data(), 1, json.size(), file.get()) != json.size() ||
        std::fclose(file.release()) != 0)
        throw std::system_error(errno ? errno : EIO, std::generic_category(),
                                "cannot exclusively create soak report: " + settings.soak.string());
    const auto& first = samples.front();
    const auto& last = samples.back();
    std::string teardown_rss;
    for (const auto& t : teardowns) teardown_rss += (teardown_rss.empty() ? "" : "/") + std::to_string(t.rss_kib);
    std::cout << "Soak: " << settings.soak_restarts << " restarts, " << settings.soak_menu_cycles
              << " menu round trips, " << last.source_frame << " source frames; RSS " << first.rss_kib << " -> "
              << last.rss_kib << " KiB; RSS after each teardown " << teardown_rss << " KiB; "
              << (passed ? "passed" : "FAILED") << "; report: " << settings.soak.string() << '\n';
    return passed ? 0 : 1;
}

} // namespace c4
