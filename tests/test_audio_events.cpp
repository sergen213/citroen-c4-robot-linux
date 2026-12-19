// Audio event audit over real gameplay: the recorded two-lap route plus a scripted
// segment (restart from results, turbo, transformations, jump, pause/resume, menu,
// reload, restart from pause). Every mixer call is logged per 32 Hz tick and
// checked against the original WDL sound call sites.
#include "GameState.hpp"
#include "InputScenario.hpp"
#include "assets/GpuImage.hpp"
#include "audio/Audio.hpp"
#include "physics/NativeNumeric.hpp"
#include "ui/NativeUi.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace {
using namespace c4;
using physics::Var;
using physics::number;
using physics::v;
using game::GamePhase;
using game::InputSnapshot;
using game::UiCommand;

constexpr std::uint64_t frames_per_tick = 1500; // 48000 Hz / 32 Hz offline mixer

struct Snapshot {
    GamePhase phase{};
    Var freeze, reset, gameover_panel, hud, durum, vites, ivme, motor_ses_ivme, ghost_start;
    Var turbo_ekle, game_over_ok, crash_totaltime, mouse_mode;
    std::uint64_t checkpoints{};
    int zaman_skin{};
    bool finish_buttons{};
    audio::Handle music{}, street{};
    InputSnapshot input;
    UiCommand command{UiCommand::none};
    // Camera inputs/outputs (arac_fizik.wdl camera_ingame_fx).
    physics::ScriptVec target_position, target_angles, camera_position, camera_angles;
    Var camera_arc, turbo, start_turbo, tipno, tip_no, path_pan, path_tilt, path_up, path_xy, path_dist, path_ivme;
    Var kayma, level_restart, shake_m, model_robot;
    bool shake_s{};
    std::uint64_t history_epoch{};
};
struct Logged {
    std::uint64_t tick{};
    audio::Event event;
};

class Driver {
public:
    explicit Driver(const std::filesystem::path& root)
        : root_(root), world_(load_world(root)), ids_(game::bootstrap_game(world_, root, state_, visuals_)),
          physics_(world_), audio_(48000, audio::Mode::Offline),
          runtime_(world_, physics_, audio_, state_, ids_, visuals_, root),
          gpu_(assets::cold_gpu_image_context(16384, 16384, true)),
          ui_(root, gpu_, 1280, 720, std::nullopt) {
        audio_.record_events(true);
        auto& context = runtime_.context();
        context.persist_ghosts = false;
        const game::FrameTiming timing{v(0), 0, 0, v(0)};
        ui_.advance_continuations(context, timing);
        ui_.update(context, timing);
        // Aliases that share one decoded resource share one clip: name it by all of them.
        std::map<const audio::Clip*, std::set<std::string>> aliases;
        for (const auto& [name, clip] : context.sounds) aliases[clip.get()].insert(name);
        for (const auto& [clip, names] : aliases) {
            std::string joined;
            for (const auto& name : names) joined += (joined.empty() ? "" : "|") + name;
            names_[clip] = {joined, names};
        }
    }

    // Mirrors GameSession::update without the render bridge: identical source, UI and
    // command order, so every sound starts where the shipped headless session starts it.
    void update(InputSnapshot input) {
        auto& context = runtime_.context();
        const game::FrameTiming timing{v(.5), frames_, static_cast<double>(frames_) / 32.0, v(.5)};
        const auto published = input;
        ui::MenuInput pass{};
        pass.pointer_enabled = state_.mouse_mode != v(0);
        auto scripted = input.ui_command;
        input.ui_command = UiCommand::none;
        if (ui_.captures_game_input(pass)) {
            input = {};
            scripted = UiCommand::none;
        }
        runtime_.advance_source_processes(input, timing);
        dispatch(ui_.advance_continuations(context, timing), input, timing);
        switch (scripted) {
        case UiCommand::play: case UiCommand::restart: case UiCommand::menu: case UiCommand::quit:
            ui_.script(scripted, context);
            dispatch(scripted, input, timing);
            scripted = UiCommand::none;
            break;
        default: break;
        }
        runtime_.finish_source_frame(input, timing);
        ui_.update(context, timing);
        pass.pointer_enabled = state_.mouse_mode != v(0);
        const auto before_world = ui_.input(pass, ui::UiPass::BeforeWorld);
        if (ui_.captures_game_input()) scripted = UiCommand::none;
        ui_.script(scripted, context);
        dispatch(scripted == UiCommand::none ? before_world : scripted, input, timing);
        ui_.apply_callbacks(context);
        ui_.compose(state_);
        runtime_.publish_draw_frame();
        pass.pointer_enabled = state_.mouse_mode != v(0);
        dispatch(ui_.input(pass, ui::UiPass::AfterWorld), input, timing);
        ui_.apply_callbacks(context);
        ui_.compose(state_);
        ++frames_;
        if (audio_.rendered_frames() != frames_ * frames_per_tick) ++mixer_drift_ticks_;
        const auto tick = frames_ - 1;
        // Construction-time events (initial menu music) belong to tick 0.
        for (auto& event : audio_.take_events()) log_.push_back({tick, event});
        Snapshot snap;
        snap.phase = state_.phase;
        snap.freeze = state_.freeze_mode; snap.reset = state_.ghost_reset_ok;
        snap.gameover_panel = state_.gameover_panel_acik; snap.hud = state_.oyunici_panel_acik;
        snap.durum = state_.arac_durum_tip; snap.vites = state_.arac_vites_no; snap.ivme = state_.arac_ivme;
        snap.motor_ses_ivme = state_.motor_ses_ivme; snap.ghost_start = state_.ghost_yaris_start;
        snap.turbo_ekle = state_.turbo_ekle_miktar; snap.game_over_ok = state_.game_over_ok;
        snap.crash_totaltime = state_.crash_totaltime; snap.mouse_mode = state_.mouse_mode;
        snap.checkpoints = state_.checkpoint_event_counter;
        snap.zaman_skin = visuals_.at(ids_.p_zamanlama).skin;
        snap.finish_buttons = state_.finish_buttons_visible;
        snap.music = state_.music_handle; snap.street = state_.ses_sokakhandle;
        snap.input = published; snap.command = published.ui_command;
        const auto& target = physics_.body(ids_.p_camera_target);
        snap.target_position = physics::body_source(target.position);
        snap.target_angles = physics::body_source(target.angles);
        snap.camera_position = state_.camera_position; snap.camera_angles = state_.camera_angles;
        snap.camera_arc = state_.camera_arc; snap.turbo = state_.arac_turbo; snap.start_turbo = state_.start_turbo;
        snap.tipno = state_.camera_tipno; snap.tip_no = state_.camera_tip_no;
        snap.path_pan = state_.cam_path_pan; snap.path_tilt = state_.cam_path_tilt; snap.path_up = state_.cam_path_up;
        snap.path_xy = state_.cam_path_xy; snap.path_dist = state_.cam_path_dist; snap.path_ivme = state_.cam_path_ivme;
        snap.kayma = state_.r_kayma_fark; snap.level_restart = state_.level_restart_no;
        snap.shake_s = state_.bombacam_salla_s != v(0); snap.shake_m = state_.bombacam_salla_m;
        snap.model_robot = state_.model_robot_ok; snap.history_epoch = state_.history_epoch;
        ticks_.push_back(snap);
    }
    void idle(std::uint64_t count, InputSnapshot input = {}) { for (std::uint64_t i = 0; i < count; ++i) update(input); }
    void command(UiCommand command, InputSnapshot held = {}) { held.ui_command = command; update(held); }
    void press(bool InputSnapshot::* key, InputSnapshot held = {}) {
        held.*key = true;
        update(held);
    }
    void press_esc() {
        InputSnapshot input;
        input.key_esc = input.key_esc_pressed = true;
        update(input);
        update({});
    }
    template <class Done> bool until(Done done, std::uint64_t limit, InputSnapshot input = {}) {
        for (std::uint64_t i = 0; i < limit; ++i) {
            if (done()) return true;
            update(input);
        }
        return done();
    }

