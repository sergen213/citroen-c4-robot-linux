#ifndef C4_QUALITY_TEMPORAL_GLSL
#define C4_QUALITY_TEMPORAL_GLSL

// Vulkan temporal anti-aliasing / upsampling and motion blur (GLSL 4.50).
// Inputs: the current SDR frame at render size (jittered by jitterUv), the
// previous resolved frame at output size, the raster velocity attachment
// (current - previous in UV) and resolved depth (smaller is nearer).

vec3 c4_taa_ycocg(vec3 rgb) {
    return vec3(0.25 * rgb.r + 0.5 * rgb.g + 0.25 * rgb.b,
                0.5 * rgb.r - 0.5 * rgb.b,
                -0.25 * rgb.r + 0.5 * rgb.g - 0.25 * rgb.b);
}
vec3 c4_taa_rgb(vec3 ycocg) {
    return vec3(ycocg.x + ycocg.y - ycocg.z, ycocg.x + ycocg.z, ycocg.x - ycocg.y - ycocg.z);
}

// Five-tap Catmull-Rom history fetch: sharper than bilinear, so repeated
// reprojection does not blur the image frame after frame.
vec3 c4_taa_history(sampler2D history, vec2 uv) {
    vec2 size = vec2(textureSize(history, 0));
    vec2 position = uv * size;
    vec2 center = floor(position - 0.5) + 0.5;
    vec2 f = position - center;
    vec2 w0 = f * (-0.5 + f * (1.0 - 0.5 * f));
    vec2 w1 = 1.0 + f * f * (-2.5 + 1.5 * f);
    vec2 w2 = f * (0.5 + f * (2.0 - 1.5 * f));
    vec2 w3 = f * f * (-0.5 + 0.5 * f);
    vec2 w12 = w1 + w2;
    vec2 tc0 = (center - 1.0) / size, tc3 = (center + 2.0) / size;
    vec2 tc12 = (center + w2 / w12) / size;
    vec3 result = texture(history, vec2(tc12.x, tc0.y)).rgb * (w12.x * w0.y)
        + texture(history, vec2(tc0.x, tc12.y)).rgb * (w0.x * w12.y)
        + texture(history, tc12).rgb * (w12.x * w12.y)
        + texture(history, vec2(tc3.x, tc12.y)).rgb * (w3.x * w12.y)
        + texture(history, vec2(tc12.x, tc3.y)).rgb * (w12.x * w3.y);
    float weight = w12.x * w0.y + w0.x * w12.y + w12.x * w12.y + w3.x * w12.y + w12.x * w3.y;
    return max(result / max(weight, 1.0e-4), vec3(0.0));
}

// Clip toward the neighbourhood centre instead of clamping per channel: keeps
// hue and removes ghosts of colours the current frame no longer contains.
vec3 c4_taa_clip(vec3 history, vec3 minimum, vec3 maximum) {
    vec3 center = 0.5 * (maximum + minimum);
    vec3 extent = max(0.5 * (maximum - minimum), vec3(1.0e-4));
    vec3 offset = history - center;
    vec3 units = abs(offset / extent);
    float largest = max(units.x, max(units.y, units.z));
    return largest > 1.0 ? center + offset / largest : history;
}

