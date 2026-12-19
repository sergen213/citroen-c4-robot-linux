// --self-test: scripted gameplay checks on the real original assets, headless,
// offline audio, private XDG dirs. Every step reports measured values; a step
// that cannot be measured reports passed:false with the reason.
#include "core/headless.hpp"

#include "core/game_session.hpp"
#include "core/private_xdg.hpp"
#include "core/replay.hpp"
#include "core/self_test_route.hpp"
#include "core/source_clock.hpp"
#include "game/Ghost.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <memory>
#include <optional>
#include <random>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <system_error>
#include <unistd.h>
#include <vector>

#ifndef C4_VERSION
#define C4_VERSION "development"
#endif

namespace c4 {
namespace {
using game::GamePhase;
using game::InputSnapshot;
using game::UiCommand;
using physics::number;
using physics::Var;

constexpr std::array<std::string_view, 22> step_names{
    "asset_loading", "menu_navigation", "race_initialization", "countdown", "vehicle_acceleration",
    "steering", "braking", "boost", "transformation", "robot_movement", "return_to_vehicle",
    "collision_response", "checkpoint_progression", "race_completion", "camera_behavior",
    "audio_events", "hud_rendering", "restart", "save_persistence", "ghost_playback",
    "framerate_independence", "clean_shutdown"};

// The same 10-second script as tests/source_backend_compare.input.
constexpr std::string_view framerate_script = "0 Play 1\n0 Up 1\n192 C 1\n193 C 0\n288 Up 0\n";
constexpr std::uint64_t framerate_frames = 640;

struct Result {
    bool passed{};
    std::string detail;
};

class Report {
public:
    void add(std::string_view step, bool passed, std::string detail) {
        if (!results_.contains(std::string(step))) results_[std::string(step)] = {passed, std::move(detail)};
    }
    void stage_failed(std::string_view message) {
        errors_ += (errors_.empty() ? "" : "; ") + std::string(message);
    }
    std::string json(int& passed, int& failed) const {
        passed = failed = 0;
        std::string out = "{\n\"version\":1,\n\"runtime\":";
        quote(out, C4_VERSION);
        out += ",\n\"steps\":[";
        bool first = true;
        for (const auto name : step_names) {
            const auto found = results_.find(std::string(name));
            const Result result = found == results_.end()
                ? Result{false, "not measured: " + (errors_.empty() ? std::string("step never ran") : errors_)}
                : found->second;
            (result.passed ? passed : failed) += 1;
            out += first ? "\n" : ",\n";
            first = false;
            out += "{\"step\":";
            quote(out, name);
            out += ",\"passed\":";
            out += result.passed ? "true" : "false";
            out += ",\"detail\":";
            quote(out, result.detail);
            out += '}';
        }
        out += "\n],\n\"passed\":" + std::to_string(passed) + ",\n\"failed\":" + std::to_string(failed) + "\n}\n";
        return out;
    }

private:
    static void quote(std::string& out, std::string_view text) {
        static constexpr char hex[] = "0123456789abcdef";
        out += '"';
        for (const unsigned char byte : text) {
            if (byte == '"' || byte == '\\') { out += '\\'; out += static_cast<char>(byte); }
            else if (byte < 0x20) { out += "\\u00"; out += hex[byte >> 4]; out += hex[byte & 15]; }
            else out += static_cast<char>(byte);
        }
        out += '"';
    }
    std::map<std::string, Result, std::less<>> results_;
    std::string errors_;
};

std::string fmt(double value, int precision = 3) {
    std::ostringstream out;
    out << std::fixed << std::setprecision(precision) << value;
    return out.str();
}
double speed(const game::SharedState& s) { return std::abs(number(s.arac_ivme)); }
double wrap_degrees(double delta) {
    delta = std::fmod(delta + 180.0, 360.0);
    if (delta < 0) delta += 360.0;
    return delta - 180.0;
}
double distance_xy(physics::Vec3 a, physics::Vec3 b) { return std::hypot(a.x - b.x, a.y - b.y); }
double distance_xyz(physics::Vec3 a, physics::Vec3 b) { return std::hypot(a.x - b.x, a.y - b.y, a.z - b.z); }
std::string time_text(Var ticks) { // source race clock: 1/16 s ticks
    const double seconds = number(ticks) / 16.0;
    const int minutes = static_cast<int>(seconds / 60);
    std::ostringstream out;
    out << minutes << ':' << std::setw(6) << std::setfill('0') << std::fixed << std::setprecision(3)
        << seconds - minutes * 60;
    return out.str();
}
std::string phase_name(GamePhase phase) {
    switch (phase) {
    case GamePhase::menu: return "menu";
    case GamePhase::selection: return "selection";
    case GamePhase::intro: return "intro";
    case GamePhase::countdown: return "countdown";
    case GamePhase::race: return "race";
    case GamePhase::paused: return "paused";
    case GamePhase::results: return "results";
    }
    return "unknown";
}

// One headless session stepped one 32 Hz source tick at a time.
class Driver {
public:
    Driver(const Settings& settings, const assets::GpuImageRuntimeContext& context, bool persist_ghosts)
        : session_(settings, context, options(persist_ghosts)) {
        session_.set_viewport(settings.width, settings.height, settings.fullscreen);
        session_.observe_sounds([this](std::string_view name) { ++sounds_[std::string(name)]; });
    }
    Driver(const Driver&) = delete;
    Driver& operator=(const Driver&) = delete;
    ~Driver() { session_.observe_sounds({}); }

