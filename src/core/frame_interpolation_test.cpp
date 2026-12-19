#include "frame_interpolation.hpp"

#include <cassert>
#include <cmath>
#include <cstring>
#include <numbers>
#include <vector>

namespace {
using c4::rendering::FrameInterpolator;
using c4::rendering::FrameSnapshot;
using c4::rendering::Instance;
using c4::rendering::RenderScene;
using Mat4 = std::array<float, 16>;

bool near(float a, float b, float tolerance = 1e-4f) { return std::abs(a - b) <= tolerance; }

Mat4 yaw_matrix(float degrees, float scale, std::array<float, 3> position) {
    const float r = degrees * std::numbers::pi_v<float> / 180;
    const float c = std::cos(r) * scale, s = std::sin(r) * scale;
    return {c, s, 0, 0, -s, c, 0, 0, 0, 0, scale, 0, position[0], position[1], position[2], 1};
}

float yaw_of(const Mat4& m) { return std::atan2(m[1], m[0]) * 180 / std::numbers::pi_v<float>; }

// Camera at eye looking along yaw, Z up; mirrors the source view row layout.
c4::rendering::CameraState camera(float yaw_degrees, std::array<float, 3> eye) {
    c4::rendering::CameraState state{};
    const float r = yaw_degrees * std::numbers::pi_v<float> / 180;
    const std::array<float, 3> forward{std::cos(r), std::sin(r), 0}, right{std::sin(r), -std::cos(r), 0}, up{0, 0, 1};
    const auto dot = [&](const std::array<float, 3>& a) { return a[0] * eye[0] + a[1] * eye[1] + a[2] * eye[2]; };
    state.view = {right[0], up[0], -forward[0], 0, right[1], up[1], -forward[1], 0,
                  right[2], up[2], -forward[2], 0, -dot(right), -dot(up), dot(forward), 1};
    state.projection = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, -1, -1, 0, 0, -2, 0};
    state.view_position = eye;
    state.projection_known = true;
    return state;
}

struct Fixture {
    RenderScene scene;
    explicit Fixture(std::size_t count) {
        scene.instances.resize(count);
        for (std::uint32_t i = 0; i < count; ++i) {
            scene.instances[i].mesh_index = i;
            scene.instances[i].source_entity = i;
            scene.instances[i].model_to_world = yaw_matrix(0, 1, {0, 0, 0});
        }
    }
    FrameSnapshot frame(const c4::rendering::CameraState& camera, std::uint64_t epoch = 1) const {
        FrameSnapshot snapshot{scene, scene.instances, camera};
        snapshot.history_epoch = epoch;
        return snapshot;
    }
};

void transform_math() {
    using c4::rendering::blend_transform;
    // Translation lerps; rotation takes the 20-degree arc through 0, not the 340-degree one.
    const auto a = yaw_matrix(350, 1, {0, 0, 0}), b = yaw_matrix(10, 1, {8, -4, 2});
    const auto mid = blend_transform(a, b, .5f);
    assert(near(mid[12], 4) && near(mid[13], -2) && near(mid[14], 1));
    assert(near(yaw_of(mid), 0, 1e-3f));
    const auto quarter = blend_transform(a, b, .25f);
    assert(near(yaw_of(quarter), -5, 1e-3f));
    // Per-axis scale survives the rotation blend instead of shrinking like an element lerp.
    const auto scaled = blend_transform(yaw_matrix(0, 2, {}), yaw_matrix(90, 2, {}), .5f);
    assert(near(std::hypot(scaled[0], scaled[1]), 2) && near(yaw_of(scaled), 45, 1e-3f));
    // A mirrored model stays mirrored.
    auto mirror_a = yaw_matrix(0, 1, {}), mirror_b = yaw_matrix(60, 1, {});
    for (int r = 0; r < 3; ++r) { mirror_a[r] = -mirror_a[r]; mirror_b[r] = -mirror_b[r]; }
    const auto mirrored = blend_transform(mirror_a, mirror_b, .5f);
    const float det = mirrored[0] * (mirrored[5] * mirrored[10] - mirrored[6] * mirrored[9])
                    - mirrored[4] * (mirrored[1] * mirrored[10] - mirrored[2] * mirrored[9])
                    + mirrored[8] * (mirrored[1] * mirrored[6] - mirrored[2] * mirrored[5]);
    assert(near(det, -1));
    // Endpoints are exact.
    assert(blend_transform(a, b, 0) == a && blend_transform(a, b, 1) == b);

    // The view blend keeps the eye at the view origin.
    const auto ca = camera(350, {0, 0, 5}), cb = camera(10, {10, 0, 5});
    const auto view = c4::rendering::blend_view(ca.view, ca.view_position, cb.view, cb.view_position, .5f);
    for (int r = 0; r < 3; ++r)
        assert(near(view[r] * 5 + view[4 + r] * 0 + view[8 + r] * 5 + view[12 + r], 0, 1e-3f));
    assert(near(-view[2], 1, 1e-5f)); // forward = +X at the midpoint yaw 0.

    using c4::rendering::interpolation_alpha;
    assert(interpolation_alpha(1000, 100, 850) == 0 && interpolation_alpha(1000, 100, 900) == 0);
    assert(near(interpolation_alpha(1000, 100, 950), .5f));
    assert(interpolation_alpha(1000, 100, 1000) == 1 && interpolation_alpha(1000, 100, 5000) == 1);
}