    const game::SharedState& state() const { return state_; }
    audio::Audio& audio() { return audio_; }
    std::uint64_t frames() const { return frames_; }
    std::uint64_t mixer_drift_ticks() const { return mixer_drift_ticks_; }
    const std::vector<Logged>& log() const { return log_; }
    const std::vector<Snapshot>& ticks() const { return ticks_; }
    const std::string& name(const audio::Clip* clip) const {
        static const std::string unknown{"<unbound>"};
        const auto found = names_.find(clip);
        return found == names_.end() ? unknown : found->second.joined;
    }
    bool is(const audio::Clip* clip, std::string_view alias) const {
        const auto found = names_.find(clip);
        return found != names_.end() && found->second.aliases.contains(std::string(alias));
    }
    bool any_of(const audio::Clip* clip, std::initializer_list<std::string_view> aliases) const {
        for (const auto alias : aliases) if (is(clip, alias)) return true;
        return false;
    }

private:
    struct Names { std::string joined; std::set<std::string> aliases; };
    static assets::WorldScene load_world(const std::filesystem::path& root) {
        constexpr std::array<std::string_view, 1> names{"bogazici.wmb"};
        return assets::load_world(assets::resolve_resources(root / "C4.wrs", names).at(0));
    }
    void dispatch(UiCommand command, const InputSnapshot& input, const game::FrameTiming& timing) {
        if (command == UiCommand::select_local) ui_.set_selected_ghost(1);
        else if (command == UiCommand::select_web) ui_.set_selected_ghost(2);
        runtime_.dispatch_ui_command(command, input, timing);
    }

    std::filesystem::path root_;
    assets::WorldScene world_;
    game::SharedState state_;
    std::vector<game::VisualState> visuals_;
    game::ComponentIds ids_;
    physics::PhysicsWorld physics_;
    audio::Audio audio_;
    game::GameRuntime runtime_;
    assets::GpuImageRuntimeContext gpu_;
    ui::NativeUi ui_;
    std::uint64_t frames_{}, mixer_drift_ticks_{};
    std::vector<Logged> log_;
    std::vector<Snapshot> ticks_;
    std::unordered_map<const audio::Clip*, Names> names_;
};

// ---- analysis -------------------------------------------------------------------

struct Voice {
    audio::Handle handle{};
    const audio::Clip* clip{};
    std::uint64_t start{}, start_frame{};
    std::uint64_t stop{UINT64_MAX}, stop_frame{};
    bool loop{}, ended{}, tuned_frequency{};
    float volume{}, frequency{100};
    audio::Category category{};
};

class Audit {
public:
    explicit Audit(const Driver& driver) : d_(driver) {}
    void fail(std::string message) {
        // Group repeats by the text after "tick N: " so one stuck voice reads as one finding.
        const auto colon = message.starts_with("tick ") ? message.find(": ") : std::string::npos;
        auto& kind = kinds_[colon == std::string::npos ? message : message.substr(colon + 2)];
        if (!kind.count++) kind.first = message;
        ++failure_count_;
    }
    std::vector<std::string> messages() const {
        std::vector<std::string> result;
        for (const auto& [text, kind] : kinds_)
            result.push_back(kind.first + (kind.count > 1 ? " (x" + std::to_string(kind.count) + ")" : ""));
        return result;
    }
    void expect(bool ok, const std::string& message) { if (!ok) fail(message); }
    std::uint64_t failures() const { return failure_count_; }
    std::vector<std::string> notes;

    // Rebuild every voice lifetime from the event log.
    std::vector<Voice> voices() {
        std::vector<Voice> result;
        std::unordered_map<audio::Handle, std::size_t> live;
        for (const auto& [tick, event] : d_.log()) {
            using Kind = audio::Event::Kind;
            if (event.kind == Kind::play) {
                if (!event.handle) { fail("32-voice exhaustion: play of " + d_.name(event.clip) + " at tick " + std::to_string(tick)); continue; }
                live[event.handle] = result.size();
                result.push_back({event.handle, event.clip, tick, event.frame, UINT64_MAX, 0, event.state.loop, false, false,
                                  event.state.volume, event.state.frequency, event.category});
                continue;
            }
            const auto found = live.find(event.handle);
            if (found == live.end()) { fail("event for unknown voice at tick " + std::to_string(tick)); continue; }
            auto& voice = result[found->second];
            if (event.kind == Kind::tune) {
                if (event.state.frequency != voice.frequency) voice.tuned_frequency = true;
                voice.frequency = event.state.frequency;
                continue;
            }
            voice.stop = tick;
            voice.stop_frame = event.frame;
            voice.ended = event.kind == Kind::end;
            live.erase(found);
        }
        return result;
    }

private:
    struct Kind { std::string first; std::uint64_t count{}; };
    const Driver& d_;
    std::map<std::string, Kind> kinds_;
    std::uint64_t failure_count_{};
};

std::string tick_text(std::uint64_t tick) { return "tick " + std::to_string(tick); }

// Clips the original starts with snd_loop (every other SOUND is snd_play).
constexpr std::array<std::string_view, 17> loop_aliases{
    "motor_bas_cek_wav", "motor_bosta_wav", "motor_pati_wav", "motor_geri_wav", // ingame_panels.wdl:650-725
    "yol_kum_wav", "yol_asfalt_wav",                                          // ingame_panels.wdl:617-640
    "nitro_loop_wav",                                                         // arac_fizik.wdl turbo
    "carp_surt_wav",                                                          // arac_fizik.wdl:605, robot_fizik.wdl:346
    "robot_kay_asfalt_wav", "robot_kay_demir_wav",                            // robot_fizik.wdl kayma_ses_handle
    "muzik_oyun_ses", "muzik_menu_ses", "load_music_wav",                     // c4_yaris_start.wdl:92, ana_menu.wdl:1032
    "helikopter_loop_ogg", "sokak_ses_ogg", "orman_ses_wav", "deniz_ses_wav"}; // ingame_panels.wdl:765-
// ingame_panels.wdl:580-606: loops the HUD audio loop stops while ghost_reset_ok,
// freeze_mode or gameover_panel_acik holds (GameState pause additionally stops nitro).
constexpr std::array<std::string_view, 14> suppressed_aliases{
    "motor_bas_cek_wav", "motor_bosta_wav", "motor_pati_wav", "motor_geri_wav", "yol_kum_wav", "yol_asfalt_wav",
    "carp_surt_wav", "robot_kay_asfalt_wav", "robot_kay_demir_wav", "helikopter_loop_ogg", "orman_ses_wav",
    "deniz_ses_wav", "sokak_ses_ogg", "nitro_loop_wav"};