    void tick(InputSnapshot input = {}) {
        session_.update(input, {}, clock_.next_tick_seconds());
        clock_.advance();
        if (session_.audio().rendered_frames() != session_.source_frames() * 1500) ++audio_mismatches_;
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
    GameSession& session() { return session_; }
    const game::SharedState& state() const { return session_.state(); }
    const physics::Body& player() const { return session_.physics().body(session_.ids().p_aracgovde); }
    const physics::Body& body(game::EntityId id) const { return session_.physics().body(id); }
    std::uint64_t frames() const { return session_.source_frames(); }
    std::uint64_t audio_mismatches() const { return audio_mismatches_; }
    int sounds(std::string_view name) const {
        const auto found = sounds_.find(std::string(name));
        return found == sounds_.end() ? 0 : found->second;
    }

private:
    static GameSessionOptions options(bool persist_ghosts) {
        GameSessionOptions result;
        result.offline_audio = true;
        result.persist_ghosts = persist_ghosts;
        return result;
    }
    GameSession session_;
    SourceClock clock_{0};
    std::map<std::string, int, std::less<>> sounds_;
    std::uint64_t audio_mismatches_{};
};

InputSnapshot up() { InputSnapshot input; input.key_cuu = true; return input; }

void write_file(const std::filesystem::path& path, std::string_view text) {
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file.write(text.data(), static_cast<std::streamsize>(text.size()));
    if (!file.flush()) throw std::runtime_error("cannot write " + path.string());
}

// Shared audio evidence gathered across sessions.
struct AudioEvidence {
    std::uint64_t ticks{}, mismatches{};
    std::map<std::string, int, std::less<>> clips;
    void add(const Driver& driver, std::initializer_list<std::string_view> names) {
        ticks += driver.frames();
        mismatches += driver.audio_mismatches();
        for (const auto name : names) clips[std::string(name)] += driver.sounds(name);
    }
};

// Session A: menu, countdown, driving, camera, robot, pause/help, restart, menu return.
void gameplay_session(const Settings& settings, const assets::GpuImageRuntimeContext& context,
                      Report& report, AudioEvidence& audio) {
    const auto load_start = std::chrono::steady_clock::now();
    Driver driver(settings, context, false);
    const double load_seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - load_start).count();
    auto& session = driver.session();
    const auto& s = driver.state();
    const auto& ids = session.ids();
    const auto& visuals = session.visuals();
    {
        const auto& world = *session.scene().world;
        const bool ok = !world.entities.empty() && !world.models.empty() && !session.scene().instances.empty() &&
                        !session.scene().gpu_textures.empty() && !session.ui().frame().images.empty() &&
                        session.physics().size() == world.entities.size() && !ids.pickups.empty() &&
                        s.phase == GamePhase::menu;
        report.add("asset_loading", ok,
            "loaded in " + fmt(load_seconds, 2) + " s: " + std::to_string(world.entities.size()) + " world entities, " +
            std::to_string(world.models.size()) + " models, " + std::to_string(session.scene().instances.size()) +
            " render instances, " + std::to_string(session.scene().gpu_textures.size()) + " prepared textures, " +
            std::to_string(session.ui().frame().images.size()) + " UI images, " +
            std::to_string(session.physics().size()) + " physics bodies, " + std::to_string(ids.pickups.size()) +
            " pickups; start phase " + phase_name(s.phase));
    }

    // Menu → Play.
    std::string menu_detail = "start " + phase_name(s.phase);
    bool menu_ok = s.phase == GamePhase::menu;
    driver.command(UiCommand::play);
    menu_detail += "; Play -> " + phase_name(s.phase);
    menu_ok = menu_ok && s.phase == GamePhase::intro;

