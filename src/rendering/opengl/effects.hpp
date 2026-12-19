#pragma once

#include "core/render_scene.hpp"
#include "game/effects/EffectFrame.hpp"
#include "rendering/opengl/gl.hpp"
#include "QualityShaders.hpp"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>

namespace c4 {
namespace {

// Enhanced-only particle presentation. Defaults reproduce the original draw exactly.
struct EffectStyle {
    float softness{};  // World units over which sprites fade into nearer scene depth; 0 is off.
    float glow_gain{1}; // Linear-HDR scale of bright (additive) sprites; 1 is off.
};

class OriginalEffectRenderer {
    InspectionGL& gl_;
    InspectionResources resources_{gl_};
    // Soft particles sample a copy of the scene depth: the live depth stays bound for testing.
    PFNGLGENFRAMEBUFFERSPROC gen_framebuffers_{};
    PFNGLDELETEFRAMEBUFFERSPROC delete_framebuffers_{};
    PFNGLBINDFRAMEBUFFERPROC bind_framebuffer_{};
    PFNGLFRAMEBUFFERTEXTURE2DPROC framebuffer_texture_{};
    PFNGLCHECKFRAMEBUFFERSTATUSPROC framebuffer_status_{};
    PFNGLBLITFRAMEBUFFERPROC blit_framebuffer_{};
    GLuint depth_fbo_ = 0, depth_texture_ = 0;
    GLsizei depth_width_ = 0, depth_height_ = 0;
    GLint soft_location_ = -1, projection_location_ = -1, viewport_location_ = -1, glow_location_ = -1;
    std::uint64_t soft_depth_copies_ = 0;
    const assets::Image* texture_origin_ = nullptr;
    GLint maximum_texture_ = 0;
    GLint camera_location_ = -1;
    GLint alpha_test_location_ = -1;
    GLint linear_output_location_ = -1;
    std::uint64_t revision_ = 0;
    std::size_t vertex_count_ = 0;
    std::size_t index_count_ = 0;
    bool uploaded_ = false;
    std::uint64_t draw_calls_ = 0;
    float maximum_sampler_anisotropy_ = 1;
    float sampler_anisotropy_level_ = 1;
    bool sampler_anisotropy_supported_ = false;
    bool sampler_initialized_ = false;
    std::int32_t source_anisotropy_raw_ = 0;
    std::size_t sampler_texture_count_ = 0;

    void upload_images(const game::EffectFrame& frame) {
        if (texture_origin_) {
            if (texture_origin_ != frame.textures.data() || resources_.textures.size() != frame.textures.size()) {
                throw std::runtime_error("Original effect image lifetime does not match uploaded assets");
            }
            return;
        }
        if (frame.textures.empty()) return;
        if (frame.textures.size() > static_cast<std::size_t>(std::numeric_limits<GLsizei>::max())) {
            throw std::runtime_error("Too many original effect images for OpenGL");
        }
        for (const auto& image : frame.textures) {
            if (image.face_count != 1 || !image.width || !image.height ||
                image.width > static_cast<std::uint32_t>(maximum_texture_) ||
                image.height > static_cast<std::uint32_t>(maximum_texture_) ||
                static_cast<std::uint64_t>(image.width) * image.height * 4 != image.rgba.size()) {
                throw std::runtime_error("Invalid original effect image dimensions or GPU texture limit exceeded");
            }
        }
        resources_.textures.resize(frame.textures.size());
        glGenTextures(static_cast<GLsizei>(resources_.textures.size()), resources_.textures.data());
        for (std::size_t i = 0; i < frame.textures.size(); ++i) {
            if (!resources_.textures[i]) throw std::runtime_error("OpenGL could not allocate original effect texture");
            const auto& image = frame.textures[i];
            glBindTexture(GL_TEXTURE_2D, resources_.textures[i]);
            // Original particle prep selects linear filtering and clamp addressing.
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            // All five actual original particle BMAPs allocate exactly one GPU level.
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, static_cast<GLsizei>(image.width),
                         static_cast<GLsizei>(image.height), 0, GL_RGBA, GL_UNSIGNED_BYTE, image.rgba.data());
        }
        texture_origin_ = frame.textures.data();
    }

