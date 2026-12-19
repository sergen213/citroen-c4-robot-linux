#pragma once

#include "rendering/quality/GraphicSettings.hpp"

#include <array>
#include <cstdint>
#include <span>

namespace c4::rendering::quality {

// Linear colours measured from the authored declared sky strip (sky_blue_*+6.tga).
// Optional Enhanced water/atmosphere inputs, never original D3D state.
struct SkyColours {
    std::array<float, 3> horizon{}, zenith{};
    bool known{};
    bool operator==(const SkyColours&) const = default;
};

// strip: one-level top-down RGBA8 horizontal six-face strip in the original +6 order
// (faces 0..3 sides, 4 down, 5 up). Horizon = centre band of the side faces, zenith = up face.
SkyColours sky_colours_from_strip(std::uint32_t width, std::uint32_t height,
                                  std::span<const std::uint8_t> rgba);

// Fills the environment/horizon/zenith uniform rows from the resolved settings and the
// scene's authored sky. Without a known sky the water/atmosphere/sky terms stay off.
void apply_environment_uniforms(QualityUniforms& uniforms, const ResolvedGraphics& graphics,
                                const SkyColours& sky, bool rt_reflections) noexcept;

} // namespace c4::rendering::quality
