#pragma once

#include "render_scene.hpp"

#include <array>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <vector>

namespace c4::rendering {

// Presentation-only blend between the last two completed 32 Hz source ticks.
// Nothing here is read back by the simulation: it only rewrites copies of
// instance/camera/sky transforms in the FrameSnapshot handed to a backend.
// With interpolation disabled (or alpha >= 1) present() returns its input
// unchanged, so captures stay byte-identical to the unblended path.

// Rigid+scale decomposition blend: translation and per-axis scale lerp,
// rotation by shortest-arc quaternion slerp. Matrices that are not
// rotation*scale (shear, zero scale) lerp element-wise.
std::array<float, 16> blend_transform(const std::array<float, 16>& previous,
                                      const std::array<float, 16>& current, float alpha) noexcept;
// Blends a world-to-view matrix by eye position lerp and orientation slerp.
std::array<float, 16> blend_view(const std::array<float, 16>& previous, const std::array<float, 3>& previous_eye,
                                 const std::array<float, 16>& current, const std::array<float, 3>& current_eye,
                                 float alpha) noexcept;
// Fraction of the tick interval elapsed since the last completed tick's deadline,
// clamped to [0, 1]. next_tick_ns is SourceClock::next_tick_ns() after advance().
float interpolation_alpha(std::uint64_t next_tick_ns, std::uint64_t interval_ns, std::uint64_t now_ns) noexcept;

class FrameInterpolator {
public:
    FrameInterpolator();
    ~FrameInterpolator();
    FrameInterpolator(const FrameInterpolator&) = delete;
    FrameInterpolator& operator=(const FrameInterpolator&) = delete;

    // Call once after every completed source tick with that tick's snapshot.
    void record(const FrameSnapshot& tick);
    // Returns `current` blended from the previous toward the current tick.
    // The result borrows this object's buffers until the next present/record.
    FrameSnapshot present(const FrameSnapshot& current, float alpha, bool enabled);

    // Last present(), for diagnostics and tests.
    struct Stats {
        float alpha{1};
        bool blended{};
        std::uint64_t recorded_ticks{};
        std::size_t moving_instances{}, snapped_instances{};
        std::array<float, 3> camera_position{};
        std::optional<std::uint32_t> probe_instance;
        std::array<float, 3> probe_position{};
    };
    const Stats& stats() const noexcept { return stats_; }

private:
    struct Pose {
        std::array<float, 16> model_to_world{};
        std::uint32_t mesh_index{};
        std::optional<std::uint32_t> source_entity;
        bool visible{};
    };
    struct Tick {
        std::vector<Pose> poses;
        std::array<float, 16> view{};
        std::array<float, 3> eye{};
        std::optional<std::array<std::array<float, 16>, 6>> sky_faces;
        std::array<float, 16> sky_view{};
        std::uint64_t history_epoch{};
        bool camera_known{};
    };

    void capture(Tick& tick, const FrameSnapshot& frame);
    void write_trace(const FrameSnapshot& result, bool enabled);

    Tick previous_, current_;
    std::uint64_t ticks_{};
    bool continuous_{}; // previous_ -> current_ may be blended.
    std::vector<std::uint32_t> moving_;
    std::size_t snapped_{};
    std::vector<Instance> blended_;
    std::uint64_t blended_tick_{};
    Stats stats_;
    std::FILE* trace_{};
    std::uint64_t presents_{};
};

} // namespace c4::rendering
