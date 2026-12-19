#pragma once

#include "core/render_scene.hpp"
#include "rendering/quality/GraphicSettings.hpp"
#include "rendering/quality/VehicleShadow.hpp"

namespace c4::rendering {

// A visible car/robot/ghost part (see quality::vehicle_shadow_resource).
inline bool vehicle_shadow_instance(const Instance& instance) noexcept {
    return instance_visible(instance) && quality::vehicle_shadow_resource(instance.source);
}

// World-space bounds of this frame's visible vehicle parts: current (posed)
// vertices through model_to_world, the same transform the raster vertex stage uses.
inline quality::VehicleBounds vehicle_shadow_bounds(const FrameSnapshot& frame) {
    quality::VehicleBounds bounds;
    for (const auto& instance : frame.instances) {
        if (!vehicle_shadow_instance(instance) || instance.mesh_index >= frame.scene.meshes.size()) continue;
        const auto& m = instance.model_to_world;
        for (const auto& v : frame.scene.meshes[instance.mesh_index].vertices)
            bounds.add(m[0] * v.x + m[4] * v.y + m[8] * v.z + m[12],
                       m[1] * v.x + m[5] * v.y + m[9] * v.z + m[13],
                       m[2] * v.x + m[6] * v.y + m[10] * v.z + m[14]);
    }
    return bounds;
}

// Authored STQ world shadows plus the vehicle map: the raster shadow pass
// draws only vehicle casters into one fitted cascade.
inline bool vehicle_shadow_mode(const RenderScene& scene, const quality::ResolvedGraphics& resolved) noexcept {
    return authored_source_shadows(scene) && resolved.enhanced() && resolved.vehicle_shadows;
}

} // namespace c4::rendering
