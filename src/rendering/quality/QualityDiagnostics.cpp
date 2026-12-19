#include "QualityDiagnostics.hpp"

#include <cmath>
#include <iomanip>
#include <initializer_list>
#include <limits>
#include <locale>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace c4::rendering::quality {

std::string capabilities_json(const GraphicsCapabilities& caps) {
    if (!std::isfinite(caps.max_anisotropy))
        throw std::invalid_argument("graphics capability diagnostic float members must be finite");

    std::ostringstream json;
    json.imbue(std::locale::classic());
    json << std::boolalpha << std::setprecision(std::numeric_limits<float>::max_digits10)
         << "{\"sample_counts\":[1";
    for (const unsigned count : {2u, 4u, 8u})
        if (caps.sample_count_mask & count) json << ',' << count;
    json << "],\"fxaa\":" << caps.fxaa
         << ",\"ssao\":" << caps.ssao
         << ",\"pbr\":" << caps.pbr
         << ",\"internal_hdr\":" << caps.internal_hdr
         << ",\"bloom\":" << caps.bloom
         << ",\"max_shadow_cascades\":" << caps.max_shadow_cascades
         << ",\"max_shadow_size\":" << caps.max_shadow_size
         << ",\"hdr_display_output\":" << caps.hdr_display_output
         << ",\"trilinear\":" << caps.trilinear
         << ",\"max_anisotropy\":" << caps.max_anisotropy
         << ",\"temporal_denoise\":" << caps.temporal_denoise
         << ",\"high_quality_denoise\":" << caps.high_quality_denoise
         << ",\"sharpen\":" << caps.sharpen
         << ",\"depth_of_field\":" << caps.depth_of_field
         << ",\"taa\":" << caps.taa
         << ",\"motion_blur\":" << caps.motion_blur << '}';
    return std::move(json).str();
}

std::string resolved_graphics_json(const ResolvedGraphics& graphics) {
    if (!std::isfinite(graphics.ssao_radius) || !std::isfinite(graphics.ssao_bias) ||
        !std::isfinite(graphics.exposure_ev) || !std::isfinite(graphics.bloom_strength) ||
        !std::isfinite(graphics.anisotropy) || !std::isfinite(graphics.sharpen) ||
        !std::isfinite(graphics.dof_radius) || !std::isfinite(graphics.particle_softness) ||
        !std::isfinite(graphics.particle_glow_gain))
        throw std::invalid_argument("graphics diagnostic float members must be finite");

    std::ostringstream json;
    json.imbue(std::locale::classic());
    json << std::boolalpha << std::setprecision(std::numeric_limits<float>::max_digits10)
         << "{\"requested_preset\":\"" << preset_name(graphics.requested_preset)
         << "\",\"effective_preset\":\"" << preset_name(graphics.effective_preset)
         << "\",\"samples\":" << graphics.samples
         << ",\"post_aa\":\"" << post_aa_name(graphics.post_aa)
         << "\",\"ssao\":" << graphics.ssao
         << ",\"ssao_samples\":" << graphics.ssao_samples
         << ",\"ssao_radius\":" << graphics.ssao_radius
         << ",\"ssao_bias\":" << graphics.ssao_bias
         << ",\"shadows\":\"" << shadow_quality_name(graphics.shadows)
         << "\",\"shadow_cascades\":" << graphics.shadow_cascades
         << ",\"shadow_size\":" << graphics.shadow_size
         << ",\"pbr\":" << graphics.pbr
         << ",\"internal_hdr\":" << graphics.internal_hdr
         << ",\"exposure_ev\":" << graphics.exposure_ev
         << ",\"bloom\":" << graphics.bloom
         << ",\"bloom_strength\":" << graphics.bloom_strength
         << ",\"tone_mapping\":\"" << tone_mapping_name(graphics.tone_mapping)
         << "\",\"hdr_display_output\":" << graphics.hdr_display_output
         << ",\"texture_filtering\":\"" << texture_filtering_name(graphics.texture_filtering)
         << "\",\"anisotropy\":" << graphics.anisotropy
         << ",\"denoising\":\"" << denoising_name(graphics.denoising)
         << "\",\"denoise_passes\":" << graphics.denoise_passes
         << ",\"sharpen\":" << graphics.sharpen
         << ",\"depth_of_field\":" << graphics.depth_of_field
         << ",\"dof_radius\":" << graphics.dof_radius
         << ",\"taa\":" << graphics.taa
         << ",\"render_scale\":" << graphics.render_scale
         << ",\"motion_blur\":" << graphics.motion_blur
         << ",\"soft_particles\":" << graphics.soft_particles
         << ",\"particle_softness\":" << graphics.particle_softness
         << ",\"particle_glow\":" << graphics.particle_glow
         << ",\"particle_glow_gain\":" << graphics.particle_glow_gain
         << ",\"particle_smoothing\":" << graphics.particle_smoothing
         << ",\"vehicle_shadows\":" << graphics.vehicle_shadows
         << ",\"vehicle_shadow_size\":" << graphics.vehicle_shadow_size
         << ",\"soft_shadows\":" << graphics.soft_shadows
         << ",\"soft_shadow_light\":" << graphics.soft_shadow_light
         << ",\"enhanced_water\":" << graphics.enhanced_water
         << ",\"atmosphere\":" << graphics.atmosphere
         << ",\"hdr_sky\":" << graphics.hdr_sky
         << ",\"fresnel_reflections\":" << graphics.fresnel_reflections
         << ",\"specular_aa\":" << graphics.specular_aa
         << ",\"environment_reflections\":" << graphics.environment_reflections
         << ",\"fallbacks\":" << graphics.fallbacks << '}';
    return std::move(json).str();
}

} // namespace c4::rendering::quality
