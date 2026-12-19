// --validate-animation: every original model clip in the real world samples
// finite, in-range, monotonic poses, and the robot's car->robot->car clip
// sequence observed through the actual game runtime is the recovered one.
#include "core/private_xdg.hpp"
#include "core/validate_common.hpp"

#include "assets/Animation.hpp"

#include <algorithm>
#include <cmath>
#include <set>
#include <string>
#include <vector>

namespace c4 {
namespace {
using game::InputSnapshot;
using validate::Check;
using validate::number;

bool finite(const assets::Vertex& v) {
    for (const float f : {v.x, v.y, v.z, v.u, v.v, v.nx, v.ny, v.nz})
        if (!std::isfinite(f)) return false;
    return true;
}

bool in_clip(const assets::AnimationClip& clip, std::uint32_t frame) {
    return frame >= clip.first_frame && frame < clip.first_frame + clip.frame_count;
}

// Every clip of every distinct world model group: 101 percentages, one-shot and cycled.
Check clip_sampling(const assets::WorldScene& world) {
    std::set<const assets::Model*> models;
    for (const auto& binding : world.models)
        for (const auto* model : {binding.model.get(), binding.morphed_model.get()})
            if (model) models.insert(model);
    std::size_t groups = 0, clips = 0, samples = 0, non_finite = 0, out_of_range = 0, non_monotonic = 0,
                duplicate_names = 0, empty_clips = 0;
    std::string first_problem;
    const auto problem = [&](const std::string& text) { if (first_problem.empty()) first_problem = text; };
    std::vector<assets::Vertex> pose;
    for (const auto* model : models) {
        for (const auto& group : model->groups) {
            if (group.clips.empty()) continue;
            ++groups;
            std::set<std::string_view> names;
            for (const auto& clip : group.clips) {
                // animation_sample selects by name: a repeated name is not independently reachable.
                if (!names.insert(clip.name).second) { ++duplicate_names; continue; }
                ++clips;
                if (clip.frame_count == 0 || clip.first_frame + clip.frame_count > group.frames.size()) {
                    ++empty_clips;
                    problem(group.name + "/" + clip.name + ": frame range outside the model's frames");
                    continue;
                }
                double previous = -1;
                for (int step = 0; step <= 100; ++step) {
                    for (const bool cycle : {false, true}) {
                        const auto sample = assets::animation_sample(group, clip.name, static_cast<float>(step), cycle);
                        ++samples;
                        const bool second_ok = in_clip(clip, sample.second_frame) ||
                                               (cycle && sample.second_frame == clip.first_frame);
                        if (!in_clip(clip, sample.first_frame) || !second_ok || !std::isfinite(sample.blend) ||
                            sample.blend < 0 || sample.blend > 1) {
                            ++out_of_range;
                            problem(group.name + "/" + clip.name + " at " + std::to_string(step) + "%: frames " +
                                    std::to_string(sample.first_frame) + "->" + std::to_string(sample.second_frame) +
                                    " outside " + std::to_string(clip.first_frame) + "+" + std::to_string(clip.frame_count));
                        }
                        if (!cycle) {
                            const double position = sample.first_frame - clip.first_frame + sample.blend;
                            if (position + 1e-6 < previous) {
                                ++non_monotonic;
                                problem(group.name + "/" + clip.name + " went back at " + std::to_string(step) + "%");
                            }
                            previous = position;
                        }
                        pose = group.mesh.vertices;
                        assets::sample_pose(group, sample, pose);
                        if (!std::all_of(pose.begin(), pose.end(), [](const auto& v) { return finite(v); })) {
                            ++non_finite;
                            problem(group.name + "/" + clip.name + " non-finite pose at " + std::to_string(step) + "%");
                        }
                    }
                }
            }
        }
    }
    const bool ok = clips > 0 && non_finite == 0 && out_of_range == 0 && non_monotonic == 0 && empty_clips == 0;
    return {"clip_sampling", ok,
        std::to_string(models.size()) + " distinct world models, " + std::to_string(groups) + " animated groups, " +
        std::to_string(clips) + " clips, " + std::to_string(samples) +
        " samples (0..100% step 1, one-shot and cycled): non-finite poses " + std::to_string(non_finite) +
        ", frames outside the clip " + std::to_string(out_of_range) + ", one-shot position going backwards " +
        std::to_string(non_monotonic) + ", clips outside the frame table " + std::to_string(empty_clips) +
        ", repeated clip names skipped " + std::to_string(duplicate_names) +
        (first_problem.empty() ? std::string() : "; first problem: " + first_problem)};
}

// One tick of the robot body's pose: the clip holding first_frame, position in it, or a cross-clip blend.
struct PoseTick {
    std::string clip; // empty: blend between two clips (transition)
    double position{};
};

struct Segment {
    std::string clip;
    std::vector<double> positions;
};

class RobotObserver {
public:
    explicit RobotObserver(validate::Session& session) : session_(session) {
        const auto& world = *session.game().scene().world;
        const auto entity = session.ids().p_robot_mekanik;
        const auto& binding = world.models.at(world.entities.at(entity).model_index);
        const auto& model = binding.morphed_model ? binding.morphed_model : binding.model;
        group_ = &model->groups.at(0);
    }
    PoseTick sample() const {
        const auto& visual = session_.game().visuals().at(session_.ids().p_robot_mekanik).sample;
        for (const auto& clip : group_->clips) {
            if (!in_clip(clip, visual.first_frame)) continue;
            if (visual.blend != 0 && !in_clip(clip, visual.second_frame) && visual.second_frame != clip.first_frame)
                return {};
            return {clip.name, visual.first_frame - clip.first_frame + visual.blend};
        }
        return {};
    }
    // Clip span in frames (last position), at least 1.
    double length(std::string_view name) const {
        for (const auto& clip : group_->clips)
            if (clip.name == name) return std::max<double>(1, clip.frame_count - 1.0);
        return 1;
    }
    void record(std::vector<Segment>& segments) const {
        const auto tick = sample();
        if (segments.empty() || segments.back().clip != tick.clip) segments.push_back({tick.clip, {}});
        segments.back().positions.push_back(tick.position);
    }

private:
    validate::Session& session_;
    const assets::ModelGroup* group_{};
};

bool monotonic(const std::vector<double>& values, int direction) {
    for (std::size_t i = 1; i < values.size(); ++i)
        if (direction * (values[i] - values[i - 1]) < -1e-6) return false;
    return true;
}

std::string describe(const std::vector<Segment>& segments) {
    std::string out;
    for (const auto& segment : segments) {
        out += out.empty() ? "" : " > ";
        out += segment.clip.empty() ? "(blend)" : segment.clip;
        out += "x" + std::to_string(segment.positions.size());
    }
    return out;
}

const Segment* find(const std::vector<Segment>& segments, std::string_view clip, std::size_t from = 0,
                    std::size_t* index = nullptr) {
    for (std::size_t i = from; i < segments.size(); ++i)
        if (segments[i].clip == clip) { if (index) *index = i; return &segments[i]; }
    return nullptr;
}

// D -> robot (donus rising), walk, D -> car (arac_ol rising, then donus falling), all observed
// on the robot body's actual pose through GameRuntime.
std::vector<Check> robot_sequence(validate::Session& session) {
    if (!session.start_race())
        return {{"robot_conversion", false, "race phase never reached"}, {"robot_reverse", false, "race phase never reached"}};
    const auto& s = session.state();
    const auto& ids = session.ids();
    InputSnapshot up;
    up.key_cuu = true;
    for (int n = 0; n < 32; ++n) session.tick(up);
    const RobotObserver robot(session);
    InputSnapshot d;
    d.key_d = true;
    const auto car_mode = [&] { return s.arac_durum_tip.raw == 0 && s.model_robot_ok.raw == 0; };

    // Car -> robot, then 32 ticks of steady locomotion.
    std::vector<Segment> to_robot;
    session.tick(d);
    robot.record(to_robot);
    const bool activated = s.arac_durum_tip == physics::Var::literal(1);
    int steady = 0, ticks = 1;
    bool stayed_robot = true;
    for (; ticks < 512 && steady < 32; ++ticks) {
        session.tick(up);
        robot.record(to_robot);
        stayed_robot = stayed_robot && s.arac_durum_tip == physics::Var::literal(1);
        const auto& clip = to_robot.back().clip;
        steady = !clip.empty() && clip != "donus" ? steady + 1 : 0;
    }
    std::vector<Check> checks;
    {
        std::size_t donus_index = 0;
        const auto* donus = find(to_robot, "donus", 0, &donus_index);
        const double span = robot.length("donus");
        const bool first_is_donus = donus && std::all_of(to_robot.begin(), to_robot.begin() + donus_index,
                                                         [](const Segment& seg) { return seg.clip.empty(); });
        const bool rising = donus && monotonic(donus->positions, +1);
        const double start = donus ? donus->positions.front() / span * 100 : -1;
        const double end = donus ? donus->positions.back() / span * 100 : -1;
        const bool locomotion = steady >= 32;
        checks.push_back({"robot_conversion",
            activated && stayed_robot && first_is_donus && rising && start <= 15 && end >= 85 && locomotion,
            "D -> robot mode " + std::string(activated ? "yes" : "no") + "; clip sequence " + describe(to_robot) +
            "; donus first " + (first_is_donus ? "yes" : "no") + ", monotonic rising " + (rising ? "yes" : "no") +
            ", " + number(start, 1) + "% -> " + number(end, 1) + "% of the clip; steady locomotion after " +
            std::to_string(ticks) + " ticks " + (locomotion ? "yes" : "no")});
    }

    // Robot -> car with no input.
    std::vector<Segment> to_car;
    session.tick(d);
    robot.record(to_car);
    int back = 1;
    for (; back < 512 && !car_mode(); ++back) {
        session.tick();
        robot.record(to_car);
    }
    {
        std::size_t fold_index = 0, donus_index = 0;
        const auto* fold = find(to_car, "arac_ol", 0, &fold_index);
        const auto* donus = fold ? find(to_car, "donus", fold_index + 1, &donus_index) : nullptr;
        const bool fold_rising = fold && monotonic(fold->positions, +1);
        const bool donus_falling = donus && monotonic(donus->positions, -1);
        const double fold_end = fold ? fold->positions.back() / robot.length("arac_ol") * 100 : -1;
        const double donus_start = donus ? donus->positions.front() / robot.length("donus") * 100 : -1;
        const double donus_end = donus ? donus->positions.back() / robot.length("donus") * 100 : -1;
        const bool car_shown = !session.game().visuals().at(ids.p_arac_cam).invisible;
        const bool robot_hidden = session.game().visuals().at(ids.p_robot_mekanik).invisible;
        checks.push_back({"robot_reverse",
            car_mode() && fold_rising && fold_end >= 90 && donus_falling && donus_start > donus_end && car_shown && robot_hidden,
            "D -> car after " + std::to_string(back) + " ticks (mode " + number(physics::number(s.arac_durum_tip), 0) +
            ", model_robot_ok " + number(physics::number(s.model_robot_ok), 0) + "); clip sequence " + describe(to_car) +
            "; arac_ol rising " + (fold_rising ? "yes" : "no") + " to " + number(fold_end, 1) +
            "%, then donus falling " + (donus_falling ? "yes" : "no") + " " + number(donus_start, 1) + "% -> " +
            number(donus_end, 1) + "%; car body visible " + (car_shown ? "yes" : "no") + ", robot hidden " +
            (robot_hidden ? "yes" : "no")});
    }
    return checks;
}
} // namespace

int run_validate_animation(const Settings& base) {
    std::vector<Check> checks;
    {
        validate::StdoutToLog quiet;
        PrivateXdg xdg("citroen-validate-animation");
        try {
            // Clip tables come from the same prepared world the session animates.
            const auto context = headless_gpu_context();
            validate::Session session(base, context);
            checks.push_back(clip_sampling(*session.game().scene().world));
            for (auto& check : robot_sequence(session)) checks.push_back(std::move(check));
        } catch (const std::exception& error) {
            checks.push_back({"animation_session", false, error.what()});
        }
    }
    return validate::report("validate-animation", checks);
}

} // namespace c4

