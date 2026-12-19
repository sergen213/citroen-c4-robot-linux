#pragma once

#include "core/render_scene.hpp"
#include "game/ui/NativeUi.hpp"
#include "rendering/opengl/runtime_diagnostics.hpp"
#include "rendering/opengl/gl.hpp"
#include "rendering/opengl/material_program.hpp"
#include "rendering/opengl/effects.hpp"
#include "rendering/opengl/texture_filtering.hpp"
#include "rendering/opengl/gpu_texture.hpp"
#include "rendering/quality/OpenGLQuality.hpp"
#include "rendering/VehicleShadowScene.hpp"
#include <algorithm>
#include <array>
#include <cstddef>
#include <limits>
#include <optional>
#include <stdexcept>
#include <unordered_map>
#include <vector>
#include <string>
#include <string_view>
#include <utility>

namespace c4 {
namespace {

// One upload per shared source span, with entity-specific animated spans kept
// separate. Material batches reuse these buffers and their original indices.
class InspectionScene {
    const rendering::RenderScene& scene_;
    InspectionGL& gl_;
    InspectionResources resources_{gl_};
    OriginalMaterialProgram material_{gl_};
    OriginalEffectRenderer effects_{gl_};
    rendering::quality::OpenGLQuality* quality_{};
    GpuTextureCapabilities gpu_texture_capabilities_;
    std::uint64_t source_gpu_texture_count_{}, source_gpu_precision_fallback_count_{};
    std::vector<std::string> source_gpu_fallback_reasons_;
    std::optional<EnhancedTextureFiltering> texture_filtering_;
    // All source meshes live in four shared buffers (vertices, UV1, tangents,
    // indices). A vertex slot is one uploaded vertex span (shared by every mesh
    // with the same span and UV1 span) at `base` vertices into each attribute
    // arena; meshes draw with glDrawElementsBaseVertex from their index offset.
    struct VertexUpload {
        std::size_t base;
        std::uint64_t revision;
        const void* secondary;
        bool tangent{};
        bool mutable_pose{};
    };
    std::vector<VertexUpload> vertex_uploads_;
    std::vector<std::size_t> vertex_upload_indices_;
    std::vector<std::size_t> index_offsets_; // Bytes into index_arena_.
    GLuint vertex_arena_{}, secondary_arena_{}, tangent_arena_{}, index_arena_{};
    // Vertex array objects over the arenas, indexed [UV1 array][tangent array];
    // other renderers keep using VAO 0.
    std::array<std::array<GLuint, 2>, 2> arena_vaos_{};
    GLuint bound_vao_{};
    // Current values of disabled attributes 3/4 are context state, not VAO state.
    bool absent_attribute_values_known_{};
    // The quality shadow program's per-caster uniforms; draw_shadow is their only
    // writer. Reset every frame, so a relinked program never sees stale values.
    UniformCache shadow_uniforms_{gl_};
    // Raster state set by raster()/sprite_cull()/enable(); same validity rules
    // as the texture shadow below. -1 = unknown.
    enum Capability : std::size_t { DepthTestCap, BlendCap, CullFaceCap, AlphaTestCap, DitherCap, CapabilityCount };
    static constexpr std::array<GLenum, CapabilityCount> capabilities_{
        GL_DEPTH_TEST, GL_BLEND, GL_CULL_FACE, GL_ALPHA_TEST, GL_DITHER};
    std::array<int, CapabilityCount> enabled_{-1, -1, -1, -1, -1};
    GLint depth_func_{-1}, depth_mask_{-1}, blend_source_{-1}, blend_destination_{-1}, front_face_{-1}, cull_mode_{-1};
    void enable(Capability capability, bool on) {
        if (enabled_[capability] == static_cast<int>(on)) return;
        if (on) glEnable(capabilities_[capability]); else glDisable(capabilities_[capability]);
        enabled_[capability] = on;
    }
    void depth_func(GLenum value) {
        if (depth_func_ != static_cast<GLint>(value)) { glDepthFunc(value); depth_func_ = static_cast<GLint>(value); }
    }
    void depth_mask(bool value) {
        if (depth_mask_ != static_cast<GLint>(value)) { glDepthMask(value ? GL_TRUE : GL_FALSE); depth_mask_ = value; }
    }
    void blend_func(GLenum source, GLenum destination) {
        if (blend_source_ == static_cast<GLint>(source) && blend_destination_ == static_cast<GLint>(destination)) return;
        glBlendFunc(source, destination);
        blend_source_ = static_cast<GLint>(source);
        blend_destination_ = static_cast<GLint>(destination);
    }
    void front_face(GLenum value) {
        if (front_face_ != static_cast<GLint>(value)) { glFrontFace(value); front_face_ = static_cast<GLint>(value); }
    }
    void cull_mode(GLenum value) {
        if (cull_mode_ != static_cast<GLint>(value)) { glCullFace(value); cull_mode_ = static_cast<GLint>(value); }
    }
    std::array<rendering::Instance, 6> sky_instances_;
    std::vector<std::uint32_t> draw_order_; // Reused per frame: source entity list order.
    std::uint64_t draw_calls_{}, world_draw_calls_{}, mesh_draw_calls_{}, image_draw_calls_{};
    std::uint64_t incomplete_material_draw_calls_{}, shadow_draw_calls_{}, pbr_draw_calls_{};
    unsigned active_shadow_cascades_{}, active_shadow_size_{};
    float caster_reach_{};
    // Shadow of the texture unit/binding/parameter state texture() sets. Only
    // trusted between forget_gl_state() calls, which run wherever other
    // code may have changed that state (frame start, shadow callbacks, attrib pops).
    static constexpr GLuint unknown_binding_ = ~GLuint{};
    static constexpr unsigned texture_units_ = 6;
    std::array<std::array<GLuint, 2>, texture_units_> bound_textures_{};
    unsigned active_unit_{};
    bool active_unit_known_{};
    struct TextureParameters {
        std::uint64_t generation{};
        std::array<GLint, 5> values{}; // wrap S/T/R, mag, min
    };
    enum TextureParameter : std::size_t { WrapS, WrapT, WrapR, MagFilter, MinFilter };
    std::vector<TextureParameters> texture_parameters_;
    // ARB_multi_bind (GL 4.4), when the context has it; GL 2.1 contexts use glBindTexture.
    PFNGLBINDTEXTURESPROC glBindTextures_ = SDL_GL_ExtensionSupported("GL_ARB_multi_bind")
        ? reinterpret_cast<PFNGLBINDTEXTURESPROC>(SDL_GL_GetProcAddress("glBindTextures")) : nullptr;
    std::uint64_t texture_generation_{1};
    // Forget every shadowed texture, attribute and raster value; called wherever
    // other code may have changed that state.
    void forget_gl_state() {
        for (auto& unit : bound_textures_) unit.fill(unknown_binding_);
        active_unit_known_ = false;
        absent_attribute_values_known_ = false;
        ++texture_generation_;
        enabled_.fill(-1);
        depth_func_ = depth_mask_ = blend_source_ = blend_destination_ = front_face_ = cull_mode_ = -1;
        material_.forget_current_program();
    }
    void bind_vertex_array(GLuint vao) {
        if (bound_vao_ == vao) return;
        gl_.glBindVertexArray(vao);
        bound_vao_ = vao;
    }
    void active_texture(unsigned unit) {
        if (active_unit_known_ && active_unit_ == unit) return;
        gl_.glActiveTexture(GL_TEXTURE0 + unit);
        active_unit_ = unit;
        active_unit_known_ = true;
    }
    void bind_texture(unsigned unit, GLenum target, GLuint id) {
        auto& bound = bound_textures_[unit][target == GL_TEXTURE_CUBE_MAP];
        if (bound == id) return;
        active_texture(unit);
        glBindTexture(target, id);
        bound = id;
    }
    // Sets a parameter of texture `id`, which must be bound to `target` on `unit`.
    void texture_parameter(unsigned unit, GLenum target, GLuint id, TextureParameter parameter,
                           GLenum name, GLint value) {
        if (id >= texture_parameters_.size()) texture_parameters_.resize(id + 1);
        auto& known = texture_parameters_[id];
        if (known.generation != texture_generation_) {
            known.generation = texture_generation_;
            known.values.fill(-1); // No valid GL enum is -1.
        }
        if (known.values[parameter] == value) return;
        active_texture(unit);
        glTexParameteri(target, name, value);
        known.values[parameter] = value;
    }
    // vehicle_only: authored STQ world shadows; only car/robot/ghost parts cast.
    struct ShadowContext { InspectionScene& renderer; const rendering::FrameSnapshot& frame; bool vehicle_only{}; };
    void sprite_cull(const rendering::Instance& instance) {
        if (!instance.source_sprite) return;
        if (!instance.source_sprite_state_known)
            throw std::runtime_error("Missing original sprite raster state");
        source_cull(instance);
    }
    void source_cull(const rendering::Instance& instance) {
        // Preserve original RS22 screen winding; the XYZ/XZY basis swaps
        // cancel between sprite vertices and WVP, not the source fan order.
        switch (instance.source_cull_mode) {
        case 1: enable(CullFaceCap, false); break;
        case 2: front_face(GL_CCW); cull_mode(GL_BACK); enable(CullFaceCap, true); break;
        case 3: front_face(GL_CW); cull_mode(GL_BACK); enable(CullFaceCap, true); break;
        default: throw std::runtime_error("Invalid original sprite RS22 cull mode");
        }
    }