constexpr std::array<std::string_view, 6> engine_aliases{
    "motor_bas_cek_wav", "motor_bosta_wav", "motor_pati_wav", "motor_geri_wav", "yol_kum_wav", "yol_asfalt_wav"};

bool listed(const Driver& d, const audio::Clip* clip, auto&& aliases) {
    for (const auto alias : aliases) if (d.is(clip, alias)) return true;
    return false;
}

// Per tick: voices alive at the end of the tick (after the offline render).
std::vector<std::vector<const Voice*>> alive_by_tick(const std::vector<Voice>& voices, std::uint64_t ticks) {
    std::vector<std::vector<const Voice*>> alive(ticks);
    for (const auto& voice : voices) {
        const auto last = std::min<std::uint64_t>(voice.stop == UINT64_MAX ? ticks : voice.stop, ticks);
        for (auto t = voice.start; t < last; ++t) alive[t].push_back(&voice);
    }
    return alive;
}

void audit(const Driver& d, Audit& a, std::uint64_t scripted_reloads, std::uint64_t race_starts_expected) {
    const auto& ticks = d.ticks();
    const auto count = ticks.size();
    const auto voices = a.voices();
    const auto alive = alive_by_tick(voices, count);
    std::vector<std::vector<const Voice*>> started(count);
    for (const auto& voice : voices) started[voice.start].push_back(&voice);

    // 1. Mixer clock: exactly 1500 frames per tick, every event stamped inside its tick.
    a.expect(d.mixer_drift_ticks() == 0, std::to_string(d.mixer_drift_ticks()) + " ticks rendered other than 1500 frames");
    for (const auto& [tick, event] : d.log()) {
        const auto low = tick * frames_per_tick, high = (tick + 1) * frames_per_tick;
        if (event.frame < low || event.frame > high)
            a.fail(tick_text(tick) + ": " + d.name(event.clip) + " event stamped at mixer frame " + std::to_string(event.frame));
    }

    // 2. snd_play vs snd_loop per original SOUND; nothing outside the bound sound table.
    for (const auto& voice : voices) {
        const bool loop = listed(d, voice.clip, loop_aliases);
        if (d.name(voice.clip) == "<unbound>") a.fail(tick_text(voice.start) + ": started a clip outside the original sound table");
        else if (voice.loop != loop)
            a.fail(tick_text(voice.start) + ": " + d.name(voice.clip) + (voice.loop ? " looped" : " played once") +
                   " but the original uses " + (loop ? "snd_loop" : "snd_play"));
        if (voice.frequency <= 0 || voice.volume < 0 || voice.volume > 100)
            a.fail(tick_text(voice.start) + ": " + d.name(voice.clip) + " invalid volume/frequency");
    }

    // 3. One-shots: never two starts of the same clip in one tick; natural length at their pitch.
    std::uint64_t duration_checked{};
    for (std::uint64_t t = 0; t < count; ++t) {
        std::map<const audio::Clip*, int> once;
        for (const auto* voice : started[t]) if (!voice->loop) ++once[voice->clip];
        for (const auto& [clip, n] : once)
            if (n > 1) a.fail(tick_text(t) + ": " + d.name(clip) + " one-shot started " + std::to_string(n) + " times");
    }
    for (const auto& voice : voices) {
        if (voice.loop || !voice.ended || voice.tuned_frequency) continue;
        const auto& clip = *voice.clip;
        const double step = static_cast<double>(clip.sample_rate) / 48000.0 * voice.frequency / 100.0;
        const auto expected = static_cast<std::int64_t>(std::ceil(static_cast<double>(clip.frames()) / step));
        const auto actual = static_cast<std::int64_t>(voice.stop_frame - voice.start_frame);
        ++duration_checked;
        if (std::llabs(actual - expected) > 1)
            a.fail(tick_text(voice.start) + ": " + d.name(voice.clip) + " lasted " + std::to_string(actual) +
                   " output frames, expected " + std::to_string(expected) + " at its native pitch");
    }
    a.expect(duration_checked > 50, "too few naturally finished one-shots to check playback length");

    // 4. Loops never stack. Bounds come from the original handle sets:
    // four orman_handle and three deniz_handle emitters (ingame_panels.wdl:596-604);
    // the HUD street loop sokak_ses_handle (ingame_panels.wdl:765) plus at most one
    // tekrarLevel_yukle street loop ses_sokakhandle (ana_menu.wdl:3033), which the menu-return
    // callbacks stop (game_over.wdl:1082/1695). The source's function-local shadowing leaks
    // that handle; repeated reloads must not stack street loops.
    std::map<std::string, std::size_t> peak;
    std::uint64_t reload_street{};
    std::size_t music_peak{};
    for (std::uint64_t t = 0; t < count; ++t) {
        for (const auto* voice : started[t])
            if (d.is(voice->clip, "sokak_ses_ogg") && voice->handle != ticks[t].street) ++reload_street;
        std::size_t reload_alive{};
        for (const auto* voice : alive[t])
            if (d.is(voice->clip, "sokak_ses_ogg") && voice->handle != ticks[voice->start].street) ++reload_alive;
        if (reload_alive > 1) a.fail(tick_text(t) + ": " + std::to_string(reload_alive) + " reload street loops stack");
        std::map<const audio::Clip*, std::size_t> loops;
        std::size_t music{};
        for (const auto* voice : alive[t]) {
            if (!voice->loop) continue;
            ++loops[voice->clip];
            if (voice->category == audio::Category::Music) ++music;
        }
        music_peak = std::max(music_peak, music);
        if (music > 1) a.fail(tick_text(t) + ": " + std::to_string(music) + " music loops play together");
        for (const auto& [clip, n] : loops) {
            auto& top = peak[d.name(clip)];
            top = std::max(top, n);
            std::size_t bound = 1;
            if (d.is(clip, "orman_ses_wav")) bound = 4;
            else if (d.is(clip, "deniz_ses_wav")) bound = 3;
            else if (d.is(clip, "sokak_ses_ogg")) bound = 2;
            if (n > bound)
                a.fail(tick_text(t) + ": " + std::to_string(n) + " concurrent " + d.name(clip) + " loops (bound " +
                       std::to_string(bound) + ")");
        }
    }
    a.expect(reload_street == scripted_reloads, "reload street loop started " + std::to_string(reload_street) +
             " times, expected once per scripted level reload (" + std::to_string(scripted_reloads) + ")");
    std::string peaks;
    for (const auto& [name, n] : peak) peaks += " " + name + "=" + std::to_string(n);
    a.notes.push_back("peak concurrent loops:" + peaks);

    // 5. Event ticks follow their scripted conditions.
    auto starts_of = [&](std::uint64_t t, std::string_view alias) {
        int n{};
        for (const auto* voice : started[t]) if (d.is(voice->clip, alias)) ++n;
        return n;
    };
    std::map<std::string, int, std::less<>> totals;
    for (const auto& voice : voices) {
        const auto found = d.name(voice.clip);
        totals[found] += 1;
    }
    int race_starts{}, checkpoints{}, finishes{}, transforms{}, pickups{}, impacts{};
    for (std::uint64_t t = 1; t < count; ++t) {
        const auto& now = ticks[t];
        const auto& before = ticks[t - 1];
        // RaceCamera proc_late: ses_checkpoint exactly on each checkpoint event.
        const bool checkpoint = now.checkpoints > before.checkpoints;
        checkpoints += checkpoint;
        if (starts_of(t, "ses_checkpoint") != (checkpoint ? 1 : 0))
            a.fail(tick_text(t) + ": ses_checkpoint does not match the checkpoint event");
        // Finish: ses_checkfinish on the tick game_over_ok is raised.
        const bool finish = before.game_over_ok == v(0) && now.game_over_ok != v(0);
        finishes += finish;
        if (starts_of(t, "ses_checkfinish") != (finish ? 1 : 0))
            a.fail(tick_text(t) + ": ses_checkfinish does not match the finish event");
        // Countdown light (c4_yaris_start.wdl): red with skins 2..5, green with skin 6.
        const bool skin_changed = now.zaman_skin != before.zaman_skin;
        const int red = starts_of(t, "ses_zaman_red"), green = starts_of(t, "ses_zaman_green");
        if (red != (skin_changed && now.zaman_skin >= 2 && now.zaman_skin <= 5 ? 1 : 0))
            a.fail(tick_text(t) + ": ses_zaman_red does not match countdown skin " + std::to_string(now.zaman_skin));
        if (green != (skin_changed && now.zaman_skin == 6 ? 1 : 0))
            a.fail(tick_text(t) + ": ses_zaman_green does not match countdown skin " + std::to_string(now.zaman_skin));
        race_starts += green;
        // Car -> robot: robot_donus_wav on the conversion tick (VehicleController/RobotController::initialize).
        if (before.durum == v(0) && now.durum == v(1)) {
            ++transforms;
            if (starts_of(t, "robot_donus_wav") != 1) a.fail(tick_text(t) + ": car->robot without one robot_donus_wav");
        }
        // Turbo pickup (c4_yaris_start.wdl turbo_al): turboal_ses_wav with every charge increase.
        const bool charged = now.turbo_ekle > before.turbo_ekle;
        pickups += charged;
        const int turboal = starts_of(t, "turboal_ses_wav");
        if (charged && turboal != 1) a.fail(tick_text(t) + ": turbo charge rose without turboal_ses_wav");
        if (turboal && !charged && now.turbo_ekle != v(300)) a.fail(tick_text(t) + ": turboal_ses_wav without a pickup");
        // Impacts (arac_fizik.wdl / robot_fizik.wdl collision branch) only on a consumed collision.
        for (const auto* voice : started[t]) {
            if (!d.any_of(voice->clip, {"carp_high1_wav", "carp_high2_wav", "carp_high3_wav", "carp_high4_wav",
                                         "carp_low1_wav", "carp_low2_wav", "carp_low3_wav"})) continue;
            ++impacts;
            if (now.crash_totaltime != v(0)) a.fail(tick_text(t) + ": " + d.name(voice->clip) + " without a collision");
        }
        // Turbo loop only while Up+S drive the car (arac_fizik.wdl turbo branch).
        for (const auto* voice : alive[t]) {
            if (!d.is(voice->clip, "nitro_loop_wav")) continue;
            if (!(now.input.key_cuu && now.input.key_s && now.durum == v(0)))
                a.fail(tick_text(t) + ": nitro_loop_wav alive without Up+S in car mode");
        }
        // Robot mode replaces the engine: running-race neutral with arac_durum_tip!=0 stops
        // road, engine and idle loops (ingame_panels.wdl:738-759).
        if (before.durum == v(1) && now.durum == v(1) && now.freeze == v(0) && now.reset == v(0))
            for (const auto* voice : alive[t])
                if (listed(d, voice->clip, engine_aliases))
                    a.fail(tick_text(t) + ": engine loop " + d.name(voice->clip) + " alive in robot mode");
        // Robot one-shots only while the robot is out.
        for (const auto* voice : started[t])
            if (d.any_of(voice->clip, {"robot_adim_1_wav", "robot_adim_2_wav", "robot_adim_3_wav", "robot_adim_4_wav",
                                        "robot_zipla_wav", "robot_raya_cik_wav", "robot_kay_asfalt_wav", "robot_kay_demir_wav"}) &&
                now.durum != v(1) && before.durum != v(1))
                a.fail(tick_text(t) + ": " + d.name(voice->clip) + " in car mode");
    }
    a.expect(race_starts == static_cast<int>(race_starts_expected),
             "countdowns completed " + std::to_string(race_starts) + " times, expected " + std::to_string(race_starts_expected));
    // nine t_point_zaman checkpoints per two-lap race
    a.expect(checkpoints >= 9 && finishes >= 1, "route reached " + std::to_string(checkpoints) + " checkpoints and " +
             std::to_string(finishes) + " finishes");
    a.expect(transforms >= 4 && pickups >= 1 && impacts >= 1,
             "coverage: transforms=" + std::to_string(transforms) + " pickups=" + std::to_string(pickups) +
             " impacts=" + std::to_string(impacts));
    for (const auto alias : {"ses_zaman_mekanik1", "ses_zaman_mekanik2", "muzik_oyun_ses", "muzik_menu_ses", "load_music_wav",
                             "nitro_start_wav", "nitro_loop_wav", "robot_zipla_wav", "robot_zipla_dus_wav", "robot_donus_dus_wav",
                             "carp_surt_wav", "helikopter_loop_ogg", "sokak_ses_ogg", "motor_ses_alev_ogg",
                             "motor_pati_wav", "yol_asfalt_wav"}) {
        int n{};
        for (const auto& voice : voices) if (d.is(voice.clip, alias)) ++n;
        a.expect(n > 0, std::string("coverage: ") + alias + " never started");
    }
    // Countdown order per race start: game music, mekanik1, four reds, green, mekanik2.
    {
        std::vector<std::string> sequence;
        for (const auto& voice : voices)
            for (const auto alias : {"muzik_oyun_ses", "ses_zaman_mekanik1", "ses_zaman_red", "ses_zaman_green", "ses_zaman_mekanik2"})
                if (d.is(voice.clip, alias)) sequence.emplace_back(alias);
        const std::vector<std::string> one{"muzik_oyun_ses", "ses_zaman_mekanik1", "ses_zaman_red", "ses_zaman_red",
                                           "ses_zaman_red", "ses_zaman_red", "ses_zaman_green", "ses_zaman_mekanik2"};
        std::vector<std::string> expected;
        for (std::uint64_t i = 0; i < race_starts_expected; ++i) expected.insert(expected.end(), one.begin(), one.end());
        a.expect(sequence == expected, "countdown sound order differs from c4_yaris_start.wdl (" +
                 std::to_string(sequence.size()) + " countdown sounds)");
    }
    a.notes.push_back("events: race_starts=" + std::to_string(race_starts) + " checkpoints=" + std::to_string(checkpoints) +
                      " finishes=" + std::to_string(finishes) + " transforms=" + std::to_string(transforms) +
                      " pickups=" + std::to_string(pickups) + " impacts=" + std::to_string(impacts));

    // 6. Motor pitch (ingame_panels.wdl:573-577,643-735) against arac_fizik.wdl:1903-1945.
    // Each motor update smooths loc_motor_frame toward the previous tick's motor_ses_ivme:
    //   L += 0.8*(motor_ses_ivme-L)*0.5*sqrt(2*time), clamp(L,100,200), time = 0.5;
    // motor_min pitch L+max(L-175,0)*3; motor_max/bosta pitch L; motor_geri pitch 1.3*L.
    {
        auto raw = [](float frequency) { return static_cast<std::int32_t>(std::lround(static_cast<double>(frequency) * 1024)); };
        std::uint64_t smoothed{}, rpm{}, pitch_ticks{};
        bool previous_valid = false;
        Var previous_l{};
        std::size_t cursor{};
        const auto& log = d.log();
        for (std::uint64_t t = 0; t < count; ++t) {
            std::vector<std::pair<const audio::Clip*, const audio::Event*>> tunes;
            // Motor tunes of this tick in call order (the log is in tick order).
            for (; cursor < log.size() && log[cursor].tick == t; ++cursor) {
                const auto& entry = log[cursor];
                if (entry.event.kind != audio::Event::Kind::tune) continue;
                const auto* clip = entry.event.clip;
                if (!d.any_of(clip, {"motor_bas_cek_wav", "motor_bosta_wav", "motor_geri_wav"})) continue;
                tunes.emplace_back(clip, &entry.event);
            }
            if (tunes.empty()) { previous_valid = false; continue; }
            // Stopped in race with no gear (ingame_panels.wdl:752-756): only the idle voice,
            // tuned to a constant 100/100, so the tick carries no loc_motor_frame sample. The
            // motor loop runs before arac_fizik_fx, so it sees the previous tick's gear.
            if (t > 0 && tunes.size() == 1 && d.is(tunes.front().first, "motor_bosta_wav") &&
                tunes.front().second->state.frequency == 100.0f && ticks[t - 1].vites == v(0) &&
                ticks[t - 1].ghost_start != v(0)) {
                previous_valid = false;
                continue;
            }
            const bool has_bosta = std::any_of(tunes.begin(), tunes.end(), [&](auto& x) { return d.is(x.first, "motor_bosta_wav"); });
            const bool has_geri = std::any_of(tunes.begin(), tunes.end(), [&](auto& x) { return d.is(x.first, "motor_geri_wav"); });
            // loc_motor_frame from the idle voice (pitch L) when present, else invert motor_min.
            Var l{};
            if (has_bosta) {
                for (const auto& [clip, event] : tunes) if (d.is(clip, "motor_bosta_wav")) l = Var{raw(event->state.frequency)};
            } else if (!has_geri) {
                const auto f = raw(tunes.front().second->state.frequency);
                l = Var{f <= 175 * 1024 ? f : (f + 3 * 175 * 1024) / 4};
            } else {
                a.fail(tick_text(t) + ": reverse engine without its idle voice");
                previous_valid = false;
                continue;
            }
            ++pitch_ticks;
            // Exact forward check of every tune against the recovered formula for l.
            const Var min_pitch = l + physics::var_max(l - v(175), v(0)) * v(3);
            for (const auto& [clip, event] : tunes) {
                Var expected = d.is(clip, "motor_geri_wav") ? l * v(1.3) : (has_bosta || has_geri ? l : min_pitch);
                if (d.is(clip, "motor_bosta_wav")) expected = l;
                if (event->state.frequency != static_cast<float>(number(expected)))
                    a.fail(tick_text(t) + ": " + d.name(clip) + " pitch " + std::to_string(event->state.frequency) +
                           " differs from the RPM formula " + std::to_string(number(expected)));
            }
            if (previous_valid && t > 0) {
                const Var m = ticks[t - 1].motor_ses_ivme;
                Var next = previous_l + v(.8) * (m - previous_l) * v(.5) * physics::var_sqrt(v(2) * v(.5));
                next = physics::var_clamp(next, v(100), v(200));
                ++smoothed;
                if (next.raw != l.raw)
                    a.fail(tick_text(t) + ": loc_motor_frame " + std::to_string(number(l)) + " does not follow motor_ses_ivme " +
                           std::to_string(number(m)) + " from " + std::to_string(number(previous_l)) + " (expected " +
                           std::to_string(number(next)) + ")");
            }
            previous_l = l;
            previous_valid = true;
        }
        // arac_fizik.wdl:1918-1924: running gears 2..5 map speed to engine sound speed.
        static constexpr std::array<double, 6> max_gears{0, 86, 136, 200, 273, 350};
        for (std::uint64_t t = 0; t < count; ++t) {
            const auto& s = ticks[t];
            if (s.phase != GamePhase::race || s.durum != v(0) || s.freeze != v(0) || s.reset != v(0)) continue;
            const auto gear = s.vites.raw / 1024;
            if (s.vites.raw % 1024 || gear < 2 || gear > 5) continue;
            const Var hesap = physics::var_min(physics::var_abs(s.ivme), v(350)) / v(max_gears[static_cast<std::size_t>(gear)]);
            const Var expected = v(100) + v(100) * physics::var_sin(hesap * v(30)) * v(2);
            ++rpm;
            if (expected.raw != s.motor_ses_ivme.raw)
                a.fail(tick_text(t) + ": motor_ses_ivme " + std::to_string(number(s.motor_ses_ivme)) + " in gear " +
                       std::to_string(gear) + " differs from the RPM formula " + std::to_string(number(expected)));
        }
        a.expect(smoothed > 1000 && rpm > 1000 && pitch_ticks > 1000,
                 "motor coverage: smoothed=" + std::to_string(smoothed) + " rpm=" + std::to_string(rpm));
        a.notes.push_back("motor: " + std::to_string(pitch_ticks) + " pitch ticks, " + std::to_string(smoothed) +
                          " smoothing steps, " + std::to_string(rpm) + " RPM samples checked exactly");
    }

    // 7. Pause / restart / menu.
    std::set<audio::Handle> reload_loops;
    for (const auto& voice : voices)
        if (d.is(voice.clip, "sokak_ses_ogg") && voice.handle != ticks[voice.start].street) reload_loops.insert(voice.handle);
    // Pause and restart leave the reload street loop alone; menu return also stops it.
    auto gameplay_loops = [&](std::uint64_t t, bool menu = false) {
        std::vector<const Voice*> found;
        for (const auto* voice : alive[t])
            if (listed(d, voice->clip, suppressed_aliases) && (menu || !reload_loops.contains(voice->handle)))
                found.push_back(voice);
        return found;
    };
    int pauses{}, resumes{}, restarts{}, menus{};
    for (std::uint64_t t = 1; t + 3 < count; ++t) {
        const auto& now = ticks[t];
        const auto& before = ticks[t - 1];
        // Pause: ESC callback runs after the process passes; the HUD audio loop sees
        // freeze_mode on the next frame and stops every listed loop.
        if (before.phase != GamePhase::paused && now.phase == GamePhase::paused && !now.input.key_f1) {
            ++pauses;
            std::uint64_t end = t + 1;
            while (end < count && ticks[end].phase == GamePhase::paused) ++end;
            const auto music = before.music;
            for (auto p = t + 1; p < end; ++p) {
                for (const auto* voice : gameplay_loops(p))
                    a.fail(tick_text(p) + ": " + d.name(voice->clip) + " still plays while paused");
                for (const auto* voice : started[p])
                    if (listed(d, voice->clip, suppressed_aliases))
                        a.fail(tick_text(p) + ": " + d.name(voice->clip) + " started while paused");
            }
            // Music is not part of the pause stop list: the race loop keeps playing.
            if (music && end > t + 1 && ticks[end - 1].command == UiCommand::none) {
                bool kept = false;
                for (const auto* voice : alive[end - 1]) kept |= voice->handle == music;
                a.expect(kept, tick_text(t) + ": pause stopped the music loop");
            }
            if (end < count && ticks[end].phase == GamePhase::race) {
                ++resumes;
                // Release frame skips the else branch; the next HUD update restarts the engine.
                bool engine = false;
                for (auto r = end; r < std::min(count, end + 3); ++r)
                    for (const auto* voice : alive[r]) engine |= listed(d, voice->clip, engine_aliases);
                a.expect(engine || ticks[end].durum != v(0), tick_text(end) + ": engine loops did not resume after pause");
            }
        }
        if (now.command == UiCommand::restart || now.command == UiCommand::menu) {
            const bool restart = now.command == UiCommand::restart;
            restart ? ++restarts : ++menus;
            // Resumed callback bodies stop music_handle (game_over.wdl:1073/1083, 1687/1696).
            for (const auto* voice : alive[t])
                if (d.any_of(voice->clip, {"muzik_oyun_ses", "load_music_wav"}))
                    a.fail(tick_text(t) + ": " + d.name(voice->clip) + " survived " + (restart ? "restart" : "menu"));
            // ghost_reset_ok=1 suppresses the HUD loop from the next frame until the reset is
            // released (the next countdown); no voice from before the command survives it.
            // A later Play starts the next load (and its street loop) while the reset still holds.
            std::uint64_t end = t + 1;
            while (end < count && ticks[end].reset != v(0) && ticks[end].command != UiCommand::play) ++end;
            a.expect(end > t + 2, tick_text(t) + ": reset window shorter than the suppression frame");
            for (auto p = t + 2; p < end; ++p)
                for (const auto* voice : gameplay_loops(p, !restart))
                    a.fail(tick_text(p) + ": " + d.name(voice->clip) + " plays after " + (restart ? "restart" : "menu"));
            for (const auto* voice : gameplay_loops(t, !restart))
                if (voice->stop >= end)
                    a.fail(tick_text(t) + ": " + d.name(voice->clip) + " from before " + (restart ? "restart" : "menu") +
                           " survives into the next race");
            if (!restart) {
                // Menu music returns once, alone.
                std::uint64_t menu_music{};
                for (auto p = t; p < std::min(count, t + 400); ++p)
                    menu_music += static_cast<std::uint64_t>(starts_of(p, "muzik_menu_ses"));
                a.expect(menu_music == 1, tick_text(t) + ": menu return started muzik_menu_ses " + std::to_string(menu_music) + " times");
            }
        }
    }
    a.expect(pauses >= 3 && resumes >= 1 && restarts >= 2 && menus >= 2,
             "coverage: pauses=" + std::to_string(pauses) + " resumes=" + std::to_string(resumes) +
             " restarts=" + std::to_string(restarts) + " menus=" + std::to_string(menus));
    a.notes.push_back("lifecycle: pauses=" + std::to_string(pauses) + " resumes=" + std::to_string(resumes) +
                      " restarts=" + std::to_string(restarts) + " menus=" + std::to_string(menus) +
                      "; voices=" + std::to_string(voices.size()) + " music_peak=" + std::to_string(music_peak));
}

