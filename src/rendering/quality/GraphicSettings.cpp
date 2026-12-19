#include "GraphicSettings.hpp"

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <stdexcept>

namespace c4::rendering::quality {

std::optional<ProfileDefaults> profile_defaults(Preset preset) noexcept {
    switch (preset) {
    case Preset::Original: return ProfileDefaults{RendererBackend::OpenGL, 0};
    case Preset::Enhanced: return ProfileDefaults{RendererBackend::Vulkan, 0};
    case Preset::Ultra: return ProfileDefaults{RendererBackend::Vulkan, 7};
    case Preset::Custom: return std::nullopt;
    }
    return std::nullopt;
}

Preset requested_profile(const GraphicSettings& settings) noexcept {
    if (settings.backend_override || settings.texture_filtering || settings.denoising || settings.samples ||
        settings.post_aa || settings.ssao || settings.shadows || settings.pbr ||
        settings.internal_hdr || settings.bloom || settings.exposure_ev || settings.tone_mapping ||
        settings.sharpen || settings.depth_of_field || settings.soft_particles ||
        settings.particle_glow || settings.particle_smoothing || settings.enhanced_water ||
        settings.atmosphere || settings.hdr_sky || settings.vehicle_shadows || settings.soft_shadows ||
        settings.rt_resolution_scale || settings.rt_ray_budget || settings.fresnel_reflections ||
        settings.specular_aa || settings.environment_reflections || settings.taa || settings.motion_blur ||
        settings.render_scale ||
        !settings.material_overrides.empty())
        return Preset::Custom;
    return settings.preset;
}

Preset effective_profile(const ResolvedGraphics& graphics, RendererBackend actual_backend,
                         std::uint32_t actual_rt_effects) noexcept {
    const auto defaults = profile_defaults(graphics.effective_preset);
    if (graphics.fallbacks != 0 || !defaults || defaults->backend != actual_backend ||
        defaults->rt_effects != actual_rt_effects)
        return Preset::Custom;
    return graphics.effective_preset;
}

ResolvedGraphics resolve_graphics(const GraphicSettings& settings, const GraphicsCapabilities& caps) {
    if (static_cast<unsigned>(settings.preset) > static_cast<unsigned>(Preset::Custom))
        throw std::invalid_argument("invalid graphics preset");
    if (settings.samples && *settings.samples != 1 && *settings.samples != 2 &&
        *settings.samples != 4 && *settings.samples != 8)
        throw std::invalid_argument("graphics samples must be 1, 2, 4 or 8");
    if (settings.post_aa && static_cast<unsigned>(*settings.post_aa) > static_cast<unsigned>(PostAA::Fxaa))
        throw std::invalid_argument("invalid graphics post AA");
    if (settings.shadows && static_cast<unsigned>(*settings.shadows) > static_cast<unsigned>(ShadowQuality::High))
        throw std::invalid_argument("invalid graphics shadow quality");
    if (settings.tone_mapping && static_cast<unsigned>(*settings.tone_mapping) > static_cast<unsigned>(ToneMapping::Neutral))
        throw std::invalid_argument("invalid graphics tone mapping");
    if (settings.texture_filtering && static_cast<unsigned>(*settings.texture_filtering) >
        static_cast<unsigned>(TextureFiltering::Anisotropic))
        throw std::invalid_argument("invalid graphics texture filtering");
    if (settings.denoising && static_cast<unsigned>(*settings.denoising) >
        static_cast<unsigned>(Denoising::High))
        throw std::invalid_argument("invalid graphics denoising");
    if (settings.sharpen && *settings.sharpen > 100)
        throw std::invalid_argument("graphics sharpening must be within [0, 100] percent");
    if (settings.render_scale && (*settings.render_scale < 50 || *settings.render_scale > 100))
        throw std::invalid_argument("graphics render scale must be within [50, 100] percent");
    if (settings.rt_resolution_scale && !valid_rt_resolution_scale(*settings.rt_resolution_scale))
        throw std::invalid_argument("ray-tracing resolution scale must be 50, 75 or 100 percent");
    if (settings.rt_ray_budget && (*settings.rt_ray_budget < 1 || *settings.rt_ray_budget > 8))
        throw std::invalid_argument("ray-tracing ray budget must be within [1, 8] rays per pixel");
    if (!std::isfinite(caps.max_anisotropy))
        throw std::invalid_argument("graphics maximum anisotropy must be finite");
    if (settings.exposure_ev && (!std::isfinite(*settings.exposure_ev) ||
        *settings.exposure_ev < -10.f || *settings.exposure_ev > 10.f))
        throw std::invalid_argument("graphics exposure EV must be finite and within [-10, 10]");
    for (const auto& material : settings.material_overrides) {
        const auto valid = [](float value) { return std::isfinite(value) && value >= 0.f && value <= 1.f; };
        if (material.material_name.empty() || !valid(material.metallic) || !valid(material.roughness) ||
            (material.reflectivity && !valid(*material.reflectivity)))
            throw std::invalid_argument("native material overrides require an exact name and finite scalars within [0, 1]");
    }

    ResolvedGraphics result;
    result.requested_preset = settings.preset;
    result.effective_preset = requested_profile(settings);
    if (settings.preset == Preset::Enhanced || settings.preset == Preset::Ultra) {
        result.samples = settings.preset == Preset::Ultra ? 8 : 4;
        result.post_aa = PostAA::Fxaa;
        result.ssao = result.pbr = result.internal_hdr = result.bloom = true;
        result.shadows = settings.preset == Preset::Ultra ? ShadowQuality::High : ShadowQuality::Low;
        result.tone_mapping = ToneMapping::Neutral;
        result.texture_filtering = TextureFiltering::Anisotropic;
        result.sharpen = .4f;
    }
    // TAA replaces MSAA/FXAA in the modern presets where the renderer has motion
    // vectors; a reduced render scale needs TAA to upsample. Only an explicit
    // request reports a fallback, so presets stay clean on renderers without TAA.
    const bool temporal_preset = settings.preset == Preset::Enhanced || settings.preset == Preset::Ultra;
    const unsigned requested_scale = settings.render_scale.value_or(100);
    result.taa = settings.taa.value_or(temporal_preset || requested_scale < 100);
    if (result.taa && !caps.taa) {
        result.taa = false;
        if (settings.taa.value_or(false) || requested_scale < 100) result.fallbacks |= TaaUnavailable;
    }
    if (result.taa) {
        result.samples = 1;
        result.post_aa = PostAA::Off;
    }
    if (requested_scale < 100) {
        if (result.taa) result.render_scale = static_cast<float>(requested_scale) / 100.f;
        else result.fallbacks |= RenderScaleUnavailable;
    }
    result.motion_blur = settings.motion_blur.value_or(false);
    if (result.motion_blur && !caps.motion_blur) {
        result.motion_blur = false;
        result.fallbacks |= MotionBlurUnavailable;
    }
    if (settings.preset == Preset::Ultra)
        result.denoising = Denoising::High;
    else if (settings.preset == Preset::Custom && caps.temporal_denoise)
        result.denoising = Denoising::Standard;

    const unsigned requested_samples = settings.samples.value_or(result.samples);
    result.samples = 1;
    for (const unsigned count : {2u, 4u, 8u})
        if (count <= requested_samples && (caps.sample_count_mask & count)) result.samples = count;
    if (result.samples != requested_samples) result.fallbacks |= SamplesUnavailable;

    const auto requested_filtering = settings.texture_filtering.value_or(result.texture_filtering);
    result.texture_filtering = requested_filtering;
    if (requested_filtering == TextureFiltering::Anisotropic) {
        const float requested_anisotropy = settings.preset == Preset::Ultra ? 8.f : 4.f;
        if (caps.trilinear && caps.max_anisotropy > 1.f)
            result.anisotropy = std::min(requested_anisotropy, caps.max_anisotropy);
        else
            result.texture_filtering = caps.trilinear ? TextureFiltering::Trilinear : TextureFiltering::Original;
        if (result.anisotropy != requested_anisotropy)
            result.fallbacks |= TextureFilteringUnavailable;
    } else if (requested_filtering == TextureFiltering::Trilinear && !caps.trilinear) {
        result.texture_filtering = TextureFiltering::Original;
        result.fallbacks |= TextureFilteringUnavailable;
    }

    const auto requested_denoising = settings.denoising.value_or(result.denoising);
    result.denoising = requested_denoising;
    if (requested_denoising != Denoising::Off && !caps.temporal_denoise)
        result.denoising = Denoising::Off;
    else if (requested_denoising == Denoising::High && !caps.high_quality_denoise)
        result.denoising = Denoising::Standard;
    if (result.denoising != requested_denoising)
        result.fallbacks |= DenoisingUnavailable;
    result.denoise_passes = result.denoising == Denoising::High ? 3u :
        result.denoising == Denoising::Standard ? 1u : 0u;

    result.post_aa = settings.post_aa.value_or(result.post_aa);
    if (result.post_aa == PostAA::Fxaa && !caps.fxaa) {
        result.post_aa = PostAA::Off;
        result.fallbacks |= FxaaUnavailable;
    }
    result.ssao = settings.ssao.value_or(result.ssao);
    if (result.ssao && !caps.ssao) {
        result.ssao = false;
        result.fallbacks |= SsaoUnavailable;
    }
    if (result.ssao) {
        result.ssao_samples = settings.preset == Preset::Ultra ? 32 : 16;
        // Enhanced-only tuning: 16 source units is ~1/5 of the measured
        // 76.56-unit car width (work/reports/physics/original-engine-probes.json:87-104).
        result.ssao_radius = 16.f;
        result.ssao_bias = .025f;
    }

    result.shadows = settings.shadows.value_or(result.shadows);
    if (result.shadows != ShadowQuality::Off) {
        const bool requested_high = result.shadows == ShadowQuality::High;
        if (caps.max_shadow_cascades < 1 || caps.max_shadow_size < 256) {
            result.shadows = ShadowQuality::Off;
            result.fallbacks |= ShadowsUnavailable;
        } else {
            if (requested_high && (caps.max_shadow_cascades < 4 || caps.max_shadow_size < 2048)) {
                result.shadows = ShadowQuality::Low;
                result.fallbacks |= ShadowsUnavailable;
            }
            const unsigned cascades = result.shadows == ShadowQuality::High ? 4 : 2;
            const unsigned size = result.shadows == ShadowQuality::High ? 2048 : 1024;
            result.shadow_cascades = std::min(cascades, caps.max_shadow_cascades);
            result.shadow_size = std::min(size, caps.max_shadow_size);
            if (result.shadow_cascades != cascades || result.shadow_size != size)
                result.fallbacks |= ShadowsUnavailable;
        }
    }

    result.pbr = settings.pbr.value_or(result.pbr);
    if (result.pbr && !caps.pbr) {
        result.pbr = false;
        result.fallbacks |= PbrUnavailable;
    }
    const bool hdr_dependency = (settings.exposure_ev && *settings.exposure_ev != 0.f) ||
                                settings.bloom.value_or(false) || settings.tone_mapping.has_value();
    result.internal_hdr = settings.internal_hdr.value_or(result.internal_hdr || hdr_dependency);
    if ((result.internal_hdr && !caps.internal_hdr) || (hdr_dependency && !result.internal_hdr)) {
        result.internal_hdr = false;
        result.fallbacks |= HdrUnavailable;
    }
    result.bloom = settings.bloom.value_or(result.bloom);
    if (result.bloom && (!caps.bloom || !result.internal_hdr)) {
        result.bloom = false;
        result.fallbacks |= BloomUnavailable;
    }
    result.bloom_strength = result.bloom ? .08f : 0.f;
    result.exposure_ev = result.internal_hdr ? settings.exposure_ev.value_or(result.exposure_ev) : 0.f;
    result.tone_mapping = result.internal_hdr ? settings.tone_mapping.value_or(result.tone_mapping) : ToneMapping::Reinhard;
    result.hdr_display_output = caps.hdr_display_output;
    if (settings.sharpen) result.sharpen = static_cast<float>(*settings.sharpen) / 100.f;
    if (result.sharpen > 0.f && !caps.sharpen) {
        result.sharpen = 0.f;
        result.fallbacks |= SharpenUnavailable;
    }
    result.depth_of_field = settings.depth_of_field.value_or(false);
    if (result.depth_of_field && !caps.depth_of_field) {
        result.depth_of_field = false;
        result.fallbacks |= DepthOfFieldUnavailable;
    }
    result.dof_radius = result.depth_of_field ? 8.f : 0.f;
    result.rt_resolution_scale = settings.rt_resolution_scale.value_or(100);
    result.rt_ray_budget = settings.rt_ray_budget.value_or(0);

    const bool modern = settings.preset == Preset::Enhanced || settings.preset == Preset::Ultra;
    result.soft_particles = settings.soft_particles.value_or(modern);
    // 12 source units: under half the smallest dust sprite (32) and ~1/6 car width.
    result.particle_softness = result.soft_particles ? 12.f : 0.f;
    result.particle_glow = settings.particle_glow.value_or(modern);
    if (result.particle_glow && !result.internal_hdr) {
        result.particle_glow = false;
        result.fallbacks |= ParticleGlowUnavailable;
    }
    result.particle_glow_gain = result.particle_glow ? 3.f : 1.f;
    result.particle_smoothing = settings.particle_smoothing.value_or(modern);
    result.enhanced_water = settings.enhanced_water.value_or(modern);
    result.atmosphere = settings.atmosphere.value_or(modern);
    result.hdr_sky = settings.hdr_sky.value_or(modern);
    if (result.hdr_sky && !result.internal_hdr) {
        result.hdr_sky = false;
        if (settings.hdr_sky) result.fallbacks |= HdrSkyUnavailable;
    }
    // Vehicle shadows render into the raster shadow pipeline as one cascade.
    result.vehicle_shadows = settings.vehicle_shadows.value_or(modern);
    if (result.vehicle_shadows && (caps.max_shadow_cascades < 1 || caps.max_shadow_size < 1024)) {
        result.vehicle_shadows = false;
        if (settings.vehicle_shadows) result.fallbacks |= VehicleShadowsUnavailable;
    }
    result.vehicle_shadow_size = result.vehicle_shadows ? std::min(2048u, caps.max_shadow_size) : 0u;
    result.soft_shadows = settings.soft_shadows.value_or(modern);
    // An overcast sun disc: tan 1/32, about 1.8 degrees (clear sky 0.53).
    result.soft_shadow_light = result.soft_shadows ? 0.03125f : 0.f;
    // Material refinements live inside the PBR shading path; without it they are inert.
    result.fresnel_reflections = result.pbr && settings.fresnel_reflections.value_or(modern);
    result.specular_aa = result.pbr && settings.specular_aa.value_or(modern);
    result.environment_reflections = result.pbr && settings.environment_reflections.value_or(modern);
    return result;
}

QualityUniforms quality_uniforms(const ResolvedGraphics& graphics, unsigned width, unsigned height) {
    if (width == 0 || height == 0)
        throw std::invalid_argument("graphics uniform dimensions must be nonzero");
    QualityUniforms result;
    result.effects = {graphics.post_aa == PostAA::Fxaa ? 1.f : 0.f,
                      static_cast<float>(graphics.ssao_samples), graphics.pbr ? 1.f : 0.f,
                      graphics.internal_hdr ? 1.f : 0.f};
    result.post = {std::exp2(graphics.exposure_ev), graphics.bloom_strength,
                   static_cast<float>(graphics.tone_mapping), graphics.ssao_radius};
    result.sampling = {1.f / static_cast<float>(width), 1.f / static_cast<float>(height),
                       graphics.ssao_bias, static_cast<float>(graphics.shadow_cascades)};
    result.display = {graphics.sharpen, graphics.depth_of_field ? 1.f : 0.f,
                      graphics.dof_radius * static_cast<float>(height) / 1080.f, 0.f};
    return result;
}

std::string_view preset_name(Preset preset) noexcept {
    switch (preset) {
    case Preset::Original: return "original";
    case Preset::Enhanced: return "enhanced";
    case Preset::Ultra: return "ultra";
    case Preset::Custom: return "custom";
    }
    return "unknown";
}

std::string_view post_aa_name(PostAA aa) noexcept {
    switch (aa) {
    case PostAA::Off: return "off";
    case PostAA::Fxaa: return "fxaa";
    }
    return "unknown";
}

std::string_view shadow_quality_name(ShadowQuality quality) noexcept {
    switch (quality) {
    case ShadowQuality::Off: return "off";
    case ShadowQuality::Low: return "low";
    case ShadowQuality::High: return "high";
    }
    return "unknown";
}

std::string_view tone_mapping_name(ToneMapping tone) noexcept {
    switch (tone) {
    case ToneMapping::Reinhard: return "reinhard";
    case ToneMapping::Aces: return "aces";
    case ToneMapping::Neutral: return "neutral";
    }
    return "unknown";
}

std::string_view texture_filtering_name(TextureFiltering filtering) noexcept {
    switch (filtering) {
    case TextureFiltering::Original: return "original";
    case TextureFiltering::Trilinear: return "trilinear";
    case TextureFiltering::Anisotropic: return "anisotropic";
    }
    return "unknown";
}

std::string_view denoising_name(Denoising denoising) noexcept {
    switch (denoising) {
    case Denoising::Off: return "off";
    case Denoising::Standard: return "standard";
    case Denoising::High: return "high";
    }
    return "unknown";
}

} // namespace c4::rendering::quality
