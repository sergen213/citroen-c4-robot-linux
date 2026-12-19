#ifndef C4_QUALITY_ENVIRONMENT_GLSL
#define C4_QUALITY_ENVIRONMENT_GLSL

// Optional native Enhanced water, aerial perspective and HDR sky. Never original
// D3D state: every input is either an authored texture sample or the authored sky
// strip colours measured at load (rendering/quality/Atmosphere.cpp). Requires
// quality_pbr.glsl. Native world space is Z-up; all colours here are linear.
// GLSL 1.20 and 4.50 compatible: math only, callers sample their own textures.

float c4_env_srgb_channel(float value) {
    value = max(value, 0.0);
    return value <= 0.0031308 ? value * 12.92 : 1.055 * pow(value, 1.0 / 2.4) - 0.055;
}

vec3 c4_env_linear_to_srgb(vec3 value) {
    return vec3(c4_env_srgb_channel(value.r), c4_env_srgb_channel(value.g),
                c4_env_srgb_channel(value.b));
}

// Authored sky radiance seen along a direction: horizon band to up-face colour.
// Below the horizon a reflected ray meets the far shore haze, i.e. the horizon.
vec3 c4_env_sky(vec3 direction, vec3 horizon, vec3 zenith) {
    return mix(horizon, zenith, sqrt(clamp(direction.z, 0.0, 1.0)));
}

// Schlick with water F0 = 0.02.
float c4_env_fresnel(float cosine) {
    float m = 1.0 - clamp(cosine, 0.0, 1.0);
    float m2 = m * m;
    return 0.02 + 0.98 * m2 * m2 * m;
}

// Two authored DuDv/normal samples (unsigned RG around 0.5) at different scales and
// scroll directions. Ripples flatten with distance so the far sea does not sparkle.
vec3 c4_env_water_normal(vec2 sampleA, vec2 sampleB, float distanceToEye) {
    vec2 slope = ((sampleA - 0.5) + (sampleB - 0.5)) * (0.6 / (1.0 + distanceToEye / 20000.0));
    return c4_pbr_unit(vec3(slope, 1.0));
}

// Second ripple layer coordinates from the source-animated bump coordinates.
vec2 c4_env_water_detail_uv(vec2 bumpUV) {
    return vec2(0.8 * bumpUV.x - 0.6 * bumpUV.y, 0.6 * bumpUV.x + 0.8 * bumpUV.y) * 1.9
        + vec2(0.37, 0.61);
}

// baseLinear: the source water result. skyReflection false leaves the reflection to
// ray tracing, which blends its traced radiance by the returned fresnel.
vec3 c4_env_water(vec3 baseLinear, vec3 normal, vec3 toEye, vec3 toSun, vec3 sunLinear,
                  vec3 horizon, vec3 zenith, bool skyReflection, out float fresnel) {
    vec3 v = c4_pbr_unit(toEye);
    vec3 l = c4_pbr_unit(toSun);
    fresnel = c4_env_fresnel(max(dot(normal, v), 1.0e-3));
    vec3 h = c4_pbr_unit(v + l);
    // Normalized Blinn-Phong n=512 sun glint, (n+8)/(8 pi).
    float glint = pow(max(dot(normal, h), 0.0), 512.0) * 20.7
        * c4_env_fresnel(max(dot(v, h), 0.0)) * max(dot(normal, l), 0.0);
    vec3 result = sunLinear * glint;
    if (!skyReflection) return result + baseLinear;
    // Without traced reflections, rays leaving just above the horizon would meet the
    // far shore, not the sky: fade them to the hazed water colour itself.
    vec3 r = reflect(-v, normal);
    vec3 shore = mix(baseLinear, horizon, 0.35);
    vec3 reflected = mix(shore, c4_env_sky(r, horizon, zenith), smoothstep(0.02, 0.25, r.z));
    return result + mix(baseLinear, reflected, fresnel);
}

// Aerial perspective: exponential extinction whose density decays with altitude
// above height 0, integrated along the eye-to-surface ray. Returns the haze weight.
float c4_env_haze_amount(vec3 eye, vec3 world, float density, float falloff, float maxOpacity) {
    float d = length(world - eye);
    float h0 = max(eye.z, 0.0);
    float h1 = max(world.z, 0.0);
    float dh = h1 - h0;
    float e0 = exp(-falloff * h0);
    float mean = abs(dh * falloff) > 1.0e-3 ? (e0 - exp(-falloff * h1)) / (falloff * dh) : e0;
    return maxOpacity * (1.0 - exp(-density * d * mean));
}

// HDR sky: expand the authored bright cloud range above 1.0 so tone mapping and
// bloom see real highlights; darker sky keeps its authored value.
vec3 c4_env_hdr_sky(vec3 linear, float gain) {
    float t = smoothstep(0.35, 1.0, dot(linear, vec3(0.2126, 0.7152, 0.0722)));
    return linear * (1.0 + gain * t * t);
}

#endif
