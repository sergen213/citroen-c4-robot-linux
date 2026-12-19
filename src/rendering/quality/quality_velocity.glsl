#ifndef C4_QUALITY_VELOCITY_GLSL
#define C4_QUALITY_VELOCITY_GLSL

// Screen-space motion of one surface sample between the previous presented frame
// and this one, in Vulkan UV units (current - previous, +v down). Both clip
// positions are unjittered OpenGL-convention clip coordinates; a sample without
// a valid previous position (w <= 0) reports zero motion.
vec2 c4_velocity(vec4 currentClip, vec4 previousClip) {
    if (currentClip.w <= 1.0e-6 || previousClip.w <= 1.0e-6) return vec2(0.0);
    vec2 delta = currentClip.xy / currentClip.w - previousClip.xy / previousClip.w;
    return vec2(delta.x, -delta.y) * 0.5;
}

#endif
