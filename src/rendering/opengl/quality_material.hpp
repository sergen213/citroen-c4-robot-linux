#pragma once

#include "core/render_scene.hpp"
#include "rendering/Material.hpp"
#include "rendering/SourceLighting.hpp"
#include "rendering/opengl/gl.hpp"
#include "rendering/opengl/environment_ibl.hpp"
#include "rendering/quality/OpenGLQuality.hpp"
#include "rendering/quality/ModernMaterial.hpp"
#include "rendering/quality/ShadowCascades.hpp"
#include "QualityShaders.hpp"
#include <algorithm>
#include <cmath>
#include <optional>
#include <span>
#include <string_view>

namespace c4 {
namespace {

using QualityMatrix = rendering::quality::OpenGLQuality::Matrix;

// The source shader world is (x,z,y); native mesh/model/world positions are Z-up.
// Only INPUT columns change: the output remains the same source view/light clip.
inline QualityMatrix quality_source_matrix_to_native(QualityMatrix source) {
    for (unsigned row = 0; row < 4; ++row) std::swap(source[4 + row], source[8 + row]);
    return source;
}
inline rendering::quality::ShadowCascades source_shadow_cascades_to_native(
    rendering::quality::ShadowCascades source) {
    for (unsigned i = 0; i < std::min(source.count, 4u); ++i)
        source.matrices[i] = quality_source_matrix_to_native(source.matrices[i]);
    return source;
}

inline QualityMatrix quality_matrix_multiply(const QualityMatrix& a, const QualityMatrix& b) {
    QualityMatrix result{};
    for (unsigned column = 0; column < 4; ++column)
        for (unsigned row = 0; row < 4; ++row)
            for (unsigned k = 0; k < 4; ++k)
                result[column * 4 + row] += a[k * 4 + row] * b[column * 4 + k];
    return result;
}
inline std::optional<QualityMatrix> quality_matrix_inverse(const QualityMatrix& matrix) {
    double rows[4][8]{};
    for (unsigned row = 0; row < 4; ++row) {
        for (unsigned column = 0; column < 4; ++column) {
            const float value = matrix[column * 4 + row];
            if (!std::isfinite(value)) return std::nullopt;
            rows[row][column] = value;
        }
        rows[row][row + 4] = 1.0;
    }
    for (unsigned column = 0; column < 4; ++column) {
        unsigned pivot = column;
        for (unsigned row = column + 1; row < 4; ++row)
            if (std::abs(rows[row][column]) > std::abs(rows[pivot][column])) pivot = row;
        if (!std::isfinite(rows[pivot][column]) || rows[pivot][column] == 0.0) return std::nullopt;
        if (pivot != column)
            for (unsigned k = 0; k < 8; ++k) std::swap(rows[pivot][k], rows[column][k]);
        const double divisor = rows[column][column];
        for (unsigned k = 0; k < 8; ++k) rows[column][k] /= divisor;
        for (unsigned row = 0; row < 4; ++row) {
            if (row == column) continue;
            const double factor = rows[row][column];
            for (unsigned k = 0; k < 8; ++k) rows[row][k] -= factor * rows[column][k];
        }
    }
    QualityMatrix result{};
    for (unsigned row = 0; row < 4; ++row)
        for (unsigned column = 0; column < 4; ++column) {
            result[column * 4 + row] = static_cast<float>(rows[row][column + 4]);
            if (!std::isfinite(result[column * 4 + row])) return std::nullopt;
        }
    return result;
}

struct QualityCameraFrame {
    QualityMatrix projection{}, inverseProjection{}, inverseViewProjection{};
    std::array<float, 4> positiveDepthRow{};
    float nearDepth{}, farDepth{}, clipNear{}, clipFar{};
};
// Prefer the actual RH camera projection/clipping metadata. The fallback uses
// the source D3D positive-Z view, converted to the SSAO negative-Z convention.
// Infinite/invalid volumes cannot fit cascades and are explicitly rejected.
inline std::optional<QualityCameraFrame> quality_camera_frame(const rendering::FrameSnapshot& frame) {
    if (frame.camera.projection_known) {
        const auto& camera = frame.camera;
        if (!std::isfinite(camera.clip_near) || !std::isfinite(camera.clip_far)
            || camera.clip_near <= 0.0f || camera.clip_far <= camera.clip_near) return std::nullopt;
        for (unsigned i = 0; i < 16; ++i)
            if (!std::isfinite(camera.view[i]) || !std::isfinite(camera.projection[i])
                || !std::isfinite(camera.inverse_projection[i])) return std::nullopt;
        const auto inverseVP = quality_matrix_inverse(camera.view_projection);
        if (!inverseVP) return std::nullopt;
        QualityCameraFrame result;
        result.projection = camera.projection;
        result.inverseProjection = camera.inverse_projection;
        result.inverseViewProjection = *inverseVP;
        result.positiveDepthRow = {-camera.view[2], -camera.view[6], -camera.view[10], -camera.view[14]};
        result.nearDepth = camera.clip_near;
        result.farDepth = camera.clip_far;
        // Only classify the documented GL clip endpoints; never recover the
        // actual far distance by inverting a quantized perspective depth.
        result.clipNear = camera.projection[10] > 0.0f ? 1.0f : -1.0f;
        result.clipFar = -result.clipNear;
        return result;
    }
    if (!frame.visuals || !frame.visuals->view_inputs_known) return std::nullopt;
    QualityCameraFrame result;
    const auto nativeView = quality_source_matrix_to_native(frame.visuals->world_to_view);
    result.positiveDepthRow = {nativeView[2], nativeView[6], nativeView[10], nativeView[14]};
    const auto inverseView = quality_matrix_inverse(nativeView);
    const auto inverseVP = quality_matrix_inverse(frame.camera.view_projection);
    if (!inverseView || !inverseVP) return std::nullopt;
    result.projection = quality_matrix_multiply(frame.camera.view_projection, *inverseView);
    const auto inverseProjection = quality_matrix_inverse(result.projection);
    if (!inverseProjection) return std::nullopt;
    result.inverseProjection = *inverseProjection;
    result.inverseViewProjection = *inverseVP;
    const auto depth = [&](float clip) -> std::optional<float> {
        const double z = static_cast<double>((*inverseProjection)[10]) * clip + (*inverseProjection)[14];
        const double w = static_cast<double>((*inverseProjection)[11]) * clip + (*inverseProjection)[15];
        if (w == 0.0) return std::nullopt;
        const float distance = static_cast<float>(z / w);
        if (!std::isfinite(distance) || distance <= 0.0f) return std::nullopt;
        return distance;
    };
    const auto minus = depth(-1.0f), plus = depth(1.0f);
    if (!minus || !plus || *minus == *plus) return std::nullopt;
    result.nearDepth = std::min(*minus, *plus);
    result.farDepth = std::max(*minus, *plus);
    result.clipNear = *minus < *plus ? -1.0f : 1.0f;
    result.clipFar = -result.clipNear;
    // P_RH = P_LH * flipZ; inverse(P_RH) = flipZ * inverse(P_LH).
    for (unsigned row = 0; row < 4; ++row) result.projection[8 + row] *= -1.0f;
    for (unsigned column = 0; column < 4; ++column) result.inverseProjection[column * 4 + 2] *= -1.0f;
    return result;
}

inline std::string quality_material_glsl() {
    static constexpr char adapter[] = R"C4QM(
// Native world to SSAO view space (GL Enhanced writes the rasterized view normal
// to COLOR1 for SSAO; only bound while the scene's normal output is enabled).
uniform mat4 qmViewNormal;
vec4 c4_quality_view_normal(vec3 worldNormal) {
    vec3 n = mat3(qmViewNormal) * worldNormal;
    float lengthSquared = dot(n, n);
    return lengthSquared > 1.0e-20 ? vec4(n * inversesqrt(lengthSquared) * 0.5 + 0.5, 1.0) : vec4(0.5, 0.5, 0.5, 1.0);
}
uniform bool qmEnhanced, qmHdr, qmPbr, qmNormal, qmDirectKnown, qmViewKnown;
uniform bool qmNormalAlphaMask;
uniform vec3 qmViewPosition, qmSunDirection;
uniform float qmMetallic, qmRoughness, qmReflectivity;
uniform bool qmFresnel, qmSpecularAA; // Enhanced material refinements (PBR only).
// Enhanced environment reflections: world IBL cube (RGBA16F GGX chain, unit 7);
// qmEnvironmentLevels is its highest mip, 0 when this draw does not use it.
uniform samplerCube qmEnvironment;
uniform float qmEnvironmentLevels;
// Enhanced Fresnel clear coat: the draw's own authored cube, GGX-prefiltered (unit 8);
// qmCoatLevels is its highest mip, 0 to keep the authored sharp cube.
uniform samplerCube qmCoatEnvironment;
uniform float qmCoatLevels;
vec4 c4_quality_cube_lod(samplerCube cube, vec3 direction, float lod) {
#ifdef GL_ARB_shader_texture_lod
    return textureCubeLod(cube, direction, lod);
#else
    return textureCube(cube, direction, lod); // Bias fallback without the extension.
#endif
}
uniform sampler2D qmShadowAtlas;
uniform int qmCascadeCount;
uniform mat4 qmLight0, qmLight1, qmLight2, qmLight3;
uniform vec4 qmTile0, qmTile1, qmTile2, qmTile3, qmSplits, qmViewDepthRow;
uniform vec2 qmAtlasTexel, qmShadowBias0, qmShadowBias1, qmShadowBias2, qmShadowBias3;
uniform float qmSoftShadow;

float c4_material_visibility(vec3 world, float normalDotLight) {
    float depth = dot(qmViewDepthRow, vec4(world, 1.0));
    int cascade = c4_quality_shadow_cascade(depth, qmSplits, qmCascadeCount);
    vec4 position = vec4(world, 1.0);
    if (qmSoftShadow > 0.0) {
        if (cascade == 0) return c4_quality_shadow_pcss(qmShadowAtlas, qmLight0 * position, qmTile0,
            qmAtlasTexel, vec2(0.5, 0.5), normalDotLight, qmShadowBias0.x, qmShadowBias0.y,
            qmSoftShadow, gl_FragCoord.xy);
        if (cascade == 1) return c4_quality_shadow_pcss(qmShadowAtlas, qmLight1 * position, qmTile1,
            qmAtlasTexel, vec2(0.5, 0.5), normalDotLight, qmShadowBias1.x, qmShadowBias1.y,
            qmSoftShadow, gl_FragCoord.xy);
        if (cascade == 2) return c4_quality_shadow_pcss(qmShadowAtlas, qmLight2 * position, qmTile2,
            qmAtlasTexel, vec2(0.5, 0.5), normalDotLight, qmShadowBias2.x, qmShadowBias2.y,
            qmSoftShadow, gl_FragCoord.xy);
        if (cascade == 3) return c4_quality_shadow_pcss(qmShadowAtlas, qmLight3 * position, qmTile3,
            qmAtlasTexel, vec2(0.5, 0.5), normalDotLight, qmShadowBias3.x, qmShadowBias3.y,
            qmSoftShadow, gl_FragCoord.xy);
        return 1.0;
    }
    if (cascade == 0) return c4_quality_shadow_pcf(qmShadowAtlas, qmLight0 * position,
        qmTile0, qmAtlasTexel, vec2(0.5, 0.5), normalDotLight, qmShadowBias0.x, qmShadowBias0.y);
    if (cascade == 1) return c4_quality_shadow_pcf(qmShadowAtlas, qmLight1 * position,
        qmTile1, qmAtlasTexel, vec2(0.5, 0.5), normalDotLight, qmShadowBias1.x, qmShadowBias1.y);
    if (cascade == 2) return c4_quality_shadow_pcf(qmShadowAtlas, qmLight2 * position,
        qmTile2, qmAtlasTexel, vec2(0.5, 0.5), normalDotLight, qmShadowBias2.x, qmShadowBias2.y);
    if (cascade == 3) return c4_quality_shadow_pcf(qmShadowAtlas, qmLight3 * position,
        qmTile3, qmAtlasTexel, vec2(0.5, 0.5), normalDotLight, qmShadowBias3.x, qmShadowBias3.y);
    return 1.0;
}
float c4_material_linear_to_srgb_channel(float value) {
    value = max(value, 0.0);
    return value <= 0.0031308 ? value * 12.92 : 1.055 * pow(value, 1.0 / 2.4) - 0.055;
}
vec3 c4_material_linear_to_srgb(vec3 value) {
    return vec3(c4_material_linear_to_srgb_channel(value.r),
                c4_material_linear_to_srgb_channel(value.g),
                c4_material_linear_to_srgb_channel(value.b));
}
// sourceDirectSrgb is the ORIGINAL full result minus the SUN-excluded result,
// including actual lightmap/cube factors. SUN ambient and ALL other lights stay
// in the residual. An unknown decomposition bypasses BOTH lighting changes.
vec4 c4_apply_quality(vec4 result, vec4 normalSample,
                      vec3 nativeWorldPosition, vec3 nativeWorldNormal,
                      vec3 tangentView, vec3 tangentSun, vec3 sourceDirectSrgb,
                      vec3 nativeResidualSrgb, vec3 albedoSrgb, float fog) {
    if (!qmEnhanced) return result;
    vec3 normal = qmNormal ? normalSample.rgb * 2.0 - vec3(1.0) : nativeWorldNormal;
    vec3 view = qmNormal ? tangentView : qmViewPosition - nativeWorldPosition;
    vec3 light = qmNormal ? tangentSun : -qmSunDirection;
    // Derivatives stay outside the PBR branch (quad-uniform control flow).
    vec3 normalDx = dFdx(normal), normalDy = dFdy(normal);
    float nl = max(dot(c4_pbr_unit(normal), c4_pbr_unit(light)), 0.0);
    float visibility = qmDirectKnown && qmViewKnown
        ? c4_material_visibility(nativeWorldPosition, nl) : 1.0;
    if (qmPbr && qmDirectKnown && qmViewKnown) {
        float mask = qmNormalAlphaMask ? normalSample.a : 1.0;
        // Preserve authored ambient/emissive/lightmap/non-SUN terms. The caller
        // may change only the existing cube RGB mix; no fabricated IBL is added.
        vec3 indirect = c4_quality_srgb_to_linear(max(nativeResidualSrgb, vec3(0.0)));
        float roughness = qmSpecularAA ? c4_quality_specular_aa(qmRoughness, normalDx, normalDy,
            qmNormal ? length(normal) : 1.0) : qmRoughness;
        vec3 direct = c4_quality_source_sun_metallic(
            sourceDirectSrgb, result.rgb - sourceDirectSrgb,
            qmMetallic, roughness, mask, normal, view, light);
        if (qmEnvironmentLevels > 0.0 && qmReflectivity > 0.0) {
            // Glossy (authored highlight) surfaces add the world environment at their
            // roughness; the authored residual (emissive, ambient art) stays.
            vec3 n = c4_pbr_unit(nativeWorldNormal);
            vec3 v = c4_pbr_unit(qmViewPosition - nativeWorldPosition);
            vec3 reflected = c4_quality_cube_lod(qmEnvironment, reflect(-v, n).xzy,
                qmRoughness * qmEnvironmentLevels).rgb;
            indirect += fog * c4_quality_environment_specular(
                albedoSrgb, qmMetallic, qmRoughness, dot(n, v), reflected);
        }
        result.rgb = indirect + direct * visibility;
        if (!qmHdr) result.rgb = clamp(c4_material_linear_to_srgb(result.rgb), 0.0, 1.0);
    } else {
        if (qmDirectKnown) result.rgb += sourceDirectSrgb * (visibility - 1.0);
        if (qmHdr) result.rgb = c4_quality_srgb_to_linear(max(result.rgb, vec3(0.0)));
    }
    return result; // Source alpha/OVERLAY comparison stays in the caller.
}
)C4QM";
    std::string source;
    source.reserve(sizeof(rendering::quality::pbr_shader) + sizeof(rendering::quality::shadow_shader)
                   + sizeof(adapter) - 3);
    source.append(rendering::quality::pbr_shader, sizeof(rendering::quality::pbr_shader) - 1);
    source.append(rendering::quality::shadow_shader, sizeof(rendering::quality::shadow_shader) - 1);
    source.append(adapter, sizeof(adapter) - 1);
    return source;
}

struct QualityMaterialUniforms {
    GLint enhanced, hdr, pbr, normal, direct_known, view_known, alpha_mask;
    GLint metallic, roughness, reflectivity, view_position, sun_direction;
    GLint shadow_atlas, cascade_count, splits, view_depth_row, atlas_texel, soft_shadow;
    GLint fresnel, specular_aa, view_normal, environment_map, environment_levels;
    // World IBL cube for Enhanced environment reflections, set by the material program.
    GLuint world_environment{};
    float world_environment_levels{};
    bool environment_reflections{};
    // Prefiltered authored cubes for the Enhanced Fresnel coat, set by the material program.
    GLint coat_map{}, coat_levels{};
    const GlEnvironmentLibrary* environments{};
    bool fresnel_coat{};
    GLuint bound_coat{};
    InspectionGL* gl_functions{}; // From bind_frame; bind_material has no GL handle.
    std::array<GLint, 4> light{}, tile{}, shadow_bias{};
    std::array<float, 3> frame_sun_color{}, frame_sun_direction{};
    bool pbr_enabled{};
    bool source_light_known{};
    bool pbr_active{};

