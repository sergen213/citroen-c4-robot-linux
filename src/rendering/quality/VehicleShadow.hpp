#pragma once

#include "ShadowCascades.hpp"

#include <array>
#include <optional>
#include <string_view>

namespace c4::rendering::quality {

// Enhanced "vehicle shadows": while the authored STQ shadow textures light the
// static world, the player's car/robot (and ghost) also cast a real sun shadow
// from one tight orthographic map. It reuses the raster shadow pipeline as a
// single cascade that covers every view depth; receivers outside the map stay lit.
inline constexpr unsigned vehicle_shadow_resolution = 2048;
// World units the map extends past the vehicle along the sun rays, so ground
// under an airborne car or robot still receives the shadow.
inline constexpr float vehicle_shadow_receiver_reach = 8192.0f;
// tan of the sun's angular diameter (0.53 degrees), the soft-shadow light size.
inline constexpr float sun_angular_tangent = 0.00925f;

// Exterior parts of the player's car and robot and both ghosts, identified by
// their original MDL resource name (instance source labels start with it).
// The authored blob decals (*_golge) are excluded: they stay authored.
bool vehicle_shadow_resource(std::string_view source) noexcept;

// World-space AABB accumulator for the vehicle casters of one frame.
struct VehicleBounds {
    std::array<float, 3> minimum{}, maximum{};
    bool valid{};
    void add(float x, float y, float z) noexcept;
};

// One cascade (count 1, split depths at float max) fitted to the bounding
// sphere of `bounds`, texel-snapped so a moving vehicle does not shimmer.
// sun_direction points along the light rays, as build_shadow_cascades.
std::optional<ShadowCascades> build_vehicle_shadow(
    const VehicleBounds& bounds, const std::array<float, 3>& sun_direction,
    unsigned resolution, bool light_clip_zero_to_one = false) noexcept;

} // namespace c4::rendering::quality