// ---- camera ---------------------------------------------------------------------
// Independent transcription of arac_fizik.wdl camera_ingame_fx (lines 2155-2760) for the
// chase views (camera_tipno<2), stepped from the recorded per-tick inputs and compared
// with the native RaceCamera output every race tick.
constexpr std::array<int, 100> rastgele_yuz{ // C4.wdl:187
    68,11,12,0,22,81,4,8,9,3,43,20,62,26,74,83,67,19,51,21,44,23,88,57,56,27,87,58,76,94,6,33,35,34,50,84,17,69,85,66,
    71,79,90,89,37,47,78,7,53,59,15,18,60,70,65,2,95,1,36,49,13,54,92,97,24,86,5,52,91,96,72,64,75,75,30,77,61,55,63,14,
    82,16,10,41,41,39,46,38,93,45,99,31,29,42,25,73,98,28,48};

struct WdlCamera {
    // camera_ingame_fx locals/globals with their initial values.
    Var pan, hedef_tilt{v(12.69)}, tilt{v(12.69)}, yukari{v(44.09)}, robotdist, robotarc, kacma, ilk_ivme{v(350)};
    Var farcam, turbo{v(1)}, arc{v(60)}, path_pan, sira, tipno_seen;
    bool robocam{};
    physics::ScriptVec campan, position;