    void update_sampler(const game::EffectFrame& frame) {
        if (sampler_initialized_ && source_anisotropy_raw_ == frame.source_anisotropy_raw &&
            sampler_texture_count_ == resources_.textures.size()) return;
        source_anisotropy_raw_ = frame.source_anisotropy_raw;
        sampler_anisotropy_level_ = source_anisotropy_raw_ != 0 && sampler_anisotropy_supported_
            ? maximum_sampler_anisotropy_ : 1;
        if (sampler_anisotropy_supported_) {
            for (const auto texture : resources_.textures) {
                glBindTexture(GL_TEXTURE_2D, texture);
                glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY_EXT, sampler_anisotropy_level_);
            }
        }
        sampler_texture_count_ = resources_.textures.size();
        sampler_initialized_ = true;
    }

    // Copies the bound framebuffer's depth (multisampled or not) into a sampled texture.
    bool copy_scene_depth(GLsizei width, GLsizei height) {
        if (!blit_framebuffer_ || width <= 0 || height <= 0) return false;
        if (!depth_fbo_ || depth_width_ != width || depth_height_ != height) {
            if (!depth_texture_) glGenTextures(1, &depth_texture_);
            glBindTexture(GL_TEXTURE_2D, depth_texture_);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_NONE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
            // Same format as the quality scene depth so the blit needs no conversion.
            glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, width, height, 0,
                         GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, nullptr);
            glBindTexture(GL_TEXTURE_2D, 0);
            if (!depth_fbo_) gen_framebuffers_(1, &depth_fbo_);
            GLint previous = 0;
            glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &previous);
            bind_framebuffer_(GL_DRAW_FRAMEBUFFER, depth_fbo_);
            framebuffer_texture_(GL_DRAW_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, depth_texture_, 0);
            glDrawBuffer(GL_NONE);
            const bool complete = framebuffer_status_(GL_DRAW_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
            bind_framebuffer_(GL_DRAW_FRAMEBUFFER, static_cast<GLuint>(previous));
            if (!complete) { blit_framebuffer_ = nullptr; return false; }
            depth_width_ = width;
            depth_height_ = height;
        }
        GLint draw = 0, read = 0;
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &draw);
        glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &read);
        bind_framebuffer_(GL_READ_FRAMEBUFFER, static_cast<GLuint>(draw));
        bind_framebuffer_(GL_DRAW_FRAMEBUFFER, depth_fbo_);
        blit_framebuffer_(0, 0, width, height, 0, 0, width, height, GL_DEPTH_BUFFER_BIT, GL_NEAREST);
        bind_framebuffer_(GL_DRAW_FRAMEBUFFER, static_cast<GLuint>(draw));
        bind_framebuffer_(GL_READ_FRAMEBUFFER, static_cast<GLuint>(read));
        ++soft_depth_copies_;
        return true;
    }

    void upload_geometry(const game::EffectFrame& frame) {
        if (uploaded_ && revision_ == frame.revision) {
            if (vertex_count_ != frame.vertices.size() || index_count_ != frame.indices.size()) {
                throw std::runtime_error("Original effect geometry changed without a revision");
            }
            return;
        }
        if (frame.vertices.size() > game::effect_vertex_capacity || frame.indices.size() > game::effect_index_capacity) {
            throw std::runtime_error("Original effect geometry exceeds source pool capacity");
        }
        for (const auto& vertex : frame.vertices) {
            for (const auto value : vertex.position) {
                if (!std::isfinite(value)) throw std::runtime_error("Original effect position is not finite");
            }
            for (const auto value : vertex.uv) {
                if (!std::isfinite(value)) throw std::runtime_error("Original effect UV is not finite");
            }
            for (const auto value : vertex.color) {
                if (!std::isfinite(value)) throw std::runtime_error("Original effect color is not finite");
            }
        }
        for (const auto index : frame.indices) {
            if (index >= frame.vertices.size()) throw std::runtime_error("Original effect vertex index out of range");
        }
        if (!frame.vertices.empty()) {
            gl_.glBufferSubData(GL_ARRAY_BUFFER, 0, static_cast<GLsizeiptr>(frame.vertices.size_bytes()), frame.vertices.data());
        }
        if (!frame.indices.empty()) {
            gl_.glBufferSubData(GL_ELEMENT_ARRAY_BUFFER, 0, static_cast<GLsizeiptr>(frame.indices.size_bytes()), frame.indices.data());
        }
        revision_ = frame.revision;
        vertex_count_ = frame.vertices.size();
        index_count_ = frame.indices.size();
        uploaded_ = true;
    }

