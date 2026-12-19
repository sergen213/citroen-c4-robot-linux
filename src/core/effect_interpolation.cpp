#include "effect_interpolation.hpp"

#include <cmath>

namespace c4::rendering {

const game::EffectFrame& EffectInterpolator::present(const game::EffectFrame& frame, float alpha) {
    blended_ = false;
    if (!std::isfinite(alpha) || alpha >= 1.f || frame.motion.size() != frame.batches.size()) return frame;
    const float back = 1.f - (alpha > 0.f ? alpha : 0.f);
    bool moving = false;
    for (const auto& motion : frame.motion)
        if (motion[0] != 0.f || motion[1] != 0.f || motion[2] != 0.f) { moving = true; break; }
    if (!moving) return frame;
    vertices_.assign(frame.vertices.begin(), frame.vertices.end());
    for (std::size_t i = 0; i < frame.batches.size(); ++i) {
        const auto& motion = frame.motion[i];
        if (motion[0] == 0.f && motion[1] == 0.f && motion[2] == 0.f) continue;
        const auto& batch = frame.batches[i];
        if (batch.index_count == 0 || batch.first_index >= frame.indices.size()) continue;
        const std::size_t first = frame.indices[batch.first_index];
        if (first + 4 > vertices_.size()) continue;
        for (std::size_t corner = 0; corner < 4; ++corner)
            for (std::size_t axis = 0; axis < 3; ++axis)
                vertices_[first + corner].position[axis] += back * motion[axis];
    }
    frame_ = frame;
    frame_.vertices = vertices_;
    // Distinct from every source revision so backends re-upload exactly this geometry.
    frame_.revision = (std::uint64_t{1} << 63) | ++presents_;
    blended_ = true;
    return frame_;
}

} // namespace c4::rendering