    static void draw_shadow(void* user, const rendering::quality::OpenGLQuality::ShadowPass& pass) {
        using Q = rendering::quality::OpenGLQuality;
        auto& context = *static_cast<ShadowContext*>(user);
        auto& renderer = context.renderer;
        const auto& frame = context.frame;
        renderer.forget_gl_state(); // Quality pass code runs between callbacks.
        renderer.gl_.glUseProgram(pass.program);
        glEnable(GL_DEPTH_TEST);
        glDepthFunc(GL_LEQUAL);
        glDepthMask(GL_TRUE);
        glDisable(GL_BLEND);
        glDisable(GL_ALPHA_TEST);
        for (const auto& instance : frame.instances) {
            if (!rendering::instance_visible(instance)) continue;
            if (context.vehicle_only && !rendering::vehicle_shadow_instance(instance)) continue;
            const auto& state = instance.material_state;
            const auto& mesh = renderer.scene_.meshes.at(instance.mesh_index);
            if (frame.source_effects_enabled && (state.pass_count == 0 || state.pass_count > state.passes.size()))
                throw std::runtime_error("Invalid source shadow material pass count");
            const auto draw = rendering::original_material_draw_state(state, frame.source_effects_enabled);
            if (draw.passes.empty()) throw std::runtime_error("Missing original shadow draw pass");
            const auto& source_pass = draw.passes[0];
            const auto* alpha = instance.original_alpha ? &*instance.original_alpha : nullptr;
            auto raster = source_pass.raster;
            if (alpha) {
                auto source_alpha = *alpha;
                if (instance.source_sprite_no_depth_write && instance.source_sprite)
                    source_alpha.depth_write = false;
                raster = rendering::apply_original_model_alpha(raster, source_alpha);
            } else if (instance.source_sprite && instance.source_sprite_no_depth_write &&
                       (raster.effect_override_mask & rendering::DepthWrite) == 0)
                raster.depth_write = false;
            if (!rendering::raster_shadow_caster(instance, draw.technique, raster, alpha).value_or(false)) continue;
            const bool cutout = raster.color_key || raster.alpha_comparison != rendering::AlphaComparison::Always;
            renderer.shadow_uniforms_.integer(pass.alpha_uniforms[Q::AlphaTest], cutout);
            // Match Original's shaderPosition=position.xzy and native model
            // coordinates: permute input columns only; light clip output stays native.
            const auto model = quality_source_matrix_to_native(instance.model_to_world);
            renderer.shadow_uniforms_.mat4(pass.model_uniform, model.data());
            renderer.bind_mesh(instance.mesh_index); // Includes live animated/sprite uploads.
            if (instance.source_sprite) renderer.sprite_cull(instance);
            else renderer.enable(CullFaceCap, false); // Shared native mesh caster policy; no stale sprite cull.
            const bool terrain = draw.technique >= rendering::MaterialTechnique::Terrain4A &&
                                 draw.technique <= rendering::MaterialTechnique::Terrain5C;
            if (terrain || draw.technique == rendering::MaterialTechnique::Water) renderer.enable(CullFaceCap, false);
            if (cutout) {
                const bool normal = rendering::material_requires_tangent(draw.technique);
                const auto base = frame.source_effects_enabled
                    ? rendering::material_texture(state, rendering::TextureRole::Color) : state.entity_skins[0];
                if (base && (raster.color_key || (instance.flags & (1u << 12)) != 0) &&
                    !renderer.scene_.gpu_textures.at(*base).source_alpha_known)
                    throw std::runtime_error("Shadow cutout requires canonical first-upload source alpha");
                if (!normal && !terrain && !alpha)
                    throw std::runtime_error("Shadow cutout requires actual source draw alpha decision");
                renderer.texture(0, base, frame.source_effects_enabled
                    ? renderer.sampler_for(state, base) : source_pass.sampler);
                renderer.shadow_uniforms_.integer(pass.alpha_uniforms[Q::Technique], static_cast<int>(draw.technique));
                renderer.shadow_uniforms_.integer(pass.alpha_uniforms[Q::Textured], base.has_value());
                renderer.shadow_uniforms_.integer(pass.alpha_uniforms[Q::ModulateDiffuse], alpha && alpha->modulate_diffuse);
                renderer.shadow_uniforms_.scalar(pass.alpha_uniforms[Q::DiffuseAlpha], alpha ? alpha->diffuse_alpha : 1.f);
                renderer.shadow_uniforms_.scalar(pass.alpha_uniforms[Q::AlphaReference], raster.alpha_reference);
                if (normal) {
                    if (!frame.visuals || !frame.visuals->view_inputs_known ||
                        !state.ambient_alpha_known || (state.skills_known_mask & 0x7fu) != 0x7fu ||
                        mesh.tertiary_uv.size() != mesh.vertices.size() ||
                        (mesh.tangent_provenance != assets::TangentProvenance::ImportedSource &&
                         mesh.tangent_provenance != assets::TangentProvenance::SourceAlgorithmNativePort) ||
                        !rendering::material_has_required_textures(state, true) ||
                        (draw.technique >= rendering::MaterialTechnique::CubeNormalOptim &&
                         (state.skills_known_mask & (1u << 8)) == 0))
                        throw std::runtime_error("Shadow cutout requires original shader alpha inputs");
                    for (const auto& [unit, role] : std::array{
                        std::pair{1u, rendering::TextureRole::Normal},
                        std::pair{2u, rendering::TextureRole::Lightmap},
                        std::pair{3u, rendering::TextureRole::Environment}}) {
                        const auto index = rendering::material_texture(state, role);
                        renderer.texture(unit, index, renderer.sampler_for(state, index), unit == 3);
                    }
                    renderer.shadow_uniforms_.vec4(pass.alpha_uniforms[Q::SourceAmbient], state.ambient.data());
                    renderer.shadow_uniforms_.vec4(pass.alpha_uniforms[Q::Skills], state.skills.data());
                    renderer.shadow_uniforms_.scalar(pass.alpha_uniforms[Q::ReflectionWeight], state.skills[8]);
                    renderer.shadow_uniforms_.vec3(pass.alpha_uniforms[Q::ViewPosition], frame.visuals->view_position.data());
                    renderer.shadow_uniforms_.vec3(pass.alpha_uniforms[Q::SunDirection], frame.visuals->sun_direction.data());
                    renderer.shadow_uniforms_.vec3(pass.alpha_uniforms[Q::ViewDirection], frame.visuals->view_direction.data());
                    renderer.shadow_uniforms_.vec3(pass.alpha_uniforms[Q::Skill5], state.skills.data() + 4);
                } else if (draw.technique == rendering::MaterialTechnique::ShadowMap ||
                           draw.technique == rendering::MaterialTechnique::Water) {
                    const auto role = draw.technique == rendering::MaterialTechnique::Water
                        ? rendering::TextureRole::BumpDuDv : rendering::TextureRole::Lightmap;
                    const auto index = rendering::material_texture(state, role);
                    renderer.texture(2, index, renderer.sampler_for(state, index));
                    renderer.shadow_uniforms_.mat4(pass.alpha_uniforms[Q::TextureTransform], state.texture_transform.data());
                } else if (terrain) {
                    const auto index = source_pass.material_slot == 0 ? state.entity_skins[0]
                        : state.material_skins[source_pass.material_slot - 1];
                    renderer.texture(0, index, source_pass.sampler);
                    renderer.shadow_uniforms_.vec2(pass.alpha_uniforms[Q::PassScale], source_pass.uv_scale.data());
                }
            }
            renderer.draw_mesh(instance.mesh_index);
            ++renderer.shadow_draw_calls_;
        }
        renderer.bind_vertex_array(0);
    }