    // Intro and countdown with Up held throughout.
    std::set<int> skins;
    int countdown_frames{}, early_acceleration_frames{};
    bool reset_seen{};
    physics::Vec3 reset_position{};
    while (s.phase != GamePhase::race && driver.frames() < 3000) {
        const auto previous_reset = s.ghost_reset_ok;
        driver.tick(up());
        if (s.phase == GamePhase::countdown) {
            ++countdown_frames;
            skins.insert(visuals.at(ids.p_zamanlama).skin);
            if (s.arac_ivme.raw != 0 || s.ghost_yaris_start.raw != 0) ++early_acceleration_frames;
        }
        if (previous_reset == Var::literal(1) && s.ghost_reset_ok.raw == 0 && !reset_seen) {
            reset_seen = true;
            reset_position = driver.player().position;
        }
    }
    const int start_skin = visuals.at(ids.p_zamanlama).skin;
    {
        std::string seen;
        for (const int skin : skins) seen += (seen.empty() ? "" : ",") + std::to_string(skin);
        const bool reds = skins.contains(2) && skins.contains(3) && skins.contains(4) && skins.contains(5);
        report.add("countdown", s.phase == GamePhase::race && reds && start_skin == 6 && early_acceleration_frames == 0,
            std::to_string(countdown_frames) + " countdown frames with Up held; light skins seen {" + seen +
            "} (2-5 red stages), skin at race start " + std::to_string(start_skin) + " (6 green); " +
            std::to_string(early_acceleration_frames) + " frames with acceleration/start before green; " +
            std::to_string(driver.sounds("ses_zaman_red")) + " ses_zaman_red, " +
            std::to_string(driver.sounds("ses_zaman_green")) + " ses_zaman_green");
    }
    {
        const physics::Vec3 spawn{number(Var::literal(27685.279)), number(Var::literal(-32348.588)), 0};
        const bool ok = reset_seen && s.phase == GamePhase::race && s.oyun_oynanabilir == Var::literal(100) &&
                        reset_position.x == spawn.x && reset_position.y == spawn.y && s.race_lap == Var::literal(1) &&
                        s.checkpoint_no.raw == 0 && s.oyunici_panel_acik == Var::literal(1) &&
                        s.ghost_yaris_start == Var::literal(1);
        report.add("race_initialization", ok,
            "race reached at source frame " + std::to_string(driver.frames()) + "; reset boundary seen " +
            (reset_seen ? "yes" : "no") + " at (" + fmt(reset_position.x) + ", " + fmt(reset_position.y) +
            ") vs source spawn (" + fmt(spawn.x) + ", " + fmt(spawn.y) + "); readiness " +
            fmt(number(s.oyun_oynanabilir), 0) + ", lap " + fmt(number(s.race_lap), 0) + ", checkpoint " +
            fmt(number(s.checkpoint_no), 0) + ", HUD panel " + fmt(number(s.oyunici_panel_acik), 0) +
            ", race clock " + time_text(s.t_oyun_zaman));
    }

    // Acceleration.
    const auto drive_start = driver.player().position;
    const double v0 = speed(s);
    std::array<double, 3> samples{};
    int max_gear{};
    for (int n = 1; n <= 64; ++n) {
        driver.tick(up());
        max_gear = std::max(max_gear, static_cast<int>(number(s.arac_vites_no)));
        if (n == 16) samples[0] = speed(s);
        if (n == 32) samples[1] = speed(s);
        if (n == 64) samples[2] = speed(s);
    }
    const double driven = distance_xy(driver.player().position, drive_start);
    report.add("vehicle_acceleration", samples[0] > v0 && samples[1] > samples[0] && samples[2] > samples[1] && driven > 0,
        "Up held 64 frames from race start: speed " + fmt(v0) + " -> " + fmt(samples[0]) + " (16) -> " +
        fmt(samples[1]) + " (32) -> " + fmt(samples[2]) + " (64); body moved " + fmt(driven) +
        " units; highest gear " + std::to_string(max_gear));

    // HUD after real driving.
    {
        const int hud_speed = static_cast<int>(number(physics::var_abs(s.arac_ivme) * Var::literal(.8)));
        const auto quads = session.ui().frame().quads.size();
        const bool ok = s.oyunici_panel_acik == Var::literal(1) && s.hud_visible && s.hud_speed_visible &&
                        hud_speed > 0 && s.hud_vites_frame.raw != 0 && quads > 0 &&
                        s.timepanel_time_str != "ZAMAN 00:00.000";
        report.add("hud_rendering", ok,
            "panel open " + fmt(number(s.oyunici_panel_acik), 0) + ", hud_visible " + (s.hud_visible ? "1" : "0") +
            ", speed published " + std::to_string(hud_speed) + ", gear frame " + fmt(number(s.hud_vites_frame)) +
            ", motor frame " + fmt(number(s.hud_motor_frame)) + ", needle roll " + fmt(number(s.gauge_needle_roll)) +
            ", time panel \"" + s.timepanel_time_str + "\", lap panel \"" + s.timepanel_lap_str + "\", " +
            std::to_string(quads) + " UI quads composed");
    }

