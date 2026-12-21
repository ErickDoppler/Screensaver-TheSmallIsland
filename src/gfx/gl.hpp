// A small OpenGL 3.3 core loader.
//
// The GL 1.1 entry points are exported by the system library (opengl32 on
// Windows, libGL on Linux) and are used straight from <GL/gl.h>. Everything
// newer is fetched through SDL at start-up.
//
// Each loaded function gets a pointer named `mc_glFoo` and a macro `glFoo`
// that redirects to it. The uniform prefix matters: mingw's GL/gl.h stops at
// 1.1 while the Khronos glext.h SDL ships declares prototypes for much more,
// and a plain `glFoo` pointer would collide with those declarations. The
// loader strips the prefix again when it asks SDL for the symbol.
#pragma once

#include <SDL3/SDL_opengl.h>

namespace mc::gl {

#define MC_GL_FUNCS(X)                                                   \
    /* ---- shaders and programs ---- */                                 \
    X(PFNGLCREATESHADERPROC, mc_glCreateShader)                          \
    X(PFNGLSHADERSOURCEPROC, mc_glShaderSource)                          \
    X(PFNGLCOMPILESHADERPROC, mc_glCompileShader)                        \
    X(PFNGLGETSHADERIVPROC, mc_glGetShaderiv)                            \
    X(PFNGLGETSHADERINFOLOGPROC, mc_glGetShaderInfoLog)                  \
    X(PFNGLDELETESHADERPROC, mc_glDeleteShader)                          \
    X(PFNGLCREATEPROGRAMPROC, mc_glCreateProgram)                        \
    X(PFNGLATTACHSHADERPROC, mc_glAttachShader)                          \
    X(PFNGLLINKPROGRAMPROC, mc_glLinkProgram)                            \
    X(PFNGLGETPROGRAMIVPROC, mc_glGetProgramiv)                          \
    X(PFNGLGETPROGRAMINFOLOGPROC, mc_glGetProgramInfoLog)                \
    X(PFNGLUSEPROGRAMPROC, mc_glUseProgram)                              \
    X(PFNGLDELETEPROGRAMPROC, mc_glDeleteProgram)                        \
    X(PFNGLBINDATTRIBLOCATIONPROC, mc_glBindAttribLocation)              \
    X(PFNGLGETATTRIBLOCATIONPROC, mc_glGetAttribLocation)                \
    X(PFNGLBINDFRAGDATALOCATIONPROC, mc_glBindFragDataLocation)          \
    /* ---- uniforms ---- */                                             \
    X(PFNGLGETUNIFORMLOCATIONPROC, mc_glGetUniformLocation)              \
    X(PFNGLUNIFORM1IPROC, mc_glUniform1i)                                \
    X(PFNGLUNIFORM1IVPROC, mc_glUniform1iv)                              \
    X(PFNGLUNIFORM1FPROC, mc_glUniform1f)                                \
    X(PFNGLUNIFORM1FVPROC, mc_glUniform1fv)                              \
    X(PFNGLUNIFORM2FPROC, mc_glUniform2f)                                \
    X(PFNGLUNIFORM2FVPROC, mc_glUniform2fv)                              \
    X(PFNGLUNIFORM3FPROC, mc_glUniform3f)                                \
    X(PFNGLUNIFORM3FVPROC, mc_glUniform3fv)                              \
    X(PFNGLUNIFORM4FPROC, mc_glUniform4f)                                \
    X(PFNGLUNIFORM4FVPROC, mc_glUniform4fv)                              \
    X(PFNGLUNIFORMMATRIX3FVPROC, mc_glUniformMatrix3fv)                  \
    X(PFNGLUNIFORMMATRIX4FVPROC, mc_glUniformMatrix4fv)                  \
    /* ---- vertex arrays and buffers ---- */                            \
    X(PFNGLGENVERTEXARRAYSPROC, mc_glGenVertexArrays)                    \
    X(PFNGLBINDVERTEXARRAYPROC, mc_glBindVertexArray)                    \
    X(PFNGLDELETEVERTEXARRAYSPROC, mc_glDeleteVertexArrays)              \
    X(PFNGLGENBUFFERSPROC, mc_glGenBuffers)                              \
    X(PFNGLBINDBUFFERPROC, mc_glBindBuffer)                              \
    X(PFNGLBUFFERDATAPROC, mc_glBufferData)                              \
    X(PFNGLBUFFERSUBDATAPROC, mc_glBufferSubData)                        \
    X(PFNGLMAPBUFFERRANGEPROC, mc_glMapBufferRange)                     \
    X(PFNGLUNMAPBUFFERPROC, mc_glUnmapBuffer)                           \
    X(PFNGLDELETEBUFFERSPROC, mc_glDeleteBuffers)                        \
    X(PFNGLENABLEVERTEXATTRIBARRAYPROC, mc_glEnableVertexAttribArray)    \
    X(PFNGLDISABLEVERTEXATTRIBARRAYPROC, mc_glDisableVertexAttribArray)  \
    X(PFNGLVERTEXATTRIBPOINTERPROC, mc_glVertexAttribPointer)            \
    X(PFNGLVERTEXATTRIBIPOINTERPROC, mc_glVertexAttribIPointer)          \
    X(PFNGLVERTEXATTRIBDIVISORPROC, mc_glVertexAttribDivisor)            \
    /* ---- instanced drawing ---- */                                    \
    X(PFNGLDRAWARRAYSINSTANCEDPROC, mc_glDrawArraysInstanced)            \
    X(PFNGLDRAWELEMENTSINSTANCEDPROC, mc_glDrawElementsInstanced)        \
    /* ---- framebuffers ---- */                                         \
    X(PFNGLGENFRAMEBUFFERSPROC, mc_glGenFramebuffers)                    \
    X(PFNGLBINDFRAMEBUFFERPROC, mc_glBindFramebuffer)                    \
    X(PFNGLFRAMEBUFFERTEXTURE2DPROC, mc_glFramebufferTexture2D)          \
    X(PFNGLCHECKFRAMEBUFFERSTATUSPROC, mc_glCheckFramebufferStatus)      \
    X(PFNGLDELETEFRAMEBUFFERSPROC, mc_glDeleteFramebuffers)              \
    X(PFNGLGENRENDERBUFFERSPROC, mc_glGenRenderbuffers)                  \
    X(PFNGLBINDRENDERBUFFERPROC, mc_glBindRenderbuffer)                  \
    X(PFNGLRENDERBUFFERSTORAGEPROC, mc_glRenderbufferStorage)            \
    X(PFNGLFRAMEBUFFERRENDERBUFFERPROC, mc_glFramebufferRenderbuffer)    \
    X(PFNGLDELETERENDERBUFFERSPROC, mc_glDeleteRenderbuffers)            \
    X(PFNGLBLITFRAMEBUFFERPROC, mc_glBlitFramebuffer)                    \
    X(PFNGLDRAWBUFFERSPROC, mc_glDrawBuffers)                            \
    X(PFNGLCLEARBUFFERFVPROC, mc_glClearBufferfv)                        \
    /* ---- textures and state ---- */                                   \
    X(PFNGLACTIVETEXTUREPROC, mc_glActiveTexture)                        \
    X(PFNGLGENERATEMIPMAPPROC, mc_glGenerateMipmap)                      \
    X(PFNGLTEXIMAGE3DPROC, mc_glTexImage3D)                              \
    X(PFNGLTEXSUBIMAGE3DPROC, mc_glTexSubImage3D)                              \
    X(PFNGLBLENDFUNCSEPARATEPROC, mc_glBlendFuncSeparate)                \
    X(PFNGLBLENDEQUATIONPROC, mc_glBlendEquation)                        \
    X(PFNGLBLENDCOLORPROC, mc_glBlendColor)                              \
    X(PFNGLGETSTRINGIPROC, mc_glGetStringi)                              \
    X(PFNGLCOPYBUFFERSUBDATAPROC, mc_glCopyBufferSubData)                \
    /* ---- sync ---- */                                                 \
    X(PFNGLFENCESYNCPROC, mc_glFenceSync)                                \
    X(PFNGLCLIENTWAITSYNCPROC, mc_glClientWaitSync)                      \
    X(PFNGLDELETESYNCPROC, mc_glDeleteSync)                              \
    /* ---- timer queries, for the dynamic resolution ---- */           \
    X(PFNGLGENQUERIESPROC, mc_glGenQueries)                              \
    X(PFNGLDELETEQUERIESPROC, mc_glDeleteQueries)                        \
    X(PFNGLBEGINQUERYPROC, mc_glBeginQuery)                              \
    X(PFNGLENDQUERYPROC, mc_glEndQuery)                                  \
    X(PFNGLGETQUERYOBJECTIVPROC, mc_glGetQueryObjectiv)                  \
    X(PFNGLGETQUERYOBJECTUI64VPROC, mc_glGetQueryObjectui64v)                \
    X(PFNGLQUERYCOUNTERPROC, mc_glQueryCounter)

#define MC_GL_DECLARE(type, name) extern type name;
MC_GL_FUNCS(MC_GL_DECLARE)
#undef MC_GL_DECLARE

// Program binaries (GL 4.1 / ARB_get_program_binary): optional. A driver without them just compiles its shaders every launch.
extern PFNGLGETPROGRAMBINARYPROC mc_glGetProgramBinary;
extern PFNGLPROGRAMBINARYPROC mc_glProgramBinary;
extern PFNGLPROGRAMPARAMETERIPROC mc_glProgramParameteri;
bool programBinariesSupported();
// Indirect multi-draw with a first instance (ARB_base_instance, ARB_multi_draw_indirect): optional. With it the city's buildings stay on the
// GPU between frames; without it they are gathered and sent each frame.
extern PFNGLMULTIDRAWELEMENTSINDIRECTPROC mc_glMultiDrawElementsIndirect;
bool multiDrawIndirectSupported();
// Both eyes in one pass (GL_OVR_multiview2) and a copy between images (GL 4.3 / ARB_copy_image): optional. With both, a headset's buildings
// are drawn once for the two eyes into a two-layer target, and each eye's pass takes its layer (Renderer::drawMassesStereo).
using MultiviewProc = void(APIENTRY*)(GLenum target, GLenum attachment, GLuint texture, GLint level, GLint baseViewIndex, GLsizei numViews);
using CopyImageProc = void(APIENTRY*)(GLuint srcName, GLenum srcTarget, GLint srcLevel, GLint srcX, GLint srcY, GLint srcZ, GLuint dstName, GLenum dstTarget,
                                      GLint dstLevel, GLint dstX, GLint dstY, GLint dstZ, GLsizei width, GLsizei height, GLsizei depth);
extern MultiviewProc mc_glFramebufferTextureMultiviewOVR;
extern CopyImageProc mc_glCopyImageSubData;
bool multiviewSupported();

// Returns nullptr on success, or the name of the first function the driver
// did not have.
const char* loadFunctions();

// Logs and clears any pending GL error. Returns true if there was one.
bool checkError(const char* where);

}  // namespace mc::gl