    GLuint allocate_buffer() {
        GLuint buffer{};
        gl_.glGenBuffers(1, &buffer);
        if (!buffer) throw std::runtime_error("OpenGL could not allocate source mesh buffer");
        resources_.buffers.push_back(buffer);
        return buffer;
    }
    static GLenum blend_factor(rendering::BlendFactor factor) {
        using F = rendering::BlendFactor;
        switch (factor) {
        case F::Zero: return GL_ZERO;
        case F::One: return GL_ONE;
        case F::SourceAlpha: return GL_SRC_ALPHA;
        case F::InverseSourceAlpha: return GL_ONE_MINUS_SRC_ALPHA;
        }
        throw std::runtime_error("Unknown source blend factor");
    }
    void raster(const rendering::RasterState& state) {
        enable(DepthTestCap, state.depth_test);
        depth_func(GL_LEQUAL);
        depth_mask(state.depth_write);
        if (state.blend) {
            enable(BlendCap, true);
            blend_func(blend_factor(state.source_blend), blend_factor(state.destination_blend));
        } else enable(BlendCap, false);
        // Alpha comparison is performed on the actual shader RGBA output, not
        // on an unrelated fixed-function texture stage.
        enable(AlphaTestCap, false);
    }
    void address(unsigned unit, GLenum target, GLuint id, TextureParameter parameter, GLenum coordinate,
                 rendering::AddressMode mode) {
        using A = rendering::AddressMode;
        switch (mode) {
        case A::Wrap: texture_parameter(unit, target, id, parameter, coordinate, GL_REPEAT); break;
        case A::Clamp: texture_parameter(unit, target, id, parameter, coordinate, GL_CLAMP_TO_EDGE); break;
        case A::Mirror: texture_parameter(unit, target, id, parameter, coordinate, GL_MIRRORED_REPEAT); break;
        case A::Unspecified: break; // Preserve inherited state; not a parity assertion.
        }
    }
    // Leaves `unit` active (as every caller expected of the uncached version)
    // unless `defer_active` is set; bind_textures then restores unit 0 itself.
    // GL texture for a source image index on a 2D or cube unit (0 for none).
    GLuint texture_id(std::optional<std::uint32_t> index, bool cube) {
        if (!index) return 0;
        if (*index >= scene_.textures.size()) throw std::runtime_error("Source material texture index out of range");
        const auto& image = scene_.gpu_textures[*index];
        if ((image.face_count == 6) != cube) throw std::runtime_error("Source material sampler/image dimensionality mismatch");
        const auto id = texture_filtering_ && quality_
            ? texture_filtering_->texture(*index, quality_->resolved()) : resources_.textures[*index];
        if (!id) throw std::runtime_error("Source material refers to an unprepared GPU texture");
        return id;
    }
    void texture(unsigned unit, std::optional<std::uint32_t> index,
                 const rendering::SamplerState& sampler, bool cube = false) {
        active_texture(unit);
        const GLenum target = cube ? GL_TEXTURE_CUBE_MAP : GL_TEXTURE_2D;
        const auto id = texture_id(index, cube);
        bind_texture(unit, target, id);
        if (id) texture_parameters(unit, *index, id, sampler, cube);
    }
    // Sampler parameters of texture `id` (image `index`), bound on `unit`.
    void texture_parameters(unsigned unit, std::uint32_t index, GLuint id,
                            const rendering::SamplerState& sampler, bool cube) {
        const GLenum target = cube ? GL_TEXTURE_CUBE_MAP : GL_TEXTURE_2D;
        const auto& image = scene_.gpu_textures[index];
        address(unit, target, id, WrapS, GL_TEXTURE_WRAP_S, sampler.u);
        address(unit, target, id, WrapT, GL_TEXTURE_WRAP_T, sampler.v);
        if (cube) address(unit, target, id, WrapR, GL_TEXTURE_WRAP_R, sampler.w);
        const bool original_filtering = !quality_ ||
            quality_->resolved().texture_filtering == rendering::quality::TextureFiltering::Original;
        if (sampler.filter_explicit && original_filtering) {
            texture_parameter(unit, target, id, MagFilter, GL_TEXTURE_MAG_FILTER,
                              sampler.linear ? GL_LINEAR : GL_NEAREST);
            texture_parameter(unit, target, id, MinFilter, GL_TEXTURE_MIN_FILTER, image.levels.size() <= 1
                ? (sampler.linear ? GL_LINEAR : GL_NEAREST)
                : (sampler.linear ? GL_LINEAR_MIPMAP_LINEAR : GL_NEAREST_MIPMAP_NEAREST));
        }
        if (texture_filtering_ && quality_ &&
            quality_->resolved().texture_filtering != rendering::quality::TextureFiltering::Original) {
            active_texture(unit); // apply_sampler changes the texture bound on the active unit.
            texture_filtering_->apply_sampler(index, target, quality_->resolved());
        }
    }
    rendering::SamplerState sampler_for(const rendering::NativeMaterialState& state,
                                       std::optional<std::uint32_t> index) const {
        for (unsigned i = 0; i < 4; ++i) if (index && state.entity_skins[i] == index) return state.entity_samplers[i];
        if (index && state.effect_entity_skin1 == index) return state.entity_samplers[0];
        for (unsigned i = 0; i < 4; ++i) if (index && state.material_skins[i] == index) return state.material_samplers[i];
        return {};
    }
    // Units 0..5 for one material pass; leaves unit 0 active. Changed bindings go
    // out in one glBindTextures call when ARB_multi_bind exists. Its zero entries
    // also clear the unit's other target, which no material sampler reads.
    void bind_textures(const rendering::NativeMaterialState& state, const rendering::MaterialPass& pass,
                       bool source_effects_enabled) {
        std::array<std::optional<std::uint32_t>, texture_units_> indices{};
        std::array<rendering::SamplerState, texture_units_> samplers{};
        if (!source_effects_enabled) {
            indices[0] = state.entity_skins[0];
            samplers.fill(pass.sampler);
        } else {
            using R = rendering::TextureRole;
            constexpr std::array roles{R::Color, R::Normal, R::Lightmap, R::Environment, R::BumpDuDv};
            // A known-unassigned pixel-shader MATERIAL skin (material_texture_null_bound)
            // stays texture 0: GL samples an incomplete texture as (0,0,0,1), the
            // D3D9 result for the NULL stage the original effect binds.
            for (unsigned unit = 0; unit < 5; ++unit) {
                indices[unit] = rendering::material_texture(state, roles[unit]);
                samplers[unit] = sampler_for(state, indices[unit]);
            }
            indices[5] = pass.material_slot == 0 ? state.entity_skins[0] : state.material_skins[pass.material_slot - 1];
            samplers[5] = pass.sampler;
        }
        std::array<GLuint, texture_units_> ids{};
        for (unsigned unit = 0; unit < texture_units_; ++unit) ids[unit] = texture_id(indices[unit], unit == 3);
        if (glBindTextures_) {
            unsigned first = texture_units_, last = 0;
            for (unsigned unit = 0; unit < texture_units_; ++unit)
                if (bound_textures_[unit][unit == 3] != ids[unit]) { first = std::min(first, unit); last = unit; }
            if (first <= last) {
                glBindTextures_(first, static_cast<GLsizei>(last - first + 1), ids.data() + first);
                for (unsigned unit = first; unit <= last; ++unit) {
                    if (ids[unit]) bound_textures_[unit][unit == 3] = ids[unit];
                    else bound_textures_[unit].fill(0);
                }
            }
        } else {
            for (unsigned unit = 0; unit < texture_units_; ++unit)
                bind_texture(unit, unit == 3 ? GL_TEXTURE_CUBE_MAP : GL_TEXTURE_2D, ids[unit]);
        }
        for (unsigned unit = 0; unit < texture_units_; ++unit)
            if (ids[unit]) texture_parameters(unit, *indices[unit], ids[unit], samplers[unit], unit == 3);
        active_texture(0);
    }
    void bind_mesh(std::size_t index) {
        const auto& mesh = scene_.meshes[index];
        auto& upload = vertex_uploads_[vertex_upload_indices_[index]];
        if (upload.revision != mesh.pose_revision) {
            if (upload.mutable_pose) {
                gl_.glBindBuffer(GL_ARRAY_BUFFER, vertex_arena_);
                gl_.glBufferSubData(GL_ARRAY_BUFFER, static_cast<GLintptr>(upload.base * sizeof(assets::Vertex)),
                                    static_cast<GLsizeiptr>(mesh.vertices.size_bytes()), mesh.vertices.data());
            } else if (!mesh.tangent_binding ||
                       mesh.tangent_provenance != assets::TangentProvenance::SourceAlgorithmNativePort) {
                throw std::runtime_error("Unexpected pose revision for immutable source vertices");
            }
            if (!mesh.tertiary_uv.empty()) {
                if (mesh.tertiary_uv.size() != mesh.vertices.size() || !tangent_arena_)
                    throw std::runtime_error("Invalid live original source tangent span");
                gl_.glBindBuffer(GL_ARRAY_BUFFER, tangent_arena_);
                gl_.glBufferSubData(GL_ARRAY_BUFFER, static_cast<GLintptr>(upload.base * sizeof(std::array<float, 4>)),
                                    static_cast<GLsizeiptr>(mesh.tertiary_uv.size_bytes()), mesh.tertiary_uv.data());
                upload.tangent = true;
            }
            upload.revision = mesh.pose_revision;
        }
        const bool secondary = upload.secondary != nullptr;
        const bool tangent = upload.tangent && !mesh.tertiary_uv.empty();
        bind_vertex_array(arena_vaos_[secondary][tangent]);
        if ((!secondary || !tangent) && !absent_attribute_values_known_) {
            // Values read by a disabled array: secondaryUV (0,0) and tertiaryUV (0,0,0,0).
            gl_.glVertexAttrib2f(3, 0, 0);
            gl_.glVertexAttrib4f(4, 0, 0, 0, 0);
            absent_attribute_values_known_ = true;
        }
    }

