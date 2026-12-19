// --validate-physics: deterministic physics checks on the real original world
// through the actual game runtime (headless, offline audio, private XDG dirs).
#include "core/private_xdg.hpp"
#include "core/self_test_route.hpp"
#include "core/validate_common.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

namespace c4 {
namespace {
using game::GamePhase;
using game::InputSnapshot;
using physics::Vec3;
using validate::Check;
using validate::number;

bool finite(Vec3 v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }
double speed(const game::SharedState& s) { return std::abs(physics::number(s.arac_ivme)); }
InputSnapshot up() { InputSnapshot input; input.key_cuu = true; return input; }

// Bodies with a non-finite position, angle or scale component.
std::size_t non_finite_bodies(const physics::PhysicsWorld& world) {
    std::size_t count = 0;
    for (std::uint32_t id = 0; id < world.size(); ++id) {
        const auto& body = world.body(id);
        if (!finite(body.position) || !finite(body.angles) || !finite(body.scale)) ++count;
    }
    return count;
}

void write_file(const std::filesystem::path& path, std::string_view text) {
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file.write(text.data(), static_cast<std::streamsize>(text.size()));
    if (!file.flush()) throw std::runtime_error("cannot write " + path.string());
}

// Lift the parked car 400 units above the real road and let the source gravity land it.
Check gravity_landing(const Settings& settings, const assets::GpuImageRuntimeContext& context) {
    validate::Session session(settings, context);
    if (!session.start_race()) return {"gravity_landing", false, "race phase never reached"};
    const auto& s = session.state();
    for (int n = 0; n < 160 && speed(s) > 0; ++n) session.tick(); // coast to rest
    for (int n = 0; n < 16; ++n) session.tick();
    const double ground_before = physics::number(s.yc_alt_mesafe);
    const double z_ground = session.player().position.z;
    constexpr double lift = 400;
    session.player().position.z += lift;
    // yc_alt_mesafe is measured before each tick's move, so landing is read from the motion:
    // the first tick the car no longer descends. The tick before it is clamped onto the floor.
    double z = session.player().position.z, min_ground = ground_before;
    std::vector<double> drop;
    int landed_at = -1;
    for (int n = 1; n <= 256; ++n) {
        session.tick();
        const double now = session.player().position.z;
        min_ground = std::min(min_ground, physics::number(s.yc_alt_mesafe));
        if (landed_at < 0) {
            drop.push_back(z - now);
            if (n > 1 && drop.back() <= 0) landed_at = n;
        }
        z = now;
        if (landed_at >= 0 && n >= landed_at + 64) break;
    }
    // Free fall must accelerate. Tick 1 carries the source formula's t=0 term (older time 0) and
    // the last airborne tick is clamped to the remaining clearance, so ticks 2..landing-2 are compared.
    int rising_ticks = 0, decelerating_ticks = 0, fall_ticks = 0;
    double max_drop = 0;
    std::string drops;
    const int airborne = landed_at > 0 ? landed_at - 1 : static_cast<int>(drop.size());
    for (int i = 0; i < airborne; ++i) {
        if (drop[i] < 0) ++rising_ticks;
        if (drop[i] > 0) ++fall_ticks;
        if (i >= 2 && i <= airborne - 2 && drop[i] + 1e-9 < drop[i - 1]) ++decelerating_ticks;
        max_drop = std::max(max_drop, drop[i]);
        drops += (drops.empty() ? "" : ",") + number(drop[i], 2);
    }
    const double ground_after = physics::number(s.yc_alt_mesafe);
    const double z_after = session.player().position.z;
    // Settled: same clearance as before the lift, never below the floor, still there 64 ticks on.
    const bool ok = landed_at > 2 && fall_ticks > 1 && rising_ticks == 0 && decelerating_ticks == 0 &&
                    ground_after >= 0 && ground_after <= 1.5 && std::abs(ground_after - ground_before) <= 1.0 &&
                    min_ground >= -1.0 && std::abs(z_after - z_ground) <= 2.0 &&
                    non_finite_bodies(session.game().physics()) == 0;
    return {"gravity_landing", ok,
        "car at rest, clearance " + number(ground_before) + " at z " + number(z_ground) + "; lifted " + number(lift, 0) +
        "; fell " + std::to_string(fall_ticks) + " ticks, resting from tick " + std::to_string(landed_at) +
        ", peak drop " + number(max_drop) + "/tick, ticks rising " + std::to_string(rising_ticks) +
        ", ticks decelerating mid-air " + std::to_string(decelerating_ticks) + ", lowest clearance " +
        number(min_ground) + "; 64 ticks after landing clearance " + number(ground_after) + ", z " + number(z_after) +
        " (" + number(z_after - z_ground) + " from start); per-tick drops " + drops};
}

// Full throttle with no steering from the start line into the first real wall.
Check wall_collision(const Settings& settings, const assets::GpuImageRuntimeContext& context) {
    validate::Session session(settings, context);
    if (!session.start_race()) return {"wall_collision", false, "race phase never reached"};
    const auto& s = session.state();
    auto& world = session.game().physics();
    const auto me = session.ids().p_aracgovde;
    constexpr auto mode = physics::Mode::ignore_me | physics::Mode::ignore_passable | physics::Mode::ignore_push |
                          physics::Mode::ignore_sprites | physics::Mode::ignore_content;
    // Drive into whatever the start straight leads to; keep the hardest processed contact.
    std::vector<Vec3> path{session.player().position};
    int tunnels = 0, contact_tick = -1, contacts = 0;
    double speed_before = 0, loss = 0;
    for (int n = 1; n <= 1500; ++n) {
        const double before = speed(s);
        session.tick(up());
        const Vec3 now = session.player().position;
        // The body centre must never pass through world geometry between ticks.
        if (const auto hit = world.trace(path.back(), now, mode, me); hit.trace_hit && hit.fraction < 1) ++tunnels;
        path.push_back(now);
        if (s.crash_totaltime.raw == 0 && s.phase == GamePhase::race) {
            ++contacts;
            if (before - speed(s) > loss) { loss = before - speed(s); speed_before = before; contact_tick = n; }
        }
        if (contact_tick > 0 && n >= contact_tick + 64 && loss > 0.5 * speed_before) break;
    }
    if (contact_tick < 0) return {"wall_collision", false, "Up held 1500 ticks from race start: no processed contact"};
    // The wall: nearest horizontal surface around the body centre at the contact tick.
    const Vec3 centre = path[static_cast<std::size_t>(contact_tick)];
    physics::Hit wall;
    wall.distance = std::numeric_limits<double>::infinity();
    for (int degrees = 0; degrees < 360; degrees += 2) {
        const double a = degrees * 3.14159265358979323846 / 180;
        const auto hit = world.trace(centre, centre + Vec3{std::cos(a), std::sin(a), 0} * 300, mode, me);
        if (hit.trace_hit && std::abs(hit.normal.z) < 0.5 && hit.distance < wall.distance) wall = hit;
    }
    if (!wall.trace_hit)
        return {"wall_collision", false, "contact at tick " + std::to_string(contact_tick) + " (speed loss " +
                number(loss) + ") but no wall surface within 300 units of the body centre"};
    // Signed distance of the centre to the wall plane, and motion into it, from 16 ticks before to 64 after.
    double min_distance = std::numeric_limits<double>::infinity(), approach = 0, into_after = 0;
    const auto last = std::min(path.size() - 1, static_cast<std::size_t>(contact_tick) + 64);
    for (std::size_t i = static_cast<std::size_t>(std::max(1, contact_tick - 16)); i <= last; ++i) {
        const double distance = physics::dot(path[i] - wall.target, wall.normal);
        const double into = -physics::dot(path[i] - path[i - 1], wall.normal);
        min_distance = std::min(min_distance, distance);
        if (i <= static_cast<std::size_t>(contact_tick)) approach = std::max(approach, into);
        else if (i > static_cast<std::size_t>(contact_tick) + 1) into_after = std::max(into_after, into);
    }
    // Stopped: after the contact settles the centre no longer advances into the wall.
    const bool ok = loss > 0 && tunnels == 0 && min_distance > 0 && into_after <= std::max(1.0, 0.1 * approach) &&
                    non_finite_bodies(world) == 0;
    return {"wall_collision", ok,
        "Up held from race start: " + std::to_string(contacts) + " processed contact ticks; hardest at tick " +
        std::to_string(contact_tick) + ": speed " + number(speed_before) + " -> " + number(speed_before - loss) +
        "; wall entity " + std::to_string(wall.you) + " " + number(wall.distance) + " units from the centre, normal (" +
        number(wall.normal.x) + ", " + number(wall.normal.y) + ", " + number(wall.normal.z) +
        "); centre-to-wall-plane distance never below " + number(min_distance) + " (16 ticks before to 64 after); " +
        "motion into the wall " + number(approach) + "/tick before contact, at most " + number(into_after) +
        "/tick after it settled; centre path crossed geometry " + std::to_string(tunnels) + " times"};
}

// FNV-1a over every body's position/angles bit patterns.
std::uint64_t body_hash(const physics::PhysicsWorld& world) {
    std::uint64_t hash = 1469598103934665603ULL;
    for (std::uint32_t id = 0; id < world.size(); ++id) {
        const auto& body = world.body(id);
        const double values[] = {body.position.x, body.position.y, body.position.z,
                                 body.angles.x, body.angles.y, body.angles.z};
        unsigned char bytes[sizeof values];
        std::memcpy(bytes, values, sizeof values);
        for (const auto byte : bytes) { hash ^= byte; hash *= 1099511628211ULL; }
    }
    return hash;
}

// Two fresh sessions running the same script must end byte-identical.
Check determinism(const Settings& base, const assets::GpuImageRuntimeContext& context,
                  const std::filesystem::path& script) {
    Settings settings = base;
    settings.input_script = script;
    std::string state[2];
    std::uint64_t hashes[2]{};
    for (int run = 0; run < 2; ++run) {
        validate::Session session(settings, context);
        for (std::uint64_t n = 0; n < validate::standard_script_frames; ++n) session.tick();
        state[run] = session.game().diagnostics();
        hashes[run] = body_hash(session.game().physics());
    }
    const bool ok = !state[0].empty() && state[0] == state[1] && hashes[0] == hashes[1];
    return {"determinism", ok,
        "two fresh sessions, " + std::to_string(validate::standard_script_frames) +
        " source frames of the standard script: game diagnostics " + std::to_string(state[0].size()) + " vs " +
        std::to_string(state[1].size()) + " bytes, " + (state[0] == state[1] ? "identical" : "DIFFERENT") +
        "; body position/angle hash " + std::to_string(hashes[0]) + " vs " + std::to_string(hashes[1])};
}

// Every body stays finite on every tick of the earned two-lap route to Results.
Check finite_route(const Settings& base, const assets::GpuImageRuntimeContext& context,
                   const std::filesystem::path& route) {
    Settings settings = base;
    settings.input_script = route;
    validate::Session session(settings, context);
    const auto& s = session.state();
    std::uint64_t ticks = 0, bad_ticks = 0, first_bad = 0;
    double top_speed = 0;
    while (ticks < 30000 && s.phase != GamePhase::results) {
        session.tick();
        ++ticks;
        top_speed = std::max(top_speed, speed(s));
        if (non_finite_bodies(session.game().physics()) && !bad_ticks++) first_bad = ticks;
    }
    const bool results = s.phase == GamePhase::results;
    return {"finite_route", results && bad_ticks == 0,
        std::to_string(ticks) + " ticks of the two-lap route, " + std::to_string(session.game().physics().size()) +
        " bodies checked each tick; Results reached " + (results ? "yes" : "no") + ", laps " +
        number(physics::number(s.race_lap), 0) + "; ticks with a non-finite body " + std::to_string(bad_ticks) +
        (bad_ticks ? " (first at " + std::to_string(first_bad) + ")" : std::string()) + "; top speed " + number(top_speed)};
}
} // namespace

int run_validate_physics(const Settings& base) {
    std::vector<Check> checks;
    {
        validate::StdoutToLog quiet;
        PrivateXdg xdg("citroen-validate-physics");
        Settings settings = base;
        settings.input_script.clear();
        const auto context = headless_gpu_context();
        const auto script = xdg.root() / "standard.input";
        write_file(script, validate::standard_script);
        const auto route = xdg.root() / "race_two_lap.input";
        write_file(route, std::string_view(reinterpret_cast<const char*>(self_test_route.data()), self_test_route.size()));
        const auto run = [&](std::string_view name, auto&& body) {
            try { checks.push_back(body()); }
            catch (const std::exception& error) { checks.push_back({std::string(name), false, error.what()}); }
        };
        run("gravity_landing", [&] { return gravity_landing(settings, context); });
        run("wall_collision", [&] { return wall_collision(settings, context); });
        run("determinism", [&] { return determinism(settings, context, script); });
        run("finite_route", [&] { return finite_route(settings, context, route); });
    }
    return validate::report("validate-physics", checks);
}

} // namespace c4
