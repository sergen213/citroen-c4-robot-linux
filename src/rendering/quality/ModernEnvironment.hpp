#pragma once

#include "assets/GpuImage.hpp"
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <thread>
#include <vector>

namespace c4::rendering::quality {

// Native approximation, not recovered original lighting. Both cubes hold linear
// RGBA16F texels (texel_bytes per texel in the byte storage of assets::Image):
// radiance keeps its authored range without 8-bit banding in dark sky regions.
// irradiance is the cosine convolution (irradiance/pi); prefiltered is a GGX
// roughness chain whose level l holds roughness l/(levels-1), level 0 at the
// authored face resolution (at least minimum_base).
struct ModernEnvironment {
    static constexpr unsigned texel_bytes = 8;
    assets::Image irradiance, prefiltered;
    std::size_t bytes() const noexcept {
        return irradiance.rgba.size() + prefiltered.rgba.size() + prefiltered.mip_rgba.size();
    }
};

namespace modern_environment_detail {
using Direction = std::array<float,3>;
constexpr unsigned irradiance_size = 16, minimum_base = 128, maximum_base = 512, smallest_mip = 4;
// Filtered importance sampling converges at a few hundred samples (measured load: 9 cubes).
constexpr unsigned ggx_samples = 256, irradiance_samples = 256;
constexpr float pi = 3.14159265358979323846f;

inline float dot(const Direction& a, const Direction& b) noexcept {
    return a[0]*b[0] + a[1]*b[1] + a[2]*b[2];
}
inline Direction cross(const Direction& a, const Direction& b) noexcept {
    return {a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]};
}
inline Direction normalized(Direction v) noexcept {
    const float scale = 1.f / std::sqrt(dot(v,v));
    for (float& component : v) component *= scale;
    return v;
}

// Same +X,-X,+Y,-Y,+Z,-Z mapping as the existing cube resolve shader;
// directly matches samplerCube, without a source-strip remap or rotation.
inline Direction face_direction(unsigned face, float u, float v) noexcept {
    switch (face) {
    case 0: return normalized({1.f,-v,-u});
    case 1: return normalized({-1.f,-v,u});
    case 2: return normalized({u,1.f,v});
    case 3: return normalized({u,-1.f,-v});
    case 4: return normalized({u,-v,1.f});
    default: return normalized({-u,-v,-1.f});
    }
}

// IEEE binary16, round to nearest even; overflow saturates to infinity.
inline std::uint16_t to_half(float value) noexcept {
    const auto bits = std::bit_cast<std::uint32_t>(value);
    const std::uint32_t sign = (bits >> 16) & 0x8000u, mantissa = bits & 0x7fffffu;
    const int raw_exponent = static_cast<int>((bits >> 23) & 0xffu);
    if (raw_exponent == 0xff) return static_cast<std::uint16_t>(sign | 0x7c00u | (mantissa ? 0x200u : 0u));
    const int exponent = raw_exponent - 127 + 15;
    if (exponent >= 31) return static_cast<std::uint16_t>(sign | 0x7c00u);
    if (exponent <= 0) {
        if (exponent < -10) return static_cast<std::uint16_t>(sign);
        const std::uint32_t full = mantissa | 0x800000u;
        const unsigned shift = static_cast<unsigned>(14 - exponent);
        std::uint32_t half = full >> shift;
        const std::uint32_t rest = full & ((1u << shift) - 1u), midpoint = 1u << (shift - 1u);
        if (rest > midpoint || (rest == midpoint && (half & 1u))) ++half;
        return static_cast<std::uint16_t>(sign | half);
    }
    std::uint32_t half = sign | (static_cast<std::uint32_t>(exponent) << 10) | (mantissa >> 13);
    const std::uint32_t rest = mantissa & 0x1fffu;
    if (rest > 0x1000u || (rest == 0x1000u && (half & 1u))) ++half; // May carry into infinity.
    return static_cast<std::uint16_t>(half);
}

struct Basis {
    Direction normal, tangent, bitangent;
    explicit Basis(const Direction& n) : normal(n) {
        const Direction up = std::abs(n[2]) < .999f ? Direction{0,0,1} : Direction{1,0,0};
        tangent = normalized(cross(up,n));
        bitangent = cross(n,tangent);
    }
    Direction world(const Direction& local) const noexcept {
        Direction result{};
        for (unsigned axis = 0; axis < 3; ++axis)
            result[axis] = tangent[axis]*local[0] + bitangent[axis]*local[1] + normal[axis]*local[2];
        return result;
    }
};

// Linear source with a box-filtered mip pyramid per face, for filtered importance sampling.
struct Pyramid {
    std::vector<std::vector<Direction>> levels;
    std::vector<unsigned> sizes;
    Pyramid(std::vector<Direction> base, unsigned size) {
        levels.push_back(std::move(base));
        sizes.push_back(size);
        while (size > 1) {
            const unsigned next = size / 2;
            const auto& source = levels.back();
            std::vector<Direction> reduced(static_cast<std::size_t>(next) * next * 6);
            for (unsigned face = 0; face < 6; ++face)
                for (unsigned y = 0; y < next; ++y)
                    for (unsigned x = 0; x < next; ++x) {
                        Direction sum{};
                        for (unsigned dy = 0; dy < 2; ++dy)
                            for (unsigned dx = 0; dx < 2; ++dx) {
                                const auto& texel = source[(static_cast<std::size_t>(face) * size + y * 2 + dy) * size + x * 2 + dx];
                                for (unsigned c = 0; c < 3; ++c) sum[c] += texel[c] * .25f;
                            }
                        reduced[(static_cast<std::size_t>(face) * next + y) * next + x] = sum;
                    }
            levels.push_back(std::move(reduced));
            sizes.push_back(size = next);
        }
    }
    Direction bilinear(unsigned level, const Direction& direction) const noexcept {
        const unsigned size = sizes[level];
        const auto& linear = levels[level];
        const float ax = std::abs(direction[0]), ay = std::abs(direction[1]), az = std::abs(direction[2]);
        unsigned face;
        float u, v, major;
        if (ax >= ay && ax >= az) {
            face = direction[0] >= 0.f ? 0 : 1;
            major = ax; u = face == 0 ? -direction[2] : direction[2]; v = -direction[1];
        } else if (ay >= az) {
            face = direction[1] >= 0.f ? 2 : 3;
            major = ay; u = direction[0]; v = face == 2 ? direction[2] : -direction[2];
        } else {
            face = direction[2] >= 0.f ? 4 : 5;
            major = az; u = face == 4 ? direction[0] : -direction[0]; v = -direction[1];
        }
        // Face-local bilinear clamps approximate seams; prefiltered lobes hide them.
        const float x = std::clamp((u/major+1.f)*.5f*size-.5f,0.f,static_cast<float>(size-1));
        const float y = std::clamp((v/major+1.f)*.5f*size-.5f,0.f,static_cast<float>(size-1));
        const unsigned x0 = static_cast<unsigned>(x), y0 = static_cast<unsigned>(y);
        const unsigned x1 = std::min(x0+1,size-1), y1 = std::min(y0+1,size-1);
        const float tx = x-x0, ty = y-y0;
        const std::size_t base = static_cast<std::size_t>(face)*size*size;
        const auto& a = linear[base+static_cast<std::size_t>(y0)*size+x0];
        const auto& b = linear[base+static_cast<std::size_t>(y0)*size+x1];
        const auto& c = linear[base+static_cast<std::size_t>(y1)*size+x0];
        const auto& d = linear[base+static_cast<std::size_t>(y1)*size+x1];
        Direction result{};
        for (unsigned channel = 0; channel < 3; ++channel)
            result[channel] = (a[channel]*(1.f-tx)+b[channel]*tx)*(1.f-ty) +
                              (c[channel]*(1.f-tx)+d[channel]*tx)*ty;
        return result;
    }
    Direction trilinear(float lod, const Direction& direction) const noexcept {
        lod = std::clamp(lod, 0.f, static_cast<float>(levels.size() - 1));
        const unsigned low = static_cast<unsigned>(lod);
        const unsigned high = std::min<unsigned>(low + 1, static_cast<unsigned>(levels.size() - 1));
        const float t = lod - static_cast<float>(low);
        const auto a = bilinear(low, direction);
        if (t == 0.f || high == low) return a;
        const auto b = bilinear(high, direction);
        return {a[0] + (b[0]-a[0])*t, a[1] + (b[1]-a[1])*t, a[2] + (b[2]-a[2])*t};
    }
};

inline float radical_inverse(std::uint32_t bits) noexcept {
    bits = (bits << 16u) | (bits >> 16u);
    bits = ((bits & 0x55555555u) << 1u) | ((bits & 0xAAAAAAAAu) >> 1u);
    bits = ((bits & 0x33333333u) << 2u) | ((bits & 0xCCCCCCCCu) >> 2u);
    bits = ((bits & 0x0F0F0F0Fu) << 4u) | ((bits & 0xF0F0F0F0u) >> 4u);
    bits = ((bits & 0x00FF00FFu) << 8u) | ((bits & 0xFF00FF00u) >> 8u);
    return static_cast<float>(bits) * 2.3283064365386963e-10f;
}

// One output level of six faces, faces in parallel. roughness < 0 selects the cosine
// (irradiance) convolution. Filtered importance sampling (Krivanek/Colbert, Karis'
// +1 bias) reads the source mip matching each sample's solid angle, so a few hundred
// samples converge without fireflies from small bright texels.
inline void convolve_level(const Pyramid& source, unsigned size, float roughness, std::uint8_t* destination) {
    const unsigned count = roughness < 0.f ? irradiance_samples : ggx_samples;
    const float alpha = roughness * roughness, alpha2 = alpha * alpha;
    const float source_texel = 4.f * pi / (6.f * static_cast<float>(source.sizes[0]) * source.sizes[0]);
    const auto face_job = [&](unsigned face) {
        for (unsigned y = 0; y < size; ++y)
            for (unsigned x = 0; x < size; ++x) {
                const auto normal = face_direction(face,2.f*(x+.5f)/size-1.f,2.f*(y+.5f)/size-1.f);
                Direction color{};
                float weight = 0.f;
                if (roughness == 0.f) {
                    // A mirror lobe is the authored texel itself at this resolution.
                    color = source.trilinear(std::log2(std::max(1.f, static_cast<float>(source.sizes[0]) / size)), normal);
                    weight = 1.f;
                } else {
                    const Basis basis(normal);
                    for (unsigned sample = 0; sample < count; ++sample) {
                        const float u = (static_cast<float>(sample) + .5f) / static_cast<float>(count);
                        const float v = radical_inverse(sample);
                        const float phi = 2.f * pi * v;
                        Direction light;
                        float pdf, contribution;
                        if (roughness < 0.f) {
                            const float r = std::sqrt(u);
                            light = basis.world({r*std::cos(phi), r*std::sin(phi), std::sqrt(1.f-u)});
                            pdf = std::max(dot(light, normal), 1.e-4f) / pi;
                            contribution = 1.f;
                        } else {
                            // Importance-sampled GGX halfway vector with V = N.
                            const float z = std::sqrt((1.f-u)/(1.f+(alpha2-1.f)*u));
                            const float xy = std::sqrt(std::max(0.f,1.f-z*z));
                            const auto half = basis.world({xy*std::cos(phi), xy*std::sin(phi), z});
                            const float twice_ndoth = 2.f*dot(normal,half);
                            for (unsigned axis = 0; axis < 3; ++axis) light[axis] = twice_ndoth*half[axis]-normal[axis];
                            contribution = dot(normal,light);
                            if (contribution <= 0.f) continue;
                            const float d = z*z*(alpha2-1.f)+1.f;
                            pdf = alpha2 / (pi * d * d) * .25f; // D(h) NdotH / (4 VdotH), V = N.
                        }
                        const float sample_angle = 1.f / (static_cast<float>(count) * std::max(pdf, 1.e-6f));
                        const float lod = .5f * std::log2(sample_angle / source_texel) + 1.f;
                        const auto radiance = source.trilinear(lod, light);
                        for (unsigned channel = 0; channel < 3; ++channel)
                            color[channel] += radiance[channel]*contribution;
                        weight += contribution;
                    }
                }
                auto* texel = reinterpret_cast<std::uint16_t*>(destination +
                    (static_cast<std::size_t>(face)*size*size+static_cast<std::size_t>(y)*size+x)*ModernEnvironment::texel_bytes);
                for (unsigned channel = 0; channel < 3; ++channel)
                    texel[channel] = to_half(weight > 0.f ? color[channel]/weight : 0.f);
                texel[3] = to_half(1.f);
            }
    };
    std::array<std::thread, 5> workers;
    for (unsigned face = 1; face < 6; ++face) workers[face-1] = std::thread(face_job, face);
    face_job(0);
    for (auto& worker : workers) worker.join();
}
} // namespace modern_environment_detail