    QualityMaterialUniforms(InspectionGL& gl, GLuint program) {
        const auto location = [&](const char* name) { return gl.glGetUniformLocation(program, name); };
        enhanced = location("qmEnhanced"); hdr = location("qmHdr"); pbr = location("qmPbr");
        normal = location("qmNormal"); direct_known = location("qmDirectKnown");
        view_known = location("qmViewKnown"); alpha_mask = location("qmNormalAlphaMask");
        metallic = location("qmMetallic"); roughness = location("qmRoughness");
        reflectivity = location("qmReflectivity");
        view_position = location("qmViewPosition"); sun_direction = location("qmSunDirection");
        shadow_atlas = location("qmShadowAtlas"); cascade_count = location("qmCascadeCount");
        splits = location("qmSplits"); view_depth_row = location("qmViewDepthRow");
        atlas_texel = location("qmAtlasTexel"); soft_shadow = location("qmSoftShadow");
        fresnel = location("qmFresnel"); specular_aa = location("qmSpecularAA");
        environment_map = location("qmEnvironment"); environment_levels = location("qmEnvironmentLevels");
        coat_map = location("qmCoatEnvironment"); coat_levels = location("qmCoatLevels");
        view_normal = location("qmViewNormal");
        constexpr const char* lights[]{"qmLight0", "qmLight1", "qmLight2", "qmLight3"};
        constexpr const char* tiles[]{"qmTile0", "qmTile1", "qmTile2", "qmTile3"};
        constexpr const char* biases[]{"qmShadowBias0", "qmShadowBias1", "qmShadowBias2", "qmShadowBias3"};
        for (unsigned i = 0; i < 4; ++i) {
            light[i] = location(lights[i]); tile[i] = location(tiles[i]);
            shadow_bias[i] = location(biases[i]);
        }
    }
    // Cascades here and in draw_shadows MUST use the same NATIVE world basis.
    void bind_frame(InspectionGL& gl, UniformCache& u, const rendering::quality::OpenGLQuality* helper,
                    const rendering::quality::ShadowCascades* cascades,
                    const rendering::NativeGameVisualState& visuals,
                    const std::array<float, 4>* nativePositiveDepthRow = nullptr,
                    const QualityMatrix* viewFromWorld = nullptr) {
        const auto* settings = helper ? &helper->resolved() : nullptr;
        const bool active = settings && settings->enhanced();
        if (viewFromWorld) u.mat4(view_normal, viewFromWorld->data());
        pbr_enabled = active && settings->pbr;
        pbr_active = false;
        u.integer(enhanced, active); u.integer(hdr, active && settings->internal_hdr);
        u.integer(fresnel, pbr_enabled && settings->fresnel_reflections);
        u.integer(specular_aa, pbr_enabled && settings->specular_aa);
        environment_reflections = pbr_enabled && settings->environment_reflections && world_environment;
        u.scalar(environment_levels, 0.0f);
        // Always unit 7 (outside the material's cached units 0..5 and the shadow atlas 6):
        // a samplerCube left on unit 0 would clash with baseImage and fail every draw.
        u.integer(environment_map, 7);
        u.integer(coat_map, 8); // Same sampler-type rule as unit 7.
        u.scalar(coat_levels, 0.0f);
        fresnel_coat = pbr_enabled && settings->fresnel_reflections && environments;
        gl_functions = &gl;
        bound_coat = 0;
        if (environment_reflections) {
            GLint previousActive{}; glGetIntegerv(GL_ACTIVE_TEXTURE, &previousActive);
            gl.glActiveTexture(GL_TEXTURE7); glBindTexture(GL_TEXTURE_CUBE_MAP, world_environment);
            gl.glActiveTexture(static_cast<GLenum>(previousActive));
        }
        u.integer(view_known, visuals.view_inputs_known);
        const std::array<float, 3> eye{visuals.view_position[0], visuals.view_position[2], visuals.view_position[1]};
        const std::array<float, 3> sun{visuals.sun_direction[0], visuals.sun_direction[2], visuals.sun_direction[1]};
        frame_sun_direction = sun;
        for (unsigned i = 0; i < 3; ++i) frame_sun_color[i] = visuals.sun_color[i];
        source_light_known = visuals.view_inputs_known;
        double directionLength = 0.0;
        for (unsigned i = 0; i < 3; ++i) {
            source_light_known = source_light_known && std::isfinite(sun[i]) && std::isfinite(eye[i])
                && std::isfinite(visuals.sun_color[i]) && visuals.sun_color[i] >= 0.0f;
            directionLength += static_cast<double>(sun[i]) * sun[i];
        }
        source_light_known = source_light_known && directionLength > 0.0;
        u.vec3(view_position, eye.data()); u.vec3(sun_direction, sun.data());
        const auto view = quality_source_matrix_to_native(visuals.world_to_view);
        const std::array<float, 4> depthRow{view[2], view[6], view[10], view[14]};
        u.vec4(view_depth_row, nativePositiveDepthRow ? nativePositiveDepthRow->data() : depthRow.data());
        unsigned count = 0;
        if (active && visuals.view_inputs_known && cascades && helper->shadow_texture()
            && helper->capabilities().max_shadow_size
            && (settings->shadows != rendering::quality::ShadowQuality::Off || settings->vehicle_shadows))
            count = std::min({cascades->count,
                std::max(settings->shadow_cascades, settings->vehicle_shadows ? 1u : 0u), 4u});
        u.integer(cascade_count, static_cast<GLint>(count));
        if (!count) return;
        u.scalar(soft_shadow, settings->soft_shadow_light);
        u.vec4(splits, cascades->split_depths.data());
        const float texel = 1.0f / (2.0f * static_cast<float>(helper->capabilities().max_shadow_size));
        const std::array<float, 2> texels{texel, texel};
        u.vec2(atlas_texel, texels.data());
        for (unsigned i = 0; i < count; ++i) {
            u.mat4(light[i], cascades->matrices[i].data());
            u.vec2(shadow_bias[i], cascades->depth_bias[i].data());
            const auto atlasTile = helper->shadow_tile(i);
            u.vec4(tile[i], atlasTile.data());
        }
        GLint previousActive{}; glGetIntegerv(GL_ACTIVE_TEXTURE, &previousActive);
        // Source material samplers occupy units 0..5, including water/lightmap.
        gl.glActiveTexture(GL_TEXTURE6); glBindTexture(GL_TEXTURE_2D, helper->shadow_texture());
        u.integer(shadow_atlas, 6); gl.glActiveTexture(static_cast<GLenum>(previousActive));
    }
    void bind_material(UniformCache& u, const rendering::NativeMaterialState& material,
                       bool normalTechnique, bool sourceDirectKnown,
                       const rendering::SourceLightingUniforms* selectedFixed = nullptr,
                       std::string_view material_name = {},
                       std::span<const rendering::quality::ModernMaterialOverride> overrides = {},
                       bool sourceComplete = true) {
        constexpr unsigned specularRgb = 7u << 6;
        const bool fixed = !normalTechnique && selectedFixed;
        const auto& sourceSpecular = fixed ? selectedFixed->specular : material.specular;
        const float sourcePower = fixed ? selectedFixed->material_params[0] : material.power;
        static constexpr std::array<float, 3> neutralTint{1.0f, 1.0f, 1.0f};
        const float* sourceTint = fixed ? selectedFixed->diffuse.data() : neutralTint.data();
        const auto modern = pbr_enabled ? [&] {
            if (!fixed) return rendering::quality::modern_material_data(material, material_name, overrides);
            // Project only the selected draw coefficients; the named MATERIAL
            // may differ from the actual MDL palette/factory material.
            rendering::NativeMaterialState selected;
            selected.technique = rendering::material_requires_tangent(material.technique)
                ? rendering::MaterialTechnique::FixedFunction : material.technique;
            selected.specular = sourceSpecular;
            selected.power = sourcePower;
            selected.power_known = selectedFixed->status[0] != 0;
            selected.color_known_mask = selected.power_known ? specularRgb : 0;
            selected.texture_factor = material.texture_factor;
            selected.texture_factor_known = material.texture_factor_known;
            selected.skills[8] = material.skills[8];
            selected.skills_known_mask = material.skills_known_mask & (1u << 8);
            return rendering::quality::modern_material_data(selected, material_name, overrides);
        }() : std::array<float, 4>{0.0f, 1.0f, 0.0f, 0.0f};
        const rendering::SourceLight* selectedSun = nullptr;
        if (fixed) {
            const unsigned slotPlusOne = selectedFixed->options[3];
            if (slotPlusOne && slotPlusOne <= std::min(selectedFixed->status[1], 8u))
                selectedSun = &selectedFixed->lights[slotPlusOne - 1];
        }
        std::array<float, 3> selectedSunDirection{};
        const float* sourceSunColor = frame_sun_color.data();
        const float* sourceSunDirection = frame_sun_direction.data();
        if (selectedSun) {
            selectedSunDirection = {selectedSun->direction_type[0], selectedSun->direction_type[2],
                                    selectedSun->direction_type[1]};
            sourceSunColor = selectedSun->diffuse.data();
            sourceSunDirection = selectedSunDirection.data();
        }
        // SUN identity is authored provenance, NOT a directional-type heuristic.
        // The caller subtracts its SUN-excluded result, preserving other lights.
        const bool direct = sourceDirectKnown && (!fixed || (selectedFixed->status[0]
            && selectedFixed->controls[0] && selectedSun && selectedSun->cone_enabled[2] > 0.5f));
        // Fixed draws use the ACTUAL selected D3D palette/factory payload,
        // never coefficients from a differently selected named MATERIAL.
        bool known = fixed ? selectedFixed->status[0] != 0
            : material.power_known && (material.color_known_mask & specularRgb) == specularRgb;
        known = known && std::isfinite(sourcePower) && sourcePower >= 0.0f;
        for (unsigned i = 0; i < 3; ++i)
            known = known && std::isfinite(sourceSpecular[i]);
        bool lightKnown = true;
        double sunLength = 0.0;
        for (unsigned i = 0; i < 3; ++i) {
            lightKnown = lightKnown && std::isfinite(sourceTint[i])
                && std::isfinite(sourceSunColor[i]) && sourceSunColor[i] >= 0.0f
                && std::isfinite(sourceSunDirection[i]);
            sunLength += static_cast<double>(sourceSunDirection[i]) * sourceSunDirection[i];
        }
        lightKnown = lightKnown && sunLength > 0.0;
        pbr_active = pbr_enabled && sourceComplete && source_light_known && lightKnown && direct
            && (known || modern[3] == 2.0f);
        u.integer(pbr, pbr_active);
        u.integer(normal, normalTechnique); u.integer(direct_known, direct);
        using T = rendering::MaterialTechnique;
        u.integer(alpha_mask, normalTechnique
            && (material.technique == T::NormalTileSpec || material.technique == T::NormalTSpecShadow));
        u.scalar(metallic, modern[0]); u.scalar(roughness, modern[1]);
        u.scalar(reflectivity, modern[2]);
        u.vec3(sun_direction, sourceSunDirection);
        u.scalar(environment_levels, pbr_active && environment_reflections &&
            !rendering::material_uses_cube(material.technique) ? world_environment_levels : 0.0f);
        const GlEnvironmentCube* coat = pbr_active && fresnel_coat &&
            rendering::material_uses_cube(material.technique) && material.material_skins[0]
            ? environments->find(*material.material_skins[0]) : nullptr;
        if (coat && coat->prefiltered != bound_coat) {
            GLint previousActive{}; glGetIntegerv(GL_ACTIVE_TEXTURE, &previousActive);
            gl_functions->glActiveTexture(GL_TEXTURE8); glBindTexture(GL_TEXTURE_CUBE_MAP, coat->prefiltered);
            gl_functions->glActiveTexture(static_cast<GLenum>(previousActive));
            bound_coat = coat->prefiltered;
        }
        u.scalar(coat_levels, coat ? coat->max_level : 0.0f);
    }
};

} // namespace
} // namespace c4
