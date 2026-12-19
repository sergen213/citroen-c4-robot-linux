#pragma once

#include "core/render_scene.hpp"
#include "rendering/opengl/gl.hpp"
#include "rendering/quality/ModernEnvironment.hpp"
#include <chrono>
#include <cstdint>
#include <map>

namespace c4 {
namespace {

// Enhanced IBL cubes for the GL material program (RGBA16F, roughness mip chain from
// prepare_modern_environment). Prepared once per scene from every authored cube;
// the world environment is the lowest-index cube, as in the Vulkan scene and RT.
struct GlEnvironmentCube {
    GLuint prefiltered{};
    float max_level{};
};

class GlEnvironmentLibrary {
    std::map<std::uint32_t, GlEnvironmentCube> cubes_;
    const rendering::RenderScene* scene_{};
    double prepare_ms_{};
    std::size_t bytes_{};

    static GLuint upload(const assets::Image& image) {
        GLuint texture{};
        glGenTextures(1, &texture);
        glBindTexture(GL_TEXTURE_CUBE_MAP, texture);
        constexpr auto texel = rendering::quality::ModernEnvironment::texel_bytes;
        const auto face_bytes = [&](unsigned size) { return static_cast<std::size_t>(size) * size * texel; };
        for (unsigned face = 0; face < 6; ++face)
            glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + face, 0, GL_RGBA16F,
                         static_cast<GLsizei>(image.width), static_cast<GLsizei>(image.height), 0,
                         GL_RGBA, GL_HALF_FLOAT, image.rgba.data() + face * face_bytes(image.width));
        for (std::size_t level = 0; level < image.mip_levels.size(); ++level) {
            const auto& mip = image.mip_levels[level];
            for (unsigned face = 0; face < 6; ++face)
                glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + face, static_cast<GLint>(level + 1), GL_RGBA16F,
                             static_cast<GLsizei>(mip.width), static_cast<GLsizei>(mip.height), 0, GL_RGBA,
                             GL_HALF_FLOAT, image.mip_rgba.data() + mip.offset + face * face_bytes(mip.width));
        }
        glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_BASE_LEVEL, 0);
        glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAX_LEVEL, static_cast<GLint>(image.mip_levels.size()));
        return texture;
    }
    void release() noexcept {
        for (auto& [index, cube] : cubes_) glDeleteTextures(1, &cube.prefiltered);
        cubes_.clear();
        prepare_ms_ = 0;
        bytes_ = 0;
    }

public:
    GlEnvironmentLibrary() = default;
    GlEnvironmentLibrary(const GlEnvironmentLibrary&) = delete;
    GlEnvironmentLibrary& operator=(const GlEnvironmentLibrary&) = delete;
    ~GlEnvironmentLibrary() { release(); }

    // Caller restores its active texture unit and cube binding afterwards.
    void prepare(const rendering::RenderScene& scene) {
        if (scene_ != &scene) { release(); scene_ = &scene; }
        for (std::uint32_t index = 0; index < scene.gpu_textures.size(); ++index) {
            const auto& texture = scene.gpu_textures[index];
            if (texture.face_count != 6 || cubes_.contains(index)) continue;
            const auto start = std::chrono::steady_clock::now();
            const auto prepared = rendering::quality::prepare_modern_environment(texture);
            prepare_ms_ += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
            bytes_ += prepared.prefiltered.rgba.size() + prepared.prefiltered.mip_rgba.size();
            cubes_.emplace(index, GlEnvironmentCube{upload(prepared.prefiltered),
                                                    static_cast<float>(prepared.prefiltered.mip_levels.size())});
        }
    }
    const GlEnvironmentCube* world() const noexcept { return cubes_.empty() ? nullptr : &cubes_.begin()->second; }
    const GlEnvironmentCube* find(std::uint32_t texture) const noexcept {
        const auto found = cubes_.find(texture);
        return found == cubes_.end() ? nullptr : &found->second;
    }
    double prepare_ms() const noexcept { return prepare_ms_; }
    std::size_t bytes() const noexcept { return bytes_; }
};

} // namespace
} // namespace c4
