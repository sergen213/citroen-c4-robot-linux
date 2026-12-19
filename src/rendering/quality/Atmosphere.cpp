#include "Atmosphere.hpp"

#include <cmath>
#include <stdexcept>

namespace c4::rendering::quality {
namespace {

float srgb_to_linear(float value) noexcept {
    return value <= 0.04045f ? value / 12.92f : std::pow((value + 0.055f) / 1.055f, 2.4f);
}

// Mean linear colour of rows [row0,row1) of one strip face.
std::array<double, 3> face_mean(std::uint32_t width, std::uint32_t face_width,
                                std::span<const std::uint8_t> rgba, std::uint32_t face,
                                std::uint32_t row0, std::uint32_t row1) {
    std::array<double, 3> sum{};
    for (std::uint32_t row = row0; row < row1; ++row) {
        const auto* pixel = rgba.data() + (std::size_t(row) * width + std::size_t(face) * face_width) * 4;
        for (std::uint32_t x = 0; x < face_width; ++x, pixel += 4)
            for (unsigned c = 0; c < 3; ++c) sum[c] += srgb_to_linear(pixel[c] / 255.0f);
    }
    const double count = double(face_width) * double(row1 - row0);
    for (auto& value : sum) value /= count;
    return sum;
}

} // namespace

SkyColours sky_colours_from_strip(std::uint32_t width, std::uint32_t height,
                                  std::span<const std::uint8_t> rgba) {
    if (width < 6 || height < 10 || rgba.size() != std::size_t(width) * height * 4)
        throw std::invalid_argument("sky colours need a complete RGBA8 six-face strip");
    const auto face_width = width / 6;
    // Sky faces sit at the clip-far box: the side faces' centre rows are the horizon.
    const auto band0 = height * 9 / 20, band1 = height * 11 / 20;
    std::array<double, 3> horizon{};
    for (std::uint32_t face = 0; face < 4; ++face) {
        const auto mean = face_mean(width, face_width, rgba, face, band0, band1);
        for (unsigned c = 0; c < 3; ++c) horizon[c] += mean[c] / 4;
    }
    const auto zenith = face_mean(width, face_width, rgba, 5, 0, height);
    SkyColours result;
    for (unsigned c = 0; c < 3; ++c) {
        result.horizon[c] = static_cast<float>(horizon[c]);
        result.zenith[c] = static_cast<float>(zenith[c]);
    }
    result.known = true;
    return result;
}

void apply_environment_uniforms(QualityUniforms& uniforms, const ResolvedGraphics& graphics,
                                const SkyColours& sky, bool rt_reflections) noexcept {
    uniforms.environment = {};
    uniforms.horizon = {};
    uniforms.zenith = {};
    if (!sky.known || !graphics.enhanced()) return;
    // Native look parameters in source units (the bridge-to-shore world is ~140000 across):
    // haze is about 9% at 100000 units and 16% at 200000 near sea level, thinning with
    // altitude over ~30000 units, so distant authored colours stay recognisable.
    constexpr float density = 1.0f / 500000.0f, max_opacity = 0.5f, height_falloff = 1.0f / 30000.0f;
    constexpr float sky_gain = 1.5f;
    uniforms.environment = {graphics.enhanced_water ? 1.f : 0.f, graphics.atmosphere ? density : 0.f,
                            graphics.hdr_sky ? sky_gain : 0.f,
                            graphics.enhanced_water && rt_reflections ? 1.f : 0.f};
    uniforms.horizon = {sky.horizon[0], sky.horizon[1], sky.horizon[2], max_opacity};
    uniforms.zenith = {sky.zenith[0], sky.zenith[1], sky.zenith[2], height_falloff};
}

} // namespace c4::rendering::quality
