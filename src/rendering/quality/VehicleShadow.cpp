#include "VehicleShadow.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <limits>

namespace c4::rendering::quality {
namespace {

bool starts_with_nocase(std::string_view text, std::string_view prefix) noexcept {
    if (text.size() < prefix.size()) return false;
    for (std::size_t i = 0; i < prefix.size(); ++i)
        if (std::tolower(static_cast<unsigned char>(text[i])) != prefix[i]) return false;
    return true;
}

bool contains_nocase(std::string_view text, std::string_view needle) noexcept {
    for (std::size_t i = 0; i + needle.size() <= text.size(); ++i)
        if (starts_with_nocase(text.substr(i), needle)) return true;
    return false;
}

} // namespace

bool vehicle_shadow_resource(std::string_view source) noexcept {
    // Labels are "<resource path or archive::member>#group=...": keep the file name.
    source = source.substr(0, source.find('#'));
    if (const auto slash = source.find_last_of("/\\:"); slash != std::string_view::npos)
        source.remove_prefix(slash + 1);
    if (contains_nocase(source, "_golge")) return false;
    return starts_with_nocase(source, "c4_arac_") || starts_with_nocase(source, "c4_robot_")
        || starts_with_nocase(source, "ghost_arac") || starts_with_nocase(source, "ghost_robot");
}

void VehicleBounds::add(float x, float y, float z) noexcept {
    if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z)) return;
    if (!valid) {
        minimum = maximum = {x, y, z};
        valid = true;
        return;
    }
    minimum = {std::min(minimum[0], x), std::min(minimum[1], y), std::min(minimum[2], z)};
    maximum = {std::max(maximum[0], x), std::max(maximum[1], y), std::max(maximum[2], z)};
}

std::optional<ShadowCascades> build_vehicle_shadow(
    const VehicleBounds& bounds, const std::array<float, 3>& sun_direction,
    unsigned resolution, bool light_clip_zero_to_one) noexcept {
    if (!bounds.valid || resolution < 4) return std::nullopt;
    double sx = sun_direction[0], sy = sun_direction[1], sz = sun_direction[2];
    const double length = std::sqrt(sx * sx + sy * sy + sz * sz);
    if (!std::isfinite(length) || length == 0.0) return std::nullopt;
    sx /= length; sy /= length; sz /= length;
    // Same light basis as build_shadow_cascades.
    double rx, ry, rz;
    if (std::abs(sz) < 0.9) { rx = sy; ry = -sx; rz = 0; }       // sun x (0,0,1)
    else { rx = -sz; ry = 0; rz = sx; }                           // sun x (0,1,0)
    const double right_length = std::sqrt(rx * rx + ry * ry + rz * rz);
    rx /= right_length; ry /= right_length; rz /= right_length;
    const double ux = ry * sz - rz * sy, uy = rz * sx - rx * sz, uz = rx * sy - ry * sx;

    const double cx = 0.5 * (double(bounds.minimum[0]) + bounds.maximum[0]);
    const double cy = 0.5 * (double(bounds.minimum[1]) + bounds.maximum[1]);
    const double cz = 0.5 * (double(bounds.minimum[2]) + bounds.maximum[2]);
    const double ex = double(bounds.maximum[0]) - bounds.minimum[0];
    const double ey = double(bounds.maximum[1]) - bounds.minimum[1];
    const double ez = double(bounds.maximum[2]) - bounds.minimum[2];
    // Bounding sphere: the footprint does not change size as the vehicle turns.
    // A small margin keeps filter taps at the outline inside the map.
    const double radius = std::max(0.5 * std::sqrt(ex * ex + ey * ey + ez * ez), 1.0) * 1.08;
    if (!std::isfinite(radius) || radius > 1.0e6) return std::nullopt;
    const double texel = 2.0 * radius / resolution;
    // Snap the light-space centre to whole texels against shimmering edges.
    const double light_x = std::floor((rx * cx + ry * cy + rz * cz) / texel) * texel;
    const double light_y = std::floor((ux * cx + uy * cy + uz * cz) / texel) * texel;
    const double light_z = sx * cx + sy * cy + sz * cz;
    const double minimum_z = light_z - radius;
    const double maximum_z = light_z + radius + vehicle_shadow_receiver_reach;
    const double z_range = maximum_z - minimum_z;
    const double z_scale = (light_clip_zero_to_one ? 1.0 : 2.0) / z_range;
    const double z_offset = -minimum_z * z_scale - (light_clip_zero_to_one ? 0.0 : 1.0);
    const std::array<double, 16> fitted{
        rx / radius, ux / radius, sx * z_scale, 0,
        ry / radius, uy / radius, sy * z_scale, 0,
        rz / radius, uz / radius, sz * z_scale, 0,
        -light_x / radius, -light_y / radius, z_offset, 1};

    ShadowCascades result{};
    result.count = 1;
    result.split_depths.fill(std::numeric_limits<float>::max());
    for (auto& matrix : result.matrices) matrix[0] = matrix[5] = matrix[10] = matrix[15] = 1.0f;
    for (unsigned i = 0; i < fitted.size(); ++i) {
        if (!std::isfinite(fitted[i])) return std::nullopt;
        result.matrices[0][i] = static_cast<float>(fitted[i]);
    }
    result.depth_bias[0] = {static_cast<float>(0.5 * texel / z_range), static_cast<float>(texel / z_range)};
    return result;
}

} // namespace c4::rendering::quality