// Scene owns caching by authored texture identity and both derived GPU images.
// No authored bytes/metadata are modified; lower authored mips are not renamed
// as IBL. Exactly one existing decode precedes linear-sRGB base-level sampling.
inline ModernEnvironment prepare_modern_environment(const assets::GpuImage& authored) {
    if (authored.face_count != 6 || authored.width == 0 || authored.height != authored.width ||
        authored.texels.empty() || authored.levels.empty())
        throw std::runtime_error("modern environment requires a nonempty square six-face authored cube");
    const assets::Image decoded = assets::decode_gpu_image(authored);
    using namespace modern_environment_detail;
    static const auto srgb_to_linear = [] {
        std::array<float,256> values{};
        for (unsigned i = 0; i < values.size(); ++i) {
            const float s = static_cast<float>(i)/255.f;
            values[i] = s <= .04045f ? s/12.92f : std::pow((s+.055f)/1.055f,2.4f);
        }
        return values;
    }();
    std::vector<Direction> linear(decoded.rgba.size()/4);
    for (std::size_t pixel = 0; pixel < linear.size(); ++pixel)
        for (unsigned channel = 0; channel < 3; ++channel)
            linear[pixel][channel] = srgb_to_linear[decoded.rgba[pixel*4+channel]];
    const Pyramid source(std::move(linear), decoded.width);

    // Sharpest level at the authored face size (never below minimum_base), power of two.
    unsigned base = minimum_base;
    while (base < std::min(decoded.width, maximum_base)) base *= 2;
    unsigned levels = 1;
    for (unsigned size = base; size > smallest_mip; size /= 2) ++levels;

    ModernEnvironment result;
    constexpr auto texel = ModernEnvironment::texel_bytes;
    result.irradiance.width = result.irradiance.height = irradiance_size;
    result.irradiance.face_count = 6;
    result.irradiance.rgba.resize(static_cast<std::size_t>(irradiance_size)*irradiance_size*texel*6);
    convolve_level(source, irradiance_size, -1.f, result.irradiance.rgba.data());
    result.prefiltered.width = result.prefiltered.height = base;
    result.prefiltered.face_count = 6;
    result.prefiltered.rgba.resize(static_cast<std::size_t>(base)*base*texel*6);
    std::size_t mip_bytes = 0;
    for (unsigned level = 1, size = base / 2; level < levels; ++level, size /= 2) {
        result.prefiltered.mip_levels.push_back({size,size,mip_bytes});
        mip_bytes += static_cast<std::size_t>(size)*size*texel*6;
    }
    result.prefiltered.mip_rgba.resize(mip_bytes);
    convolve_level(source, base, 0.f, result.prefiltered.rgba.data());
    for (unsigned level = 1; level < levels; ++level) {
        const auto& mip = result.prefiltered.mip_levels[level-1];
        convolve_level(source, mip.width, static_cast<float>(level) / static_cast<float>(levels-1),
                       result.prefiltered.mip_rgba.data()+mip.offset);
    }
    return result;
}
} // namespace c4::rendering::quality