    // Steering while moving: straight, Left, Right; heading = body pan.
    {
        const auto heading_change = [&](InputSnapshot input, int frames) {
            const double before = driver.player().angles.x;
            for (int n = 0; n < frames; ++n) driver.tick(input);
            return wrap_degrees(driver.player().angles.x - before);
        };
        auto left = up();
        left.key_cul = true;
        auto right = up();
        right.key_cur = true;
        const double straight = heading_change(up(), 16);
        const double speed_left = speed(s);
        const double turned_left = heading_change(left, 16);
        const double turned_right = heading_change(right, 16);
        const bool ok = speed_left > 0 && turned_left * turned_right < 0 &&
                        std::abs(turned_left) > std::abs(straight) && std::abs(turned_right) > std::abs(straight);
        report.add("steering", ok,
            "16 frames each at speed " + fmt(speed_left) + ": heading change straight " + fmt(straight) +
            " deg, Left " + fmt(turned_left) + " deg, Right " + fmt(turned_right) + " deg");
    }

    // Braking vs coasting from comparable speeds.
    {
        for (int n = 0; n < 32; ++n) driver.tick(up());
        const double coast_from = speed(s);
        for (int n = 0; n < 16; ++n) driver.tick();
        const double coast_to = speed(s);
        for (int n = 0; n < 48; ++n) driver.tick(up());
        const double brake_from = speed(s);
        InputSnapshot down;
        down.key_cud = true;
        for (int n = 0; n < 16; ++n) driver.tick(down);
        const double brake_to = speed(s);
        const double coast_loss = coast_from - coast_to, brake_loss = brake_from - brake_to;
        report.add("braking", brake_loss > coast_loss && brake_loss > 0,
            "16 frames each: coasting " + fmt(coast_from) + " -> " + fmt(coast_to) + " (loss " + fmt(coast_loss) +
            "); Down " + fmt(brake_from) + " -> " + fmt(brake_to) + " (loss " + fmt(brake_loss) + ")");
    }

    // Camera: C cycles modes; target and view follow the body.
    {
        std::vector<int> modes{static_cast<int>(number(s.camera_tipno))};
        bool every_press_changed = true;
        for (int press = 0; press < 4; ++press) {
            InputSnapshot c = up();
            c.key_c = true;
            driver.tick(c);
            driver.tick(up());
            const int mode = static_cast<int>(number(s.camera_tipno));
            every_press_changed = every_press_changed && mode != modes.back();
            modes.push_back(mode);
        }
        const bool cycled = std::find(modes.begin() + 1, modes.end(), modes.front()) != modes.end();
        const auto body_before = driver.player().position;
        const auto camera_before = physics::native(s.camera_position);
        double max_target_gap{};
        for (int n = 0; n < 32; ++n) {
            driver.tick(up());
            max_target_gap = std::max(max_target_gap,
                distance_xyz(driver.body(ids.p_camera_target).position, driver.player().position));
        }
        const double body_moved = distance_xyz(driver.player().position, body_before);
        const double camera_moved = distance_xyz(physics::native(s.camera_position), camera_before);
        std::string sequence;
        for (const int mode : modes) sequence += (sequence.empty() ? "" : "->") + std::to_string(mode);
        const bool follows = body_moved > 0 && camera_moved > 0.5 * body_moved && max_target_gap < 0.5 * body_moved;
        report.add("camera_behavior", every_press_changed && cycled && follows,
            "camera_tipno over 4 C presses " + sequence + "; over 32 driving frames the body moved " +
            fmt(body_moved) + ", the camera moved " + fmt(camera_moved) + ", camera-target to body gap max " +
            fmt(max_target_gap));
    }

    // Pause/help/resume commands during the race.
    {
        driver.command(UiCommand::help);
        const auto help_phase = s.phase;
        const bool help_shown = s.help_visible;
        driver.command(UiCommand::close_help);
        const auto closed_phase = s.phase;
        const bool help_hidden = !s.help_visible;
        driver.press_esc();
        const auto esc_phase = s.phase;
        driver.command(UiCommand::resume);
        const auto resumed_phase = s.phase;
        menu_ok = menu_ok && help_phase == GamePhase::paused && help_shown && closed_phase == GamePhase::race &&
                  help_hidden && esc_phase == GamePhase::paused && resumed_phase == GamePhase::race;
        menu_detail += "; Help -> " + phase_name(help_phase) + " (help " + (help_shown ? "shown" : "hidden") +
                       "); CloseHelp -> " + phase_name(closed_phase) + "; Esc -> " + phase_name(esc_phase) +
                       "; Resume -> " + phase_name(resumed_phase);
    }

