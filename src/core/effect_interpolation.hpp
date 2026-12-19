#pragma once

#include "game/effects/EffectFrame.hpp"

#include <cstdint>
#include <vector>

namespace c4::rendering {

// Presentation-only sub-tick particle motion for frame interpolation. Each source
// sprite is a 4-vertex quad; EffectFrame::motion holds its previous-minus-current
// center. Blending moves the whole quad (1 - alpha) of that motion back toward the
// previous tick, keeping its size and camera-facing corners. Nothing here is read
// by the simulation, and alpha >= 1 returns the source frame itself, so captures of
// a source tick stay byte-identical.
class EffectInterpolator {
public:
    // The result borrows this object's vertices until the next present().
    const game::EffectFrame& present(const game::EffectFrame& frame, float alpha);
    bool blended() const noexcept { return blended_; }

private:
    std::vector<game::EffectVertex> vertices_;
    game::EffectFrame frame_;
    std::uint64_t presents_{};
    bool blended_{};
};

} // namespace c4::rendering