    // Draws mesh `index` after bind_mesh(index).
    void draw_mesh(std::size_t index) const {
        gl_.glDrawElementsBaseVertex(GL_TRIANGLES, static_cast<GLsizei>(scene_.meshes[index].indices.size()),
            GL_UNSIGNED_INT, reinterpret_cast<const void*>(index_offsets_[index]),
            static_cast<GLint>(vertex_uploads_[vertex_upload_indices_[index]].base));
    }
    void draw_sky(const rendering::FrameSnapshot& frame, bool quality_active) {
        if (!scene_.sky || !frame.sky) return;
        glPushAttrib(GL_ENABLE_BIT | GL_DEPTH_BUFFER_BIT | GL_POLYGON_BIT |
                     GL_COLOR_BUFFER_BIT | GL_TEXTURE_BIT);
        struct RestoreRaster { ~RestoreRaster() { glPopAttrib(); } } restore;
        material_.bind_sky_camera(frame.sky->camera, quality_active ? quality_ : nullptr);
        // Six original bitmap faces, not an environment/reflection cubemap.
        for (std::size_t face = 0; face < sky_instances_.size(); ++face) {
            auto& instance = sky_instances_[face];
            instance.model_to_world = frame.sky->model_to_world[face];
            const auto& state = instance.material_state;
            const auto draw = rendering::original_material_draw_state(state, false);
            bind_mesh(instance.mesh_index);
            for (std::size_t pass_index = 0; pass_index < draw.passes.size(); ++pass_index) {
                const auto& pass = draw.passes[pass_index];
                bind_textures(state, pass, false);
                auto sky_raster = material_.bind_instance(instance, pass, pass_index,
                    &scene_.gpu_textures[*instance.texture_index], &*instance.original_alpha, draw, false);
                // Original private20000 sprite draw overrides depth after alpha.
                sky_raster.depth_test = true;
                sky_raster.depth_write = false;
                raster(sky_raster);
                enable(CullFaceCap, false);
                gl_.glBlendEquation(GL_FUNC_ADD);
                draw_mesh(instance.mesh_index);
                if (material_.incomplete_source_state()) ++incomplete_material_draw_calls_;
                ++draw_calls_;
                ++image_draw_calls_;
            }
        }
        material_.bind_frame(frame); // Restore the selected world projection and lighting.
    }

public:
    InspectionScene(const rendering::RenderScene& scene, InspectionGL& gl,
                    rendering::quality::OpenGLQuality* quality = nullptr)
        : scene_(scene), gl_(gl), quality_(quality) {
        const auto maximum = static_cast<std::size_t>(std::numeric_limits<GLsizei>::max());
        if (scene.meshes.size() > maximum / 4 || scene.textures.size() > maximum)
            throw std::runtime_error("Too many source mesh/image resources for OpenGL");
        vertex_upload_indices_.resize(scene.meshes.size());
        index_offsets_.resize(scene.meshes.size());
        vertex_uploads_.reserve(scene.meshes.size());
        // Slot assignment first: arena sizes must be known before any upload.
        std::unordered_map<const void*, std::vector<std::size_t>> slots_by_vertices;
        std::unordered_map<const void*, std::pair<std::size_t, std::size_t>> uploaded_indices; // bytes, offset
        std::vector<std::size_t> slot_mesh; // First mesh of each slot: its spans are uploaded.
        std::vector<std::optional<std::size_t>> slot_tangent_mesh;
        std::size_t total_vertices = 0, total_index_bytes = 0;
        bool any_secondary = false, any_tangent = false, any_mutable = false;
        std::vector<std::size_t> index_sources; // Meshes whose index span is uploaded.
        for (std::size_t i = 0; i < scene.meshes.size(); ++i) {
            const auto& mesh = scene.meshes[i];
            if (mesh.vertices.empty() || mesh.indices.empty() || mesh.indices.size() % 3 || mesh.indices.size() > maximum ||
                mesh.vertices.size_bytes() > static_cast<std::size_t>(std::numeric_limits<GLsizeiptr>::max()) ||
                mesh.indices.size_bytes() > static_cast<std::size_t>(std::numeric_limits<GLsizeiptr>::max()) ||
                (!mesh.secondary_uv.empty() && mesh.secondary_uv.size() != mesh.vertices.size()) ||
                (!mesh.tertiary_uv.empty() && mesh.tertiary_uv.size() != mesh.vertices.size()))
                throw std::runtime_error("Invalid original source mesh/attribute span");
            for (const auto index : mesh.indices) if (index >= mesh.vertices.size())
                throw std::runtime_error("Source mesh index out of range");
            const void* secondary = mesh.secondary_uv.empty() ? nullptr : mesh.secondary_uv.data();
            auto& candidates = slots_by_vertices[mesh.vertices.data()];
            const auto found = std::find_if(candidates.begin(), candidates.end(), [&](std::size_t slot) {
                const auto& first = scene.meshes[slot_mesh[slot]];
                return first.vertices.size() == mesh.vertices.size() && vertex_uploads_[slot].secondary == secondary;
            });
            if (found != candidates.end()) {
                vertex_upload_indices_[i] = *found;
            } else {
                const bool mutable_pose = std::any_of(scene.posed_vertices.begin(), scene.posed_vertices.end(),
                    [&](const auto& vertices) {
                        return vertices.data() == mesh.vertices.data() && vertices.size() == mesh.vertices.size();
                    }) || std::any_of(scene.sprite_bindings.begin(), scene.sprite_bindings.end(),
                    [&](const auto& binding) {
                        const auto& vertices = scene.meshes.at(binding.mesh_index).vertices;
                        return vertices.data() == mesh.vertices.data() && vertices.size() == mesh.vertices.size();
                    });
                vertex_upload_indices_[i] = vertex_uploads_.size();
                candidates.push_back(vertex_uploads_.size());
                vertex_uploads_.push_back({total_vertices, mesh.pose_revision, secondary, false, mutable_pose});
                slot_mesh.push_back(i);
                slot_tangent_mesh.emplace_back();
                total_vertices += mesh.vertices.size();
                any_secondary = any_secondary || secondary;
                any_mutable = any_mutable || mutable_pose;
            }
            auto& upload = vertex_uploads_[vertex_upload_indices_[i]];
            if (!upload.tangent && !mesh.tertiary_uv.empty()) {
                upload.tangent = true;
                slot_tangent_mesh[vertex_upload_indices_[i]] = i;
            }
            any_tangent = any_tangent || !mesh.tertiary_uv.empty() || mesh.tangent_binding;
            const auto indices = uploaded_indices.find(mesh.indices.data());
            if (indices != uploaded_indices.end() && indices->second.first == mesh.indices.size_bytes()) {
                index_offsets_[i] = indices->second.second;
            } else {
                index_offsets_[i] = total_index_bytes;
                uploaded_indices.insert_or_assign(mesh.indices.data(),
                                                  std::pair{mesh.indices.size_bytes(), total_index_bytes});
                index_sources.push_back(i);
                total_index_bytes += mesh.indices.size_bytes();
            }
        }
        if (total_vertices > static_cast<std::size_t>(std::numeric_limits<GLint>::max()) ||
            total_vertices > static_cast<std::size_t>(std::numeric_limits<GLsizeiptr>::max()) / sizeof(assets::Vertex) ||
            total_index_bytes > static_cast<std::size_t>(std::numeric_limits<GLsizeiptr>::max()))
            throw std::runtime_error("Source mesh arenas exceed OpenGL limits");
        const auto arena = [&](GLenum target, std::size_t bytes, GLenum usage) {
            const GLuint buffer = allocate_buffer();
            gl_.glBindBuffer(target, buffer);
            gl_.glBufferData(target, static_cast<GLsizeiptr>(bytes), nullptr, usage);
            return buffer;
        };
        const auto upload_span = [&](GLenum target, std::size_t offset, auto span) {
            gl_.glBufferSubData(target, static_cast<GLintptr>(offset), static_cast<GLsizeiptr>(span.size_bytes()),
                                span.data());
        };
        if (!scene.meshes.empty()) {
            vertex_arena_ = arena(GL_ARRAY_BUFFER, total_vertices * sizeof(assets::Vertex),
                                  any_mutable ? GL_DYNAMIC_DRAW : GL_STATIC_DRAW);
            for (std::size_t slot = 0; slot < vertex_uploads_.size(); ++slot)
                upload_span(GL_ARRAY_BUFFER, vertex_uploads_[slot].base * sizeof(assets::Vertex),
                            scene.meshes[slot_mesh[slot]].vertices);
            if (any_secondary) {
                secondary_arena_ = arena(GL_ARRAY_BUFFER, total_vertices * sizeof(std::array<float, 2>), GL_STATIC_DRAW);
                for (std::size_t slot = 0; slot < vertex_uploads_.size(); ++slot)
                    if (vertex_uploads_[slot].secondary)
                        upload_span(GL_ARRAY_BUFFER, vertex_uploads_[slot].base * sizeof(std::array<float, 2>),
                                    scene.meshes[slot_mesh[slot]].secondary_uv);
            }
            if (any_tangent) {
                tangent_arena_ = arena(GL_ARRAY_BUFFER, total_vertices * sizeof(std::array<float, 4>), GL_DYNAMIC_DRAW);
                for (std::size_t slot = 0; slot < vertex_uploads_.size(); ++slot)
                    if (slot_tangent_mesh[slot])
                        upload_span(GL_ARRAY_BUFFER, vertex_uploads_[slot].base * sizeof(std::array<float, 4>),
                                    scene.meshes[*slot_tangent_mesh[slot]].tertiary_uv);
            }
            index_arena_ = arena(GL_ELEMENT_ARRAY_BUFFER, total_index_bytes, GL_STATIC_DRAW);
            for (const auto i : index_sources)
                upload_span(GL_ELEMENT_ARRAY_BUFFER, index_offsets_[i], scene.meshes[i].indices);
            for (unsigned secondary = 0; secondary < 2; ++secondary)
                for (unsigned tangent = 0; tangent < 2; ++tangent) {
                    if ((secondary && !secondary_arena_) || (tangent && !tangent_arena_)) continue;
                    auto& vao = arena_vaos_[secondary][tangent];
                    gl_.glGenVertexArrays(1, &vao);
                    if (!vao) throw std::runtime_error("OpenGL could not allocate source mesh vertex array");
                    resources_.vertex_arrays.push_back(vao);
                    gl_.glBindVertexArray(vao);
                    gl_.glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, index_arena_);
                    gl_.glBindBuffer(GL_ARRAY_BUFFER, vertex_arena_);
                    for (GLuint attribute = 0; attribute < 3; ++attribute) gl_.glEnableVertexAttribArray(attribute);
                    gl_.glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(assets::Vertex), reinterpret_cast<const void*>(offsetof(assets::Vertex, x)));
                    gl_.glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(assets::Vertex), reinterpret_cast<const void*>(offsetof(assets::Vertex, u)));
                    gl_.glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, sizeof(assets::Vertex), reinterpret_cast<const void*>(offsetof(assets::Vertex, nx)));
                    if (secondary) {
                        gl_.glBindBuffer(GL_ARRAY_BUFFER, secondary_arena_);
                        gl_.glEnableVertexAttribArray(3);
                        gl_.glVertexAttribPointer(3, 2, GL_FLOAT, GL_FALSE, sizeof(std::array<float, 2>), nullptr);
                    }
                    if (tangent) {
                        gl_.glBindBuffer(GL_ARRAY_BUFFER, tangent_arena_);
                        gl_.glEnableVertexAttribArray(4);
                        gl_.glVertexAttribPointer(4, 4, GL_FLOAT, GL_FALSE, sizeof(std::array<float, 4>), nullptr);
                    }
                }
            gl_.glBindVertexArray(0);
        }
        GLint maximum_texture{}, maximum_cube{}, texture_units{};
        glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maximum_texture);
        glGetIntegerv(GL_MAX_CUBE_MAP_TEXTURE_SIZE, &maximum_cube);
        glGetIntegerv(GL_MAX_TEXTURE_IMAGE_UNITS, &texture_units);
        if (texture_units < 6) throw std::runtime_error("Original material shader requires six texture image units");
        rendering::SourceLightingDeviceState lighting_device;
        lighting_device.sourceMaxTextureWidth = maximum_texture > 0 ? static_cast<std::uint32_t>(maximum_texture) : 0;
        lighting_device.supportedADD = material_.program() != 0;
        lighting_device.supportedMOD2X = material_.program() != 0;
        lighting_device.capabilitiesKnown = material_.program() != 0 && maximum_texture > 0;
        material_.set_lighting_device(lighting_device);
        resources_.textures.resize(scene.textures.size());
        gl_.glActiveTexture(GL_TEXTURE0);
        if (scene.gpu_textures.size() != scene.textures.size())
            throw std::runtime_error("Source GPU image records must match scene texture identities");
        const auto prepare_texture = [&](std::uint32_t i) {
            if (i >= scene.gpu_textures.size())
                throw std::runtime_error("Source GPU texture reference out of range");
            const auto& image = scene.gpu_textures[i];
            const bool cube = image.face_count == 6;
            const auto limit = cube ? maximum_cube : maximum_texture;
            if ((image.face_count != 1 && !cube) || !image.width || !image.height || limit <= 0 ||
                image.width > static_cast<unsigned>(limit) || image.height > static_cast<unsigned>(limit) ||
                (cube && image.width != image.height))
                throw std::runtime_error("Invalid actual source image or GPU texture size limit");
            if (resources_.textures[i]) throw std::runtime_error("Duplicate source GPU texture preparation reference");
            glGenTextures(1, &resources_.textures[i]);
            if (!resources_.textures[i]) throw std::runtime_error("OpenGL could not allocate source texture");
            const GLenum target = cube ? GL_TEXTURE_CUBE_MAP : GL_TEXTURE_2D;
            glBindTexture(target, resources_.textures[i]);
            // Inherited filtering remains explicitly incomplete where no
            // source FX state declares it; authored levels stay accessible.
            glTexParameteri(target, GL_TEXTURE_MIN_FILTER, image.levels.size() > 1 ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
            glTexParameteri(target, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri(target, GL_TEXTURE_WRAP_S, cube ? GL_CLAMP_TO_EDGE : GL_REPEAT);
            glTexParameteri(target, GL_TEXTURE_WRAP_T, cube ? GL_CLAMP_TO_EDGE : GL_REPEAT);
            if (cube) glTexParameteri(target, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
            const auto upload = upload_bound_gpu_image(gl_, target, image, gpu_texture_capabilities_);
            ++source_gpu_texture_count_;
            if (upload.implementation_precision_fallback) {
                ++source_gpu_precision_fallback_count_;
                if (upload.reason && std::find(source_gpu_fallback_reasons_.begin(), source_gpu_fallback_reasons_.end(),
                                               upload.reason) == source_gpu_fallback_reasons_.end())
                    source_gpu_fallback_reasons_.emplace_back(upload.reason);
            }
        };
        for (const auto i : scene.referenced_texture_indices) prepare_texture(i);
        if (scene.sky) {
            for (std::size_t face = 0; face < scene.sky->faces.size(); ++face) {
                const auto& source = scene.sky->faces[face];
                if (source.mesh_index >= scene.meshes.size() || source.texture_index >= scene.gpu_textures.size() ||
                    scene.gpu_textures[source.texture_index].face_count != 1 ||
                    source.material_state.entity_skins[0] != source.texture_index)
                    throw std::runtime_error("Invalid prepared original sky bitmap face");
                const auto draw = rendering::original_material_draw_state(source.material_state, false);
                if (draw.technique != rendering::MaterialTechnique::FixedFunction || draw.passes.empty())
                    throw std::runtime_error("Original sky requires the fixed bitmap material branch");
                if (!resources_.textures[source.texture_index]) prepare_texture(source.texture_index);
                auto& instance = sky_instances_[face];
                instance.mesh_index = source.mesh_index;
                instance.texture_index = source.texture_index;
                instance.source = scene.sky->resource;
                instance.material = "mat_sprite";
                instance.kind = rendering::InstanceKind::Image;
                instance.flags = scene.sky->authored_flags;
                instance.material_state = source.material_state;
                instance.source_lighting_cache = &scene.sky->source_lighting_cache;
                instance.original_alpha = source.original_alpha;
            }
        }
        for (const auto& instance : scene.instances) if (instance.mesh_index >= scene.meshes.size())
            throw std::runtime_error("Source scene instance mesh index out of range");
        const auto error = glGetError();
        if (error != GL_NO_ERROR) throw std::runtime_error("Upload source scene: OpenGL error " + std::to_string(error));
        if (quality_) quality_->set_material_support(material_.qualitySupport(), material_.qualitySupport());
        if (quality_) {
            texture_filtering_.emplace(gl_, std::span<const assets::GpuImage>(scene_.gpu_textures),
                                      std::span<const GLuint>(resources_.textures));
            quality_->set_texture_support(texture_filtering_->trilinear_support(),
                                          texture_filtering_->max_anisotropy());
        }
        if (quality_ && scene_.has_bounds && !rendering::authored_source_shadows(scene_)) {
            double squared{};
            for (unsigned axis = 0; axis < 3; ++axis) {
                const double extent = static_cast<double>(scene_.bounds_max[axis]) - scene_.bounds_min[axis];
                squared += extent * extent;
            }
            caster_reach_ = static_cast<float>(std::sqrt(squared));
        }
        prepare_quality();
    }
    InspectionScene(const InspectionScene&) = delete;
    InspectionScene& operator=(const InspectionScene&) = delete;
    // Called during candidate preparation, before an active-backend swap.
    void prepare_quality() {
        if (!quality_ || !texture_filtering_ ||
            quality_->resolved().texture_filtering == rendering::quality::TextureFiltering::Original) return;
        glPushAttrib(GL_TEXTURE_BIT);
        struct RestoreTextures { ~RestoreTextures() { glPopAttrib(); } } restore;
        gl_.glActiveTexture(GL_TEXTURE0);
        for (std::size_t i = 0; i < scene_.textures.size(); ++i) {
            if (!resources_.textures[i]) continue;
            const auto id = texture_filtering_->texture(i, quality_->resolved());
            const GLenum target = scene_.gpu_textures[i].face_count == 6 ? GL_TEXTURE_CUBE_MAP : GL_TEXTURE_2D;
            glBindTexture(target, id);
            texture_filtering_->apply_sampler(i, target, quality_->resolved());
        }
    }

    void draw(const rendering::FrameSnapshot& frame) {
        if (&frame.scene != &scene_) throw std::runtime_error("Source snapshot does not match uploaded scene");
        active_shadow_cascades_ = active_shadow_size_ = 0;
        forget_gl_state(); // Other renderers ran since the last frame.
        shadow_uniforms_.reset();
        if (frame.overlay && !frame.overlay->draw_world) return;
        const bool effects_enabled = frame.source_effects_enabled;
        const auto camera = quality_ && quality_->resolved().enhanced()
            ? quality_camera_frame(frame) : std::optional<QualityCameraFrame>{};
        std::optional<rendering::quality::ShadowCascades> cascades;
        if (quality_ && quality_->resolved().enhanced() && !camera)
            throw std::runtime_error("Enhanced OpenGL requires the actual camera projection/view decomposition");
        const auto* source_lighting = frame.source_lighting;
        const auto sun_slot = source_lighting ? source_lighting->sun_slot_plus_one : 0u;
        const bool source_sun = source_lighting && source_lighting->lights_known &&
            sun_slot > 0 && sun_slot <= source_lighting->light_count &&
            sun_slot <= source_lighting->lights.size() &&
            source_lighting->lights[sun_slot - 1].cone_enabled[2] != 0.f &&
            source_lighting->lights[sun_slot - 1].direction_type[3] == 3.f;
        if (!rendering::authored_source_shadows(scene_) && quality_ && camera &&
            frame.visuals && frame.visuals->view_inputs_known &&
            source_sun && quality_->resolved().shadow_cascades) {
            const auto& sun = source_lighting->lights[sun_slot - 1].direction_type;
            const std::array<float, 3> native_sun{sun[0], sun[2], sun[1]};
            const auto& settings = quality_->resolved();
            cascades = rendering::quality::build_shadow_cascades(camera->inverseViewProjection,
                native_sun, camera->nearDepth, camera->farDepth, camera->clipNear, camera->clipFar,
                settings.shadow_cascades, settings.shadow_size,
                rendering::quality::native_shadow_split_lambda, caster_reach_);
            if (cascades) {
                ShadowContext context{*this, frame};
                quality_->draw_shadows(std::span<const QualityMatrix>(cascades->matrices.data(), cascades->count),
                                       draw_shadow, &context);
                active_shadow_cascades_ = cascades->count;
                active_shadow_size_ = settings.shadow_size;
            }
        } else if (quality_ && camera && frame.visuals && frame.visuals->view_inputs_known && source_sun &&
                   rendering::vehicle_shadow_mode(scene_, quality_->resolved())) {
            const auto& sun = source_lighting->lights[sun_slot - 1].direction_type;
            const std::array<float, 3> native_sun{sun[0], sun[2], sun[1]};
            const auto& settings = quality_->resolved();
            const unsigned size = settings.shadow_size ? settings.shadow_size
                : std::min(settings.vehicle_shadow_size, quality_->capabilities().max_shadow_size);
            cascades = rendering::quality::build_vehicle_shadow(rendering::vehicle_shadow_bounds(frame),
                native_sun, size);
            if (cascades) {
                ShadowContext context{*this, frame, true};
                quality_->draw_shadows(std::span<const QualityMatrix>(cascades->matrices.data(), cascades->count),
                                       draw_shadow, &context);
                active_shadow_cascades_ = cascades->count;
                active_shadow_size_ = size;
            }
        }
        const bool quality_active = quality_ && camera && quality_->begin_scene();
        struct FinishQuality {
            rendering::quality::OpenGLQuality* helper;
            ~FinishQuality() { if (helper) helper->finish(); }
        } finish_quality{quality_active ? quality_ : nullptr};
        if (quality_active) {
            glDepthMask(GL_TRUE);
            glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        }
        material_.use();
        material_.bind_frame(frame);
        // Native world to the SSAO view space of camera->projection: the rasterized
        // SSAO normals must share the depth reconstruction's view basis.
        std::optional<QualityMatrix> view_from_world;
        if (quality_active) view_from_world = quality_matrix_multiply(camera->inverseProjection, frame.camera.view_projection);
        material_.bind_quality_frame(quality_active ? quality_ : nullptr, cascades ? &*cascades : nullptr,
                                     camera ? &camera->positiveDepthRow : nullptr,
                                     view_from_world ? &*view_from_world : nullptr);
        gl_.glBlendEquation(GL_FUNC_ADD);
        forget_gl_state(); // Shadow and quality scene setup ran since the frame start.
        const auto draw_instance = [&](const rendering::Instance& instance) {
            if (!rendering::instance_visible(instance)) return;
            if (instance.mesh_index >= scene_.meshes.size()) throw std::runtime_error("Source frame instance mesh out of range");
            const auto& state = instance.material_state;
            if (effects_enabled && (state.pass_count == 0 || state.pass_count > state.passes.size()))
                throw std::runtime_error("Invalid original material pass count");
            const auto draw = rendering::original_material_draw_state(state, effects_enabled);
            if (draw.passes.empty()) throw std::runtime_error("Missing original draw pass");
            bind_mesh(instance.mesh_index);
            if (instance.source_sprite) sprite_cull(instance);
            else if (instance.source_entity) source_cull(instance); // Model RS22: 10049e60 -> 10046fb0.
            else enable(CullFaceCap, false); // Level geometry must not inherit an entity's RS22.
            const auto image_index = state.entity_skins[0];
            const auto* image = image_index ? &scene_.gpu_textures.at(*image_index) : nullptr;
            const auto* alpha = instance.original_alpha ? &*instance.original_alpha : nullptr;
            const bool terrain = draw.technique >= rendering::MaterialTechnique::Terrain4A && draw.technique <= rendering::MaterialTechnique::Terrain5C;
            if (terrain || draw.technique == rendering::MaterialTechnique::Water) {
                enable(CullFaceCap, false); enable(DitherCap, true);
            }
            for (std::size_t pass_index = 0; pass_index < draw.passes.size(); ++pass_index) {
                const auto& pass = draw.passes[pass_index];
                bind_textures(state, pass, effects_enabled);
                const auto pass_raster = material_.bind_instance(instance, pass, pass_index, image, alpha, draw,
                    effects_enabled, quality_active ? quality_->material_overrides()
                                                    : std::span<const rendering::quality::ModernMaterialOverride>{});
                raster(pass_raster);
                // SSAO normals follow the depth buffer: only opaque depth-writing passes write them.
                if (quality_active)
                    quality_->scene_normal_output(pass_raster.depth_test && pass_raster.depth_write && !pass_raster.blend);
                draw_mesh(instance.mesh_index);
                if (material_.incomplete_source_state()) ++incomplete_material_draw_calls_;
                if (quality_active && material_.pbr_active()) ++pbr_draw_calls_;
                ++draw_calls_;
                switch (instance.kind) {
                case rendering::InstanceKind::World: ++world_draw_calls_; break;
                case rendering::InstanceKind::Model: ++mesh_draw_calls_; break;
                case rendering::InstanceKind::Image: ++image_draw_calls_; break;
                }
            }
        };
        const auto opaque = rendering::source_entity_draw_order(frame, draw_order_);
        for (std::size_t k = 0; k < opaque; ++k) draw_instance(frame.instances[draw_order_[k]]);
        if (scene_.sky && frame.sky) {
            // Before draw_sky's glPushAttrib, which would otherwise restore the draw buffers.
            if (quality_active) quality_->scene_normal_output(false);
            draw_sky(frame, quality_active);
            forget_gl_state(); // Its glPopAttrib restored bindings and bound objects' parameters.
            material_.bind_quality_frame(quality_active ? quality_ : nullptr, cascades ? &*cascades : nullptr,
                                         camera ? &camera->positiveDepthRow : nullptr,
                                         view_from_world ? &*view_from_world : nullptr);
        }
        for (std::size_t k = opaque; k < draw_order_.size(); ++k) draw_instance(frame.instances[draw_order_[k]]);
        bind_vertex_array(0); // Effects, quality passes and UI use the default vertex array.
        if (quality_active) quality_->scene_normal_output(false); // Effects write gl_FragColor to every buffer.
        glDepthMask(GL_TRUE);
        if (frame.effects) {
            EffectStyle style;
            if (quality_active) {
                const auto& resolved = quality_->resolved();
                style = {resolved.particle_softness, resolved.internal_hdr ? resolved.particle_glow_gain : 1.f};
            }
            effects_.draw(*frame.effects, frame.camera, quality_active && quality_->resolved().internal_hdr, style);
        }
        if (quality_active) quality_->end_scene(camera->projection, camera->inverseProjection);
    }
    std::uint64_t draw_calls() const noexcept { return draw_calls_; }
    std::uint64_t effect_draw_calls() const noexcept { return effects_.draw_calls(); }
    std::uint64_t shadow_draw_calls() const noexcept { return shadow_draw_calls_; }
    std::uint64_t pbr_draw_calls() const noexcept { return pbr_draw_calls_; }
    std::uint64_t source_gpu_texture_count() const noexcept { return source_gpu_texture_count_; }
    std::uint64_t source_gpu_precision_fallback_count() const noexcept { return source_gpu_precision_fallback_count_; }
    std::span<const std::string> source_gpu_fallback_reasons() const noexcept { return source_gpu_fallback_reasons_; }
    std::int32_t source_anisotropy_raw() const noexcept { return effects_.source_anisotropy_raw(); }
    float sampler_anisotropy_level() const noexcept { return effects_.sampler_anisotropy_level(); }
    float sampler_anisotropy_maximum() const noexcept { return effects_.sampler_anisotropy_maximum(); }
    bool sampler_anisotropy_supported() const noexcept { return effects_.sampler_anisotropy_supported(); }
    std::string_view sampler_anisotropy_fallback_reason() const noexcept { return effects_.sampler_anisotropy_fallback_reason(); }
    void diagnostics(RuntimeDiagnostics& value) const {
        value.draw_calls = draw_calls_ + effects_.draw_calls() + shadow_draw_calls_;
        value.material_draw_calls = draw_calls_;
        value.incomplete_material_draw_calls = incomplete_material_draw_calls_;
        value.particle_draw_calls = effects_.draw_calls();
        value.shadow_draw_calls = shadow_draw_calls_;
        value.authored_source_shadows = rendering::authored_source_shadows(scene_);
        value.active_shadow_cascades = active_shadow_cascades_;
        value.active_shadow_size = active_shadow_size_;
        value.pbr_draw_calls = pbr_draw_calls_;
        value.world_draw_calls = world_draw_calls_;
        value.mesh_draw_calls = mesh_draw_calls_;
        value.image_draw_calls = image_draw_calls_;
    }
};

} // namespace
} // namespace c4