    void step(const Snapshot& s) {
        using namespace physics;
        const Var time = v(.5), root = var_sqrt(v(2) * time);
        const bool start = s.ghost_start != v(0);
        const auto& tp = s.target_position;
        const auto& ta = s.target_angles;
        const Var speed = var_min(var_abs(s.ivme), v(350));
        kacma += var_sign(speed - ilk_ivme) * v(.5) * var_cos((kacma * v(1.2)) - v(60)) * time *
                 var_abs(var_clamp(speed - ilk_ivme, v(-30), v(30)));
        kacma = var_clamp(kacma, v(0), v(100));
        const Var factor = (v(76) - var_min(arc, v(76))) / v(16);
        Var k3_tilt = v(-1.410) + ((v(1.051) - v(-1.410)) * kacma / v(100)) * factor;
        const Var k3_up = v(0) + ((v(-0.785) - v(0)) * kacma / v(100)) * factor;
        const Var k3_dist = v(-11.438) + ((v(47.586) - v(-11.438)) * kacma / v(100)) * factor;
        ilk_ivme += v(.2) * (speed - ilk_ivme) * time;
        if (!start) ilk_ivme = v(350);
        k3_tilt += v(1.2) * (var_min(arc, v(76)) - v(60)) / v(16);
        farcam = s.tipno == v(1) ? var_min(farcam + v(6.25) / v(.5) * time, v(100)) : var_max(farcam - v(6.25) / v(.5) * time, v(0));
        const Var turbo_target = s.turbo + s.start_turbo, old_turbo = turbo;
        turbo += v(.2) * (turbo_target - turbo) * v(.5) * root;
        if (var_sign(old_turbo - turbo_target) != var_sign(turbo - turbo_target)) turbo = turbo_target;
        if (s.level_restart != v(0)) return;
        const Var m = robocam ? v(2) : v(1.5);
        auto toward = [&](Var& value, Var rate, Var low, Var high) {
            value = robocam ? var_min(value + rate * time * m, high) : var_max(value - rate * time * m, low);
        };
        toward(robotdist, v(6.25) / v(.396), v(0), v(220));
        const Var before_tilt = tilt;
        toward(tilt, v(6.25) / v(2.292), v(12.69), v(50.678));
        hedef_tilt -= before_tilt - tilt;
        toward(yukari, v(6.25) / v(1.096), v(44.09), v(123.468));
        toward(robotarc, v(6.25) / v(8.706), v(0), v(10));
        const Var turn = var_ang(ta.x - v(180) - pan), first_pan = pan;
        pan += v(.3) * turn * v(.5) * root;
        if (var_sign(var_ang(ta.x - v(180) - pan)) != var_sign(var_ang(ta.x - v(180) - first_pan)) || !start) pan = ta.x - v(180);
        const Var temp_pan = pan + Var{} + s.path_pan + path_pan;
        const Var first_tilt = hedef_tilt;
        hedef_tilt += v(.1) * var_ang(tilt - ta.y - hedef_tilt) * v(.5) * root;
        if (var_sign(var_ang(tilt - ta.y - hedef_tilt)) != var_sign(var_ang(tilt - ta.y - first_tilt)) || !start)
            hedef_tilt = tilt - ta.y;
        const Var temp_tilt = hedef_tilt + Var{} + s.path_tilt + (k3_tilt * v(100) / v(100)) + (v(0.542) * farcam / v(100));
        Var aradist = v(232.96) + robotdist + s.path_dist + (k3_dist * v(100) / v(100)) + (v(50) * farcam / v(100));
        Var zdist = v(232.96) + s.path_dist;
        const auto kuvvet = var_vec_rotate({Var{}, s.kayma, Var{}}, ta);
        aradist += turbo * v(8);
        zdist += turbo * v(4);
        position = {tp.x + (var_cos(temp_pan) * aradist * var_cos(temp_tilt)) - kuvvet.x,
                    tp.y + (var_sin(temp_pan) * aradist * var_cos(temp_tilt)) - kuvvet.y,
                    tp.z + (var_sin(temp_tilt) * zdist)};
        ScriptVec look = tp;
        look.x -= kuvvet.x + (s.path_xy * var_cos(ta.x + v(90)));
        look.y -= kuvvet.y + (s.path_xy * var_sin(ta.x + v(90)));
        look.z += yukari + s.path_up + (k3_up * v(100) / v(100));
        campan = var_vec_to_angle(look - position, campan);
        campan.z = Var{};
        if (s.ivme > v(77)) {
            sira = var_modulo(sira + v(1), v(100));
            const Var noise = ((v(rastgele_yuz[static_cast<std::size_t>(sira.raw / 1024)]) - v(50)) * (s.ivme - v(77))) / v(138240);
            angles = {campan.x + noise, campan.y + noise, campan.z};
        } else angles = campan;
        if (s.shake_s) {
            sira = var_modulo(sira + v(1), v(100));
            angles.x += s.shake_m * (v(rastgele_yuz[static_cast<std::size_t>(sira.raw / 1024)]) - v(50)) / v(10);
            sira = var_modulo(sira + v(1), v(100));
            angles.y += s.shake_m * (v(rastgele_yuz[static_cast<std::size_t>(sira.raw / 1024)]) - v(50)) / v(10);
        }
        fov_target = v(60) + robotarc + ((var_max(s.ivme - v(100), v(0)) / v(15.625)) * (v(.5) + (v(.5) * s.path_ivme)));
        const Var first_fov = arc;
        arc += v(.1) * (fov_target - arc) * v(.5) * root;
        if (var_sign(first_fov - fov_target) != var_sign(arc - fov_target) || !start) arc = fov_target;
        if (tipno_seen != s.tip_no) { robocam = s.tip_no != v(0); tipno_seen = s.tip_no; }
        // mouse_right orbit (loc_path_pan) decays while released.
        if (s.input.mouse_right) path_pan = var_ang(path_pan + v(10) * s.input.mouse_force_x);
        else { const Var old = path_pan; path_pan -= path_pan * v(.1) * var_sqrt(v(2) * time); if (var_sign(path_pan) != var_sign(old)) path_pan = Var{}; }
    }
    physics::ScriptVec angles;
    Var fov_target;
};

