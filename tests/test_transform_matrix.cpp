// Car<->robot transformation matrix on the real original world through the
// actual GameRuntime (32 Hz source half-ticks). Every condition presses D for
// car->robot, waits for steady robot locomotion, presses D back and samples
// each tick: finite pose, floor clearance, per-tick velocity change, single
// collidable player body, one visible model, monotonic transition frames,
// attached parts, bounded mesh, phase-graph validity and camera state.
#include "GameState.hpp"
#include "InputScenario.hpp"
#include "RobotController.hpp"
#include "physics/NativeNumeric.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <map>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {
using namespace c4;
using physics::Vec3;
using physics::number;
using physics::v;
using Phase = game::RobotController::Phase;

void check(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}
double magnitude(Vec3 a) { return std::sqrt(a.x * a.x + a.y * a.y + a.z * a.z); }
double horizontal(Vec3 a) { return std::hypot(a.x, a.y); }
bool finite(Vec3 a) { return std::isfinite(a.x) && std::isfinite(a.y) && std::isfinite(a.z); }
double wrap180(double a) { a = std::fmod(a + 180.0, 360.0); return (a < 0 ? a + 360.0 : a) - 180.0; }
bool locomotion(int p) { return p >= int(Phase::running) && p <= int(Phase::idle); }
bool reversing(int p) { return p >= int(Phase::reverse_blend) && p <= int(Phase::reverse_inis); }
bool jumping(int p) { return p >= int(Phase::free_jump); }
const char* phase_name(int p) {
    static constexpr std::array<const char*, 19> names{"inactive", "conversion", "running", "slide", "coast",
        "brake", "idle", "reverse_blend", "reverse_fold", "reverse_donus", "reverse_inis", "free_jump",
        "rail_entry", "rail_slide", "rail_ground", "rail_exit", "hang_entry", "hang_loop", "hang_exit"};
    return p >= 0 && p < int(names.size()) ? names[std::size_t(p)] : "?";
}

// One-tick edges of robot_fizik.wdl's coroutine chain: robot_fizik_fx ->
// robot_kosma_fx family (D -> robot_geridonus_fx, S -> robot_zipla_fx) ->
// geridonus -> arac_fizik_fx. Several edges may run in one tick (calls before
// the callee's first wait(1)); inactive is never crossed mid-tick because the
// new car loop rejects D on its first iteration (arac_fizik.wdl:1140,1191).
bool edge(int a, int b) {
    const auto P = [](Phase p) { return int(p); };
    if (a == P(Phase::inactive)) return b == P(Phase::conversion);
    if (a == P(Phase::conversion)) return b == P(Phase::running);
    if (locomotion(a)) return locomotion(b) || b == P(Phase::reverse_blend) || b == P(Phase::reverse_fold) ||
                              b == P(Phase::free_jump) || b == P(Phase::rail_entry) || b == P(Phase::hang_entry);
    if (a == P(Phase::reverse_inis)) return b == P(Phase::inactive);
    if (reversing(a)) return b == a + 1;
    if (a == P(Phase::free_jump) || a == P(Phase::rail_exit) || a == P(Phase::hang_exit)) return b == P(Phase::running);
    if (a == P(Phase::rail_entry)) return b == P(Phase::rail_slide);
    if (a == P(Phase::rail_slide)) return b == P(Phase::rail_ground);
    if (a == P(Phase::rail_ground)) return b == P(Phase::rail_exit);
    if (a == P(Phase::hang_entry)) return b == P(Phase::hang_loop);
    if (a == P(Phase::hang_loop)) return b == P(Phase::hang_exit);
    return false;
}
bool reachable(int from, int to) {
    if (from == to) return true;
    std::array<bool, 19> seen{};
    std::vector<int> open{from};
    seen[std::size_t(from)] = true;
    while (!open.empty()) {
        const int a = open.back();
        open.pop_back();
        if (a == int(Phase::inactive) && a != from) continue;
        for (int b = 0; b < 19; ++b) {
            if (seen[std::size_t(b)] || !edge(a, b)) continue;
            if (b == to) return true;
            seen[std::size_t(b)] = true;
            open.push_back(b);
        }
    }
    return false;
}

struct Window { double max_dv{}, max_dvh{}; };
struct Metrics {
    std::string name;
    int conversion_ticks{}, steady_wait_ticks{}, reverse_ticks{}, settle_ticks{};
    std::array<int, 4> reverse_sub{};
    Window baseline, conversion, robot, reverse, car_after;
    double speed_before{}, speed_after_conversion{}, speed_after_reverse{};
    double min_clearance{1e9}, max_grounded_clearance{-1e9}, max_air_clearance{};
    double max_tilt{}, max_roll{};
    double max_vertex_radius{}, max_frame_step_within{}, max_frame_step_boundary{};
    int camera_occluded_ticks{}, jump_ticks{};
    double settle_pop{}, d_tick_ratio{}, quirk_dv{}, contact_dvh{}, max_visual_excess{};
    std::vector<std::string> air_phases;
    std::string back_phase{"any"};
    int latch_ticks{};
    std::map<std::string, double> boundary_steps;
};

struct VertexSet { game::EntityId id; std::vector<std::uint32_t> vertices; std::vector<Vec3> previous; };
} // namespace

