#pragma once

#include <SDL3/SDL.h>
#include <SDL3/SDL_opengl.h>
#include <SDL3/SDL_opengl_glext.h>
#include <array>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

namespace c4 {
namespace {

template<class Function>
Function gl_function(const char* name) {
    auto address = SDL_GL_GetProcAddress(name);
    if (!address) throw std::runtime_error(std::string(name) + ": " + SDL_GetError());
    return reinterpret_cast<Function>(address);
}

struct InspectionGL {
#define C4_GL_FUNCTION(type, name) type name = gl_function<type>(#name)
    C4_GL_FUNCTION(PFNGLGENBUFFERSPROC, glGenBuffers);
    C4_GL_FUNCTION(PFNGLDELETEBUFFERSPROC, glDeleteBuffers);
    C4_GL_FUNCTION(PFNGLBINDBUFFERPROC, glBindBuffer);
    C4_GL_FUNCTION(PFNGLBUFFERDATAPROC, glBufferData);
    C4_GL_FUNCTION(PFNGLACTIVETEXTUREPROC, glActiveTexture);
    C4_GL_FUNCTION(PFNGLBUFFERSUBDATAPROC, glBufferSubData);
    C4_GL_FUNCTION(PFNGLCOMPRESSEDTEXIMAGE2DPROC, glCompressedTexImage2D);
    C4_GL_FUNCTION(PFNGLCREATESHADERPROC, glCreateShader);
    C4_GL_FUNCTION(PFNGLDELETESHADERPROC, glDeleteShader);
    C4_GL_FUNCTION(PFNGLSHADERSOURCEPROC, glShaderSource);
    C4_GL_FUNCTION(PFNGLCOMPILESHADERPROC, glCompileShader);
    C4_GL_FUNCTION(PFNGLGETSHADERIVPROC, glGetShaderiv);
    C4_GL_FUNCTION(PFNGLGETSHADERINFOLOGPROC, glGetShaderInfoLog);
    C4_GL_FUNCTION(PFNGLCREATEPROGRAMPROC, glCreateProgram);
    C4_GL_FUNCTION(PFNGLDELETEPROGRAMPROC, glDeleteProgram);
    C4_GL_FUNCTION(PFNGLATTACHSHADERPROC, glAttachShader);
    C4_GL_FUNCTION(PFNGLBINDATTRIBLOCATIONPROC, glBindAttribLocation);
    C4_GL_FUNCTION(PFNGLLINKPROGRAMPROC, glLinkProgram);
    C4_GL_FUNCTION(PFNGLGETPROGRAMIVPROC, glGetProgramiv);
    C4_GL_FUNCTION(PFNGLGETPROGRAMINFOLOGPROC, glGetProgramInfoLog);
    C4_GL_FUNCTION(PFNGLUSEPROGRAMPROC, glUseProgram);
    C4_GL_FUNCTION(PFNGLGETUNIFORMLOCATIONPROC, glGetUniformLocation);
    C4_GL_FUNCTION(PFNGLUNIFORMMATRIX4FVPROC, glUniformMatrix4fv);
    C4_GL_FUNCTION(PFNGLUNIFORM1IPROC, glUniform1i);
    C4_GL_FUNCTION(PFNGLUNIFORM4FVPROC, glUniform4fv);
    C4_GL_FUNCTION(PFNGLBLENDEQUATIONPROC, glBlendEquation);
    C4_GL_FUNCTION(PFNGLUNIFORM1FPROC, glUniform1f);
    C4_GL_FUNCTION(PFNGLUNIFORM2FVPROC, glUniform2fv);
    C4_GL_FUNCTION(PFNGLUNIFORM3FVPROC, glUniform3fv);
    C4_GL_FUNCTION(PFNGLDISABLEVERTEXATTRIBARRAYPROC, glDisableVertexAttribArray);
    C4_GL_FUNCTION(PFNGLVERTEXATTRIB2FPROC, glVertexAttrib2f);
    C4_GL_FUNCTION(PFNGLVERTEXATTRIB3FPROC, glVertexAttrib3f);
    C4_GL_FUNCTION(PFNGLVERTEXATTRIB4FPROC, glVertexAttrib4f);
    C4_GL_FUNCTION(PFNGLGENFRAMEBUFFERSEXTPROC, glGenFramebuffersEXT);
    C4_GL_FUNCTION(PFNGLDELETEFRAMEBUFFERSEXTPROC, glDeleteFramebuffersEXT);
    C4_GL_FUNCTION(PFNGLBINDFRAMEBUFFEREXTPROC, glBindFramebufferEXT);
    C4_GL_FUNCTION(PFNGLCHECKFRAMEBUFFERSTATUSEXTPROC, glCheckFramebufferStatusEXT);
    C4_GL_FUNCTION(PFNGLFRAMEBUFFERTEXTURE2DEXTPROC, glFramebufferTexture2DEXT);
    C4_GL_FUNCTION(PFNGLGENRENDERBUFFERSEXTPROC, glGenRenderbuffersEXT);
    C4_GL_FUNCTION(PFNGLDELETERENDERBUFFERSEXTPROC, glDeleteRenderbuffersEXT);
    C4_GL_FUNCTION(PFNGLBINDRENDERBUFFEREXTPROC, glBindRenderbufferEXT);
    C4_GL_FUNCTION(PFNGLRENDERBUFFERSTORAGEEXTPROC, glRenderbufferStorageEXT);
    C4_GL_FUNCTION(PFNGLFRAMEBUFFERRENDERBUFFEREXTPROC, glFramebufferRenderbufferEXT);
    C4_GL_FUNCTION(PFNGLENABLEVERTEXATTRIBARRAYPROC, glEnableVertexAttribArray);
    C4_GL_FUNCTION(PFNGLVERTEXATTRIBPOINTERPROC, glVertexAttribPointer);
    C4_GL_FUNCTION(PFNGLGENVERTEXARRAYSPROC, glGenVertexArrays);
    C4_GL_FUNCTION(PFNGLDELETEVERTEXARRAYSPROC, glDeleteVertexArrays);
    C4_GL_FUNCTION(PFNGLBINDVERTEXARRAYPROC, glBindVertexArray);
    C4_GL_FUNCTION(PFNGLDRAWELEMENTSBASEVERTEXPROC, glDrawElementsBaseVertex);
#undef C4_GL_FUNCTION
};

// Skips glUniform* writes whose bits equal the last value written to the same
// location of ONE program. Valid only while every uniform write to that program
// goes through this cache and the program is never relinked. Location -1 is a
// GL no-op, so it is skipped outright.
class UniformCache {
    InspectionGL& gl_;
    struct Value {
        std::uint32_t bytes{};
        std::array<std::uint32_t, 16> bits{};
    };
    std::vector<Value> values_;
    bool unchanged(GLint location, const void* data, std::uint32_t bytes) {
        const auto index = static_cast<std::size_t>(location);
        if (index >= values_.size()) values_.resize(index + 1);
        auto& value = values_[index];
        if (value.bytes == bytes && std::memcmp(value.bits.data(), data, bytes) == 0) return true;
        value.bytes = bytes;
        std::memcpy(value.bits.data(), data, bytes);
        return false;
    }

public:
    explicit UniformCache(InspectionGL& gl) : gl_(gl) {}
    void reset() { values_.clear(); }
    void integer(GLint location, GLint value) {
        if (location >= 0 && !unchanged(location, &value, sizeof value)) gl_.glUniform1i(location, value);
    }
    void scalar(GLint location, GLfloat value) {
        if (location >= 0 && !unchanged(location, &value, sizeof value)) gl_.glUniform1f(location, value);
    }
    void vec2(GLint location, const GLfloat* value) {
        if (location >= 0 && !unchanged(location, value, 2 * sizeof(GLfloat))) gl_.glUniform2fv(location, 1, value);
    }
    void vec3(GLint location, const GLfloat* value) {
        if (location >= 0 && !unchanged(location, value, 3 * sizeof(GLfloat))) gl_.glUniform3fv(location, 1, value);
    }
    void vec4(GLint location, const GLfloat* value) {
        if (location >= 0 && !unchanged(location, value, 4 * sizeof(GLfloat))) gl_.glUniform4fv(location, 1, value);
    }
    void mat4(GLint location, const GLfloat* value) {
        if (location >= 0 && !unchanged(location, value, 16 * sizeof(GLfloat)))
            gl_.glUniformMatrix4fv(location, 1, GL_FALSE, value);
    }
};

struct InspectionResources {
    InspectionGL& gl;
    std::vector<GLuint> buffers;
    std::vector<GLuint> textures;
    std::vector<GLuint> vertex_arrays;
    GLuint program = 0;
    ~InspectionResources() {
        if (!vertex_arrays.empty())
            gl.glDeleteVertexArrays(static_cast<GLsizei>(vertex_arrays.size()), vertex_arrays.data());
        if (!buffers.empty()) gl.glDeleteBuffers(static_cast<GLsizei>(buffers.size()), buffers.data());
        if (!textures.empty()) glDeleteTextures(static_cast<GLsizei>(textures.size()), textures.data());
        if (program) gl.glDeleteProgram(program);
    }
};

struct InspectionShader {
    InspectionGL& gl;
    GLuint id;
    ~InspectionShader() { if (id) gl.glDeleteShader(id); }
};

inline GLuint compile_inspection_shader(InspectionGL& gl, GLenum type, const char* source) {
    const GLuint id = gl.glCreateShader(type);
    if (!id) throw std::runtime_error("OpenGL could not allocate inspection shader");
    InspectionShader shader{gl, id};
    gl.glShaderSource(id, 1, &source, nullptr);
    gl.glCompileShader(id);
    GLint success = GL_FALSE;
    gl.glGetShaderiv(id, GL_COMPILE_STATUS, &success);
    if (!success) {
        std::array<char, 4096> message{};
        gl.glGetShaderInfoLog(id, static_cast<GLsizei>(message.size()), nullptr, message.data());
        throw std::runtime_error("Inspection shader compilation: " + std::string(message.data()));
    }
    shader.id = 0;
    return id;
}

} // namespace
} // namespace c4