void camera_audit(const Driver& d, Audit& a) {
    const auto& ticks = d.ticks();
    std::uint64_t compared{}, exact_position{}, exact_angles{}, exact_arc{}, segments{}, frozen{}, frozen_moved{};
    double worst_position{}, worst_angle{}, worst_arc{};
    std::uint64_t worst_tick{};
    struct Bin { std::uint64_t n{}; double arc{}, fov{}, horizontal{}, height{}, distance{}; };
    std::map<int, Bin> bins;          // car chase, by 50-unit speed bins
    Bin robot;                        // settled robot chase
    std::string resets;
    std::optional<WdlCamera> model;
    std::uint64_t robot_since{};
    for (std::uint64_t t = 1; t < ticks.size(); ++t) {
        const auto& s = ticks[t];
        const auto& before = ticks[t - 1];
        // Countdown snap (ghost_yaris_start==0): every smoothed term equals its target and the
        // other terms hold their camera_ingame_fx initial values, so the model starts exactly.
        if (s.phase == GamePhase::countdown && s.ghost_start == v(0) && s.reset == v(0) && s.tipno == v(0)) {
            if (!model) {
                ++segments;
                const auto dx = number(s.camera_position.x - s.target_position.x), dy = number(s.camera_position.y - s.target_position.y);
                if (resets.size() < 200)
                    resets += " " + std::to_string(t) + ":" + std::to_string(static_cast<int>(std::lround(std::hypot(dx, dy)))) +
                              "/" + std::to_string(static_cast<int>(std::lround(number(s.camera_arc))));
            }
            model.emplace();
            model->arc = s.camera_arc;
            model->pan = s.target_angles.x - v(180);
            model->hedef_tilt = v(12.69) - s.target_angles.y;
            model->campan = s.camera_angles;
            continue;
        }
        if (!model) continue;
        if (s.reset != v(0) || s.game_over_ok != v(0) || s.tipno != v(0) ||
            (s.phase != GamePhase::race && s.phase != GamePhase::paused)) { model.reset(); continue; }
        if (before.freeze != v(0)) {
            // Frozen at the start of the tick (ESC applies after the process passes, Resume
            // before the next ones): the camera coroutine runs in the arac action context, so
            // nothing moves.
            ++frozen;
            if (s.camera_position.x != before.camera_position.x || s.camera_arc != before.camera_arc) ++frozen_moved;
            continue;
        }
        // camera_ingame_fx is queued after arac_fizik_fx but before the race-start body
        // (arac_fizik.wdl:2071-2075), so it reads the GO flag and start_turbo that body
        // published in the previous frame.
        auto seen = s;
        seen.ghost_start = before.ghost_start;
        seen.start_turbo = before.start_turbo;
        model->step(seen);
        ++compared;
        const double dp = std::max({std::abs(number(model->position.x - s.camera_position.x)),
                                    std::abs(number(model->position.y - s.camera_position.y)),
                                    std::abs(number(model->position.z - s.camera_position.z))});
        const double da = std::max({std::abs(number(physics::var_ang(model->angles.x - s.camera_angles.x))),
                                    std::abs(number(physics::var_ang(model->angles.y - s.camera_angles.y))),
                                    std::abs(number(physics::var_ang(model->angles.z - s.camera_angles.z)))});
        const double df = std::abs(number(model->arc - s.camera_arc));
        exact_position += dp == 0; exact_angles += da == 0; exact_arc += df == 0;
        if (dp > worst_position) { worst_position = dp; worst_tick = t; }
        worst_angle = std::max(worst_angle, da);
        worst_arc = std::max(worst_arc, df);
        // Metrics from the native output.
        const double dx = number(s.camera_position.x - s.target_position.x), dy = number(s.camera_position.y - s.target_position.y);
        const double dz = number(s.camera_position.z - s.target_position.z);
        robot_since = s.durum == v(1) ? robot_since + 1 : 0;
        Bin* bin = nullptr;
        if (s.durum == v(0) && model->robotdist == v(0)) bin = &bins[std::min(static_cast<int>(std::abs(number(s.ivme)) / 50), 7)];
        else if (robot_since > 80) bin = &robot;
        if (bin) {
            ++bin->n; bin->arc += number(s.camera_arc); bin->fov += number(model->fov_target);
            bin->horizontal += std::hypot(dx, dy); bin->height += dz; bin->distance += std::hypot(dx, dy, dz);
        }
    }
    a.expect(segments >= 4 && compared > 15000, "camera coverage: " + std::to_string(segments) + " race starts, " +
             std::to_string(compared) + " ticks compared");
    a.expect(frozen > 0 && frozen_moved == 0, "camera moved on " + std::to_string(frozen_moved) + " of " +
             std::to_string(frozen) + " paused ticks");
    a.expect(worst_position < 0.01 && worst_angle < 0.01 && worst_arc < 0.01,
             "native chase camera differs from camera_ingame_fx: position " + std::to_string(worst_position) + " (tick " +
             std::to_string(worst_tick) + "), angle " + std::to_string(worst_angle) + ", arc " + std::to_string(worst_arc));
    a.notes.push_back("camera: " + std::to_string(compared) + " race ticks vs camera_ingame_fx: exact position " +
                      std::to_string(exact_position) + ", exact angles " + std::to_string(exact_angles) + ", exact arc " +
                      std::to_string(exact_arc) + "; worst |d| position " + std::to_string(worst_position) + " angle " +
                      std::to_string(worst_angle) + " arc " + std::to_string(worst_arc) + "; paused ticks frozen " +
                      std::to_string(frozen - frozen_moved) + "/" + std::to_string(frozen));
    a.notes.push_back("camera race starts (tick:horizontal distance/arc):" + resets);
    auto row = [](const std::string& name, const Bin& b) {
        if (!b.n) return name + " n=0";
        const auto n = static_cast<double>(b.n);
        char text[200];
        std::snprintf(text, sizeof text, "%s n=%llu arc=%.3f wdl_fov_target=%.3f horizontal=%.2f height=%.2f distance=%.2f",
                      name.c_str(), static_cast<unsigned long long>(b.n), b.arc / n, b.fov / n, b.horizontal / n, b.height / n,
                      b.distance / n);
        return std::string(text);
    };
    for (const auto& [index, bin] : bins)
        a.notes.push_back(row("camera car speed " + std::to_string(index * 50) + (index == 7 ? "+" : "-" + std::to_string(index * 50 + 49)), bin));
    a.notes.push_back(row("camera robot settled", robot));
}

