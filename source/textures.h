#pragma once
#include <vitaGL.h>

void textures_open(void);
void textures_report(void);
void textures_watch(void); // before the first texture, for the names
const char *textures_name(unsigned t); // for the frame diagnostic
void textures_frame(void); // a frame was presented
void ib2_glCompressedTexImage2D(GLenum target, GLint level, GLenum fmt, GLsizei w, GLsizei h, GLint border,
                                GLsizei size, const void *data);
void ib2_glTexParameteri(GLenum target, GLenum name, GLint v);
void ib2_glGetTexParameteriv(GLenum target, GLenum name, GLint *v);
void ib2_glDeleteTextures(GLsizei n, const GLuint *t);
#ifdef TEX_PROBE
EGLBoolean ib2_eglSwapBuffers(EGLDisplay d, EGLSurface s);
#endif