// Returns the resolved colour. reset > 0.5 discards history (camera cut, resize,
// first frame). Disocclusion: history from outside the screen, or reprojected
// across a large depth/velocity discontinuity, falls back to the current frame.
vec3 c4_quality_taa(sampler2D current, sampler2D history, sampler2D velocityImage,
                    sampler2D depthImage, vec2 uv, vec2 jitterUv, float reset) {
    vec2 renderTexel = 1.0 / vec2(textureSize(current, 0));
    vec2 sampleUv = uv + jitterUv;
    // Upsampling (render smaller than output): sub-pixel detail lives in the
    // history, so the neighbourhood box below is widened to keep it.
    bool upsampling = textureSize(current, 0).x < textureSize(history, 0).x;
    vec3 center = c4_taa_ycocg(texture(current, sampleUv).rgb);
    vec3 m1 = vec3(0.0), m2 = vec3(0.0);
    vec3 minimum = center, maximum = center;
    float nearest = 2.0;
    vec2 nearestOffset = vec2(0.0);
    for (int y = -1; y <= 1; ++y) {
        for (int x = -1; x <= 1; ++x) {
            vec2 offset = vec2(float(x), float(y)) * renderTexel;
            vec3 s = c4_taa_ycocg(texture(current, sampleUv + offset).rgb);
            m1 += s;
            m2 += s * s;
            minimum = min(minimum, s);
            maximum = max(maximum, s);
            float depth = texture(depthImage, uv + offset).r;
            if (depth < nearest) { nearest = depth; nearestOffset = offset; }
        }
    }
    // The nearest surface's motion: silhouettes of moving objects reproject with
    // the object, not with the background behind their antialiased edge.
    vec2 velocity = texture(velocityImage, uv + nearestOffset).rg;
    vec2 previousUv = uv - velocity;
    vec3 currentRgb = c4_taa_rgb(center);
    if (reset > 0.5 || any(lessThan(previousUv, vec2(0.0))) || any(greaterThan(previousUv, vec2(1.0))))
        return currentRgb;
    vec3 mean = m1 / 9.0;
    vec3 sigma = sqrt(max(m2 / 9.0 - mean * mean, vec3(0.0)));
    // Variance box (gamma 1.25, 1.75 when upsampling) intersected with the min/max
    // box; the wider upsampling box keeps thin cables accumulated over the jitter.
    float gamma = upsampling ? 1.75 : 1.25;
    vec3 boxMin = upsampling ? mean - gamma * sigma : max(minimum, mean - gamma * sigma);
    vec3 boxMax = upsampling ? mean + gamma * sigma : min(maximum, mean + gamma * sigma);
    vec3 previous = c4_taa_ycocg(c4_taa_history(history, previousUv));
    previous = c4_taa_clip(previous, boxMin, boxMax);
    // Faster motion trusts the current frame more (less smear); the output-pixel
    // velocity is measured in output texels.
    float speed = length(velocity * vec2(textureSize(history, 0)));
    float alpha = mix(0.1, 0.35, clamp(speed / 32.0, 0.0, 1.0));
    if (upsampling) {
        // An output pixel far from this frame's nearest jittered render sample
        // keeps more history, so detail accumulates across the jitter phases.
        vec2 renderPixel = sampleUv / renderTexel;
        vec2 offset = renderPixel - (floor(renderPixel) + 0.5);
        alpha = clamp(alpha * 1.5 * exp(-9.0 * dot(offset, offset)), 0.03, alpha);
    }
    // Luminance weighting keeps bright specks from dominating the blend.
    float wCurrent = alpha / (1.0 + center.x);
    float wPrevious = (1.0 - alpha) / (1.0 + previous.x);
    return c4_taa_rgb((center * wCurrent + previous * wPrevious) / (wCurrent + wPrevious));
}

// Per-pixel motion blur along this frame's motion (half-frame shutter). Taps
// whose own motion is much smaller (a still car over a moving road) are
// skipped, so the sharp car does not smear into the background or back.
vec3 c4_quality_motion_blur(sampler2D image, sampler2D velocityImage, vec2 uv) {
    vec2 size = vec2(textureSize(image, 0));
    vec2 velocity = texture(velocityImage, uv).rg * 0.5;
    float pixels = length(velocity * size);
    vec3 center = texture(image, uv).rgb;
    if (pixels < 0.75) return center;
    float maxPixels = 0.04 * size.y; // Cap: 4% of the screen height per frame.
    if (pixels > maxPixels) velocity *= maxPixels / pixels;
    vec3 sum = center;
    float weight = 1.0;
    const int taps = 12;
    for (int i = 0; i < taps; ++i) {
        float t = (float(i) + 0.5) / float(taps) - 0.5;
        vec2 tapUv = clamp(uv + velocity * t, vec2(0.0), vec2(1.0));
        vec2 tapVelocity = texture(velocityImage, tapUv).rg * 0.5;
        float w = clamp(length(tapVelocity) / max(length(velocity), 1.0e-6), 0.0, 1.0);
        sum += texture(image, tapUv).rgb * w;
        weight += w;
    }
    return sum / weight;
}

#endif