void write_log(const Driver& d, Audit& a, const std::filesystem::path& path) {
    const auto voices = a.voices();
    std::ofstream out(path, std::ios::trunc);
    out << "# tick\tkind\tclip\thandle\tvolume\tfrequency\tbalance\tloop\tcategory\tmixer_frame\tstop_tick\n";
    std::unordered_map<audio::Handle, std::uint64_t> stops;
    for (const auto& voice : voices) stops[voice.handle] = voice.stop;
    static constexpr std::array<const char*, 4> kinds{"play", "tune", "stop", "end"};
    for (const auto& [tick, event] : d.log()) {
        const auto stop = stops.count(event.handle) ? stops[event.handle] : UINT64_MAX;
        out << tick << '\t' << kinds[static_cast<std::size_t>(event.kind)] << '\t' << d.name(event.clip) << '\t'
            << event.handle << '\t' << event.state.volume << '\t' << event.state.frequency << '\t' << event.state.balance
            << '\t' << event.state.loop << '\t' << (event.category == audio::Category::Music ? "music" : "effects") << '\t'
            << event.frame << '\t';
        if (stop == UINT64_MAX) out << '-'; else out << stop;
        out << '\n';
    }
    if (!out.flush()) throw std::runtime_error("cannot write audio event log " + path.string());
}

