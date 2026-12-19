#ifndef C4_QUALITY_SHADOW_SOFT_GLSL
#define C4_QUALITY_SHADOW_SOFT_GLSL

// Enhanced "soft shadows": percentage-closer soft shadows for the raster sun
// map. A blocker search estimates the caster-receiver distance; the filter
// width grows with it, so contact stays sharp and far casters blur like the
// real sun disc. GLSL 120 compatible (GL); Vulkan uses the array variant.
// Requires quality_shadow.glsl first.

// Penumbra width in texels per unit of sampled [0,1] depth: the light's
// angular size times the depth range over the world texel. Both cascade bias
// terms come from that texel (constantBias = 0.5 * texel / zRange).
float c4_soft_texels_per_depth(float tanAngle, float constantBias) {
    return tanAngle / max(2.0 * constantBias, 1.0e-9);
}

// Golden-angle spiral disc, rotated per pixel (interleaved gradient noise).
vec2 c4_soft_tap(int i, float rotation) {
    float r = sqrt((float(i) + 0.5) / 16.0);
    float a = float(i) * 2.3999632 + rotation;
    return r * vec2(cos(a), sin(a));
}
float c4_soft_rotation(vec2 pixel) {
    return 6.2831853 * fract(52.9829189 * fract(dot(pixel, vec2(0.06711056, 0.00583715))));
}
// Receiver slope (tan) bounded for the per-tap plane bias.
float c4_soft_slope(float normalDotLight) {
    float cosine = clamp(normalDotLight, 0.1, 1.0);
    return min(sqrt(max(1.0 - cosine * cosine, 0.0)) / cosine, 3.0);
}

float c4_quality_shadow_pcss(sampler2D atlas, vec4 lightClip, vec4 atlasTile,
                             vec2 atlasTexel, vec2 clipDepthScaleBias,
                             float normalDotLight, float constantBias, float slopeBias,
                             float tanAngle, vec2 pixel) {
    if (lightClip.w <= 0.0 || atlasTexel.x <= 0.0 || atlasTexel.y <= 0.0) return 1.0;
    vec3 projected = lightClip.xyz / lightClip.w;
    vec2 localUv = projected.xy * 0.5 + 0.5;
    float depth = projected.z * clipDepthScaleBias.x + clipDepthScaleBias.y;
    if (localUv.x < 0.0 || localUv.x > 1.0 || localUv.y < 0.0 || localUv.y > 1.0
        || depth < 0.0 || depth > 1.0) return 1.0;
    vec2 tileMin = min(atlasTile.xy, atlasTile.xy + atlasTile.zw) + atlasTexel * 0.5;
    vec2 tileMax = max(atlasTile.xy, atlasTile.xy + atlasTile.zw) - atlasTexel * 0.5;
    if (tileMin.x > tileMax.x || tileMin.y > tileMax.y) return 1.0;
    float reference = c4_quality_shadow_reference(depth, normalDotLight, constantBias, slopeBias);
    vec2 uv = atlasTile.xy + localUv * atlasTile.zw;
    float rotation = c4_soft_rotation(pixel);
    float texelDepth = 2.0 * constantBias;
    float slope = c4_soft_slope(normalDotLight);
    const float searchTexels = 12.0;
    float blockers = 0.0, blockerDepth = 0.0;
    for (int i = 0; i < 16; ++i) {
        vec2 offset = c4_soft_tap(i, rotation) * searchTexels;
        float sampled = C4_QUALITY_TEXTURE(atlas, clamp(uv + offset * atlasTexel, tileMin, tileMax)).r;
        if (sampled < reference - texelDepth * length(offset) * slope) {
            blockers += 1.0;
            blockerDepth += sampled;
        }
    }
    if (blockers == 0.0) return 1.0;
    blockerDepth /= blockers;
    float penumbra = clamp((reference - blockerDepth) * c4_soft_texels_per_depth(tanAngle, constantBias),
                           1.0, 24.0);
    float lit = 0.0;
    for (int i = 0; i < 16; ++i) {
        vec2 offset = c4_soft_tap(i, rotation + 1.3) * penumbra;
        float sampled = C4_QUALITY_TEXTURE(atlas, clamp(uv + offset * atlasTexel, tileMin, tileMax)).r;
        lit += step(reference - texelDepth * length(offset) * slope, sampled);
    }
    return lit / 16.0;
}

#ifdef C4_QUALITY_SHADOW_ARRAY
float c4_quality_shadow_array_pcss(sampler2DArray shadowMaps, vec4 lightClip,
                                   float layer, vec2 texel, float normalDotLight,
                                   float constantBias, float slopeBias,
                                   float tanAngle, vec2 pixel) {
    if (lightClip.w <= 0.0 || texel.x <= 0.0 || texel.y <= 0.0
        || texel.x > 1.0 || texel.y > 1.0 || layer < 0.0) return 1.0;
    vec3 projected = lightClip.xyz / lightClip.w;
    vec2 uv = vec2(projected.x, -projected.y) * 0.5 + 0.5;
    float depth = projected.z * 0.5 + 0.5;
    if (uv.x < 0.0 || uv.x > 1.0 || uv.y < 0.0 || uv.y > 1.0
        || depth < 0.0 || depth > 1.0) return 1.0;
    float reference = c4_quality_shadow_reference(depth, normalDotLight, constantBias, slopeBias);
    vec2 lowest = texel * 0.5, highest = vec2(1.0) - texel * 0.5;
    float rotation = c4_soft_rotation(pixel);
    float texelDepth = 2.0 * constantBias;
    float slope = c4_soft_slope(normalDotLight);
    const float searchTexels = 12.0;
    float blockers = 0.0, blockerDepth = 0.0;
    for (int i = 0; i < 16; ++i) {
        vec2 offset = c4_soft_tap(i, rotation) * searchTexels;
        float sampled = texture(shadowMaps, vec3(clamp(uv + offset * texel, lowest, highest), layer)).r;
        if (sampled < reference - texelDepth * length(offset) * slope) {
            blockers += 1.0;
            blockerDepth += sampled;
        }
    }
    if (blockers == 0.0) return 1.0;
    blockerDepth /= blockers;
    float penumbra = clamp((reference - blockerDepth) * c4_soft_texels_per_depth(tanAngle, constantBias),
                           1.0, 24.0);
    float lit = 0.0;
    for (int i = 0; i < 16; ++i) {
        vec2 offset = c4_soft_tap(i, rotation + 1.3) * penumbra;
        float sampled = texture(shadowMaps, vec3(clamp(uv + offset * texel, lowest, highest), layer)).r;
        lit += step(reference - texelDepth * length(offset) * slope, sampled);
    }
    return lit / 16.0;
}
#endif

#endif
