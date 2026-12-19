#ifndef C4_QUALITY_DISPLAY_GLSL
#define C4_QUALITY_DISPLAY_GLSL

// Enhanced display-stage filters, GLSL 1.20/4.50, included after quality_post.glsl.
// Both run on SDR display-encoded RGB after tone mapping/FXAA; Original never
// reaches them. Callers own alpha, targets and the depth/matrix conventions
// documented above c4_post_view_position.

vec3 c4_display_tap(sampler2D image, vec2 uv, vec2 texelSize, vec2 offset) {
    return clamp(c4_post_sample(image, uv + offset * texelSize, texelSize), 0.0, 1.0);
}

// Contrast-adaptive sharpening (the public AMD FidelityFX CAS filter, no
// scaling): per-channel 3x3 min/max sets the negative-lobe weight, so flat and
// already high-contrast areas receive less sharpening and no ringing past the
// local range. sharpness is [0,1]; 0 is the mildest lobe (-1/8), 1 is -1/5.
vec3 c4_quality_sharpen(sampler2D image, vec2 uv, vec2 texelSize, float sharpness) {
    if (!c4_post_valid_uv(uv) || !c4_post_valid_texel(texelSize)) return vec3(0.0);
    vec3 a = c4_display_tap(image, uv, texelSize, vec2(-1.0, -1.0));
    vec3 b = c4_display_tap(image, uv, texelSize, vec2( 0.0, -1.0));
    vec3 c = c4_display_tap(image, uv, texelSize, vec2( 1.0, -1.0));
    vec3 d = c4_display_tap(image, uv, texelSize, vec2(-1.0,  0.0));
    vec3 e = c4_display_tap(image, uv, texelSize, vec2( 0.0,  0.0));
    vec3 f = c4_display_tap(image, uv, texelSize, vec2( 1.0,  0.0));
    vec3 g = c4_display_tap(image, uv, texelSize, vec2(-1.0,  1.0));
    vec3 h = c4_display_tap(image, uv, texelSize, vec2( 0.0,  1.0));
    vec3 i = c4_display_tap(image, uv, texelSize, vec2( 1.0,  1.0));
    vec3 crossMin = min(min(min(d, e), min(f, b)), h);
    vec3 crossMax = max(max(max(d, e), max(f, b)), h);
    vec3 lowest = crossMin + min(crossMin, min(min(a, c), min(g, i)));
    vec3 highest = crossMax + max(crossMax, max(max(a, c), max(g, i)));
    vec3 amplitude = sqrt(clamp(min(lowest, vec3(2.0) - highest) / max(highest, vec3(1.0e-5)), 0.0, 1.0));
    vec3 weight = amplitude * (-1.0 / mix(8.0, 5.0, clamp(sharpness, 0.0, 1.0)));
    return clamp(((b + d + f + h) * weight + e) / (vec3(1.0) + 4.0 * weight), 0.0, 1.0);
}

// Positive view-space distance, or a very large value for background/sky.
float c4_display_distance(sampler2D depthImage, vec2 uv, mat4 inverseProjection,
                          vec2 clipScaleBias) {
    vec3 position;
    if (!c4_post_view_position(depthImage, uv, inverseProjection, clipScaleBias, 1.0, position))
        return 1.0e9;
    return -position.z;
}

// Far-field-only circle of confusion in [0,1]: sharp up to twice the focus
// distance, full blur at eight times it. The player car stays in focus and
// nearer geometry is never blurred, so readability of the road ahead holds.
float c4_display_coc(float distanceToCamera, float focus) {
    return clamp((distanceToCamera - 2.0 * focus) / (6.0 * focus), 0.0, 1.0);
}

// Auto-focus: the nearest of five taps around the chase-camera car position
// (focusUv, in the caller's UV orientation; flip is the screen-down UV sign).
float c4_display_focus(sampler2D depthImage, vec2 focusUv, float flip,
                       mat4 inverseProjection, vec2 clipScaleBias) {
    float focus = c4_display_distance(depthImage, focusUv, inverseProjection, clipScaleBias);
    focus = min(focus, c4_display_distance(depthImage, focusUv + vec2(-0.06, 0.0), inverseProjection, clipScaleBias));
    focus = min(focus, c4_display_distance(depthImage, focusUv + vec2(0.06, 0.0), inverseProjection, clipScaleBias));
    focus = min(focus, c4_display_distance(depthImage, focusUv + vec2(0.0, 0.05 * flip), inverseProjection, clipScaleBias));
    focus = min(focus, c4_display_distance(depthImage, focusUv + vec2(0.0, -0.05 * flip), inverseProjection, clipScaleBias));
    return clamp(focus, 1.0, 1.0e5);
}

// Depth of field: 24-tap golden-angle disc gather. A tap contributes only when
// its own blur reaches the centre (scatter-as-gather), so in-focus foreground
// edges never smear into the blurred background. radiusPixels is the maximum
// disc radius at full circle of confusion.
vec3 c4_quality_depth_of_field(sampler2D image, sampler2D depthImage, vec2 uv,
                               vec2 texelSize, mat4 inverseProjection,
                               vec2 clipScaleBias, vec2 focusUv, float flip,
                               float radiusPixels) {
    if (!c4_post_valid_uv(uv) || !c4_post_valid_texel(texelSize)) return vec3(0.0);
    vec3 center = c4_post_sample(image, uv, texelSize);
    float focus = c4_display_focus(depthImage, focusUv, flip, inverseProjection, clipScaleBias);
    float coc = c4_display_coc(c4_display_distance(depthImage, uv, inverseProjection, clipScaleBias), focus);
    if (coc * radiusPixels < 0.5) return center;
    vec3 sum = center;
    float weightSum = 1.0;
    for (int tap = 0; tap < 24; ++tap) {
        float fraction = sqrt((float(tap) + 0.5) / 24.0);
        float angle = float(tap) * 2.39996323;
        vec2 offset = vec2(cos(angle), sin(angle)) * fraction * coc * radiusPixels * texelSize;
        float tapCoc = c4_display_coc(c4_display_distance(depthImage, uv + offset,
            inverseProjection, clipScaleBias), focus);
        float weight = clamp((tapCoc - fraction * coc) * 4.0 + 1.0, 0.0, 1.0);
        sum += c4_post_sample(image, uv + offset, texelSize) * weight;
        weightSum += weight;
    }
    return sum / weightSum;
}

#endif