    // Transformation to robot.
    double robot_speed{};
    {
        driver.tick();
        InputSnapshot d;
        d.key_d = true;
        driver.tick(d);
        const bool activated = s.arac_durum_tip == Var::literal(1) && s.model_robot_ok == Var::literal(1);
        const auto first_frame = s.robot_frame_no;
        auto last_frame = first_frame;
        int changing_frames{}, last_change{};
        bool stayed_robot = true;
        for (int n = 1; n <= 128; ++n) {
            driver.tick();
            stayed_robot = stayed_robot && s.arac_durum_tip == Var::literal(1);
            if (s.robot_frame_no != last_frame) { ++changing_frames; last_change = n; }
            last_frame = s.robot_frame_no;
        }
        bool robot_shown = true;
        for (const auto id : {ids.p_robot_teker, ids.p_robot_mekanik, ids.p_robot_kaporta})
            robot_shown = robot_shown && !visuals.at(id).invisible;
        const bool car_hidden = visuals.at(ids.p_arac_cam).invisible;
        report.add("transformation", activated && stayed_robot && changing_frames > 1 && robot_shown && car_hidden,
            "D activated robot mode " + std::string(activated ? "yes" : "no") + "; robot animation frame changed on " +
            std::to_string(changing_frames) + " of 128 frames (last change at +" + std::to_string(last_change) +
            "); robot parts visible " + (robot_shown ? "yes" : "no") + ", car body hidden " +
            (car_hidden ? "yes" : "no") + "; robot_donus_wav started " + std::to_string(driver.sounds("robot_donus_wav")));

        const auto start = driver.player().position;
        for (int n = 0; n < 64; ++n) {
            driver.tick(up());
            robot_speed = std::max(robot_speed, speed(s));
        }
        const double moved = distance_xy(driver.player().position, start);
        report.add("robot_movement", s.arac_durum_tip == Var::literal(1) && moved > 0 && robot_speed > 0,
            "robot mode " + fmt(number(s.arac_durum_tip), 0) + "; Up held 64 frames: moved " + fmt(moved) +
            " units, peak speed " + fmt(robot_speed));
    }

    // Back to the car.
    {
        driver.tick();
        InputSnapshot d;
        d.key_d = true;
        driver.tick(d);
        int frames = 1;
        while ((s.arac_durum_tip.raw != 0 || s.model_robot_ok.raw != 0) && frames < 512) {
            driver.tick();
            ++frames;
        }
        const bool car_shown = !visuals.at(ids.p_arac_cam).invisible;
        report.add("return_to_vehicle", s.arac_durum_tip.raw == 0 && s.model_robot_ok.raw == 0 && frames > 1 && car_shown,
            "D in robot mode returned to the car after " + std::to_string(frames) + " frames; mode " +
            fmt(number(s.arac_durum_tip), 0) + ", car body visible " + (car_shown ? "yes" : "no"));
    }

    // Restart from pause.
    {
        for (int n = 0; n < 32; ++n) driver.tick(up());
        const auto clock_before = s.t_oyun_zaman;
        const auto position_before = driver.player().position;
        driver.press_esc();
        const auto paused = s.phase;
        driver.command(UiCommand::restart);
        int frames = 1;
        while (s.ghost_reset_ok.raw != 0 && frames < 256) { driver.tick(); ++frames; }
        // The race-start body clears ghost_reset_ok after the vehicle has run; the vehicle
        // restart (spawn pose, clock, fuel) observes it on the next frame, as
        // arac_fizik_restart does (arac_fizik.wdl:2014-2035).
        driver.tick();
        ++frames;
        const auto restart_position = driver.player().position;
        const physics::Vec3 spawn{number(Var::literal(27685.279)), number(Var::literal(-32348.588)), 0};
        const bool reset = s.ghost_reset_ok.raw == 0 && restart_position.x == spawn.x && restart_position.y == spawn.y &&
                           s.t_oyun_zaman.raw == 0 && s.race_lap == Var::literal(1) && s.turbo_ekle_miktar.raw == 0 &&
                           s.arac_durum_tip.raw == 0 && s.checkpoint_no.raw == 0;
        const auto countdown_phase = s.phase;
        int back_to_race{};
        while (s.phase != GamePhase::race && back_to_race < 1000) { driver.tick(); ++back_to_race; }
        report.add("restart", paused == GamePhase::paused && reset && countdown_phase == GamePhase::countdown &&
                                  s.phase == GamePhase::race,
            "before: clock " + time_text(clock_before) + ", body (" + fmt(position_before.x) + ", " +
            fmt(position_before.y) + "); Esc -> " + phase_name(paused) + ", Restart reset after " +
            std::to_string(frames) + " frames to body (" + fmt(restart_position.x) + ", " + fmt(restart_position.y) +
            "), clock " + time_text(s.t_oyun_zaman) + ", lap " + fmt(number(s.race_lap), 0) + ", phase " +
            phase_name(countdown_phase) + "; race again after " + std::to_string(back_to_race) + " frames");
    }

