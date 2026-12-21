#include "gfx/gl.hpp"

#include <SDL3/SDL.h>

#include <cstdlib>
#include <cstring>

#include "core/log.hpp"

// The macros in gl.hpp would rewrite the definitions below into themselves.
#undef glCreateShader
#undef glGetProgramBinary
#undef glProgramBinary
#undef glProgramParameteri
#undef glShaderSource
#undef glCompileShader
#undef glGetShaderiv
#undef glGetShaderInfoLog
#undef glDeleteShader
#undef glCreateProgram
#undef glAttachShader
#undef glLinkProgram
#undef glGetProgramiv
#undef glGetProgramInfoLog
#undef glUseProgram
#undef glDeleteProgram
#undef glBindAttribLocation
#undef glGetAttribLocation
#undef glBindFragDataLocation
#undef glGetUniformLocation
#undef glUniform1i
#undef glUniform1iv
#undef glUniform1f
#undef glUniform1fv
#undef glUniform2f
#undef glUniform2fv
#undef glUniform3f
#undef glUniform3fv
#undef glUniform4f
#undef glUniform4fv
#undef glUniformMatrix3fv
#undef glUniformMatrix4fv
#undef glGenVertexArrays
#undef glBindVertexArray
#undef glDeleteVertexArrays
#undef glGenBuffers
#undef glBindBuffer
#undef glBufferData
#undef glBufferSubData
#undef glMapBufferRange
#undef glUnmapBuffer
#undef glDeleteBuffers
#undef glEnableVertexAttribArray
#undef glDisableVertexAttribArray
#undef glVertexAttribPointer
#undef glVertexAttribIPointer
#undef glVertexAttribDivisor
#undef glDrawArraysInstanced
#undef glDrawElementsInstanced
#undef glGenFramebuffers
#undef glBindFramebuffer
#undef glFramebufferTexture2D
#undef glCheckFramebufferStatus
#undef glDeleteFramebuffers
#undef glGenRenderbuffers
#undef glBindRenderbuffer
#undef glRenderbufferStorage
#undef glFramebufferRenderbuffer
#undef glDeleteRenderbuffers
#undef glBlitFramebuffer
#undef glDrawBuffers
#undef glClearBufferfv
#undef glActiveTexture
#undef glGenerateMipmap
#undef glTexImage3D
#undef glTexSubImage3D
#undef glBlendFuncSeparate
#undef glBlendEquation
#undef glBlendColor
#undef glGetStringi
#undef glCopyBufferSubData
#undef glMultiDrawElementsIndirect
#undef glFenceSync
#undef glClientWaitSync
#undef glDeleteSync
#undef glGenQueries
#undef glDeleteQueries
#undef glBeginQuery
#undef glEndQuery
#undef glGetQueryObjectiv
#undef glGetQueryObjectui64v
#undef glQueryCounter

