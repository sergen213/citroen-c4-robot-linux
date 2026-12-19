#version 450
#extension GL_GOOGLE_include_directive : require

// Temporal post passes of QualityPasses (own descriptor layout): 20 TAA resolve /
// upsample, 21 motion blur. Kept out of compose.frag, whose other users bind
// different images at these binding numbers.
#include "../../quality/quality_temporal.glsl"

layout(constant_id = 2) const uint composeMode = 20u;

layout(set = 0, binding = 0) uniform sampler2D sceneColor;
layout(set = 0, binding = 4) uniform sampler2D qualityDepth;
layout(set = 0, binding = 8) uniform sampler2D temporalHistory;
layout(set = 0, binding = 9) uniform sampler2D temporalVelocity;
layout(set = 0, binding = 11, std140) uniform Quality {
    vec4 effects;
    vec4 post;
    vec4 sampling;
    vec4 display;
    vec4 environment, horizon, zenith;
    vec4 temporal; // jitter UV (xy), history reset (z), render/output scale (w).
} quality;

layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 color;

void main() {
    if (composeMode == 20u) {
        color = vec4(c4_quality_taa(sceneColor, temporalHistory, temporalVelocity, qualityDepth,
            uv, quality.temporal.xy, quality.temporal.z), 1.0);
    } else {
        color = vec4(c4_quality_motion_blur(sceneColor, temporalVelocity, uv), texture(sceneColor, uv).a);
    }
}