// The redirect macros. Everything above is reached by its plain GL name.
#define glCreateShader mc::gl::mc_glCreateShader
#define glGetProgramBinary mc::gl::mc_glGetProgramBinary
#define glProgramBinary mc::gl::mc_glProgramBinary
#define glProgramParameteri mc::gl::mc_glProgramParameteri
#define glShaderSource mc::gl::mc_glShaderSource
#define glCompileShader mc::gl::mc_glCompileShader
#define glGetShaderiv mc::gl::mc_glGetShaderiv
#define glGetShaderInfoLog mc::gl::mc_glGetShaderInfoLog
#define glDeleteShader mc::gl::mc_glDeleteShader
#define glCreateProgram mc::gl::mc_glCreateProgram
#define glAttachShader mc::gl::mc_glAttachShader
#define glLinkProgram mc::gl::mc_glLinkProgram
#define glGetProgramiv mc::gl::mc_glGetProgramiv
#define glGetProgramInfoLog mc::gl::mc_glGetProgramInfoLog
#define glUseProgram mc::gl::mc_glUseProgram
#define glDeleteProgram mc::gl::mc_glDeleteProgram
#define glBindAttribLocation mc::gl::mc_glBindAttribLocation
#define glGetAttribLocation mc::gl::mc_glGetAttribLocation
#define glBindFragDataLocation mc::gl::mc_glBindFragDataLocation
#define glGetUniformLocation mc::gl::mc_glGetUniformLocation
#define glUniform1i mc::gl::mc_glUniform1i
#define glUniform1iv mc::gl::mc_glUniform1iv
#define glUniform1f mc::gl::mc_glUniform1f
#define glUniform1fv mc::gl::mc_glUniform1fv
#define glUniform2f mc::gl::mc_glUniform2f
#define glUniform2fv mc::gl::mc_glUniform2fv
#define glUniform3f mc::gl::mc_glUniform3f
#define glUniform3fv mc::gl::mc_glUniform3fv
#define glUniform4f mc::gl::mc_glUniform4f
#define glUniform4fv mc::gl::mc_glUniform4fv
#define glUniformMatrix3fv mc::gl::mc_glUniformMatrix3fv
#define glUniformMatrix4fv mc::gl::mc_glUniformMatrix4fv
#define glGenVertexArrays mc::gl::mc_glGenVertexArrays
#define glBindVertexArray mc::gl::mc_glBindVertexArray
#define glDeleteVertexArrays mc::gl::mc_glDeleteVertexArrays
#define glGenBuffers mc::gl::mc_glGenBuffers
#define glBindBuffer mc::gl::mc_glBindBuffer
#define glBufferData mc::gl::mc_glBufferData
#define glBufferSubData mc::gl::mc_glBufferSubData
#define glMapBufferRange mc::gl::mc_glMapBufferRange
#define glUnmapBuffer mc::gl::mc_glUnmapBuffer
#define glDeleteBuffers mc::gl::mc_glDeleteBuffers
#define glEnableVertexAttribArray mc::gl::mc_glEnableVertexAttribArray
#define glDisableVertexAttribArray mc::gl::mc_glDisableVertexAttribArray
#define glVertexAttribPointer mc::gl::mc_glVertexAttribPointer
#define glVertexAttribIPointer mc::gl::mc_glVertexAttribIPointer
#define glVertexAttribDivisor mc::gl::mc_glVertexAttribDivisor
#define glDrawArraysInstanced mc::gl::mc_glDrawArraysInstanced
#define glDrawElementsInstanced mc::gl::mc_glDrawElementsInstanced
#define glGenFramebuffers mc::gl::mc_glGenFramebuffers
#define glBindFramebuffer mc::gl::mc_glBindFramebuffer
#define glFramebufferTexture2D mc::gl::mc_glFramebufferTexture2D
#define glCheckFramebufferStatus mc::gl::mc_glCheckFramebufferStatus
#define glDeleteFramebuffers mc::gl::mc_glDeleteFramebuffers
#define glGenRenderbuffers mc::gl::mc_glGenRenderbuffers
#define glBindRenderbuffer mc::gl::mc_glBindRenderbuffer
#define glRenderbufferStorage mc::gl::mc_glRenderbufferStorage
#define glFramebufferRenderbuffer mc::gl::mc_glFramebufferRenderbuffer
#define glDeleteRenderbuffers mc::gl::mc_glDeleteRenderbuffers
#define glBlitFramebuffer mc::gl::mc_glBlitFramebuffer
#define glDrawBuffers mc::gl::mc_glDrawBuffers
#define glClearBufferfv mc::gl::mc_glClearBufferfv
#define glActiveTexture mc::gl::mc_glActiveTexture
#define glGenerateMipmap mc::gl::mc_glGenerateMipmap
#define glTexImage3D mc::gl::mc_glTexImage3D
#define glTexSubImage3D mc::gl::mc_glTexSubImage3D
#define glBlendFuncSeparate mc::gl::mc_glBlendFuncSeparate
#define glBlendEquation mc::gl::mc_glBlendEquation
#define glBlendColor mc::gl::mc_glBlendColor
#define glGetStringi mc::gl::mc_glGetStringi
#define glCopyBufferSubData mc::gl::mc_glCopyBufferSubData
#define glMultiDrawElementsIndirect mc::gl::mc_glMultiDrawElementsIndirect
#define glFenceSync mc::gl::mc_glFenceSync
#define glClientWaitSync mc::gl::mc_glClientWaitSync
#define glDeleteSync mc::gl::mc_glDeleteSync
#define glGenQueries mc::gl::mc_glGenQueries
#define glDeleteQueries mc::gl::mc_glDeleteQueries
#define glBeginQuery mc::gl::mc_glBeginQuery
#define glEndQuery mc::gl::mc_glEndQuery
#define glGetQueryObjectiv mc::gl::mc_glGetQueryObjectiv
#define glGetQueryObjectui64v mc::gl::mc_glGetQueryObjectui64v
#define glQueryCounter mc::gl::mc_glQueryCounter