namespace mc::gl {

#define MC_GL_DEFINE(type, name) type name = nullptr;
MC_GL_FUNCS(MC_GL_DEFINE)
#undef MC_GL_DEFINE

PFNGLGETPROGRAMBINARYPROC mc_glGetProgramBinary = nullptr;
PFNGLPROGRAMBINARYPROC mc_glProgramBinary = nullptr;
PFNGLPROGRAMPARAMETERIPROC mc_glProgramParameteri = nullptr;
static bool g_binaries = false;
PFNGLMULTIDRAWELEMENTSINDIRECTPROC mc_glMultiDrawElementsIndirect = nullptr;
static bool g_multiDraw = false;
bool multiDrawIndirectSupported() { return g_multiDraw; }
MultiviewProc mc_glFramebufferTextureMultiviewOVR = nullptr;
CopyImageProc mc_glCopyImageSubData = nullptr;
static bool g_multiview = false;
bool multiviewSupported() { return g_multiview; }
bool programBinariesSupported() { return g_binaries; }

namespace {
// "mc_glBindBuffer" is asked for as "glBindBuffer".
const char* stripPrefix(const char* name) {
    return (name[0] == 'm' && name[1] == 'c' && name[2] == '_') ? name + 3 : name;
}
}  // namespace

const char* loadFunctions() {
#define MC_GL_LOAD(type, name)                                                        \
    name = reinterpret_cast<type>(SDL_GL_GetProcAddress(stripPrefix(#name)));         \
    if (!name) return stripPrefix(#name);
    MC_GL_FUNCS(MC_GL_LOAD)
#undef MC_GL_LOAD
    // The program binaries, if the driver has them (the game runs without).
    mc_glGetProgramBinary = reinterpret_cast<PFNGLGETPROGRAMBINARYPROC>(SDL_GL_GetProcAddress("glGetProgramBinary"));
    mc_glProgramBinary = reinterpret_cast<PFNGLPROGRAMBINARYPROC>(SDL_GL_GetProcAddress("glProgramBinary"));
    mc_glProgramParameteri = reinterpret_cast<PFNGLPROGRAMPARAMETERIPROC>(SDL_GL_GetProcAddress("glProgramParameteri"));
    g_binaries = mc_glGetProgramBinary && mc_glProgramBinary && mc_glProgramParameteri;
    {
        // Indirect drawing with a first instance: both extensions named, or the version that has them in it.
        GLint n = 0;
        glGetIntegerv(GL_NUM_EXTENSIONS, &n);
        bool baseInstance = false, multiDraw = false, multiview = false, copyImage = false;
        for (GLint i = 0; i < n; ++i) {
            const char* e = reinterpret_cast<const char*>(mc_glGetStringi(GL_EXTENSIONS, static_cast<GLuint>(i)));
            if (!e) continue;
            baseInstance = baseInstance || std::strcmp(e, "GL_ARB_base_instance") == 0;
            multiDraw = multiDraw || std::strcmp(e, "GL_ARB_multi_draw_indirect") == 0;
            multiview = multiview || std::strcmp(e, "GL_OVR_multiview2") == 0;
            copyImage = copyImage || std::strcmp(e, "GL_ARB_copy_image") == 0;
        }
        mc_glFramebufferTextureMultiviewOVR = reinterpret_cast<MultiviewProc>(SDL_GL_GetProcAddress("glFramebufferTextureMultiviewOVR"));
        mc_glCopyImageSubData = reinterpret_cast<CopyImageProc>(SDL_GL_GetProcAddress("glCopyImageSubData"));
        g_multiview = multiview && copyImage && mc_glFramebufferTextureMultiviewOVR != nullptr && mc_glCopyImageSubData != nullptr && std::getenv("MC_NO_MULTIVIEW") == nullptr;
        logMessage("gl: multiview %s", g_multiview ? "supported (a headset's buildings are drawn once for both eyes)" : "not supported (or MC_NO_MULTIVIEW)");
        mc_glMultiDrawElementsIndirect = reinterpret_cast<PFNGLMULTIDRAWELEMENTSINDIRECTPROC>(SDL_GL_GetProcAddress("glMultiDrawElementsIndirect"));
        g_multiDraw = baseInstance && multiDraw && mc_glMultiDrawElementsIndirect != nullptr;
        logMessage("gl: indirect multi-draw %s", g_multiDraw ? "supported (the city's buildings stay on the GPU)" : "not supported (the city's buildings are sent each frame)");
    }
    logMessage("gl: program binaries %s", g_binaries ? "supported (shader cache on)" : "not supported (shaders compile each launch)");
    return nullptr;
}

bool checkError(const char* where) {
    GLenum e = glGetError();
    if (e == GL_NO_ERROR) return false;
    do {
        logMessage("GL error 0x%04X at %s", static_cast<unsigned>(e), where);
        e = glGetError();
    } while (e != GL_NO_ERROR);
    return true;
}

}  // namespace mc::gl
