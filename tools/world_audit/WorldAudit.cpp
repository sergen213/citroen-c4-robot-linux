// Istanbul course (bogazici.wmb) collision/progression audit.
// Builds the world exactly as the native race does before its first tick
// (load_world -> bootstrap_game -> PhysicsWorld -> initialize_game_physics setup,
// Bootstrap.cpp:291-308) and probes it with the car's own query modes:
//   floor  : SourceMotion::gravity box trace (contact_mode|content|push|sprites|use_box)
//   contact: SourceMotion wheel point trace (contact_mode = me|passable|flag2)
//   wall   : VehicleController move_mode without GLIDE (first contact only)
//   render : point ray against every visible (non-INVISIBLE) model, passable or not.
// Usage: c4-world-audit GAME_DIR TRAJECTORY.tsv GHOST_ROUTE.tsv OUT_DIR [SPACING]
#include "assets/World.hpp"
#include "assets/Resources.hpp"
#include "game/GameState.hpp"
#include "physics/NativeNumeric.hpp"
#include "physics/PhysicsWorld.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <thread>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

namespace {
namespace fs = std::filesystem;
using c4::physics::Vec3;
using c4::physics::Mode;
using c4::physics::PhysicsWorld;
using c4::physics::no_entity;
using c4::physics::v;
using c4::physics::number;

constexpr Mode contact_mode = Mode::ignore_me | Mode::ignore_passable | Mode::ignore_flag2;
constexpr Mode floor_mode = contact_mode | Mode::ignore_content | Mode::ignore_push |
                            Mode::ignore_sprites | Mode::use_box;
constexpr Mode wall_mode = Mode::ignore_passable | Mode::ignore_content | Mode::ignore_push |
                           Mode::ignore_sprites;
constexpr Mode render_mode = Mode::ignore_passable | Mode::ignore_sprites;
constexpr double deg = 3.14159265358979323846 / 180.0;
// ghost_car.wdl:144-154 chpoints_koor (identical to RaceCamera.cpp gates).
constexpr std::array<std::array<double, 4>, 5> gates{{
    {16811.617, 52681.492, 16126.169, 53152.059},
    {-19825.926, 45132.727, -19085.248, 45219.867},
    {-43974.715, -30874.541, -45091.395, -31609.875},
    {-6221.184, -22568.174, -6782.038, -22119.979},
    {27881.670, -32164.383, 27565.885, -32102.354}}};

std::vector<std::map<std::string, std::string>> read_tsv(const fs::path& path) {
    std::ifstream in(path);
    if (!in) throw std::runtime_error("cannot read " + path.string());
    std::string line;
    std::vector<std::string> header;
    std::vector<std::map<std::string, std::string>> rows;
    while (std::getline(in, line)) {
        std::vector<std::string> cells;
        std::stringstream ss(line);
        std::string cell;
        while (std::getline(ss, cell, '\t')) cells.push_back(cell);
        if (header.empty()) { header = cells; continue; }
        std::map<std::string, std::string> row;
        for (std::size_t i = 0; i < header.size() && i < cells.size(); ++i) row[header[i]] = cells[i];
        rows.push_back(std::move(row));
    }
    return rows;
}
double num(const std::map<std::string, std::string>& row, const char* key) { return std::stod(row.at(key)); }

std::string lower(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

struct Audit {
    c4::assets::WorldScene& world;
    std::vector<c4::game::VisualState>& visuals;
    c4::game::ComponentIds& ids;
    PhysicsWorld& col;
    PhysicsWorld& ren;
    std::uint32_t car{};
    c4::physics::Bounds car_hull{};
    c4::physics::Bounds bridge{};

    std::string label(std::uint32_t id) const {
        if (id == no_entity) return "-";
        const auto& e = world.entities[id];
        std::string res = e.resource;
        if (const auto p = res.find("::"); p != std::string::npos) res = res.substr(p + 2);
        if (const auto p = res.find_last_of('/'); p != std::string::npos) res = res.substr(p + 1);
        return std::to_string(id) + ":" + (e.name.empty() ? "?" : e.name) + "[" + res + "|" +
               (e.action.empty() ? "-" : e.action) + "|" + (e.material.empty() ? "-" : e.material) + "]";
    }
    std::string flags(std::uint32_t id) const {
        if (id == no_entity) return "-";
        const auto& b = col.body(id).flags;
        std::string s;
        if (visuals[id].invisible) s += "I";
        if (b.passable) s += "P";
        if (b.polygon) s += "G";
        if (b.flag2) s += "2";
        if (b.flag4) s += "4";
        if (b.fat && b.narrow) s += "R";
        else if (b.fat) s += "F";
        else if (b.narrow) s += "N";
        return s.empty() ? "." : s;
    }
    std::string resource(std::uint32_t id) const {
        if (id == no_entity) return "";
        std::string res = lower(world.entities[id].resource);
        if (const auto p = res.find_last_of("/:"); p != std::string::npos) res = res.substr(p + 1);
        return res;
    }
    // Course sections by the collision floor model (entities.tsv); the Bosphorus deck is the
    // ana_yol span under the bridge railing model ins_kork.MDL (towers kule*, cables halat).
    std::string area(std::uint32_t floor, std::uint32_t ceiling, double x, double y) const {
        const auto f = resource(floor), c = resource(ceiling);
        if (f.rfind("tup_", 0) == 0) return "marmaray_tube";
        if (f == "ex_yol_tunel.mdl" || c == "kopru.mdl") return "ex_yol_tunnel";
        if (f == "sinir_tunel.mdl" || c == "sinir_tunel.mdl") return "sinir_tunel_cutting";
        if (f == "ana_yol.mdl" && x >= bridge.min.x && x <= bridge.max.x && y >= bridge.min.y && y <= bridge.max.y)
            return "bosphorus_bridge";
        if (floor == no_entity) return "no_floor";
        return f.substr(0, f.find('.'));
    }
    void pose_car(Vec3 p, double heading) {
        auto& b = col.body(car);
        b.position = p;
        b.angles = {heading, 0, 0};
    }
    struct Floor { bool hit{}; double z{}; std::uint32_t you{no_entity}; bool overlap{}; Vec3 normal{}; };
    // Car rest height from the gravity box trace (rest = start - distance).
    Floor box_floor(double x, double y, double z_start, double heading) {
        pose_car({x, y, z_start}, heading);
        const auto hit = col.trace({x, y, z_start}, {x, y, z_start - 1000}, floor_mode, car);
        Floor f{hit.trace_hit, z_start - hit.distance, hit.you, hit.initially_overlapping, hit.normal};
        return f;
    }
    Floor point_floor(const PhysicsWorld& w, Mode mode, double x, double y, double z_start, double depth = 1500) const {
        const auto hit = w.trace({x, y, z_start}, {x, y, z_start - depth}, mode, car);
        return {hit.trace_hit, hit.target.z, hit.you, hit.initially_overlapping, hit.normal};
    }
    struct Wall { bool hit{}; double distance{}; std::uint32_t you{no_entity}; Vec3 normal{}, target{}; bool box{}; };
    // First-contact OBB sweep of the car hull with its own move_mode (no glide).
    Wall sweep(Vec3 from, double heading, Vec3 delta) {
        pose_car(from, heading);
        const auto r = col.move(car, {}, delta, wall_mode);
        pose_car(from, heading);
        if (!r.hit.trace_hit || r.hit.normal.z >= 0.4) return {};
        const bool box = !col.body(r.hit.you).flags.polygon;
        return {true, r.hit.distance, r.hit.you, r.hit.normal, r.hit.target, box};
    }
    // Any visible model within reach of the hull front face along delta.
    std::optional<std::pair<double, std::uint32_t>> visible_ahead(Vec3 from, double heading, Vec3 dir, double reach) const {
        const Vec3 side{-std::sin(heading * deg), std::cos(heading * deg), 0};
        std::optional<std::pair<double, std::uint32_t>> best;
        for (double lat : {-45.0, -22.0, 0.0, 22.0, 45.0})
            for (double h : {car_hull.min.z + 4, (car_hull.min.z + car_hull.max.z) * 0.5, car_hull.max.z - 1, car_hull.max.z + 30})
                for (double back : {0.0, 90.0}) {
                    const Vec3 o = from + side * lat + Vec3{0, 0, h} - dir * back;
                    const auto hit = ren.trace(o, o + dir * (reach + back), render_mode, car);
                    if (hit.trace_hit && (!best || hit.distance - back < best->first))
                        best = std::make_pair(hit.distance - back, hit.you);
                }
        return best;
    }
};
} // namespace

int main(int argc, char** argv) {
    try {
        if (argc < 5) {
            std::cerr << "Usage: c4-world-audit GAME_DIR TRAJECTORY.tsv GHOST_ROUTE.tsv OUT_DIR [SPACING]\n";
            return 2;
        }
        const fs::path root = argv[1], out = argv[4];
        const double spacing = argc > 5 ? std::stod(argv[5]) : 40.0;
        fs::create_directories(out);
        fs::path world_path = root / "bogazici.wmb";
        if (!fs::is_regular_file(world_path)) {
            constexpr std::array<std::string_view, 1> names{"bogazici.wmb"};
            world_path = c4::assets::resolve_resources(root / "kaynak_kap.rc4", names).at(0);
        }
        auto world = c4::assets::load_world(world_path);
        c4::game::SharedState state;
        std::vector<c4::game::VisualState> visuals;
        auto ids = c4::game::bootstrap_game(world, root, state, visuals);
        PhysicsWorld col(world);
        // Bootstrap.cpp:291-303 initialize_game_physics (ana_menu.wdl:3275-3291, arac_fizik.wdl:709-724).
        col.move_friction = number(v(0));
        col.move_min_z = number(v(.4));
        col.narrow_hull = {{-90, -45, -36}, {90, 45, 30}};
        const auto car = ids.p_aracgovde;
        col.set_minmax(car);
        col.body(car).flags.polygon = false;
        col.body(car).hull.max.z = number(v(col.body(car).hull.max.z) * v(.5));
        const Vec3 spawn{number(v(27685.279)), number(v(-32348.588)), number(v(-53.770))};
        const double spawn_pan = number(v(79.985));
        // Render world: every visible model is solid, invisible ones vanish; car parts excluded.
        PhysicsWorld ren = col;
        std::size_t excluded_parts = 0;
        for (std::uint32_t i = 0; i < world.entities.size(); ++i) {
            const auto& a = world.entities[i].action;
            const bool part = a.rfind("arac", 0) == 0 || a.rfind("robot_", 0) == 0 || a.rfind("c4_ghost", 0) == 0 ||
                              a == "fsolteker" || a == "fsagteker" || a == "bsolteker" || a == "bsagteker" ||
                              i == ids.p_ghost_robo || i == ids.p_zamanlama;
            excluded_parts += part;
            auto& f = ren.body(i).flags;
            f.passable = visuals.at(i).invisible || part;
            f.flag2 = false;
            f.polygon = true;
        }
        Audit A{world, visuals, ids, col, ren, car, col.body(car).hull, {}};

        // ---- entity inventory ----
        std::ofstream inv(out / "entities.tsv");
        inv << "id\tname\tresource\taction\tmaterial\tflags_hex\tclass\tmodel\tminx\tminy\tminz\tmaxx\tmaxy\tmaxz\n";
        std::map<std::string, std::size_t> class_counts;
        for (std::uint32_t i = 0; i < world.entities.size(); ++i) {
            const auto& e = world.entities[i];
            if (e.model_index == c4::assets::no_world_model) continue;
            const auto& m = world.models[e.model_index];
            const auto& g = m.morphed_model ? m.morphed_model : m.model;
            Vec3 mn{1e30, 1e30, 1e30}, mx{-1e30, -1e30, -1e30};
            if (g) for (const auto& grp : g->groups)
                for (std::uint32_t j = 0; j < grp.source_vertices.size(); ++j) {
                    const auto sv = c4::assets::sample_source_vertex(grp, {}, j);
                    const auto p = c4::physics::model_vertex_position({sv.x, sv.y, sv.z}, col.body(i).position, col.body(i).angles, col.body(i).scale);
                    mn = {std::min(mn.x, p.x), std::min(mn.y, p.y), std::min(mn.z, p.z)};
                    mx = {std::max(mx.x, p.x), std::max(mx.y, p.y), std::max(mx.z, p.z)};
                }
            if (A.resource(i) == "ins_kork.mdl") A.bridge = {mn, mx};
            const auto fl = (e.flags | e.source_flags_set) & ~e.source_flags_clear;
            const auto cls = A.flags(i);
            ++class_counts[cls];
            inv << i << '\t' << e.name << '\t' << e.resource << '\t' << e.action << '\t' << e.material << "\t0x"
                << std::hex << fl << std::dec << '\t' << cls << '\t' << A.resource(i) << std::fixed << std::setprecision(1)
                << '\t' << mn.x << '\t' << mn.y << '\t' << mn.z << '\t' << mx.x << '\t' << mx.y << '\t' << mx.z << '\n';
            inv.unsetf(std::ios::fixed);
        }

        // ---- centerline samples from the earned native route ----
        const auto traj = read_tsv(argv[2]);
        struct Sample { int frame; Vec3 p; double heading; int checkpoint; double traj_floor; };
        std::vector<Sample> samples;
        double since = 1e9, total = 0;
        for (std::size_t i = 0; i < traj.size(); ++i) {
            const Vec3 p{num(traj[i], "x"), num(traj[i], "y"), num(traj[i], "z")};
            if (i) total += std::hypot(p.x - num(traj[i - 1], "x"), p.y - num(traj[i - 1], "y"));
            if (i) since += std::hypot(p.x - num(traj[i - 1], "x"), p.y - num(traj[i - 1], "y"));
            if (since < spacing) continue;
            const auto& a = traj[i >= 3 ? i - 3 : 0];
            const auto& b = traj[std::min(i + 3, traj.size() - 1)];
            const double dx = num(b, "x") - num(a, "x"), dy = num(b, "y") - num(a, "y");
            if (std::hypot(dx, dy) < 5) continue; // standing still (countdown)
            samples.push_back({std::stoi(traj[i].at("frame")), p, std::atan2(dy, dx) / deg,
                               std::stoi(traj[i].at("checkpoint")), num(traj[i], "floor_distance")});
            since = 0;
        }

        std::ofstream fs_out(out / "floor.tsv"), walls(out / "walls.tsv"), lat_out(out / "lateral.tsv");
        fs_out << "frame\tx\ty\ttraj_z\tbox_rest_z\tbox_entity\tcontact_z\tcontact_entity\trender_z\trender_entity\tceiling_dz\tceiling_entity\tarea\tclass\n";
        walls << "frame\tprobe\tlateral\tx\ty\tz\theading\tdistance\tentity\tflags\tbox_collision\tnormal_z\tvisible_dist\tvisible_entity\tverdict\tarea\n";
        lat_out << "frame\tx\ty\tarea\tleft_extent\tleft_end\tright_extent\tright_end\n";
        // Counter slots per sample (aggregated globally and per area).
        enum : std::size_t { c_samples, c_holes, c_steps, c_render_only, c_collision_only, c_overlap, c_traj_mismatch,
                             c_lat_holes, c_lat_steps, c_fwd_visible, c_fwd_box, c_fwd_invisible, c_fwd_centre,
                             c_lat_invisible, c_probe_overlap, c_count };
        struct SampleOut { std::string floor, lateral, walls, area; std::array<std::size_t, c_count> n{}; double rest{}; bool hit{}; };
        std::vector<SampleOut> results(samples.size());
        const unsigned threads = std::max(1u, std::min(8u, std::thread::hardware_concurrency()));
        std::vector<PhysicsWorld> cols(threads, col), rens(threads, ren);
        std::atomic<std::size_t> next{0};
        auto worker = [&](unsigned t) {
            Audit L{world, visuals, ids, cols[t], rens[t], car, A.car_hull, A.bridge};
            for (std::size_t k; (k = next++) < samples.size();) {
                const auto& s = samples[k];
                auto& o = results[k];
                o.n[c_samples] = 1;
                const double x = s.p.x, y = s.p.y;
                const double z0 = s.p.z + 60;
                auto bf = L.box_floor(x, y, z0, s.heading);
                if (bf.hit && bf.overlap) ++o.n[c_overlap];
                const auto cf = L.point_floor(L.col, contact_mode, x, y, z0);
                const auto rf = L.point_floor(L.ren, render_mode, x, y, z0);
                const auto up = L.ren.trace({x, y, s.p.z + 20}, {x, y, s.p.z + 3000}, render_mode, car);
                o.area = L.area(cf.you, up.trace_hit ? up.you : no_entity, x, y);
                std::string cls;
                if (!bf.hit) { cls += "hole;"; ++o.n[c_holes]; }
                if (rf.hit && (!cf.hit || cf.z < rf.z - 8)) { cls += "render_floor_without_collision;"; ++o.n[c_render_only]; }
                if (cf.hit && (!rf.hit || rf.z < cf.z - 8)) { cls += "collision_floor_without_render;"; ++o.n[c_collision_only]; }
                if (bf.hit && std::abs(bf.z - s.p.z) > 12) { cls += "traj_z_mismatch;"; ++o.n[c_traj_mismatch]; }
                o.hit = bf.hit; o.rest = bf.z;
                std::ostringstream fl;
                fl << s.frame << '\t' << x << '\t' << y << '\t' << s.p.z << '\t' << (bf.hit ? std::to_string(bf.z) : "-") << '\t'
                   << L.label(bf.you) << '\t' << (cf.hit ? std::to_string(cf.z) : "-") << '\t' << L.label(cf.you) << '\t'
                   << (rf.hit ? std::to_string(rf.z) : "-") << '\t' << L.label(rf.you) << '\t'
                   << (up.trace_hit ? std::to_string(up.target.z - s.p.z) : "-") << '\t' << L.label(up.trace_hit ? up.you : no_entity) << '\t'
                   << o.area << '\t';
                o.floor = fl.str() + cls; // height_step appended after ordering
                const double rest = bf.hit ? bf.z : s.p.z;
                const Vec3 fwd{std::cos(s.heading * deg), std::sin(s.heading * deg), 0};
                const Vec3 side{-fwd.y, fwd.x, 0};
                std::ostringstream wl;
                // Lateral corridor: walk outward in 50-unit steps on the collision floor.
                std::array<double, 2> extent{};
                std::array<std::string, 2> end{};
                for (int sideno = 0; sideno < 2; ++sideno) {
                    const double sign = sideno == 0 ? 1.0 : -1.0;
                    double prev_z = rest;
                    Vec3 prev{x, y, rest + 3};
                    end[sideno] = "open600";
                    for (double off = 50; off <= 600; off += 50) {
                        const double px = x + side.x * sign * off, py = y + side.y * sign * off;
                        const auto lf = L.box_floor(px, py, prev_z + 120, s.heading);
                        const Vec3 here{px, py, (lf.hit ? std::max(lf.z, prev_z) : prev_z) + 3};
                        const auto w = L.sweep(prev, s.heading, Vec3{here.x - prev.x, here.y - prev.y, 0});
                        if (w.hit) {
                            end[sideno] = std::string("wall:") + L.label(w.you) + "/" + L.flags(w.you);
                            const auto vis = L.visible_ahead(prev, s.heading, side * sign, w.distance + 160);
                            if (!vis && off <= 300) {
                                ++o.n[c_lat_invisible];
                                wl << s.frame << "\tlateral\t" << sign * off << '\t' << prev.x << '\t' << prev.y << '\t' << prev.z << '\t'
                                   << s.heading << '\t' << w.distance << '\t' << L.label(w.you) << '\t' << L.flags(w.you) << '\t'
                                   << w.box << '\t' << w.normal.z << "\t-\t-\tinvisible\t" << o.area << '\n';
                            }
                            break;
                        }
                        if (!lf.hit) {
                            end[sideno] = "no_floor";
                            if (off <= 250) ++o.n[c_lat_holes];
                            break;
                        }
                        if (std::abs(lf.z - prev_z) > 40) {
                            end[sideno] = "step:" + std::to_string(lf.z - prev_z);
                            if (off <= 250) ++o.n[c_lat_steps];
                            break;
                        }
                        extent[sideno] = off;
                        prev_z = lf.z;
                        prev = here;
                    }
                }
                std::ostringstream ll;
                ll << s.frame << '\t' << x << '\t' << y << '\t' << o.area << '\t' << extent[0] << '\t' << end[0] << '\t' << extent[1] << '\t' << end[1] << '\n';
                o.lateral = ll.str();
                // Forward wall probes along the driven direction at centre and +-150 inside the corridor.
                for (double lat : {0.0, 150.0, -150.0}) {
                    if ((lat > 0 && extent[0] < lat) || (lat < 0 && extent[1] < -lat)) continue;
                    Vec3 from{x + side.x * lat, y + side.y * lat, rest + 3};
                    if (lat != 0) {
                        const auto lf = L.box_floor(from.x, from.y, rest + 120, s.heading);
                        if (!lf.hit) continue;
                        from.z = lf.z + 3;
                    }
                    const auto w = L.sweep(from, s.heading, fwd * 120);
                    if (!w.hit) continue;
                    // Probe placed into the boundary by the corridor edge, not a wall ahead.
                    if (w.distance < 0) { ++o.n[c_probe_overlap]; continue; }
                    const auto vis = L.visible_ahead(from, s.heading, fwd, w.distance + 160);
                    const std::string verdict = vis ? "visible" : (w.box ? "box_overhang" : "invisible");
                    if (vis) ++o.n[c_fwd_visible]; else if (w.box) ++o.n[c_fwd_box]; else ++o.n[c_fwd_invisible];
                    if (lat == 0) ++o.n[c_fwd_centre];
                    wl << s.frame << "\tforward\t" << lat << '\t' << from.x << '\t' << from.y << '\t' << from.z << '\t' << s.heading << '\t'
                       << w.distance << '\t' << L.label(w.you) << '\t' << L.flags(w.you) << '\t' << w.box << '\t' << w.normal.z << '\t'
                       << (vis ? std::to_string(vis->first) : "-") << '\t' << (vis ? L.label(vis->second) : "-") << '\t' << verdict
                       << '\t' << o.area << '\n';
                }
                o.walls = wl.str();
            }
        };
        {
            std::vector<std::thread> pool;
            for (unsigned t = 0; t < threads; ++t) pool.emplace_back(worker, t);
            for (auto& th : pool) th.join();
        }
        std::array<std::size_t, c_count> totals{};
        std::map<std::string, std::array<std::size_t, c_count>> area_stats;
        for (std::size_t k = 0; k < results.size(); ++k) {
            auto& o = results[k];
            // Sudden collision-floor discontinuity between consecutive centreline samples:
            // more than 30 units beyond a 0.35 (19 degree) grade over the sample gap.
            const double gap = k ? std::hypot(samples[k].p.x - samples[k - 1].p.x, samples[k].p.y - samples[k - 1].p.y) : 0;
            if (k && o.hit && results[k - 1].hit && gap < 150 && std::abs(o.rest - results[k - 1].rest) > 30 + 0.35 * gap) {
                o.floor += "height_step:" + std::to_string(o.rest - results[k - 1].rest) + ";";
                ++o.n[c_steps];
            }
            if (o.floor.back() == '\t') o.floor += "ok";
            fs_out << o.floor << '\n';
            lat_out << o.lateral;
            walls << o.walls;
            auto& st = area_stats[o.area];
            for (std::size_t c = 0; c < c_count; ++c) { totals[c] += o.n[c]; st[c] += o.n[c]; }
        }
        const std::size_t holes = totals[c_holes], steps = totals[c_steps], inv_walls = totals[c_fwd_invisible] + totals[c_lat_invisible],
                          box_walls = totals[c_fwd_box], vis_walls = totals[c_fwd_visible];

        // ---- original ghost record floor parity ----
        const auto ghost = read_tsv(argv[3]);
        std::ofstream gp(out / "ghost-floor-parity.tsv");
        gp << "index\tdonor_ticks\tmode\tx\ty\tz\tnative_rest_z\tdz\tentity\tclass\n";
        std::size_t g_ok = 0, g_air = 0, g_below = 0, g_hole = 0, g_ground = 0;
        double g_max_below = 0;
        for (const auto& r : ghost) {
            const double x = num(r, "x"), y = num(r, "y"), z = num(r, "z");
            const auto f = A.box_floor(x, y, z + 60, num(r, "pan"));
            std::string cls;
            const double dz = f.hit ? z - f.z : 0;
            if (!f.hit) { cls = "hole"; ++g_hole; }
            else if (std::abs(dz) <= 12) { cls = "on_floor"; ++g_ok; }
            else if (dz > 12) { cls = "above_floor"; ++g_air; }
            else { cls = "below_native_floor"; ++g_below; g_max_below = std::max(g_max_below, -dz); }
            if (r.at("mode") == "0") ++g_ground;
            gp << r.at("index") << '\t' << r.at("donor_ticks") << '\t' << r.at("mode") << '\t' << x << '\t' << y << '\t' << z << '\t'
               << (f.hit ? std::to_string(f.z) : "-") << '\t' << dz << '\t' << A.label(f.you) << '\t' << cls << '\n';
        }

        // ---- original ghost segment sweeps (car-mode pairs) ----
        std::ofstream gs(out / "ghost-segment-sweeps.tsv");
        gs << "from_index\tto_index\tlength\tdistance\tentity\tflags\tbox_collision\tvisible_dist\tverdict"
              "\tfrom_clear_left\tfrom_clear_right\tto_clear_left\tto_clear_right\n";
        // Lateral free distance of the hull at an original record, posed with its own pan.
        auto clearance = [&](const std::map<std::string, std::string>& r, double sign) {
            const double pan = num(r, "pan");
            const Vec3 p{num(r, "x"), num(r, "y"), num(r, "z") + 6};
            const Vec3 side{-std::sin(pan * deg) * sign, std::cos(pan * deg) * sign, 0};
            const auto w = A.sweep(p, pan, side * 300);
            return w.hit ? w.distance : 300.0;
        };
        std::size_t gs_total = 0, gs_blocked = 0, gs_blocked_invisible = 0;
        for (std::size_t i = 0; i + 1 < ghost.size(); ++i) {
            if (ghost[i].at("mode") != "0" || ghost[i + 1].at("mode") != "0") continue;
            const Vec3 a{num(ghost[i], "x"), num(ghost[i], "y"), num(ghost[i], "z")};
            const Vec3 b{num(ghost[i + 1], "x"), num(ghost[i + 1], "y"), num(ghost[i + 1], "z")};
            const double len = std::hypot(b.x - a.x, b.y - a.y);
            if (len < 1 || len > 1300) continue;
            const double h = std::atan2(b.y - a.y, b.x - a.x) / deg;
            ++gs_total;
            const auto w = A.sweep({a.x, a.y, a.z + 6}, h, {b.x - a.x, b.y - a.y, b.z - a.z});
            if (!w.hit) continue;
            ++gs_blocked;
            const Vec3 dir{std::cos(h * deg), std::sin(h * deg), 0};
            const auto vis = A.visible_ahead({a.x, a.y, a.z + 6}, h, dir, w.distance + 160);
            if (!vis && !w.box) ++gs_blocked_invisible;
            gs << i << '\t' << i + 1 << '\t' << len << '\t' << w.distance << '\t' << A.label(w.you) << '\t' << A.flags(w.you) << '\t'
               << w.box << '\t' << (vis ? std::to_string(vis->first) : "-") << '\t'
               << (vis ? "visible" : (w.box ? "box_overhang" : "invisible")) << '\t' << clearance(ghost[i], 1) << '\t'
               << clearance(ghost[i], -1) << '\t' << clearance(ghost[i + 1], 1) << '\t' << clearance(ghost[i + 1], -1) << '\n';
        }

        // ---- checkpoints ----
        std::ofstream gt(out / "gates.tsv");
        gt << "gate\tax\tay\tbx\tby\twidth\theading\tline_floor_points\tline_holes\tmin_floor_z\tmax_floor_z\tfloor_entities\tghost_cross_records"
              "\tcorridor_from_mid_toward_a\tend_a\tcorridor_from_mid_toward_b\tend_b\tbypass_beyond_a\tbypass_beyond_b\n";
        std::ostringstream gates_json;
        for (int g = 0; g < 5; ++g) {
            const auto& q = gates[g];
            const double w = std::hypot(q[2] - q[0], q[3] - q[1]);
            const double hd = std::atan2(q[3] - q[1], q[2] - q[0]) / deg;
            int pts = 0, gh = 0;
            double zmin = 1e9, zmax = -1e9;
            std::map<std::string, int> ents;
            // Height reference: nearest trajectory sample.
            double zref = 0, best = 1e18;
            for (const auto& s : samples) {
                const double d = std::hypot(s.p.x - (q[0] + q[2]) / 2, s.p.y - (q[1] + q[3]) / 2);
                if (d < best) { best = d; zref = s.p.z; }
            }
            for (int k = 0; k <= 20; ++k) {
                const double t = k / 20.0;
                const auto f = A.point_floor(col, contact_mode, q[0] + (q[2] - q[0]) * t, q[1] + (q[3] - q[1]) * t, zref + 400, 3000);
                ++pts;
                if (!f.hit) { ++gh; continue; }
                zmin = std::min(zmin, f.z); zmax = std::max(zmax, f.z);
                ++ents[A.label(f.you)];
            }
            // Original ghost crossings: side-of-line change inside the eligibility region.
            auto side_of = [&](double x, double y) {
                return (q[2] - q[0]) * (y - q[1]) - (q[3] - q[1]) * (x - q[0]);
            };
            auto eligible = [&](double x, double y) {
                const double h1 = std::atan2(y - q[1], x - q[0]) / deg, h2 = std::atan2(y - q[3], x - q[2]) / deg;
                auto ang = [](double a) { while (a > 180) a -= 360; while (a < -180) a += 360; return a; };
                return std::abs(ang(h1 - hd)) < 110 && std::abs(ang(h2 - hd - 180)) < 110 && std::hypot(x - q[0], y - q[1]) < 1500;
            };
            std::string crosses;
            for (std::size_t i = 0; i + 1 < ghost.size(); ++i) {
                const double x0 = num(ghost[i], "x"), y0 = num(ghost[i], "y"), x1 = num(ghost[i + 1], "x"), y1 = num(ghost[i + 1], "y");
                const double s0 = side_of(x0, y0), s1 = side_of(x1, y1);
                if ((s0 < 0) == (s1 < 0)) continue;
                const double t = s0 / (s0 - s1);
                const double cx = x0 + (x1 - x0) * t, cy = y0 + (y1 - y0) * t;
                if (!eligible(cx, cy)) continue;
                crosses += (crosses.empty() ? "" : ",") + std::to_string(i) + "@" + ghost[i].at("donor_ticks");
            }
            std::string ent_list;
            for (const auto& [k, n] : ents) ent_list += (ent_list.empty() ? "" : ";") + k + "x" + std::to_string(n);
            // Drivable corridor along the gate line from its midpoint: the crossing test only
            // accepts the wheels between A and B (110-degree end cones), so any floor reachable
            // beyond an endpoint before a boundary is a lane that bypasses the gate.
            std::array<double, 2> reach{};
            std::array<std::string, 2> stop{};
            const Vec3 mid{(q[0] + q[2]) / 2, (q[1] + q[3]) / 2, 0};
            const auto mf = A.box_floor(mid.x, mid.y, zref + 120, hd + 90);
            for (int sideno = 0; sideno < 2; ++sideno) {
                const Vec3 dir = Vec3{q[2] - q[0], q[3] - q[1], 0} * ((sideno == 0 ? -1.0 : 1.0) / w);
                double prev_z = mf.hit ? mf.z : zref;
                Vec3 prev{mid.x, mid.y, prev_z + 3};
                stop[sideno] = "open1500";
                for (double off = 25; off <= 1500; off += 25) {
                    const Vec3 here2 = mid + dir * off;
                    const auto lf = A.box_floor(here2.x, here2.y, prev_z + 120, hd + 90);
                    const Vec3 here{here2.x, here2.y, (lf.hit ? std::max(lf.z, prev_z) : prev_z) + 3};
                    const auto sw = A.sweep(prev, hd + 90, Vec3{here.x - prev.x, here.y - prev.y, 0});
                    if (sw.hit) { reach[sideno] = off - 25 + std::max(0.0, sw.distance); stop[sideno] = "wall:" + A.resource(sw.you); break; }
                    if (!lf.hit) { stop[sideno] = "no_floor"; break; }
                    if (std::abs(lf.z - prev_z) > 40) { stop[sideno] = "step"; break; }
                    reach[sideno] = off;
                    prev_z = lf.z;
                    prev = here;
                }
            }
            gt << g << '\t' << q[0] << '\t' << q[1] << '\t' << q[2] << '\t' << q[3] << '\t' << w << '\t' << hd << '\t' << pts << '\t' << gh << '\t'
               << zmin << '\t' << zmax << '\t' << ent_list << '\t' << crosses << '\t' << reach[0] << '\t' << stop[0] << '\t' << reach[1]
               << '\t' << stop[1] << '\t' << std::max(0.0, reach[0] - w / 2) << '\t' << std::max(0.0, reach[1] - w / 2) << '\n';
        }

        // ---- spawn and pickups ----
        std::ofstream sp(out / "spawn-pickups.tsv");
        sp << "what\tid\tx\ty\tz\tfloor_hit\tdistance\toverlap\tentity\n";
        {
            col.body(car).position = spawn;
            col.body(car).angles = {spawn_pan, number(v(1.228)), number(v(-.038))};
            const auto hit = col.trace(spawn, spawn + Vec3{0, 0, -1000}, floor_mode, car);
            sp << "spawn\t" << car << '\t' << spawn.x << '\t' << spawn.y << '\t' << spawn.z << '\t' << hit.trace_hit << '\t' << hit.distance
               << '\t' << hit.initially_overlapping << '\t' << A.label(hit.you) << '\n';
            constexpr auto pmode = Mode::ignore_me | Mode::ignore_passable | Mode::ignore_content | Mode::ignore_push |
                                   Mode::ignore_sprites | Mode::ignore_flag2;
            for (const auto id : ids.pickups) {
                const auto p = col.body(id).position;
                const auto h = col.trace(p, p + Vec3{0, 0, -2000}, pmode, id);
                sp << "pickup\t" << id << '\t' << p.x << '\t' << p.y << '\t' << p.z << '\t' << h.trace_hit << '\t' << h.distance << '\t'
                   << h.initially_overlapping << '\t' << A.label(h.you) << '\n';
            }
        }

        std::ofstream js(out / "summary.json");
        js << std::setprecision(10) << "{\"schema\":1,\"world\":\"" << world_path.string() << "\",\"entities\":" << world.entities.size()
           << ",\"render_excluded_car_parts\":" << excluded_parts << ",\"car_hull\":[" << A.car_hull.min.x << ',' << A.car_hull.min.y << ','
           << A.car_hull.min.z << ',' << A.car_hull.max.x << ',' << A.car_hull.max.y << ',' << A.car_hull.max.z << "],\"spacing\":" << spacing
           << ",\"trajectory_frames\":" << traj.size() << ",\"trajectory_length\":" << total << ",\"centerline_samples\":" << samples.size()
           << ",\"bridge_deck_bounds_from_ins_kork\":[" << A.bridge.min.x << ',' << A.bridge.min.y << ',' << A.bridge.max.x << ',' << A.bridge.max.y << ']'
           << ",\"ghost_records\":" << ghost.size() << ",\"ghost_car_mode_records\":" << g_ground << ",\"ghost_on_floor\":" << g_ok
           << ",\"ghost_above_floor\":" << g_air << ",\"ghost_below_native_floor\":" << g_below << ",\"ghost_max_below\":" << g_max_below
           << ",\"ghost_holes\":" << g_hole << ",\"ghost_segments_swept\":" << gs_total << ",\"ghost_segments_blocked\":" << gs_blocked
           << ",\"ghost_segments_blocked_invisible\":" << gs_blocked_invisible << ",\"entity_classes\":{";
        bool first = true;
        for (const auto& [k, n] : class_counts) { js << (first ? "" : ",") << '"' << k << "\":" << n; first = false; }
        static constexpr std::array<const char*, c_count> names{"samples", "holes", "height_steps", "render_floor_without_collision",
            "collision_floor_without_render", "start_overlaps", "traj_z_mismatch", "lateral_holes_within_250", "lateral_steps_within_250",
            "forward_walls_visible", "forward_walls_box_overhang", "forward_walls_invisible", "forward_walls_at_centre",
            "lateral_walls_invisible_within_300", "edge_probe_start_overlaps"};
        auto counters = [&](const std::array<std::size_t, c_count>& st) {
            js << '{';
            for (std::size_t c = 0; c < c_count; ++c) js << (c ? "," : "") << '"' << names[c] << "\":" << st[c];
            js << '}';
        };
        js << "},\"totals\":";
        counters(totals);
        js << ",\"areas\":{";
        first = true;
        for (const auto& [k, st] : area_stats) {
            js << (first ? "" : ",") << '"' << k << "\":";
            counters(st);
            first = false;
        }
        js << "}}\n";
        std::cout << "samples " << samples.size() << " holes " << holes << " steps " << steps << " invisible_walls " << inv_walls
                  << " box_walls " << box_walls << " visible_walls " << vis_walls << '\n';
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "c4-world-audit: " << error.what() << '\n';
        return 1;
    }
}