InputSnapshot held_up() { InputSnapshot input; input.key_cuu = true; return input; }

} // namespace

int main(int argc, char** argv) {
    if (argc < 3 || argc > 4) {
        std::cerr << "usage: c4_audio_event_tests ORIGINAL_ASSET_ROOT ROUTE.input [EVENT_LOG.tsv]\n";
        return 2;
    }
    try {
        Driver d(argv[1]);
        auto route = game::InputScenario::load(argv[2]);
        // Segment 1: recorded two-lap race (menu Play, countdown, checkpoints, D/S, Space, finish).
        for (std::uint64_t frame = 0; frame <= route.last_frame(); ++frame) d.update(route.frame(frame));
        if (!d.until([&] { return d.state().finish_buttons_visible; }, 2000))
            throw std::runtime_error("two-lap route did not reach the results buttons");
        std::uint64_t race_starts = 1, reloads = 0;
        // Segment 2: restart from results, then a scripted race session.
        d.command(UiCommand::restart);
        if (!d.until([&] { return d.state().phase == GamePhase::race; }, 3000, held_up()))
            throw std::runtime_error("restart from results did not reach the race");
        ++race_starts;
        d.idle(200, held_up());
        InputSnapshot turbo = held_up(); turbo.key_s = true;                   // Up+S: turbo when charged
        d.idle(60, turbo);
        InputSnapshot wall = held_up(); wall.key_cur = true;                    // steer into the barriers
        d.idle(160, wall);
        d.idle(60, held_up());
        d.press(&InputSnapshot::key_d, held_up());                             // car -> robot
        d.idle(120, held_up());
        d.press(&InputSnapshot::key_s, held_up());                             // robot jump
        d.idle(60, held_up());
        d.press(&InputSnapshot::key_d, held_up());                             // robot -> car
        d.idle(120, held_up());
        d.press_esc();                                                         // pause
        d.idle(40);
        d.command(UiCommand::resume);
        d.idle(80, held_up());
        d.press_esc();
        d.idle(10);
        d.command(UiCommand::menu);                                            // pause -> menu
        d.idle(300);
        d.command(UiCommand::play);                                            // second load: tekrarLevel_yukle
        ++reloads;
        if (!d.until([&] { return d.state().phase == GamePhase::race; }, 4000, held_up()))
            throw std::runtime_error("menu reload did not reach the race");
        ++race_starts;
        d.idle(120, held_up());
        d.press_esc();
        d.idle(10);
        d.command(UiCommand::restart);                                         // pause -> restart
        if (!d.until([&] { return d.state().phase == GamePhase::race; }, 3000, held_up()))
            throw std::runtime_error("restart from pause did not reach the race");
        ++race_starts;
        d.idle(100, held_up());
        d.press_esc();
        d.idle(10);
        d.command(UiCommand::menu);
        d.idle(300);

        if (const auto error = d.audio().error(); !error.empty()) throw std::runtime_error("offline mixer: " + error);
        Audit a(d);
        audit(d, a, reloads, race_starts);
        camera_audit(d, a);
        if (argc == 4) write_log(d, a, argv[3]);
        std::cout << "audio events: " << d.log().size() << " over " << d.frames() << " ticks\n";
        for (const auto& note : a.notes) std::cout << "  " << note << '\n';
        if (a.failures()) {
            for (const auto& message : a.messages()) std::cerr << "FAIL: " << message << '\n';
            std::cerr << a.failures() << " audio event invariant violation(s)\n";
            return 1;
        }
        std::cout << "audio event invariants hold\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "c4_audio_event_tests: " << error.what() << '\n';
        return 1;
    }
}
