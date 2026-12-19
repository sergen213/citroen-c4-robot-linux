#pragma once

// Optional Enhanced water/atmosphere/HDR sky for the OpenGL material program.
// Shares quality_environment.glsl with Vulkan raster.frag. All uniforms are zero
// whenever the quality helper is absent or Original, leaving the source result intact.

#include "rendering/opengl/quality_material.hpp"
#include "rendering/quality/Atmosphere.hpp"

#include <string>

namespace c4 {
namespace {

inline std::string environment_material_glsl() {
    static constexpr char adapter[] = R"C4QE(
uniform vec4 qeEnvironment, qeHorizon, qeZenith;
uniform vec3 qeSunColor;
uniform bool qeSky;
// Called last on the final material result; requires quality_material_glsl().
vec4 c4_apply_environment(vec4 result, vec3 world, bool water, vec2 waterA, vec2 waterB) {
    bool linearTarget = qmEnhanced && qmHdr;
    if (qeSky) {
        if (qeEnvironment.z > 0.0 && linearTarget)
            result.rgb = c4_env_hdr_sky(result.rgb, qeEnvironment.z);
        return result;
    }
    if (!qmViewKnown || (qeEnvironment.y <= 0.0 && !(water && qeEnvironment.x > 0.0))) return result;
    vec3 horizon = qeEnvironment.z > 0.0 ? c4_env_hdr_sky(qeHorizon.rgb, qeEnvironment.z) : qeHorizon.rgb;
    vec3 color = linearTarget ? result.rgb : c4_quality_srgb_to_linear(clamp(result.rgb, 0.0, 1.0));
    if (water && qeEnvironment.x > 0.0) {
        vec3 toEye = qmViewPosition - world;
        vec3 normal = c4_env_water_normal(waterA, waterB, length(toEye));
        vec3 zenith = qeEnvironment.z > 0.0 ? c4_env_hdr_sky(qeZenith.rgb, qeEnvironment.z) : qeZenith.rgb;
        float fresnel;
        color = c4_env_water(color, normal, toEye, -qmSunDirection,
            qeSunColor * c4_material_visibility(world, 1.0), horizon, zenith, true, fresnel);
    }
    if (qeEnvironment.y > 0.0)
        color = mix(color, horizon, c4_env_haze_amount(qmViewPosition, world,
            qeEnvironment.y, qeZenith.w, qeHorizon.w));
    result.rgb = linearTarget ? color : clamp(c4_env_linear_to_srgb(color), 0.0, 1.0);
    return result;
}
)C4QE";
    std::string source{rendering::quality::environment_shader};
    source.append(adapter, sizeof(adapter) - 1);
    return source;
}

struct EnvironmentMaterialUniforms {
    GLint environment, horizon, zenith, sun_color, sky;

    EnvironmentMaterialUniforms(InspectionGL& gl, GLuint program) {
        const auto location = [&](const char* name) { return gl.glGetUniformLocation(program, name); };
        environment = location("qeEnvironment"); horizon = location("qeHorizon");
        zenith = location("qeZenith"); sun_color = location("qeSunColor"); sky = location("qeSky");
    }
    // After QualityMaterialUniforms::bind_frame, which fixes the frame sun.
    void bind_frame(UniformCache& u, const rendering::quality::OpenGLQuality* helper,
                    const QualityMaterialUniforms& quality, const rendering::RenderScene* scene, bool sky_pass) {
        rendering::quality::QualityUniforms values;
        if (helper && scene && scene->sky)
            rendering::quality::apply_environment_uniforms(values, helper->resolved(), scene->sky->colours, false);
        u.vec4(environment, values.environment.data());
        u.vec4(horizon, values.horizon.data());
        u.vec4(zenith, values.zenith.data());
        // Source SUN_LIGHT RGB is 128/255 of full; the glint uses full intensity.
        std::array<float, 3> sun{};
        if (quality.source_light_known)
            for (unsigned i = 0; i < 3; ++i) sun[i] = quality.frame_sun_color[i] * 2.0f;
        u.vec3(sun_color, sun.data());
        u.integer(sky, sky_pass);
    }
};

} // namespace
} // namespace c4
