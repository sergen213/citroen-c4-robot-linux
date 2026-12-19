#include "effect_interpolation.hpp"

#ifdef NDEBUG
#undef NDEBUG
#endif
#include <array>
#include <cassert>
#include <cmath>
#include <vector>

namespace {
bool near(float a, float b) { return std::abs(a - b) < 1e-5f; }

struct Fixture {
    std::vector<c4::game::EffectVertex> vertices;
    std::vector<std::uint32_t> indices;
    std::vector<c4::game::EffectBatch> batches;
    std::vector<std::array<float, 3>> motion;
    // Two 4-unit sprites like SourceEffects::snapshot: quad corners, then 0,1,2,0,2,3.
    Fixture() {
        for (std::uint32_t sprite = 0; sprite < 2; ++sprite) {
            const float x = 100.f * static_cast<float>(sprite);
            const auto first = static_cast<std::uint32_t>(vertices.size());
            for (const auto& corner : std::array<std::array<float, 2>, 4>{{{-2, 2}, {2, 2}, {2, -2}, {-2, -2}}})
                vertices.push_back({{x + corner[0], 50.f, corner[1]}, {0, 0}, {1, 1, 1, .5f}});
            const auto first_index = static_cast<std::uint32_t>(indices.size());
            for (const auto j : {0u, 1u, 2u, 0u, 2u, 3u}) indices.push_back(first + j);
            batches.push_back({first_index, 6, 0, false, false, false, true, false});
        }
        motion = {{{-8.f, 4.f, 0.f}}, {{0.f, 0.f, 0.f}}};
    }
    c4::game::EffectFrame frame(std::uint64_t revision) const {
        c4::game::EffectFrame result;
        result.vertices = vertices;
        result.indices = indices;
        result.batches = batches;
        result.motion = motion;
        result.revision = revision;
        return result;
    }
};
} // namespace

int main() {
    Fixture fixture;
    c4::rendering::EffectInterpolator interpolator;
    const auto source = fixture.frame(7);

    // A completed tick (or no interpolation) draws the published source frame itself.
    assert(&interpolator.present(source, 1.f) == &source && !interpolator.blended());
    assert(&interpolator.present(source, NAN) == &source);

    // Three quarters of the way to the current tick: a quarter of the motion back, whole quad.
    const auto& blended = interpolator.present(source, .75f);
    assert(interpolator.blended() && &blended != &source);
    assert(blended.indices.data() == source.indices.data() && blended.batches.size() == 2);
    for (std::size_t corner = 0; corner < 4; ++corner) {
        assert(near(blended.vertices[corner].position[0], source.vertices[corner].position[0] - 2.f));
        assert(near(blended.vertices[corner].position[1], source.vertices[corner].position[1] + 1.f));
        assert(near(blended.vertices[corner].position[2], source.vertices[corner].position[2]));
        assert(blended.vertices[corner].uv == source.vertices[corner].uv);
        assert(blended.vertices[corner].color == source.vertices[corner].color);
        // The second sprite was first drawn this tick: it stays where it was published.
        assert(blended.vertices[4 + corner].position == source.vertices[4 + corner].position);
    }
    // Source data is never written.
    assert(fixture.vertices[0].position[0] == -2.f);
    // Every blended present gets its own revision, outside the source revision range.
    const auto first_revision = blended.revision;
    assert(first_revision >> 63 == 1);
    assert(interpolator.present(source, .25f).revision != first_revision);
    assert(near(interpolator.present(source, 0.f).vertices[0].position[0], -2.f - 8.f));

    // Frames without motion data (or no moving sprite) pass through untouched.
    auto still = source;
    still.motion = {};
    assert(&interpolator.present(still, .5f) == &still);
    fixture.motion[0] = {};
    const auto resting = fixture.frame(8);
    assert(&interpolator.present(resting, .5f) == &resting && !interpolator.blended());
    return 0;
}