int main(int argc, char** argv) {
    if (argc < 3) {
        std::cerr << "usage: c4_transform_matrix_tests ORIGINAL_ASSET_ROOT TURBO_ROUTE_INPUT [--trace]\n";
        return 2;
    }
    const bool trace = argc > 3 && std::string_view(argv[3]) == "--trace";
    try {
        const std::filesystem::path root(argv[1]);
        const std::filesystem::path turbo_route(argv[2]);
        constexpr std::array<std::string_view, 1> names{"bogazici.wmb"};
        const auto resources = assets::resolve_resources(root / "C4.wrs", names);
        auto world = assets::load_world(resources.at(0));
        game::SharedState state;
        std::vector<game::VisualState> visuals;
        auto ids = game::bootstrap_game(world, root, state, visuals);
        physics::PhysicsWorld physics(world);
        audio::Audio audio(48000, audio::Mode::Offline);
        game::GameRuntime runtime(world, physics, audio, state, ids, visuals, root);
        auto& context = runtime.context();

        const std::array robot_parts{ids.p_robot_teker, ids.p_robot_mekanik, ids.p_robot_farcam,
                                     ids.p_robot_fargovde, ids.p_robot_camlar, ids.p_robot_kaporta};
        const std::array car_parts{ids.p_arac_cam, ids.p_far_govde, ids.p_far_cam, ids.p_arac_ontakim,
                                   ids.p_arac_koltuk, ids.p_arac_direx, ids.p_arac_kaporta, ids.p_arac_ayna};
        const std::array wheels{ids.p_fsolteker, ids.p_fsagteker, ids.p_bsolteker, ids.p_bsagteker};
        // Every other player component must be passable: the car body is the only
        // collidable player hull in both modes (arac_fizik.wdl:41-283).
        std::vector<game::EntityId> passable_parts{ids.p_camera_target, ids.p_arac_tekerler, ids.p_arac_arkafar,
            ids.p_arac_arkaglow, ids.p_arac_golge, ids.p_robot_golge, ids.p_ic_camlar, ids.p_ic_turbo,
            ids.p_ic_panel, ids.p_ic_tavan, ids.p_ic_simit, ids.p_ic_rakam0, ids.p_ic_rakam1, ids.p_ic_rakam2};
        passable_parts.insert(passable_parts.end(), robot_parts.begin(), robot_parts.end());
        passable_parts.insert(passable_parts.end(), car_parts.begin(), car_parts.end());
        passable_parts.insert(passable_parts.end(), wheels.begin(), wheels.end());

        std::vector<VertexSet> robot_vertices, car_vertices;
        const auto vertex_set = [&](game::EntityId id) {
            VertexSet set{id, {}, {}};
            const auto count = context.group(id).source_vertices.size();
            check(count > 0, "player component has no original vertices");
            const std::size_t stride = std::max<std::size_t>(1, count / 48);
            for (std::size_t n = 1; n <= count; n += stride) set.vertices.push_back(std::uint32_t(n));
            return set;
        };
        for (auto id : robot_parts) robot_vertices.push_back(vertex_set(id));
        for (auto id : car_parts) car_vertices.push_back(vertex_set(id));

        std::uint64_t frame{};
        game::InputSnapshot latest_input{};
        game::FrameTiming latest_timing{};
        const auto robot_phase = [&] {
            const auto text = runtime.diagnostics();
            constexpr std::string_view token = "\"robot_phase\":";
            const auto offset = text.find(token);
            check(offset != std::string::npos, "missing robot_phase diagnostic");
            int value{};
            const char* first = text.data() + offset + token.size();
            check(std::from_chars(first, text.data() + text.size(), value).ec == std::errc{}, "bad robot_phase");
            return value;
        };
        const auto step = [&](game::InputSnapshot input = {}, game::UiCommand command = game::UiCommand::none) {
            const game::FrameTiming timing{v(.5), ++frame, static_cast<double>(frame) / 32};
            latest_input = input;
            latest_timing = timing;
            runtime.advance_source_processes(input, timing);
            if (command != game::UiCommand::none) runtime.dispatch_ui_command(command, input, timing);
            runtime.finish_source_frame(input, timing);
            runtime.publish_draw_frame();
        };
        const auto floor_clearance = [&] {
            const auto& body = physics.body(ids.p_aracgovde);
            constexpr auto mode = physics::Mode::ignore_me | physics::Mode::ignore_passable | physics::Mode::ignore_flag2 |
                                  physics::Mode::ignore_content | physics::Mode::ignore_push |
                                  physics::Mode::ignore_sprites | physics::Mode::use_box;
            const auto hit = physics.trace(body.position, body.position - Vec3{0, 0, 1000}, mode, ids.p_aracgovde);
            return hit.trace_hit ? hit.distance : 1000.0;
        };
        // Body-local vertex positions (part posed at the identity) isolate mesh
        // deformation from world motion.
        const auto local_vertices = [&](VertexSet& set, double& radius, double& step_max) {
            auto& body = physics.body(set.id);
            const auto saved_position = body.position;
            const auto saved_angles = body.angles;
            body.position = {};
            body.angles = {};
            const auto sample = context.visuals.at(set.id).sample;
            std::vector<Vec3> now;
            now.reserve(set.vertices.size());
            for (auto n : set.vertices) {
                const auto p = physics.vec_for_vertex(set.id, n, sample);
                check(finite(p), "non-finite animated vertex");
                radius = std::max(radius, magnitude(p));
                now.push_back(p);
            }
            body.position = saved_position;
            body.angles = saved_angles;
            if (set.previous.size() == now.size())
                for (std::size_t n = 0; n < now.size(); ++n) step_max = std::max(step_max, magnitude(now[n] - set.previous[n]));
            set.previous = std::move(now);
        };

        const auto reach_race = [&] {
            step({}, game::UiCommand::play);
            while (state.phase != game::GamePhase::race) step();
            check(state.ghost_yaris_start == v(1) && state.ghost_reset_ok == v(0), "race did not start");
        };
        const auto restart = [&] {
            step({.key_esc = true, .key_esc_pressed = true});
            check(state.phase == game::GamePhase::paused, "Esc did not pause");
            runtime.dispatch_ui_command(game::UiCommand::restart, latest_input, latest_timing);
            while (state.ghost_reset_ok != v(0)) step();
            while (state.phase != game::GamePhase::race) step();
            check(robot_phase() == int(Phase::inactive) && state.model_robot_ok == v(0) && state.arac_durum_tip == v(0),
                  "restart retained robot state");
            check(state.ghost_yaris_start == v(1), "restart did not reach green light");
        };

        // ---- Per-tick sampler ------------------------------------------------
        struct Tracker {
            int phase{int(Phase::inactive)};
            Vec3 position{}, displacement{};
            bool have_displacement{};
            int quirk_ticks{};
            double speed{};
            Vec3 shown{};
            bool have_shown{};
            double frame_value{};
            int frame_phase{-1};
        } tracker;
        Metrics* metrics = nullptr;
        Window* window = nullptr;
        const auto reset_tracker = [&] {
            tracker = {};
            tracker.phase = robot_phase();
            tracker.position = physics.body(ids.p_aracgovde).position;
            for (auto& set : robot_vertices) set.previous.clear();
            for (auto& set : car_vertices) set.previous.clear();
        };
        // Runs one tick and validates every invariant; returns new robot phase.
        const auto tick = [&](game::InputSnapshot input) {
            const int before = tracker.phase;
            step(input);
            const int now = robot_phase();
            auto& m = *metrics;
            const std::string where = m.name + " frame " + std::to_string(frame) + " " + phase_name(before) + "->" + phase_name(now);
            check(reachable(before, now), "invalid phase transition: " + where);
            tracker.phase = now;

            const auto& body = physics.body(ids.p_aracgovde);
            check(finite(body.position) && finite(body.angles), "non-finite body pose: " + where);
            m.max_tilt = std::max(m.max_tilt, std::abs(wrap180(body.angles.y)));
            m.max_roll = std::max(m.max_roll, std::abs(wrap180(body.angles.z)));
            check(m.max_tilt < 90 && m.max_roll < 90, "body flipped (|tilt| or |roll| >= 90): " + where);

            const Vec3 displacement = body.position - tracker.position;
            tracker.position = body.position;
            // A robot locomotion coroutine moves, then hands off (D: robot_geridonus_fx,
            // S: robot_zipla_fx, speed/brake/release: robot_hizlan/fren/yavasla_fx), and the
            // callee's first loop iteration moves again before its wait(1)
            // (robot_fizik.wdl:3953-4030, 2681-2747, 1079-1084): that tick carries up to two
            // source moves, and the following tick returns to one.
            if (before != now && (locomotion(before) || (jumping(before) && reversing(now)))) {
                tracker.quirk_ticks = 2;
                const double previous = magnitude(tracker.displacement);
                if (tracker.have_displacement && previous > 1e-3)
                    m.d_tick_ratio = std::max(m.d_tick_ratio, magnitude(displacement) / previous);
            }
            if (tracker.have_displacement && window) {
                const Vec3 dv = displacement - tracker.displacement;
                if (tracker.quirk_ticks > 0) m.quirk_dv = std::max(m.quirk_dv, magnitude(dv));
                else if (state.collision_ok == v(1)) {
                    // Barrier contact: collision attenuation/glide may stop and release the
                    // body (robot_fizik.wdl:310-390) but never move it faster than its own
                    // commanded 0.689*arac_ivme*time step plus the robot stride offset.
                    m.contact_dvh = std::max(m.contact_dvh, horizontal(dv));
                    const double commanded = 0.689 * std::max(std::abs(number(state.arac_ivme)), tracker.speed) * 0.5;
                    check(horizontal(displacement) <= commanded * 1.25 + 16, "barrier contact launched the body: " + where);
                } else {
                    window->max_dv = std::max(window->max_dv, magnitude(dv));
                    window->max_dvh = std::max(window->max_dvh, horizontal(dv));
                }
            }
            if (tracker.quirk_ticks > 0) --tracker.quirk_ticks;
            tracker.displacement = displacement;
            tracker.have_displacement = true;
            tracker.speed = std::abs(number(state.arac_ivme));

            const double clearance = floor_clearance();
            const bool grounded = state.c4_havadongu_no == v(0);
            m.min_clearance = std::min(m.min_clearance, clearance);
            if (grounded) m.max_grounded_clearance = std::max(m.max_grounded_clearance, clearance);
            else m.max_air_clearance = std::max(m.max_air_clearance, clearance);

            // Single collidable player hull.
            check(!body.flags.passable, "player body became passable: " + where);
            for (auto id : passable_parts) check(physics.body(id).flags.passable, "extra collidable player body: " + where);

            // Exactly one model shown, every part of it together.
            const auto all = [&](const auto& parts, bool hidden) {
                return std::all_of(parts.begin(), parts.end(), [&](auto id) { return context.visuals.at(id).invisible == hidden; });
            };
            const bool robot_shown = all(robot_parts, false), robot_hidden = all(robot_parts, true);
            const bool car_shown = all(car_parts, false), car_hidden = all(car_parts, true);
            check((robot_shown && car_hidden) || (robot_hidden && car_shown), "model visibility inconsistent: " + where);
            const bool robot_model = robot_shown;
            check(robot_model == (now != int(Phase::inactive) && now != int(Phase::reverse_inis)) ||
                      (now == int(Phase::inactive) && before == int(Phase::reverse_donus)),
                  "shown model disagrees with robot phase: " + where);
            if (!robot_model && now == int(Phase::inactive) && state.model_robot_ok == v(0)) {
                const bool wheels_shown = std::all_of(wheels.begin(), wheels.end(), [&](auto id) { return !context.visuals.at(id).invisible; });
                check(wheels_shown && context.visuals.at(ids.p_arac_tekerler).invisible, "car wheels not restored: " + where);
            }

            // Parts attached to the body (or the source camera target in path poses).
            const auto& target = physics.body(ids.p_camera_target);
            const auto attached = [&](game::EntityId id) {
                const auto& p = physics.body(id);
                const auto same = [&](const physics::Body& b) {
                    return magnitude(p.position - b.position) < 1e-6 && magnitude(p.angles - b.angles) < 1e-6;
                };
                return same(body) || same(target);
            };
            if (robot_model) for (auto id : robot_parts) check(attached(id), "detached robot part: " + where);
            else for (auto id : car_parts) check(attached(id), "detached car part: " + where);
            // Visible model root motion (what the player sees), across model swaps too.
            const Vec3 shown = physics.body(robot_model ? ids.p_robot_mekanik : ids.p_arac_kaporta).position;
            // Path phases are exempt: there the shown robot rides the rail/hang path
            // animation (camera target), not the commanded body step.
            if (tracker.have_shown && window && window != &m.baseline && !jumping(before) && !jumping(now)) {
                const double step = horizontal(shown - tracker.shown);
                const double commanded = 0.689 * std::max(std::abs(number(state.arac_ivme)), tracker.speed) * 0.5;
                m.max_visual_excess = std::max(m.max_visual_excess, step - commanded);
                check(step <= 2 * commanded + 16, "shown model jumped " + std::to_string(step) + " units: " + where);
            }
            tracker.shown = shown;
            tracker.have_shown = true;

            // Mesh bounds and per-tick deformation.
            double radius{}, step_max{};
            for (auto& set : robot_model ? robot_vertices : car_vertices) local_vertices(set, radius, step_max);
            for (auto& set : robot_model ? car_vertices : robot_vertices) set.previous.clear();
            m.max_vertex_radius = std::max(m.max_vertex_radius, radius);
            check(radius < 1000, "exploded mesh (vertex radius " + std::to_string(radius) + "): " + where);
            if (now == before) m.max_frame_step_within = std::max(m.max_frame_step_within, step_max);
            else {
                m.max_frame_step_boundary = std::max(m.max_frame_step_boundary, step_max);
                auto& worst = m.boundary_steps[std::string(phase_name(before)) + "->" + phase_name(now)];
                worst = std::max(worst, step_max);
            }

            // Monotonic single-clip transition frames.
            const bool robot_clip = now == int(Phase::conversion) || now == int(Phase::reverse_fold) || now == int(Phase::reverse_donus);
            const bool car_clip = now == int(Phase::reverse_inis) || (now == int(Phase::inactive) && state.model_robot_ok == v(2));
            if (before == int(Phase::reverse_inis) && now == int(Phase::inactive)) {
                // Original quirk: robot_geridonus_fx runs arac_animate_fx(0,loc_i,..)'s first
                // iteration, then arac_fizik_fx() immediately re-poses every car part at
                // "inis" 100 (arac_fizik.wdl:1104-1113) before the tick ends; the settle loop
                // (arac_fizik.wdl:381-401) resumes from loc_i on the next tick.
                const double value = number(context.visuals.at(ids.p_arac_kaporta).frame);
                m.settle_pop = value - tracker.frame_value;
                tracker.frame_phase = -1;
            } else if (robot_clip || car_clip) {
                const double value = number(context.visuals.at(robot_clip ? ids.p_robot_mekanik : ids.p_arac_kaporta).frame);
                const int key = car_clip ? 100 : now;
                if (tracker.frame_phase == key) {
                    const double delta = value - tracker.frame_value;
                    check(now == int(Phase::reverse_donus) ? delta <= 0 : delta >= 0, "animation frame snapped backwards: " + where);
                }
                tracker.frame_phase = key;
                tracker.frame_value = value;
            } else tracker.frame_phase = -1;

            // Camera.
            const auto camera = physics::native(state.camera_position);
            check(finite(camera) && finite(target.position) && finite(physics::native(state.camera_angles)), "non-finite camera: " + where);
            check(magnitude(camera - body.position) < 5000, "camera detached from player: " + where);
            constexpr auto sight = physics::Mode::ignore_me | physics::Mode::ignore_passable | physics::Mode::ignore_content |
                                   physics::Mode::ignore_push | physics::Mode::ignore_sprites;
            if (physics.trace(target.position + Vec3{0, 0, 40}, camera, sight, ids.p_aracgovde).trace_hit) ++m.camera_occluded_ticks;
            if (trace)
                std::printf("%s f%llu %s pos=(%.1f,%.1f,%.1f) ang=(%.1f,%.1f,%.1f) ivme=%.2f clear=%.2f air=%d coll=%d turbo=%.0f\n",
                            m.name.c_str(), static_cast<unsigned long long>(frame), phase_name(now), body.position.x,
                            body.position.y, body.position.z, body.angles.x, body.angles.y, body.angles.z,
                            number(state.arac_ivme), clearance, int(!grounded), int(state.collision_ok == v(1)),
                            number(state.arac_turbo));
            return now;
        };

        // ---- Scenario pieces -------------------------------------------------
        using Input = game::InputSnapshot;
        using Hold = std::function<Input(int)>;
        std::vector<Metrics> results;
        const auto with_d = [](Input in) { in.key_d = true; return in; };
        const auto begin = [&](const std::string& name) {
            restart();
            Metrics m;
            m.name = name;
            return m;
        };
        const auto drive = [&](Input in, int ticks) { for (int n = 0; n < ticks; ++n) tick(in); };
        // robot_fizik_fx: loc_i += 6.25/0.7*time below 86.666, else 6.25/0.925*time,
        // until > 100 (robot_fizik.wdl:4074-4076). At time=0.5 that is 20+4 updates.
        constexpr int conversion_updates = 24;
        // D: car -> robot. Returns the first non-conversion phase.
        const auto to_robot = [&](Metrics& m, const Hold& hold, int& t) {
            m.speed_before = number(state.arac_ivme);
            check(robot_phase() == int(Phase::inactive) && state.arac_durum_tip == v(0), m.name + ": not in car mode before D");
            window = &m.conversion;
            int p = tick(with_d(hold(t++)));
            check(p == int(Phase::conversion), m.name + ": D did not start conversion (phase " + phase_name(p) + ")");
            while (p == int(Phase::conversion)) {
                ++m.conversion_ticks;
                check(m.conversion_ticks <= conversion_updates, m.name + ": conversion overran");
                p = tick(hold(t++));
            }
            check(m.conversion_ticks == conversion_updates, m.name + ": conversion length depends on input/state");
            m.speed_after_conversion = number(state.arac_ivme);
            window = &m.robot;
            return p;
        };
        const auto wait_steady = [&](Metrics& m, const Hold& hold, int& t, int needed) {
            int p = tracker.phase;
            for (int steady = 0; steady < needed;) {
                check(++m.steady_wait_ticks < 800, m.name + ": robot never became steady (phase " + phase_name(p) + ")");
                p = tick(hold(t++));
                steady = locomotion(p) ? steady + 1 : 0;
            }
            return p;
        };
        // Reverse chain plus car settling; `p` is the phase after the D tick.
        const auto finish_reverse = [&](Metrics& m, const Hold& hold, int& t, int p) {
            check(reversing(p), m.name + ": D did not start reverse (phase " + phase_name(p) + ")");
            window = &m.reverse;
            while (p != int(Phase::inactive)) {
                check(reversing(p), m.name + ": reverse left its chain");
                ++m.reverse_ticks;
                ++m.reverse_sub[std::size_t(p - int(Phase::reverse_blend))];
                check(m.reverse_ticks < 128, m.name + ": reverse never finished");
                p = tick(hold(t++));
            }
            m.speed_after_reverse = number(state.arac_ivme);
            while (state.model_robot_ok != v(0)) {
                ++m.settle_ticks;
                check(m.settle_ticks < 128, m.name + ": car settling never finished");
                p = tick(hold(t++));
            }
            window = &m.car_after;
            for (int n = 0; n < 16; ++n) p = tick(hold(t++));
            check(p == int(Phase::inactive) && state.arac_durum_tip == v(0), m.name + ": car mode not restored");
        };
        // D back. Inside a locomotion entry blend the source only latches loc_donus
        // (robot_fizik.wdl:2196,2320,2727,3184,3632...) and reverses once the blend ends
        // (<= 0.3 s, 10 ticks); elsewhere the reverse starts on the D tick.
        const auto to_car = [&](Metrics& m, const Hold& hold, int& t) {
            const int pressed_in = tracker.phase;
            int p = tick(with_d(hold(t++)));
            while (!reversing(p)) {
                check(p == pressed_in && ++m.latch_ticks <= 10, m.name + ": D back was neither applied nor latched (phase " +
                                                                    phase_name(p) + ")");
                p = tick(hold(t++));
            }
            finish_reverse(m, hold, t, p);
        };
        const auto finish = [&](Metrics& m) {
            check(m.min_clearance > -2.0, m.name + ": body penetrated floor by " + std::to_string(-m.min_clearance));
            check(m.max_grounded_clearance <= 2.0, m.name + ": grounded body floated " + std::to_string(m.max_grounded_clearance));
            // Horizontal: vertical steps include real gravity/landing (c4_yercekimi_fx runs in both loops).
            check(m.conversion.max_dvh <= 16 && m.reverse.max_dvh <= 16,
                  m.name + ": transformation velocity jump " + std::to_string(std::max(m.conversion.max_dvh, m.reverse.max_dvh)));
            check(m.d_tick_ratio <= 2.2, m.name + ": D tick moved more than the two source moves (ratio " + std::to_string(m.d_tick_ratio) + ")");
            metrics = nullptr;
            window = nullptr;
            results.push_back(std::move(m));
        };
        // back_phase >= 0: press D back only once the robot dwells in that locomotion
        // phase; latch: press it on the phase's first tick, inside its entry blend, where
        // the source only latches loc_donus and reverses after the blend.
        const auto run_condition = [&](const std::string& name, const std::function<void()>& prepare, const Hold& hold,
                                       int back_phase = -1, bool latch = false) {
            Metrics m = begin(name);
            metrics = &m;
            reset_tracker();
            window = &m.baseline;
            prepare();
            int t = 0;
            to_robot(m, hold, t);
            int p = wait_steady(m, hold, t, back_phase >= 0 ? 1 : 32);
            if (back_phase >= 0) {
                // Entry blends last <= 0.3 s (10 ticks); dwell 12 to press D after them.
                for (int dwell = 0, previous = p; dwell < (latch ? 1 : 12); previous = p) {
                    check(++m.steady_wait_ticks < 1200, m.name + ": robot never reached " + phase_name(back_phase));
                    p = tick(hold(t++));
                    dwell = p == back_phase && (dwell > 0 || !latch || previous != back_phase) ? dwell + 1 : 0;
                }
                m.back_phase = phase_name(back_phase);
            }
            const bool blend_entry = p == int(Phase::idle) || p == int(Phase::brake) || p == int(Phase::coast);
            to_car(m, hold, t);
            if (latch) check(m.latch_ticks > 0, m.name + ": D inside the entry blend reversed immediately");
            else if (back_phase >= 0) check(m.latch_ticks == 0, m.name + ": D after the entry blend was delayed");
            check((m.reverse_sub[0] > 0) == blend_entry,
                  m.name + ": reverse entry type differs from robot_geridonus_fx call site (blend only from idle/brake/coast)");
            finish(m);
        };

        reach_race();

        const Input none{}, up{.key_cuu = true}, down{.key_cud = true}, up_left{.key_cuu = true, .key_cul = true};
        const auto hold = [](Input in) { return Hold([in](int) { return in; }); };
        // Steers `in` along the original ghost's racing line north of the grid (race-012
        // original-ghost-route samples 15-39, then 80: through the barrier gap at
        // y~-19600 onto the long straight between paths 15/16).
        const auto racing_line = [&](Input in) {
            static constexpr std::array<Vec3, 9> line{{{28319, -26452, 0}, {28218, -24821, 0}, {27777, -23173, 0},
                {27438, -21473, 0}, {27285, -19582, 0}, {27229, -17570, 0}, {27096, -12531, 0}, {27052, -9743, 0},
                {26804, 37622, 0}}};
            const auto& b = physics.body(ids.p_aracgovde);
            const auto next = std::find_if(line.begin(), line.end() - 1, [&](Vec3 w) { return w.y > b.position.y + 400; });
            const Vec3 waypoint = *next;
            const double bearing = std::atan2(waypoint.y - b.position.y, waypoint.x - b.position.x) * 180 / 3.14159265358979;
            const double error = wrap180(bearing - b.angles.x);
            in.key_cul = error > 1.5;
            in.key_cur = error < -1.5;
            return in;
        };
        run_condition("stationary", [&] { drive(none, 8); }, hold(none));
        run_condition("accelerating", [&] { drive(up, 40); }, hold(up));
        run_condition("braking", [&] {
            drive(up, 48);
            drive(down, 6);
            check(state.arac_ivme > v(20), "braking condition lost all speed before D");
        }, hold(down));
        run_condition("turning", [&] { drive(up, 40); drive(up_left, 12); }, hold(up_left));
        run_condition("boosting", [&] {
            // Recorded race-012 route from the green light: reverse to the turbo pickup
            // behind the grid, turn, and fire the first turbo (route frames 345-578).
            auto route = game::InputScenario::load(turbo_route);
            bool collected = false;
            for (std::uint64_t n = 1; !route.finished(n); ++n) {
                tick(route.frame(n));
                collected |= state.turbo_ekle_miktar > v(0);
            }
            check(collected, "turbo route collected no original pickup");
            for (int n = 0; state.arac_turbo != v(5) || n < 8; ++n) {
                check(n < 32, "turbo not active before D");
                tick({.key_cuu = true, .key_s = true});
            }
        }, // S stays held on the D tick only: in robot mode S is jump.
            [&](int t) { return t == 0 ? Input{.key_cuu = true, .key_s = true} : up; });
        run_condition("reversing_car", [&] {
            drive(down, 30);
            check(state.arac_ivme < v(0), "car is not reversing before D");
        }, hold(down));
        run_condition("near_obstacle", [&] {
            // Up+Left from the grid scrapes the left barrier within the first second.
            for (int n = 0; state.collision_ok != v(1); ++n) {
                check(n < 64, "obstacle condition never touched a barrier");
                tick(up_left);
            }
        }, hold(up_left));
        run_condition("car_airborne", [&] {
            drive(none, 8);
            // Harness: drop the stationary car from 120 units; real source gravity then
            // runs. arac_fizik.wdl:1140 has no ground gate on D.
            physics.body(ids.p_aracgovde).position.z += 120;
            drive(none, 2);
            check(state.c4_havadongu_no == v(1) && floor_clearance() > 50, "car is not airborne before D");
        }, hold(none));

        // Robot "airborne": S jump (free robot_bosazipla_fx on open road, rail robot_raya_cik
        // chain beside path 16), with D mashed every jump tick. Neither jump coroutine reads
        // key_d, so the jump must be tick-identical to the run without D; D still held at
        // landing then reverses from robot_kosma_fx's first iteration.
        const auto free_jump = [&](Metrics& m, int& t) {
            wait_steady(m, hold(none), t, 32);
            window = &m.robot;
            return tick({.key_s = true});
        };
        const auto rail_jump = [&](Metrics& m, int&) {
            // Run north, then steer onto the line of path 16 (anchors x~27325, heading +y)
            // and jump once within reach: acquire_path selects the rail (robot_fizik.wdl).
            window = &m.robot;
            drive(up, 300);
            for (int n = 0; n < 400; ++n) {
                const auto& b = physics.body(ids.p_aracgovde);
                const double gap = b.position.x - 27325;
                const double error = wrap180(b.angles.x - (90 + std::clamp(gap / 20, -25.0, 25.0)));
                const bool go = std::abs(gap) < 350 && std::abs(wrap180(b.angles.x - 90)) < 25;
                const int p = tick({.key_cuu = true, .key_cul = error < -2, .key_cur = error > 2, .key_s = go});
                if (go) return p;
            }
            throw std::runtime_error(m.name + ": robot never reached path 16");
        };
        const std::array<std::pair<std::string, std::function<int(Metrics&, int&)>>, 2> jumps{{
            {"robot_jump", free_jump}, {"robot_rail", rail_jump}}};
        for (const auto& [name, start_jump] : jumps) {
            int reference_jump_ticks = -1;
            std::vector<std::string> reference_phases;
            for (const bool mash : {false, true}) {
                Metrics m = begin(mash ? name + "_D" : name);
                metrics = &m;
                reset_tracker();
                window = &m.baseline;
                drive(none, 8);
                int t = 0;
                to_robot(m, hold(name == "robot_rail" ? up : none), t);
                int p = start_jump(m, t);
                check(jumping(p), m.name + ": S did not jump (phase " + phase_name(p) + ")");
                m.air_phases.emplace_back(phase_name(p));
                while (jumping(p)) {
                    ++m.jump_ticks;
                    check(m.jump_ticks < 400, m.name + ": jump never landed");
                    p = tick({.key_d = mash});
                    if (jumping(p) && m.air_phases.back() != phase_name(p)) m.air_phases.emplace_back(phase_name(p));
                }
                if (!mash) {
                    reference_jump_ticks = m.jump_ticks;
                    reference_phases = m.air_phases;
                    check(locomotion(p), m.name + ": jump did not land in locomotion");
                    p = wait_steady(m, hold(none), t, 16);
                    to_car(m, hold(none), t);
                } else {
                    check(m.jump_ticks == reference_jump_ticks && m.air_phases == reference_phases,
                          m.name + ": D changed the jump");
                    check(reversing(p), m.name + ": held D did not reverse on landing (phase " + phase_name(p) + ")");
                    finish_reverse(m, hold(none), t, p);
                }
                finish(m);
            }
        }
        // D back from each robot locomotion coroutine (robot_kosma/hizlan/yavasla/fren/bekle_fx).
        run_condition("back_from_slide", [&] {
            // Conversion keeps arac_ivme; >= 280 at its end enters robot_hizlan_fx(1).
            for (int n = 0; state.arac_ivme < v(285); ++n) {
                check(n < 1500, "car never reached robot slide speed on the north straight");
                tick(racing_line(up));
            }
        }, [&](int) { return racing_line(up); }, int(Phase::slide));
        run_condition("back_from_coast", [&] { drive(none, 8); }, hold(none), int(Phase::coast));
        run_condition("back_from_brake", [&] { drive(none, 8); }, hold(none), int(Phase::brake));
        run_condition("back_from_idle", [&] { drive(none, 8); }, hold(none), int(Phase::idle));
        run_condition("latch_in_coast", [&] { drive(none, 8); }, hold(none), int(Phase::coast), true);
        run_condition("latch_in_brake", [&] { drive(none, 8); }, hold(none), int(Phase::brake), true);
        check(std::any_of(results.begin(), results.end(), [](const Metrics& m) {
            return std::find(m.air_phases.begin(), m.air_phases.end(), "rail_exit") != m.air_phases.end(); }),
              "rail jump chain was not exercised");

        // D mashing: held every tick, every 2nd and every 3rd tick. Every observed
        // transition must follow the source coroutine graph (checked per tick) and
        // every conversion keeps its input-independent length.
        struct Mash { int period; int conversions; int reverses; int completed; int robot_ticks; };
        std::vector<Mash> mashes;
        for (const int period : {1, 2, 3}) {
            Metrics m = begin("mash_D_" + std::to_string(period));
            metrics = &m;
            reset_tracker();
            window = &m.robot;
            Mash mash{period, 0, 0, 0, 0};
            int run = 0, previous = tracker.phase;
            for (int n = 0; n < 480; ++n) {
                const int p = tick({.key_d = n % period == 0});
                if (p == int(Phase::conversion)) {
                    if (previous != p) ++mash.conversions;
                    ++run;
                } else if (previous == int(Phase::conversion)) {
                    check(run == conversion_updates, m.name + ": D changed conversion length to " + std::to_string(run));
                    run = 0;
                }
                if (p != int(Phase::inactive)) ++mash.robot_ticks;
                if (reversing(p) && !reversing(previous)) ++mash.reverses;
                if (p == int(Phase::inactive) && previous == int(Phase::reverse_inis)) ++mash.completed;
                previous = p;
            }
            check(mash.conversions >= 3 && mash.completed >= 2, m.name + ": mashing produced no full cycles");
            // Drain to car mode with released input; one D press if the robot is steady.
            for (int n = 0, steady = 0; robot_phase() != int(Phase::inactive) || state.model_robot_ok != v(0); ++n) {
                check(n < 600, m.name + ": did not drain back to car mode");
                const int p = tick({.key_d = steady == 16});
                steady = locomotion(p) ? steady + 1 : 0;
            }
            mashes.push_back(mash);
            m.conversion_ticks = conversion_updates;
            check(m.min_clearance > -2.0 && m.max_grounded_clearance <= 2.0, m.name + ": floor contact broke while mashing");
            metrics = nullptr;
            window = nullptr;
            results.push_back(std::move(m));
        }

        // ---- Report ------------------------------------------------------------
        std::printf("%-15s %-7s %4s %5s %-12s %4s %4s %6s %11s %11s %7s %7s %6s %5s %6s %6s %6s %5s %5s %6s %6s %6s %4s %6s  %s\n",
                    "condition", "back", "conv", "rwait", "rev(b/f/d/i)", "setl", "jump", "dvBase", "dvConv(h)",
                    "dvRev(h)", "dvRobot", "dvQuirk", "dvWall", "Dx", "minClr", "gndMax", "airMax", "tilt", "roll", "vtxR", "snapIn",
                    "snapB", "cam", "visEx", "speed before/after-conv/after-rev");
        for (const auto& m : results) {
            char rev[32];
            std::snprintf(rev, sizeof rev, "%d/%d/%d/%d", m.reverse_sub[0], m.reverse_sub[1], m.reverse_sub[2], m.reverse_sub[3]);
            std::printf("%-15s %-7s %4d %5d %-12s %4d %4d %6.2f %5.2f(%4.2f) %5.2f(%4.2f) %7.2f %7.2f %6.2f %5.2f %6.2f %6.2f %6.1f %5.1f %5.1f %6.1f %6.1f %6.1f %4d %6.1f  %.0f/%.0f/%.0f\n",
                        m.name.c_str(), m.back_phase.c_str(), m.conversion_ticks, m.steady_wait_ticks, rev,
                        m.settle_ticks, m.jump_ticks, m.baseline.max_dv, m.conversion.max_dv, m.conversion.max_dvh,
                        m.reverse.max_dv, m.reverse.max_dvh, m.robot.max_dv, m.quirk_dv, m.contact_dvh, m.d_tick_ratio,
                        m.min_clearance, m.max_grounded_clearance, m.max_air_clearance, m.max_tilt, m.max_roll,
                        m.max_vertex_radius, m.max_frame_step_within, m.max_frame_step_boundary,
                        m.camera_occluded_ticks, m.max_visual_excess, m.speed_before, m.speed_after_conversion,
                        m.speed_after_reverse);
        }
        std::map<std::string, double> boundary_steps;
        for (const auto& m : results)
            for (const auto& [name, step] : m.boundary_steps) boundary_steps[name] = std::max(boundary_steps[name], step);
        double pop_min = 1e9, pop_max = -1e9;
        for (const auto& m : results) {
            if (m.latch_ticks > 0) std::printf("%s: D latched in the entry blend for %d ticks\n", m.name.c_str(), m.latch_ticks);
            if (m.settle_ticks > 0) pop_min = std::min(pop_min, m.settle_pop), pop_max = std::max(pop_max, m.settle_pop);
        }
        std::printf("settle-start car pose pop (original arac_fizik_fx inis-100 re-pose): %+.2f..%+.2f model frames\n",
                    pop_min, pop_max);
        std::printf("max sampled-vertex step per phase boundary:");
        for (const auto& [name, step] : boundary_steps) std::printf(" %s=%.1f", name.c_str(), step);
        std::printf("\n");
        for (const auto& mash : mashes)
            std::printf("mash period %d: %d conversions, %d reverses, %d completed robot->car cycles, %d robot ticks in 480\n",
                        mash.period, mash.conversions, mash.reverses, mash.completed, mash.robot_ticks);
        for (const auto& m : results) {
            if (m.air_phases.empty()) continue;
            std::printf("%s airborne phases:", m.name.c_str());
            for (const auto& p : m.air_phases) std::printf(" %s", p.c_str());
            std::printf("\n");
        }
        std::cout << "transform matrix passed\n";
    } catch (const std::exception& error) {
        std::cerr << "c4_transform_matrix_tests: " << error.what() << '\n';
        return 1;
    }
}