    // Pause → Menu.
    driver.press_esc();
    const auto pause_phase = s.phase;
    driver.command(UiCommand::menu);
    menu_ok = menu_ok && pause_phase == GamePhase::paused && s.phase == GamePhase::menu;
    menu_detail += "; Esc -> " + phase_name(pause_phase) + "; Menu -> " + phase_name(s.phase);
    report.add("menu_navigation", menu_ok, menu_detail);
    audio.add(driver, {"ses_zaman_red", "ses_zaman_green", "robot_donus_wav", "muzik_oyun_ses"});
}

struct RouteOutcome {
    bool finished{};
    Var record_ticks{};
};

// Session B: the earned normal-input two-lap route to Results, ghost saving on.
RouteOutcome route_session(const Settings& base, const assets::GpuImageRuntimeContext& context,
                           const std::filesystem::path& route, Report& report, AudioEvidence& audio,
                           const PrivateXdg& xdg) {
    Settings settings = base;
    settings.input_script = route;
    Driver driver(settings, context, true);
    const auto& s = driver.state();
    std::vector<std::pair<std::uint64_t, int>> checkpoints;
    std::uint64_t lap2_frame{}, results_frame{};
    int collisions{};
    double largest_loss{}, loss_speed{};
    std::uint64_t first_collision{};
    double max_reservoir{}, max_start_boost{}, max_top_speed{};
    int boost_frames{};
    int last_checkpoint = static_cast<int>(number(s.checkpoint_no));
    constexpr std::uint64_t limit = 30000;
    while (driver.frames() < limit && s.phase != GamePhase::results) {
        const double before = speed(s);
        driver.tick();
        if (s.crash_totaltime.raw == 0 && s.phase == GamePhase::race) {
            if (!collisions++) first_collision = driver.frames();
            if (before - speed(s) > largest_loss) { largest_loss = before - speed(s); loss_speed = before; }
        }
        const int checkpoint = static_cast<int>(number(s.checkpoint_no));
        if (checkpoint != last_checkpoint) checkpoints.emplace_back(driver.frames(), checkpoint);
        last_checkpoint = checkpoint;
        if (!lap2_frame && s.race_lap == Var::literal(2)) lap2_frame = driver.frames();
        max_reservoir = std::max(max_reservoir, number(s.turbo_ekle_miktar));
        max_start_boost = std::max(max_start_boost, number(s.start_turbo));
        max_top_speed = std::max(max_top_speed, number(s.arac_max_hiz));
        if (s.arac_turbo == Var::literal(5)) ++boost_frames;
    }
    if (s.phase == GamePhase::results) results_frame = driver.frames();

    report.add("collision_response", collisions > 0 && largest_loss > 0,
        std::to_string(collisions) + " frames with a processed wall/object contact on the route (first at source frame " +
        std::to_string(first_collision) + "); largest speed loss " + fmt(largest_loss) + " from " + fmt(loss_speed) +
        "; carp_* impact clips started " + std::to_string(driver.sounds("carp_high1_wav") + driver.sounds("carp_high2_wav") +
        driver.sounds("carp_high3_wav") + driver.sounds("carp_high4_wav")) + ", carp_surt_wav " +
        std::to_string(driver.sounds("carp_surt_wav")));
    report.add("boost", max_reservoir > 0 && boost_frames > 0 && max_top_speed > 350,
        "turbo reservoir peak " + fmt(max_reservoir) + " (pickups, turboal_ses_wav x" +
        std::to_string(driver.sounds("turboal_ses_wav")) + "), start boost peak " + fmt(max_start_boost) + ", " +
        std::to_string(boost_frames) + " frames with nitro (arac_turbo 5, nitro_start_wav x" +
        std::to_string(driver.sounds("nitro_start_wav")) + "), top-speed cap peak " + fmt(max_top_speed) + " (base 350)");
    {
        std::string sequence;
        int distinct{};
        int previous = -1;
        for (const auto& [frame, checkpoint] : checkpoints) {
            sequence += (sequence.empty() ? "" : ",") + std::to_string(checkpoint) + "@" + std::to_string(frame);
            if (checkpoint != previous) ++distinct;
            previous = checkpoint;
        }
        report.add("checkpoint_progression", distinct >= 2 && lap2_frame > 0,
            std::to_string(checkpoints.size()) + " checkpoint changes (value@frame): " + sequence + "; lap 2 at frame " +
            std::to_string(lap2_frame) + "; checkpoint events " + std::to_string(s.checkpoint_event_counter) +
            "; ses_checkpoint x" + std::to_string(driver.sounds("ses_checkpoint")) + ", ses_checkfinish x" +
            std::to_string(driver.sounds("ses_checkfinish")));
    }
    const bool finished = s.phase == GamePhase::results && s.game_over_ok == Var::literal(1) && s.race_lap == Var::literal(2);
    report.add("race_completion", finished,
        "phase " + phase_name(s.phase) + " at source frame " + std::to_string(results_frame ? results_frame : driver.frames()) +
        "; laps " + fmt(number(s.race_lap), 0) + ", game_over " + fmt(number(s.game_over_ok), 0) + ", final time " +
        time_text(s.t_oyun_zaman) + " (" + fmt(number(s.t_oyun_zaman), 0) + " ticks), time panel \"" +
        s.timepanel_time_str + "\"");

    // Ghost persisted under the private data dir and reloadable.
    {
        const auto path = game::local_ghost_path();
        const bool private_path = path.lexically_relative(xdg.data()).native().rfind("..", 0) != 0;
        std::string detail = "ghost path " + path.string() + (private_path ? " (private)" : " (NOT private)");
        bool ok = false;
        try {
            const auto ghost = game::load_ghost(path);
            if (!ghost) detail += "; file absent";
            else {
                ok = private_path && finished && ghost->record_ticks == s.local_ghost_ticks && !ghost->records.empty() &&
                     s.local_ghost_available;
                detail += "; " + std::to_string(std::filesystem::file_size(path)) + " bytes, " +
                          std::to_string(ghost->records.size()) + " records, record " + time_text(ghost->record_ticks) +
                          " vs session best " + time_text(s.local_ghost_ticks) + ", name \"" + ghost->name + "\"";
            }
        } catch (const std::exception& error) {
            detail += "; reload failed: " + std::string(error.what());
        }
        if (!s.record_error.empty()) detail += "; record_error: " + s.record_error;
        report.add("save_persistence", ok, detail);
    }
    audio.add(driver, {"turboal_ses_wav", "nitro_start_wav", "ses_checkpoint", "ses_checkfinish"});
    return {finished, s.local_ghost_ticks};
}

// Session C: a new session loads the saved ghost and samples it during a race, then quits.
void ghost_session(const Settings& settings, const assets::GpuImageRuntimeContext& context,
                   const RouteOutcome& route, Report& report, AudioEvidence& audio) {
    std::optional<game::GhostTrack> track;
    try { track = game::load_ghost(game::local_ghost_path()); } catch (const std::exception&) {}
    bool shutdown_ok = false;
    std::string shutdown_detail;
    {
        auto driver = std::make_unique<Driver>(settings, context, false);
        const auto& s = driver->state();
        const auto& ids = driver->session().ids();
        const bool loaded = s.local_ghost_available && route.finished && s.local_ghost_ticks == route.record_ticks;
        driver->command(UiCommand::select_local);
        while (s.phase != GamePhase::race && driver->frames() < 3000) driver->tick(up());
        int active_frames{}, matched{}, sampled{}, visible{};
        const auto ghost_start = driver->body(ids.p_ghost_arac).position;
        for (int n = 0; n < 160 && track; ++n) {
            driver->tick(up());
            if (!s.active_ghost) continue;
            ++active_frames;
            const auto sample = game::sample_ghost(*track, s.t_oyun_zaman);
            if (!sample) continue;
            ++sampled;
            const auto id = sample->record.mode ? ids.p_ghost_robo : ids.p_ghost_arac;
            const auto expected = physics::native(sample->record.position);
            const auto actual = driver->body(id).position;
            if (actual.x == expected.x && actual.y == expected.y && actual.z == expected.z) ++matched;
            if (!driver->session().visuals().at(id).invisible) ++visible;
        }
        const double ghost_moved = distance_xyz(driver->body(ids.p_ghost_arac).position, ghost_start);
        report.add("ghost_playback", loaded && track && active_frames > 0 && sampled > 0 && matched == sampled && ghost_moved > 0,
            std::string("new session loaded the saved ghost: ") + (loaded ? "yes" : "no") + " (" +
            time_text(s.local_ghost_ticks) + "); SelectLocal then race; over 160 race frames the ghost was active " +
            std::to_string(active_frames) + ", sampled " + std::to_string(sampled) + ", ghost body at the Ghost API sample " +
            std::to_string(matched) + ", drawn (not near-hidden) " + std::to_string(visible) + ", ghost car moved " +
            fmt(ghost_moved) + " units");

        driver->press_esc();
        const auto paused = s.phase;
        driver->command(UiCommand::menu);
        const auto menu = s.phase;
        driver->command(UiCommand::quit);
        const bool finished = driver->session().finished();
        audio.add(*driver, {});
        shutdown_detail = "Esc -> " + phase_name(paused) + ", Menu -> " + phase_name(menu) + ", Quit -> finished() " +
                          (finished ? "true" : "false");
        try {
            driver.reset();
            shutdown_ok = finished && paused == GamePhase::paused && menu == GamePhase::menu;
            shutdown_detail += "; session destroyed without exception";
        } catch (const std::exception& error) {
            shutdown_detail += "; destruction threw: " + std::string(error.what());
        }
    }
    report.add("clean_shutdown", shutdown_ok, shutdown_detail);
}

// Same script under many presentation cadences; only the 32 Hz SourceClock decides ticks.
void framerate_session(const Settings& base, const assets::GpuImageRuntimeContext& context,
                       const std::filesystem::path& script, Report& report) {
    Settings settings = base;
    settings.input_script = script;
    struct Cadence { std::string name; double hz; bool jitter; };
    const std::array<Cadence, 9> cadences{{{"30 Hz", 30, false}, {"60 Hz", 60, false}, {"90 Hz", 90, false},
        {"120 Hz", 120, false}, {"144 Hz", 144, false}, {"165 Hz", 165, false}, {"240 Hz", 240, false},
        {"1000 Hz (uncapped)", 1000, false}, {"jittered 1-50 ms", 0, true}}};
    std::optional<std::string> reference;
    std::string detail;
    bool all_equal = true;
    for (const auto& cadence : cadences) {
        GameSessionOptions options;
        options.offline_audio = true;
        options.persist_ghosts = false;
        GameSession session(settings, context, options);
        session.set_viewport(settings.width, settings.height, settings.fullscreen);
        constexpr std::uint64_t epoch = 7'000'000'000ULL;
        SourceClock clock(epoch);
        std::mt19937_64 random(20261219);
        std::uniform_int_distribution<std::uint64_t> jitter(1'000'000, 50'000'000);
        std::uint64_t now = epoch, presentations{}, max_catch_up{};
        while (session.source_frames() < framerate_frames) {
            now += cadence.jitter ? jitter(random) : static_cast<std::uint64_t>(1e9 / cadence.hz);
            ++presentations;
            std::uint64_t ran{};
            while (clock.due(now) && session.source_frames() < framerate_frames) {
                session.update({}, {}, clock.next_tick_seconds());
                clock.advance();
                ++ran;
            }
            max_catch_up = std::max(max_catch_up, ran);
        }
        const auto game = session.diagnostics();
        std::string state;
        for (const auto name : {"source_raw", "source_vector_raw", "source_array_raw", "source_state"})
            state += json_member(game, name);
        const bool equal = !reference || *reference == state;
        if (!reference) reference = state;
        all_equal = all_equal && equal;
        detail += (detail.empty() ? "" : "; ") + cadence.name + ": " + std::to_string(presentations) +
                  " presentations, max " + std::to_string(max_catch_up) + " ticks/presentation, " +
                  (equal ? "identical" : "DIFFERENT");
    }
    report.add("framerate_independence", all_equal,
        std::to_string(framerate_frames) + " source frames of the backend-compare script per cadence; final "
        "source_raw/source_vector_raw/source_array_raw/source_state (" + std::to_string(reference ? reference->size() : 0) +
        " bytes) compared byte for byte: " + detail);
}
} // namespace

int run_self_test(const Settings& base) {
    const auto started = std::chrono::steady_clock::now();
    Report report;
    try {
        PrivateXdg xdg;
        const auto context = headless_gpu_context();
        Settings settings = base;
        settings.self_test.clear();
        settings.input_script.clear();
        const auto route = xdg.root() / "race_two_lap.input";
        write_file(route, std::string_view(reinterpret_cast<const char*>(self_test_route.data()), self_test_route.size()));
        const auto script = xdg.root() / "source_backend_compare.input";
        write_file(script, framerate_script);
        AudioEvidence audio;
        const auto stage = [&](std::string_view name, auto&& body) {
            try { body(); }
            catch (const std::exception& error) {
                std::cerr << "self-test " << name << " stopped: " << error.what() << '\n';
                report.stage_failed(std::string(name) + " stopped: " + error.what());
            }
        };
        stage("gameplay session", [&] { gameplay_session(settings, context, report, audio); });
        RouteOutcome outcome;
        stage("route session", [&] { outcome = route_session(settings, context, route, report, audio, xdg); });
        stage("ghost session", [&] { ghost_session(settings, context, outcome, report, audio); });
        stage("framerate sessions", [&] { framerate_session(settings, context, script, report); });

        std::string clips;
        bool all_clips = true;
        for (const auto& [name, count] : audio.clips) {
            clips += (clips.empty() ? "" : ", ") + name + " x" + std::to_string(count);
            all_clips = all_clips && count > 0;
        }
        report.add("audio_events", audio.ticks > 0 && audio.mismatches == 0 && all_clips && !audio.clips.empty(),
            "offline mixer advanced exactly 1500 frames per tick on " + std::to_string(audio.ticks - audio.mismatches) +
            " of " + std::to_string(audio.ticks) + " ticks; original clips started at their events: " + clips);
    } catch (const std::exception& error) {
        std::cerr << "self-test setup failed: " << error.what() << '\n';
        report.stage_failed(std::string("setup failed: ") + error.what());
    }
    int passed{}, failed{};
    const auto json = report.json(passed, failed);
    {
        const auto& path = base.self_test;
        struct FileClose { void operator()(std::FILE* file) const noexcept { std::fclose(file); } };
        std::unique_ptr<std::FILE, FileClose> file(std::fopen(path.c_str(), "wbx"));
        if (!file || std::fwrite(json.data(), 1, json.size(), file.get()) != json.size() ||
            std::fclose(file.release()) != 0)
            throw std::system_error(errno ? errno : EIO, std::generic_category(),
                                    "cannot exclusively create self-test report: " + path.string());
    }
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
    std::cout << "Self-test: " << passed << " passed, " << failed << " failed in " << fmt(seconds, 1)
              << " s; report: " << base.self_test.string() << '\n';
    return failed == 0 ? 0 : 1;
}

} // namespace c4
