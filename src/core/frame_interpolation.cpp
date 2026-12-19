#include "frame_interpolation.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace c4::rendering {
namespace {

using Mat4 = std::array<float, 16>;
struct Quat { double w, x, y, z; };
struct Basis { // Column-major 3x3 rotation plus signed per-axis scale.
    std::array<std::array<double, 3>, 3> axis;
    std::array<double, 3> scale;
};

double dot3(const std::array<double, 3>& a, const std::array<double, 3>& b) {
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

std::optional<Basis> decompose(const Mat4& m) {
    if (m[3] != 0 || m[7] != 0 || m[11] != 0 || m[15] != 1) return std::nullopt;
    Basis basis{};
    for (int c = 0; c < 3; ++c) {
        const std::array<double, 3> column{m[c * 4], m[c * 4 + 1], m[c * 4 + 2]};
        const double length = std::sqrt(dot3(column, column));
        if (!(length > 1e-6)) return std::nullopt;
        basis.scale[c] = length;
        for (int r = 0; r < 3; ++r) basis.axis[c][r] = column[r] / length;
    }
    const auto& a = basis.axis;
    const double det = a[0][0] * (a[1][1] * a[2][2] - a[1][2] * a[2][1])
                     - a[1][0] * (a[0][1] * a[2][2] - a[0][2] * a[2][1])
                     + a[2][0] * (a[0][1] * a[1][2] - a[0][2] * a[1][1]);
    if (det < 0) { // Mirror: keep a proper rotation, carry the reflection in the scale.
        basis.scale[0] = -basis.scale[0];
        for (auto& value : basis.axis[0]) value = -value;
    }
    constexpr double orthogonal = 1e-3;
    if (std::abs(dot3(a[0], a[1])) > orthogonal || std::abs(dot3(a[0], a[2])) > orthogonal ||
        std::abs(dot3(a[1], a[2])) > orthogonal) return std::nullopt;
    return basis;
}

Quat to_quat(const Basis& b) {
    // R(row, col) = axis[col][row].
    const auto R = [&](int row, int col) { return b.axis[col][row]; };
    const double trace = R(0, 0) + R(1, 1) + R(2, 2);
    Quat q{};
    if (trace > 0) {
        const double s = std::sqrt(trace + 1) * 2;
        q = {s / 4, (R(2, 1) - R(1, 2)) / s, (R(0, 2) - R(2, 0)) / s, (R(1, 0) - R(0, 1)) / s};
    } else if (R(0, 0) > R(1, 1) && R(0, 0) > R(2, 2)) {
        const double s = std::sqrt(1 + R(0, 0) - R(1, 1) - R(2, 2)) * 2;
        q = {(R(2, 1) - R(1, 2)) / s, s / 4, (R(0, 1) + R(1, 0)) / s, (R(0, 2) + R(2, 0)) / s};
    } else if (R(1, 1) > R(2, 2)) {
        const double s = std::sqrt(1 + R(1, 1) - R(0, 0) - R(2, 2)) * 2;
        q = {(R(0, 2) - R(2, 0)) / s, (R(0, 1) + R(1, 0)) / s, s / 4, (R(1, 2) + R(2, 1)) / s};
    } else {
        const double s = std::sqrt(1 + R(2, 2) - R(0, 0) - R(1, 1)) * 2;
        q = {(R(1, 0) - R(0, 1)) / s, (R(0, 2) + R(2, 0)) / s, (R(1, 2) + R(2, 1)) / s, s / 4};
    }
    return q;
}

Quat slerp(Quat a, Quat b, double t) {
    double d = a.w * b.w + a.x * b.x + a.y * b.y + a.z * b.z;
    if (d < 0) { b = {-b.w, -b.x, -b.y, -b.z}; d = -d; } // Shortest arc.
    double wa = 1 - t, wb = t;
    if (d < 0.9995) {
        const double theta = std::acos(std::min(d, 1.0));
        const double s = std::sin(theta);
        wa = std::sin((1 - t) * theta) / s;
        wb = std::sin(t * theta) / s;
    }
    Quat q{wa * a.w + wb * b.w, wa * a.x + wb * b.x, wa * a.y + wb * b.y, wa * a.z + wb * b.z};
    const double n = std::sqrt(q.w * q.w + q.x * q.x + q.y * q.y + q.z * q.z);
    return {q.w / n, q.x / n, q.y / n, q.z / n};
}

float lerp(float a, float b, float t) { return a + (b - a) * t; }

Mat4 multiply(const Mat4& a, const Mat4& b) { // Column-major a*b.
    Mat4 out{};
    for (int c = 0; c < 4; ++c)
        for (int r = 0; r < 4; ++r) {
            float entry = 0;
            for (int k = 0; k < 4; ++k) entry += a[k * 4 + r] * b[c * 4 + k];
            out[c * 4 + r] = entry;
        }
    return out;
}

bool same_linear(const Mat4& a, const Mat4& b) {
    for (int c = 0; c < 3; ++c)
        for (int r = 0; r < 4; ++r)
            if (a[c * 4 + r] != b[c * 4 + r]) return false;
    return true;
}

bool visible_pose(const Instance& instance) { return instance_visible(instance); }

} // namespace

Mat4 blend_transform(const Mat4& previous, const Mat4& current, float alpha) noexcept {
    if (alpha <= 0) return previous;
    if (alpha >= 1) return current;
    Mat4 out = current;
    for (int r = 0; r < 3; ++r) out[12 + r] = lerp(previous[12 + r], current[12 + r], alpha);
    if (same_linear(previous, current)) return out;
    const auto a = decompose(previous), b = decompose(current);
    if (!a || !b || (a->scale[0] < 0) != (b->scale[0] < 0)) {
        for (int i = 0; i < 12; ++i) out[i] = lerp(previous[i], current[i], alpha);
        return out;
    }
    const Quat q = slerp(to_quat(*a), to_quat(*b), alpha);
    const double xx = q.x * q.x, yy = q.y * q.y, zz = q.z * q.z;
    const double xy = q.x * q.y, xz = q.x * q.z, yz = q.y * q.z;
    const double wx = q.w * q.x, wy = q.w * q.y, wz = q.w * q.z;
    const double R[3][3] = { // R[row][col]
        {1 - 2 * (yy + zz), 2 * (xy - wz), 2 * (xz + wy)},
        {2 * (xy + wz), 1 - 2 * (xx + zz), 2 * (yz - wx)},
        {2 * (xz - wy), 2 * (yz + wx), 1 - 2 * (xx + yy)}};
    for (int c = 0; c < 3; ++c) {
        const double s = a->scale[c] + (b->scale[c] - a->scale[c]) * alpha;
        for (int r = 0; r < 3; ++r) out[c * 4 + r] = static_cast<float>(R[r][c] * s);
    }
    return out;
}

Mat4 blend_view(const Mat4& previous, const std::array<float, 3>& previous_eye,
                const Mat4& current, const std::array<float, 3>& current_eye, float alpha) noexcept {
    if (alpha <= 0) return previous;
    if (alpha >= 1) return current;
    auto a = previous, b = current;
    for (int r = 0; r < 3; ++r) a[12 + r] = b[12 + r] = 0;
    auto out = blend_transform(a, b, alpha);
    std::array<float, 3> eye{};
    for (int k = 0; k < 3; ++k) eye[k] = lerp(previous_eye[k], current_eye[k], alpha);
    for (int r = 0; r < 3; ++r)
        out[12 + r] = -(out[r] * eye[0] + out[4 + r] * eye[1] + out[8 + r] * eye[2]);
    return out;
}

float interpolation_alpha(std::uint64_t next_tick_ns, std::uint64_t interval_ns, std::uint64_t now_ns) noexcept {
    if (interval_ns == 0 || now_ns >= next_tick_ns) return 1;
    const std::uint64_t remaining = next_tick_ns - now_ns;
    if (remaining >= interval_ns) return 0;
    return static_cast<float>(static_cast<double>(interval_ns - remaining) / static_cast<double>(interval_ns));
}

FrameInterpolator::FrameInterpolator() {
    if (const char* path = std::getenv("C4_FRAME_INTERPOLATION_TRACE"); path && *path)
        trace_ = std::fopen(path, "w");
    if (const char* probe = std::getenv("C4_FRAME_INTERPOLATION_PROBE"); probe && *probe)
        stats_.probe_instance = static_cast<std::uint32_t>(std::strtoul(probe, nullptr, 10));
}

FrameInterpolator::~FrameInterpolator() {
    if (trace_) std::fclose(trace_);
}

void FrameInterpolator::capture(Tick& tick, const FrameSnapshot& frame) {
    tick.poses.resize(frame.instances.size());
    for (std::size_t i = 0; i < frame.instances.size(); ++i) {
        const auto& instance = frame.instances[i];
        auto& pose = tick.poses[i];
        pose.model_to_world = instance.model_to_world;
        pose.mesh_index = instance.mesh_index;
        pose.source_entity = instance.source_entity;
        pose.visible = visible_pose(instance);
    }
    tick.view = frame.camera.view;
    tick.eye = frame.camera.view_position;
    tick.camera_known = frame.camera.projection_known;
    if (frame.sky) tick.sky_faces = frame.sky->model_to_world;
    else tick.sky_faces.reset();
    tick.history_epoch = frame.history_epoch;
}

void FrameInterpolator::record(const FrameSnapshot& tick) {
    std::swap(previous_, current_);
    capture(current_, tick);
    ++ticks_;
    // history_epoch marks every known non-continuous pose (reset teleport,
    // camera cut/mode change, intro, restart, world/menu admission, VIEW swap).
    continuous_ = ticks_ > 1 && previous_.history_epoch == current_.history_epoch &&
                  previous_.poses.size() == current_.poses.size() &&
                  previous_.camera_known == current_.camera_known &&
                  previous_.sky_faces.has_value() == current_.sky_faces.has_value();
    moving_.clear();
    snapped_ = 0;
    if (!continuous_) return;
    for (std::uint32_t i = 0; i < current_.poses.size(); ++i) {
        const auto& p = previous_.poses[i];
        const auto& c = current_.poses[i];
        if (!c.visible || p.model_to_world == c.model_to_world) continue;
        // Birth/death, slot reuse and model swaps draw the new state as-is.
        if (!p.visible || p.mesh_index != c.mesh_index || p.source_entity != c.source_entity) {
            ++snapped_;
            continue;
        }
        moving_.push_back(i);
    }
}

FrameSnapshot FrameInterpolator::present(const FrameSnapshot& current, float alpha, bool enabled) {
    alpha = std::clamp(std::isfinite(alpha) ? alpha : 1.0f, 0.0f, 1.0f);
    const auto probe = stats_.probe_instance;
    stats_ = {};
    stats_.probe_instance = probe;
    stats_.alpha = alpha;
    stats_.recorded_ticks = ticks_;
    FrameSnapshot result = current;
    const bool blend = enabled && alpha < 1 && continuous_ &&
        current.history_epoch == current_.history_epoch &&
        current.instances.size() == current_.poses.size();
    if (blend) {
        stats_.blended = true;
        stats_.moving_instances = moving_.size();
        stats_.snapped_instances = snapped_;
        if (!moving_.empty()) {
            if (blended_tick_ != ticks_) { // Scene instances only change inside a source tick.
                blended_.assign(current.instances.begin(), current.instances.end());
                blended_tick_ = ticks_;
            }
            for (const auto i : moving_)
                blended_[i].model_to_world = blend_transform(previous_.poses[i].model_to_world,
                                                             current_.poses[i].model_to_world, alpha);
            result.instances = blended_;
        }
        const bool camera_moved = previous_.view != current_.view || previous_.eye != current_.eye;
        if (camera_moved && current_.camera_known && current.camera.projection_known &&
            current.camera.view == current_.view) {
            const auto view = blend_view(previous_.view, previous_.eye, current_.view, current_.eye, alpha);
            std::array<float, 3> eye{};
            for (int k = 0; k < 3; ++k) eye[k] = lerp(previous_.eye[k], current_.eye[k], alpha);
            result.camera.view = view;
            result.camera.view_position = eye;
            result.camera.view_projection = multiply(result.camera.projection, view);
            if (result.sky && current_.sky_faces && previous_.sky_faces) {
                auto& sky = *result.sky;
                sky.camera.view = view;
                sky.camera.view_position = eye;
                sky.camera.view_projection = multiply(sky.camera.projection, view);
                for (std::size_t face = 0; face < sky.model_to_world.size(); ++face)
                    sky.model_to_world[face] = blend_transform((*previous_.sky_faces)[face],
                                                               (*current_.sky_faces)[face], alpha);
            }
        }
    }
    stats_.camera_position = result.camera.view_position;
    // Default probe: the instance moving farthest per tick, kept until it disappears.
    if (!stats_.probe_instance && continuous_ && !moving_.empty()) {
        float best = -1;
        for (const auto i : moving_) {
            const auto& p = previous_.poses[i].model_to_world;
            const auto& c = current_.poses[i].model_to_world;
            const float dx = c[12] - p[12], dy = c[13] - p[13], dz = c[14] - p[14];
            const float d = dx * dx + dy * dy + dz * dz;
            if (d > best) { best = d; stats_.probe_instance = i; }
        }
    }
    if (stats_.probe_instance && *stats_.probe_instance < result.instances.size()) {
        const auto& m = result.instances[*stats_.probe_instance].model_to_world;
        stats_.probe_position = {m[12], m[13], m[14]};
    }
    if (trace_) write_trace(result, enabled);
    return result;
}

void FrameInterpolator::write_trace(const FrameSnapshot& result, bool enabled) {
    const auto& c = stats_.camera_position;
    const auto& p = stats_.probe_position;
    std::fprintf(trace_,
        "{\"present\":%llu,\"ticks\":%llu,\"epoch\":%llu,\"enabled\":%s,\"blended\":%s,\"alpha\":%.6f,"
        "\"moving\":%zu,\"snapped\":%zu,\"instances\":%zu,\"camera\":[%.4f,%.4f,%.4f],\"probe\":%lld,"
        "\"probe_position\":[%.4f,%.4f,%.4f]}\n",
        static_cast<unsigned long long>(presents_++), static_cast<unsigned long long>(ticks_),
        static_cast<unsigned long long>(result.history_epoch), enabled ? "true" : "false",
        stats_.blended ? "true" : "false", stats_.alpha, stats_.moving_instances, stats_.snapped_instances,
        result.instances.size(), c[0], c[1], c[2],
        stats_.probe_instance ? static_cast<long long>(*stats_.probe_instance) : -1LL, p[0], p[1], p[2]);
}

} // namespace c4::rendering