public:
    // ANO1 requests a float-bit DWORD, not integer anisotropy 2; native capability
    // translation is supported by bounded Wine/llvmpipe observations only.
    static constexpr std::string_view unresolved_source_semantics =
        "Native maximum-capability anisotropy translation matches 18 bounded Wine/llvmpipe cases; "
        "this does not establish universal Windows-driver or internal-filter equivalence.";

    explicit OriginalEffectRenderer(InspectionGL& gl) : gl_(gl) {
        static_assert(std::is_standard_layout_v<game::EffectVertex>);
        glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maximum_texture_);
        if (maximum_texture_ <= 0) throw std::runtime_error("OpenGL original effect texture limit unavailable");
        sampler_anisotropy_supported_ =
            SDL_GL_ExtensionSupported("GL_EXT_texture_filter_anisotropic") ||
            SDL_GL_ExtensionSupported("GL_ARB_texture_filter_anisotropic");
        if (sampler_anisotropy_supported_) {
            glGetFloatv(GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT, &maximum_sampler_anisotropy_);
            if (!std::isfinite(maximum_sampler_anisotropy_) || maximum_sampler_anisotropy_ < 1) {
                sampler_anisotropy_supported_ = false;
                maximum_sampler_anisotropy_ = 1;
            }
        }
        const char* vertex_source =
            "#version 120\n"
            "attribute vec3 position; attribute vec2 uv; attribute vec4 color;\n"
            "uniform mat4 camera; varying vec2 texcoord; varying vec4 vertexColor;\n"
            "void main(){gl_Position=camera*vec4(position,1.0);texcoord=uv;vertexColor=color;}\n";
        const std::string fragment_source =
            std::string("#version 120\n") + rendering::quality::pbr_shader +
            "uniform sampler2D image; uniform bool alphaTest; uniform bool linearOutput;\n"
            // Enhanced only. softParams.x: 1/softness (0 off); projectionDepth: P[2][2], P[3][2], P[2][3], P[3][3].
            "uniform sampler2D sceneDepth; uniform vec4 softParams; uniform vec4 projectionDepth;\n"
            "uniform vec2 inverseViewport; uniform float glow;\n"
            "varying vec2 texcoord; varying vec4 vertexColor;\n"
            "float c4_view_depth(float d){float n=d*2.0-1.0;"
            "return abs((projectionDepth.y-n*projectionDepth.w)/(n*projectionDepth.z-projectionDepth.x));}\n"
            // Source vertices contain MODULATE2X scaling; the fixed-function result clamps before blending.
            // Active C4.wdl sets d3d_alpharef=100, overriding the engine default of 127.
            "void main(){vec4 result=vertexColor*texture2D(image,texcoord);result.rgb=clamp(result.rgb,0.0,1.0);"
            "if(alphaTest && result.a<100.0/255.0)discard;"
            "if(softParams.x>0.0){float scene=texture2D(sceneDepth,gl_FragCoord.xy*inverseViewport).r;"
            "result.a*=clamp((c4_view_depth(scene)-c4_view_depth(gl_FragCoord.z))*softParams.x,0.0,1.0);}"
            // Glow lifts only the hot, opaque core (by blended intensity), never the faint
            // low-alpha square around spark sprites whose texels are bright everywhere.
            "if(linearOutput){result.rgb=c4_quality_srgb_to_linear(result.rgb);"
            "if(glow!=1.0)result.rgb*=mix(1.0,glow,smoothstep(0.15,0.6,max(max(result.r,result.g),result.b)*result.a));}"
            "gl_FragColor=result;}\n";
        InspectionShader vertex{gl_, compile_inspection_shader(gl_, GL_VERTEX_SHADER, vertex_source)};
        InspectionShader fragment{gl_, compile_inspection_shader(gl_, GL_FRAGMENT_SHADER, fragment_source.c_str())};
        resources_.program = gl_.glCreateProgram();
        if (!resources_.program) throw std::runtime_error("OpenGL could not allocate original effect program");
        gl_.glAttachShader(resources_.program, vertex.id);
        gl_.glAttachShader(resources_.program, fragment.id);
        gl_.glBindAttribLocation(resources_.program, 0, "position");
        gl_.glBindAttribLocation(resources_.program, 1, "uv");
        gl_.glBindAttribLocation(resources_.program, 2, "color");
        gl_.glLinkProgram(resources_.program);
        GLint linked = GL_FALSE;
        gl_.glGetProgramiv(resources_.program, GL_LINK_STATUS, &linked);
        if (!linked) {
            std::array<char, 4096> message{};
            gl_.glGetProgramInfoLog(resources_.program, static_cast<GLsizei>(message.size()), nullptr, message.data());
            throw std::runtime_error("Original effect shader link: " + std::string(message.data()));
        }
        camera_location_ = gl_.glGetUniformLocation(resources_.program, "camera");
        alpha_test_location_ = gl_.glGetUniformLocation(resources_.program, "alphaTest");
        linear_output_location_ = gl_.glGetUniformLocation(resources_.program, "linearOutput");
        const GLint image_location = gl_.glGetUniformLocation(resources_.program, "image");
        if (camera_location_ < 0 || alpha_test_location_ < 0 || linear_output_location_ < 0 || image_location < 0) {
            throw std::runtime_error("Original effect shader uniform missing");
        }
        soft_location_ = gl_.glGetUniformLocation(resources_.program, "softParams");
        projection_location_ = gl_.glGetUniformLocation(resources_.program, "projectionDepth");
        viewport_location_ = gl_.glGetUniformLocation(resources_.program, "inverseViewport");
        glow_location_ = gl_.glGetUniformLocation(resources_.program, "glow");
        const GLint depth_location = gl_.glGetUniformLocation(resources_.program, "sceneDepth");
        gl_.glUseProgram(resources_.program);
        gl_.glUniform1i(image_location, 0);
        if (depth_location >= 0) gl_.glUniform1i(depth_location, 1);
        if (glow_location_ >= 0) gl_.glUniform1f(glow_location_, 1.f);
        gen_framebuffers_ = reinterpret_cast<PFNGLGENFRAMEBUFFERSPROC>(SDL_GL_GetProcAddress("glGenFramebuffers"));
        delete_framebuffers_ = reinterpret_cast<PFNGLDELETEFRAMEBUFFERSPROC>(SDL_GL_GetProcAddress("glDeleteFramebuffers"));
        bind_framebuffer_ = reinterpret_cast<PFNGLBINDFRAMEBUFFERPROC>(SDL_GL_GetProcAddress("glBindFramebuffer"));
        framebuffer_texture_ = reinterpret_cast<PFNGLFRAMEBUFFERTEXTURE2DPROC>(SDL_GL_GetProcAddress("glFramebufferTexture2D"));
        framebuffer_status_ = reinterpret_cast<PFNGLCHECKFRAMEBUFFERSTATUSPROC>(SDL_GL_GetProcAddress("glCheckFramebufferStatus"));
        blit_framebuffer_ = reinterpret_cast<PFNGLBLITFRAMEBUFFERPROC>(SDL_GL_GetProcAddress("glBlitFramebuffer"));
        if (!gen_framebuffers_ || !delete_framebuffers_ || !bind_framebuffer_ || !framebuffer_texture_ ||
            !framebuffer_status_ || soft_location_ < 0 || projection_location_ < 0 || viewport_location_ < 0)
            blit_framebuffer_ = nullptr; // Soft particles unavailable; hard edges as in the original.
        resources_.buffers.resize(2);
        gl_.glGenBuffers(2, resources_.buffers.data());
        if (!resources_.buffers[0] || !resources_.buffers[1]) {
            throw std::runtime_error("OpenGL could not allocate original effect buffers");
        }
        gl_.glBindBuffer(GL_ARRAY_BUFFER, resources_.buffers[0]);
        gl_.glBufferData(GL_ARRAY_BUFFER, game::effect_vertex_capacity * sizeof(game::EffectVertex), nullptr, GL_DYNAMIC_DRAW);
        gl_.glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, resources_.buffers[1]);
        gl_.glBufferData(GL_ELEMENT_ARRAY_BUFFER, game::effect_index_capacity * sizeof(std::uint32_t), nullptr, GL_DYNAMIC_DRAW);
    }

    ~OriginalEffectRenderer() {
        if (depth_fbo_ && delete_framebuffers_) delete_framebuffers_(1, &depth_fbo_);
        if (depth_texture_) glDeleteTextures(1, &depth_texture_);
    }
    OriginalEffectRenderer(const OriginalEffectRenderer&) = delete;
    OriginalEffectRenderer& operator=(const OriginalEffectRenderer&) = delete;
    OriginalEffectRenderer(OriginalEffectRenderer&&) = delete;
    OriginalEffectRenderer& operator=(OriginalEffectRenderer&&) = delete;

    // `style` applies only inside the Enhanced quality scene (linear_output or not); the
    // default style and the Original path draw exactly the recovered fixed-function result.
    void draw(const game::EffectFrame& frame, const rendering::CameraState& camera, bool linear_output = false,
              EffectStyle style = {}) {
        for (const auto& batch : frame.batches) {
            if (batch.texture_index >= frame.textures.size() || batch.first_index > frame.indices.size() ||
                batch.index_count > frame.indices.size() - batch.first_index || batch.index_count % 3 != 0) {
                throw std::runtime_error("Original effect batch image or triangle range invalid");
            }
        }
        gl_.glActiveTexture(GL_TEXTURE0);
        upload_images(frame);
        update_sampler(frame);
        gl_.glBindBuffer(GL_ARRAY_BUFFER, resources_.buffers[0]);
        gl_.glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, resources_.buffers[1]);
        upload_geometry(frame);
        if (frame.batches.empty()) return;
        gl_.glUseProgram(resources_.program);
        gl_.glUniformMatrix4fv(camera_location_, 1, GL_FALSE, camera.view_projection.data());
        gl_.glUniform1i(linear_output_location_, linear_output ? 1 : 0);
        bool soft = false;
        if (style.softness > 0.f && camera.projection_known && blit_framebuffer_) {
            GLint viewport[4]{};
            glGetIntegerv(GL_VIEWPORT, viewport);
            soft = viewport[0] == 0 && viewport[1] == 0 && copy_scene_depth(viewport[2], viewport[3]);
            if (soft) {
                const auto& p = camera.projection;
                const std::array<float, 4> depth{p[10], p[14], p[11], p[15]};
                const std::array<float, 2> inverse{1.f / static_cast<float>(viewport[2]), 1.f / static_cast<float>(viewport[3])};
                gl_.glUniform4fv(projection_location_, 1, depth.data());
                gl_.glUniform2fv(viewport_location_, 1, inverse.data());
                gl_.glActiveTexture(GL_TEXTURE1);
                glBindTexture(GL_TEXTURE_2D, depth_texture_);
                gl_.glActiveTexture(GL_TEXTURE0);
            }
        }
        if (soft_location_ >= 0) {
            const std::array<float, 4> params{soft ? 1.f / style.softness : 0.f, 0.f, 0.f, 0.f};
            gl_.glUniform4fv(soft_location_, 1, params.data());
        }
        struct UnbindDepth {
            InspectionGL& gl; bool active;
            ~UnbindDepth() {
                if (!active) return;
                gl.glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, 0); gl.glActiveTexture(GL_TEXTURE0);
            }
        } unbind_depth{gl_, soft};
        const bool glow = linear_output && style.glow_gain != 1.f && glow_location_ >= 0;
        if (glow_location_ >= 0) gl_.glUniform1f(glow_location_, 1.f);
        gl_.glEnableVertexAttribArray(0);
        gl_.glEnableVertexAttribArray(1);
        gl_.glEnableVertexAttribArray(2);
        gl_.glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(game::EffectVertex),
                                  reinterpret_cast<const void*>(offsetof(game::EffectVertex, position)));
        gl_.glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(game::EffectVertex),
                                  reinterpret_cast<const void*>(offsetof(game::EffectVertex, uv)));
        gl_.glVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, sizeof(game::EffectVertex),
                                  reinterpret_cast<const void*>(offsetof(game::EffectVertex, color)));
        glPushAttrib(GL_ENABLE_BIT | GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_POLYGON_BIT);
        struct RestoreState {
            InspectionGL& gl;
            ~RestoreState() { glPopAttrib(); gl.glDisableVertexAttribArray(2); }
        } restore{gl_};
        glEnable(GL_DEPTH_TEST);
        glDepthFunc(GL_LEQUAL);
        glDisable(GL_ALPHA_TEST);
        glDisable(GL_CULL_FACE);
        // Original particle prep explicitly disables fog; source diffuse is already unlit.
        glDisable(GL_FOG);
        gl_.glBlendEquation(GL_FUNC_ADD);
        for (const auto& batch : frame.batches) {
            if (!batch.index_count) continue;
            // bright preserves source identity; additive is the resolved blend flag.
            if (batch.transparent || batch.additive) {
                glEnable(GL_BLEND);
                glBlendFunc(GL_SRC_ALPHA, batch.additive ? GL_ONE : GL_ONE_MINUS_SRC_ALPHA);
            } else {
                glDisable(GL_BLEND);
            }
            glDepthMask(batch.depth_write ? GL_TRUE : GL_FALSE);
            gl_.glUniform1i(alpha_test_location_, batch.alpha_test ? 1 : 0);
            if (glow) gl_.glUniform1f(glow_location_, batch.bright ? style.glow_gain : 1.f);
            glBindTexture(GL_TEXTURE_2D, resources_.textures[batch.texture_index]);
            glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(batch.index_count), GL_UNSIGNED_INT,
                           reinterpret_cast<const void*>(static_cast<std::uintptr_t>(batch.first_index) * sizeof(std::uint32_t)));
            ++draw_calls_;
        }
    }

    std::uint64_t draw_calls() const noexcept { return draw_calls_; }
    std::uint64_t soft_depth_copies() const noexcept { return soft_depth_copies_; }
    std::int32_t source_anisotropy_raw() const noexcept { return source_anisotropy_raw_; }
    float sampler_anisotropy_level() const noexcept { return sampler_anisotropy_level_; }
    float sampler_anisotropy_maximum() const noexcept { return maximum_sampler_anisotropy_; }
    bool sampler_anisotropy_supported() const noexcept { return sampler_anisotropy_supported_; }
    std::string_view sampler_anisotropy_fallback_reason() const noexcept {
        return source_anisotropy_raw_ != 0 && !sampler_anisotropy_supported_
            ? "OpenGL anisotropic sampling unavailable or invalid maximum; original capability-guarded linear filtering"
            : "";
    }
};

} // namespace
} // namespace c4
