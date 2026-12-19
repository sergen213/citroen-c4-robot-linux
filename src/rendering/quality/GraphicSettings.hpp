#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string_view>
#include <string>
#include <vector>

namespace c4::rendering::quality {

enum class Preset : std::uint8_t { Original, Enhanced, Ultra, Custom };
enum class RendererBackend : std::uint8_t { OpenGL, Vulkan };
struct ProfileDefaults {
    RendererBackend backend;
    std::uint32_t rt_effects;
};
enum class TextureFiltering : std::uint8_t { Original, Trilinear, Anisotropic };
enum class Denoising : std::uint8_t { Off, Standard, High };
enum class PostAA : std::uint8_t { Off, Fxaa };
enum class ShadowQuality : std::uint8_t { Off, Low, High };
// Neutral keeps Original colours for every on-screen value and only rolls off
// highlights above it; Reinhard/ACES are filmic curves applied in linear light.
enum class ToneMapping : std::uint8_t { Reinhard, Aces, Neutral };

// Optional native approximation, never recovered original physical metadata.
struct ModernMaterialOverride {
    std::string material_name;
    float metallic{}, roughness{1.f};
    std::optional<float> reflectivity;
};

inline constexpr bool valid_rt_resolution_scale(unsigned percent) noexcept {
    return percent == 50 || percent == 75 || percent == 100;
}
// Optional members are explicit user overrides, not capability promises.
struct GraphicSettings {
    Preset preset{Preset::Original};
    bool backend_override{};
    std::optional<TextureFiltering> texture_filtering;
    std::optional<Denoising> denoising;
    std::optional<unsigned> samples;
    std::optional<PostAA> post_aa;
    std::optional<bool> ssao;
    std::optional<ShadowQuality> shadows;
    std::optional<bool> pbr, internal_hdr, bloom;
    std::optional<float> exposure_ev;
    std::optional<ToneMapping> tone_mapping;
    std::optional<unsigned> sharpen; // Contrast-adaptive sharpening percent, 0..100; 0 is off.
    std::optional<bool> depth_of_field; // Far-field auto-focus depth of field; off in every preset.
    // Temporal anti-aliasing from per-object motion vectors; render_scale (percent,
    // 50..100) renders below the output size and lets TAA upsample; motion_blur
    // smears along the same motion vectors (off in every preset).
    std::optional<bool> taa, motion_blur;
    std::optional<unsigned> render_scale;
    // Presentation-only particle enhancements; the simulation never reads them.
    std::optional<bool> soft_particles, particle_glow, particle_smoothing;
    // Presentation-only water and sky enhancements derived from authored textures.
    std::optional<bool> enhanced_water, atmosphere, hdr_sky;
    // Presentation-only sun shadow enhancements (vehicle casters, PCSS filtering).
    std::optional<bool> vehicle_shadows, soft_shadows;
    // Ray tracing cost controls: trace at 50/75/100 % resolution (edge-aware upsampled
    // into the denoiser) and spend 1..8 rays per pixel across the enabled effects.
    std::optional<unsigned> rt_resolution_scale, rt_ray_budget;
    // Enhanced material shading (requires PBR): Fresnel paint/glass reflections and
    // specular anti-aliasing of sun highlights.
    std::optional<bool> fresnel_reflections, specular_aa, environment_reflections;
    std::vector<ModernMaterialOverride> material_overrides;
};

// Backends populate these only after both resource creation and shader/pass
// integration succeed. Extension presence alone is insufficient.
struct GraphicsCapabilities {
    unsigned sample_count_mask{1}; // OR of sample counts: 1 | 2 | 4 | 8.
    bool fxaa{}, ssao{}, pbr{}, internal_hdr{}, bloom{};
    unsigned max_shadow_cascades{}, max_shadow_size{};
    bool hdr_display_output{}; // Actual negotiated surface; not internal HDR.
    bool trilinear{};
    float max_anisotropy{1.f};
    bool temporal_denoise{}, high_quality_denoise{};
    bool sharpen{}, depth_of_field{};
    bool taa{}, motion_blur{}; // Velocity output and the temporal resolve pass exist.
};

enum Fallback : std::uint32_t {
    SamplesUnavailable = 1u << 0, FxaaUnavailable = 1u << 1,
    SsaoUnavailable = 1u << 2, ShadowsUnavailable = 1u << 3,
    PbrUnavailable = 1u << 4, HdrUnavailable = 1u << 5,
    BloomUnavailable = 1u << 6, TextureFilteringUnavailable = 1u << 7,
    DenoisingUnavailable = 1u << 8,
    ParticleGlowUnavailable = 1u << 14, SharpenUnavailable = 1u << 9,
    DepthOfFieldUnavailable = 1u << 10, TaaUnavailable = 1u << 11,
    RenderScaleUnavailable = 1u << 12, MotionBlurUnavailable = 1u << 13,
    HdrSkyUnavailable = 1u << 15,
    VehicleShadowsUnavailable = 1u << 20
};
struct ResolvedGraphics {
    Preset requested_preset{Preset::Original}, effective_preset{Preset::Original};
    unsigned samples{1};
    PostAA post_aa{PostAA::Off};
    TextureFiltering texture_filtering{TextureFiltering::Original};
    float anisotropy{1.f};
    Denoising denoising{Denoising::Off};
    unsigned denoise_passes{};
    bool ssao{}, pbr{}, internal_hdr{}, bloom{}, hdr_display_output{};
    ShadowQuality shadows{ShadowQuality::Off};
    unsigned ssao_samples{}, shadow_cascades{}, shadow_size{};
    float exposure_ev{}, bloom_strength{}, ssao_radius{}, ssao_bias{};
    ToneMapping tone_mapping{ToneMapping::Reinhard};
    float sharpen{}; // CAS sharpness [0,1]; 0 runs no pass.
    bool depth_of_field{};
    float dof_radius{}; // Maximum blur disc radius in pixels at 1080 lines; scaled by height.
    // taa: jittered raster + temporal resolve. render_scale: rendered fraction of the
    // output size per axis (1 = native; below 1 TAA upsamples). motion_blur: velocity blur.
    bool taa{}, motion_blur{};
    float render_scale{1.f};
    // soft_particles: depth-faded sprite edges over particle_softness world units.
    // particle_glow: bright (additive) sprites scaled by particle_glow_gain in internal HDR.
    // particle_smoothing: sprites follow frame interpolation between source ticks.
    bool soft_particles{}, particle_glow{}, particle_smoothing{};
    float particle_softness{}, particle_glow_gain{1.f};
    // enhanced_water: fresnel sky reflection, authored-DuDv ripple normals and sun glint
    //   (RT reflections replace the sky term when active).
    // atmosphere: aerial perspective toward the authored sky horizon colour.
    // hdr_sky: authored sky highlights expanded above 1.0 in internal HDR.
    bool enhanced_water{}, atmosphere{}, hdr_sky{};
    // vehicle_shadows: car/robot/ghost cast a sun shadow from one tight map of
    // vehicle_shadow_size while authored STQ shadow textures light the world.
    // soft_shadows: PCSS filtering of raster sun shadows; soft_shadow_light is the
    // light's angular tangent (0 = the original four-tap PCF).
    bool vehicle_shadows{}, soft_shadows{};
    // rt_resolution_scale: percent of the output resolution rays are traced at.
    // rt_ray_budget: rays per pixel; 0 keeps the preset rule (Ultra with all three
    // effects: 2 reflection, 4 shadow, 2 GI; otherwise one ray per effect).
    unsigned rt_resolution_scale{100}, rt_ray_budget{};
    unsigned vehicle_shadow_size{};
    float soft_shadow_light{};
    // fresnel_reflections: authored cube reflections (car paint, glass, mirrors) use a
    //   view-dependent clear-coat Fresnel weight in raster and RT reflections.
    // specular_aa: sun highlights widen GGX roughness by normal variance (no sparkle).
    // environment_reflections: metals and glossy surfaces without an authored cube reflect
    //   the world's authored environment cube (sky IBL) instead of losing their diffuse.
    // All three need PBR and resolve false without it.
    bool fresnel_reflections{}, specular_aa{}, environment_reflections{};
    std::uint32_t fallbacks{};
    bool enhanced() const noexcept { return effective_preset != Preset::Original; }
};

// std140 vec4 schema shared by GL/Vulkan, no bool packing or implicit padding.
// effects: FXAA, SSAO sample count, PBR, internal HDR.
// post: exposure multiplier (2^EV), bloom strength, tone map (0 Reinhard/1 ACES/2 Neutral), SSAO radius.
// sampling: inverse width, inverse height, SSAO bias, shadow cascade count.
// display: CAS sharpness (0 off), depth of field (0/1), DOF radius in pixels, unused.
// environment: enhanced water (0/1), atmosphere density per unit (0 off), HDR sky gain (0 off),
//   RT reflections replace the water sky term (0/1). Filled by apply_environment_uniforms.
// horizon/zenith: linear authored sky colours; w = atmosphere maximum opacity / height falloff.
struct alignas(16) QualityUniforms {
    std::array<float, 4> effects{}, post{}, sampling{}, display{};
    std::array<float, 4> environment{}, horizon{}, zenith{};
    // temporal: per-frame TAA jitter in UV (xy), history reset (z), render/output
    // scale (w); written by the Vulkan post passes, zero from quality_uniforms().
    std::array<float, 4> temporal{};
};
static_assert(sizeof(QualityUniforms) == 128);

std::optional<ProfileDefaults> profile_defaults(Preset) noexcept;
// Requested label is capability-independent; the preset remains the quality base.
Preset requested_profile(const GraphicSettings&) noexcept;
ResolvedGraphics resolve_graphics(const GraphicSettings&, const GraphicsCapabilities&);
// Runtime diagnostics/display copies use the actual backend and enabled RT mask.
// Keep the resolved quality base separately for shaders and resource tuning.
Preset effective_profile(const ResolvedGraphics&, RendererBackend actual_backend,
                         std::uint32_t actual_rt_effects) noexcept;
QualityUniforms quality_uniforms(const ResolvedGraphics&, unsigned width, unsigned height);
std::string_view preset_name(Preset) noexcept;
std::string_view post_aa_name(PostAA) noexcept;
std::string_view shadow_quality_name(ShadowQuality) noexcept;
std::string_view tone_mapping_name(ToneMapping) noexcept;
std::string_view texture_filtering_name(TextureFiltering) noexcept;
std::string_view denoising_name(Denoising) noexcept;

} // namespace c4::rendering::quality