void blending_and_discontinuities() {
    Fixture fixture(3);
    auto& instances = fixture.scene.instances;
    FrameInterpolator interpolator;
    const auto cam0 = camera(0, {0, 0, 5}), cam1 = camera(20, {10, 0, 5});

    // One recorded tick has nothing to blend from.
    interpolator.record(fixture.frame(cam0));
    auto first = interpolator.present(fixture.frame(cam0), .5f, true);
    assert(first.instances.data() == instances.data() && !interpolator.stats().blended);

    instances[0].model_to_world = yaw_matrix(0, 1, {10, 0, 0});
    instances[1].model_to_world = yaw_matrix(90, 1, {0, 20, 0});
    interpolator.record(fixture.frame(cam1));
    const auto current = fixture.frame(cam1);

    // Disabled, or alpha 1: the exact tick snapshot, borrowed unchanged.
    for (const auto& [alpha, enabled] : {std::pair{.5f, false}, std::pair{1.f, true}}) {
        const auto off = interpolator.present(current, alpha, enabled);
        assert(off.instances.data() == instances.data() && off.instances.size() == instances.size());
        assert(std::memcmp(&off.camera.view_projection, &current.camera.view_projection, sizeof(Mat4)) == 0);
        assert(off.camera.view_position == cam1.view_position);
    }

    const auto mid = interpolator.present(current, .5f, true);
    assert(interpolator.stats().blended && interpolator.stats().moving_instances == 2);
    assert(near(mid.instances[0].model_to_world[12], 5) && near(mid.instances[1].model_to_world[13], 10));
    assert(near(yaw_of(mid.instances[1].model_to_world), 45, 1e-3f));
    assert(mid.instances[2].model_to_world == instances[2].model_to_world);
    assert(near(mid.camera.view_position[0], 5));
    assert(instances[0].model_to_world[12] == 10); // The scene itself is never written.
    // view_projection follows the blended view.
    assert(near(mid.camera.view_projection[14], mid.camera.view[14] * -1 - 2, 1e-4f));

    // Model swap on one instance and birth of another: both snap; the rest still blend.
    instances[0].model_to_world = yaw_matrix(0, 1, {20, 0, 0});
    instances[1].mesh_index = 7;
    instances[1].model_to_world = yaw_matrix(90, 1, {0, 40, 0});
    instances[2].flags = 1u << 8; // Hidden this tick ...
    interpolator.record(fixture.frame(cam1));
    instances[0].model_to_world = yaw_matrix(0, 1, {30, 0, 0});
    instances[2].flags = 0; // ... and born at a new place the next.
    instances[2].model_to_world = yaw_matrix(0, 1, {500, 0, 0});
    interpolator.record(fixture.frame(cam1));
    auto swap = interpolator.present(fixture.frame(cam1), .5f, true);
    assert(interpolator.stats().moving_instances == 1 && interpolator.stats().snapped_instances == 1);
    assert(near(swap.instances[0].model_to_world[12], 25));
    assert(swap.instances[2].model_to_world[12] == 500);

    // A history epoch change (reset teleport, camera cut, restart, menu) snaps everything.
    instances[0].model_to_world = yaw_matrix(0, 1, {9000, 0, 0});
    interpolator.record(fixture.frame(cam0, 2));
    const auto cut = interpolator.present(fixture.frame(cam0, 2), .5f, true);
    assert(!interpolator.stats().blended && cut.instances.data() == instances.data());
    assert(cut.camera.view_position == cam0.view_position);

    // An entity-set change snaps too.
    interpolator.record(fixture.frame(cam0, 2));
    instances.emplace_back();
    interpolator.record(fixture.frame(cam1, 2));
    interpolator.present(fixture.frame(cam1, 2), .5f, true);
    assert(!interpolator.stats().blended);

    // Ticks after a snap blend again.
    instances[0].model_to_world = yaw_matrix(0, 1, {9100, 0, 0});
    interpolator.record(fixture.frame(cam1, 2));
    const auto resumed = interpolator.present(fixture.frame(cam1, 2), .25f, true);
    assert(interpolator.stats().blended && near(resumed.instances[0].model_to_world[12], 9025));
}
} // namespace

int main() {
    transform_math();
    blending_and_discontinuities();
    return 0;
}
