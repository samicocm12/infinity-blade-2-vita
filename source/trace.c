// Diagnostic, off unless ux0:data/ib2/trace.txt holds a frame number: writes every
// graphics call of that frame to the log, with the colours each target ends with.
#include "ib2.h"

#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>
#include "textures.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vitaGL.h>

#include "utils/logger.h"

static int at = -1, on, draws, cur_fb;
static unsigned frame;
static int when, shots, effects;

// Colours of the current target after a draw, said only when they change.
static void changed(void) {
    static char last[80];
    char now[80];
    uint8_t p[4];
    GLint v[4] = { 0 };
    int n = 0;
    glGetIntegerv(GL_VIEWPORT, v);
    for (int i = 0; i < 9; i++) {
        glReadPixels(v[0] + v[2] * (1 + i % 3) / 4, v[1] + v[3] * (1 + i / 3) / 4, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, p);
        n += snprintf(now + n, sizeof(now) - n, "%02x%02x%02x ", p[0], p[1], p[2]);
    }
    if (strcmp(now, last)) l_info("trace: now %s", now);
    strcpy(last, now);
}
// What the video memory holds for a picture assembled by the game, at the moment it is used.
static void kept(int t) {
    static int seen[4], n;
    if (t <= 0 || !strstr(textures_name(t), " f0 ")) return;
    for (int i = 0; i < n; i++) if (seen[i] == t) return;
    if (n == 4) return;
    seen[n++] = t;
    void *p = vglGetTexDataPointer(GL_TEXTURE_2D);
    char name[64];
    snprintf(name, sizeof(name), DATA_PATH "trace/gpu_%d.bin", t);
    SceUID f = p ? sceIoOpen(name, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666) : -1;
    if (f >= 0) { sceIoWrite(f, p, 1024 * 1024 * 4); sceIoClose(f); }
    l_info("effect: texture %d is at %p", t, p);
}
// What a draw really changed: how many pixels, where, how vivid, and with which pictures.
static void effect(void) {
    static uint8_t *before, *after;
    static int fb = -1;
    GLint v[4] = { 0 };
    glGetIntegerv(GL_VIEWPORT, v);
    int w = v[2], h = v[3], n = 0, x0 = w, y0 = h, x1 = 0, y1 = 0;
    unsigned vivid = 0;
    if (w < 480 || w > 960 || h > 544) return;
    if (!before) { before = calloc(1, 960 * 544 * 4); after = malloc(960 * 544 * 4); }
    glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, after);
    if (fb == cur_fb) for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
        const uint8_t *a = after + 4 * (y * w + x), *b = before + 4 * (y * w + x);
        if (!((a[0] ^ b[0]) | (a[1] ^ b[1]) | (a[2] ^ b[2]))) continue;
        int hi = a[0] > a[1] ? a[0] : a[1], lo = a[0] < a[1] ? a[0] : a[1];
        if (a[2] > hi) hi = a[2];
        if (a[2] < lo) lo = a[2];
        vivid += hi - lo; n++;
        if (x < x0) x0 = x;
        if (x > x1) x1 = x;
        if (y < y0) y0 = y;
        if (y > y1) y1 = y;
    }
    fb = cur_fb;
    uint8_t *s = before; before = after; after = s;
    if (n < 40) return;
    char line[400];
    int k = 0;
    GLint unit = 0, prog = 0;
    glGetIntegerv(GL_ACTIVE_TEXTURE, &unit);
    glGetIntegerv(GL_CURRENT_PROGRAM, &prog);
    for (int i = 0; i < 6; i++) { GLint t = 0; glActiveTexture(GL_TEXTURE0 + i); glGetIntegerv(GL_TEXTURE_BINDING_2D, &t); k += snprintf(line + k, sizeof(line) - k, " [%s]", textures_name(t)); if (shots == 1) kept(t); }
    glActiveTexture(unit);
    l_info("effect: fb %d draw %d program %d: %d px, %d,%d to %d,%d (from the bottom), vivid %u:%s", cur_fb, draws, prog, n, x0, y0, x1, y1, vivid / n, line);
}
static void save(int w, int h) { // the whole target, 32 bits per pixel, bottom line first
    static int k;
    char name[64];
    uint8_t *b = malloc(w * h * 4);
    if (!b) return;
    glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, b);
    snprintf(name, sizeof(name), DATA_PATH "trace/f%u_%02d_%dx%d.rgba", frame, k++, w, h);
    SceUID f = sceIoOpen(name, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
    if (f >= 0) { sceIoWrite(f, b, w * h * 4); sceIoClose(f); }
    free(b);
}

static void look(const char *when) { // colours at nine points of the current target
    uint8_t p[4];
    char line[256];
    GLint v[4] = { 0 };
    int n = 0;
    glGetIntegerv(GL_VIEWPORT, v);
    for (int i = 0; i < 9; i++) {
        memset(p, 0xEE, 4);
        glReadPixels(v[0] + v[2] * (1 + i % 3) / 4, v[1] + v[3] * (1 + i / 3) / 4, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, p);
        n += snprintf(line + n, sizeof(line) - n, " %02x%02x%02x%02x", p[0], p[1], p[2], p[3]);
    }
    l_info("trace: %s fb %d, %d draws, viewport %d %d %d %d, colours%s", when, cur_fb, draws, v[0], v[1], v[2], v[3], line);
    if (draws) save(v[2], v[3]);
    draws = 0;
}
void trace_frame(void) { // before each presentation
    static int read;
    if (!read) {
        char t[16] = "";
        read = 1;
        SceUID f = test_file(DATA_PATH "trace.txt");
        if (f >= 0) { sceIoRead(f, t, sizeof(t) - 1); sceIoClose(f); if (*t == 't') when = atoi(t + 1); else at = atoi(t); }
    }
    if (on) { look("end of frame,"); l_info("trace: end of frame %u", frame); }
    frame++;
    on = at > 0 && frame % at == 0 && frame / at <= 1;
    // "t 80": one frame at 80 s, and two more 6 s apart, effects only
    effects = when && shots < 3 && sceKernelGetProcessTimeWide() / 1000000 >= (unsigned)(when + 6 * shots);
    if (effects) { shots++; draws = 0; l_info("effect: frame %u, shot %d", frame, shots); }
    if (on) l_info("trace: frame %u", frame);
}

#define T(...) do { if (on || effects) l_info("trace: " __VA_ARGS__); } while (0)
static void err(const char *what) { if (!on) return; GLenum e = glGetError(); if (e) l_warn("trace: %s gives error 0x%x", what, e); }

static void t_BindFramebuffer(GLenum t, GLuint f) { if (on) look("leaving"); T("bind framebuffer %u", f); glBindFramebuffer(t, f); cur_fb = f; err("bind"); }
static void t_FramebufferTexture2D(GLenum t, GLenum a, GLenum tt, GLuint x, GLint l) { l_info("gl: framebuffer %d, attachment 0x%x = texture %u level %d", cur_fb, a, x, l); glFramebufferTexture2D(t, a, tt, x, l); }
static void t_FramebufferRenderbuffer(GLenum t, GLenum a, GLenum r, GLuint x) { l_info("gl: framebuffer %d, attachment 0x%x = renderbuffer %u", cur_fb, a, x); glFramebufferRenderbuffer(t, a, r, x); }
static void t_RenderbufferStorage(GLenum t, GLenum f, GLsizei w, GLsizei h) { l_info("gl: renderbuffer 0x%x %dx%d", f, w, h); glRenderbufferStorage(t, f, w, h); }
static GLenum t_CheckFramebufferStatus(GLenum t) { GLenum r = glCheckFramebufferStatus(t); l_info("gl: framebuffer %d status 0x%x", cur_fb, r); return r; }
void ib2_glTexImage2D(GLenum t, GLint l, GLint i, GLsizei w, GLsizei h, GLint b, GLenum f, GLenum ty, const void *d);
static void t_TexImage2D(GLenum t, GLint l, GLint i, GLsizei w, GLsizei h, GLint b, GLenum f, GLenum ty, const void *d) {
    if (!d && !l) { GLint x = 0; glGetIntegerv(GL_TEXTURE_BINDING_2D, &x); l_info("gl: texture %d without data, %dx%d, 0x%x 0x%x 0x%x", x, w, h, i, f, ty); }
    ib2_glTexImage2D(t, l, i, w, h, b, f, ty, d);
}
static void t_Viewport(GLint x, GLint y, GLsizei w, GLsizei h) { T("viewport %d %d %d %d", x, y, w, h); glViewport(x, y, w, h); }
static void t_Scissor(GLint x, GLint y, GLsizei w, GLsizei h) { T("scissor %d %d %d %d", x, y, w, h); glScissor(x, y, w, h); }
static void t_Enable(GLenum c) { T("enable 0x%x", c); glEnable(c); }
static void t_Disable(GLenum c) { T("disable 0x%x", c); glDisable(c); }
static void t_ColorMask(GLboolean r, GLboolean g, GLboolean b, GLboolean a) { T("colour mask %d%d%d%d", r, g, b, a); glColorMask(r, g, b, a); }
static void t_DepthMask(GLboolean d) { T("depth mask %d", d); glDepthMask(d); }
static void t_DepthFunc(GLenum f) { T("depth func 0x%x", f); glDepthFunc(f); }
static void t_BlendFunc(GLenum s, GLenum d) { T("blend 0x%x 0x%x", s, d); glBlendFunc(s, d); }
static void t_BlendFuncSeparate(GLenum s, GLenum d, GLenum a, GLenum b) { T("blend 0x%x 0x%x 0x%x 0x%x", s, d, a, b); glBlendFuncSeparate(s, d, a, b); }
static void t_ClearColor(GLfloat r, GLfloat g, GLfloat b, GLfloat a) { T("clear colour %g %g %g %g", r, g, b, a); glClearColor(r, g, b, a); }
static void t_Clear(GLbitfield m) { T("clear 0x%x", m); glClear(m); err("clear"); }
static void t_UseProgram(GLuint p) { T("program %u", p); glUseProgram(p); err("program"); }
static void t_LinkProgram(GLuint p) {
    GLint ok = 0;
    glLinkProgram(p);
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) l_error("program %u does not link", p);
}
static void t_BindTexture(GLenum t, GLuint x) { T("texture %u", x); glBindTexture(t, x); }
static void t_ActiveTexture(GLenum t) { T("unit %u", t - GL_TEXTURE0); glActiveTexture(t); }
static void t_Uniform1i(GLint l, GLint v) { T("uniform %d = %d", l, v); glUniform1i(l, v); }
static void t_Uniform4fv(GLint l, GLsizei n, const GLfloat *v) { T("uniform %d x%d = %g %g %g %g", l, n, v[0], v[1], v[2], v[3]); glUniform4fv(l, n, v); }

static void t_DrawArrays(GLenum m, GLint f, GLsizei n) { draws++; T("draw 0x%x, %d points", m, n); glDrawArrays(m, f, n); if (effects) effect(); err("draw"); if (on) changed(); }

static void t_UniformMatrix4fv(GLint l, GLsizei n, GLboolean tr, const GLfloat *v) {
    T("matrix %d x%d t%d = %g %g %g %g | %g %g %g %g | %g %g %g %g | %g %g %g %g", l, n, tr, v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7], v[8], v[9], v[10], v[11], v[12], v[13], v[14], v[15]);
    glUniformMatrix4fv(l, n, tr, v);
}
static void t_UniformMatrix3fv(GLint l, GLsizei n, GLboolean tr, const GLfloat *v) { T("matrix3 %d x%d t%d = %g %g %g | %g %g %g | %g %g %g", l, n, tr, v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7], v[8]); glUniformMatrix3fv(l, n, tr, v); }
static void t_Uniform3fv(GLint l, GLsizei n, const GLfloat *v) { T("uniform3 %d x%d = %g %g %g", l, n, v[0], v[1], v[2]); glUniform3fv(l, n, v); }
static void t_Uniform1fv(GLint l, GLsizei n, const GLfloat *v) { T("uniform1 %d x%d = %g", l, n, v[0]); glUniform1fv(l, n, v); }
static const uint8_t *at0; static GLsizei at0_stride; static GLuint array_buffer;
// Vertices given straight from memory: what they really hold, and the states that could hide them.
static void client_draw(GLsizei n, GLenum t, const GLvoid *i) {
    if (!on || array_buffer || !at0 || t != GL_UNSIGNED_SHORT) return;
    const uint16_t *x = i;
    GLint cull = 0, cullmode = 0, front = 0, depth = 0, func = 0, prog = 0, ab = 0, ib = 0, e0 = 0, e1 = 0;
    glGetIntegerv(GL_CURRENT_PROGRAM, &prog);
    glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &ab);
    glGetIntegerv(GL_ELEMENT_ARRAY_BUFFER_BINDING, &ib);
    glGetIntegerv(GL_CULL_FACE_MODE, &cullmode);
    glGetIntegerv(GL_FRONT_FACE, &front);
    glGetIntegerv(GL_DEPTH_FUNC, &func);
    cull = glIsEnabled(GL_CULL_FACE); depth = glIsEnabled(GL_DEPTH_TEST);
    glGetVertexAttribiv(0, GL_VERTEX_ATTRIB_ARRAY_ENABLED, &e0);
    glGetVertexAttribiv(1, GL_VERTEX_ATTRIB_ARRAY_ENABLED, &e1);
    while (glGetError()) ;
    l_info("trace: client draw, program %d, buffers %d %d, cull %d mode 0x%x front 0x%x, depth %d func 0x%x, attributes %d %d, indices at %p: %u %u %u %u %u %u", prog, ab, ib, cull, cullmode, front, depth, func, e0, e1, i, x[0], x[1], x[2], x[3], x[4], x[5]);
    for (int k = 0; k < 4 && k < n; k++) { const float *v = (const float *)(at0 + k * at0_stride); l_info("trace:   vertex %d: %g %g %g %g | %g %g", k, v[0], v[1], v[2], v[3], v[4], v[5]); }
}
static void t_VertexAttribPointer(GLuint i, GLint s, GLenum ty, GLboolean nz, GLsizei st, const void *p) { if (!i) { at0 = p; at0_stride = st; } T("attribute %u: %d of 0x%x, norm %d, stride %d, at %p", i, s, ty, nz, st, p); glVertexAttribPointer(i, s, ty, nz, st, p); }
static void t_EnableVertexAttribArray(GLuint i) { T("attribute %u on", i); glEnableVertexAttribArray(i); }
static void t_DisableVertexAttribArray(GLuint i) { T("attribute %u off", i); glDisableVertexAttribArray(i); }
static void t_BindBuffer(GLenum b, GLuint x) { if (b == GL_ARRAY_BUFFER) array_buffer = x; T("buffer 0x%x %u", b, x); glBindBuffer(b, x); }
static GLint t_GetUniformLocation(GLuint p, const GLchar *n) { GLint r = glGetUniformLocation(p, n); if (r != -1) l_info("gl: program %u, %s at %d", p, n, r); return r; }
static void t_AttachShader(GLuint p, GLuint s) { l_info("gl: program %u gets shader %u", p, s); glAttachShader(p, s); }
static void t_BindAttribLocation(GLuint p, GLuint i, const GLchar *n) { l_info("gl: program %u, attribute %s at %u", p, n, i); glBindAttribLocation(p, i, n); }
void glShaderSource_soloader(GLuint, GLsizei, const GLchar **, const GLint *);
// shader_test.txt holds lines "text<TAB>replacement": a trial on the shaders without a rebuild.
static char *replaced(char *s) {
    static char *rules;
    if (!rules) {
        rules = calloc(1, 8192);
        SceUID f = test_file(DATA_PATH "shader_test.txt");
        if (f >= 0) { sceIoRead(f, rules, 8191); sceIoClose(f); }
    }
    for (char *r = rules; r && *r;) {
        char *e = strchr(r, '\n'), *tab = strchr(r, '\t');
        size_t len = e ? (size_t)(e - r) : strlen(r);
        if (tab && tab < r + len) {
            char from[512], to[512];
            snprintf(from, sizeof(from), "%.*s", (int)(tab - r), r);
            snprintf(to, sizeof(to), "%.*s", (int)(r + len - tab - 1), tab + 1);
            char *at = strstr(s, from);
            if (at) {
                char *n = malloc(strlen(s) + strlen(to) + 1);
                sprintf(n, "%.*s%s%s", (int)(at - s), s, to, at + strlen(from));
                free(s);
                s = n;
                l_info("gl: shader test, \"%s\" replaced", from);
            }
        }
        r = e ? e + 1 : NULL;
    }
    return s;
}
static void t_ShaderSource(GLuint s, GLsizei n, const GLchar **p, const GLint *len) {
    char name[64];
    snprintf(name, sizeof(name), DATA_PATH "trace/shader_%u.txt", s);
    SceUID f = sceIoOpen(name, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
    for (int i = 0; f >= 0 && i < n; i++) sceIoWrite(f, p[i], len ? len[i] : strlen(p[i]));
    if (f >= 0) sceIoClose(f);
    size_t all = 1;
    for (int i = 0; i < n; i++) all += len ? len[i] : strlen(p[i]);
    char *whole = calloc(1, all);
    for (int i = 0; whole && i < n; i++) strncat(whole, p[i], len ? len[i] : strlen(p[i]));
    if (!whole) { glShaderSource_soloader(s, n, p, len); return; }
    whole = replaced(whole);
    glShaderSource_soloader(s, 1, (const GLchar **)&whole, NULL);
    free(whole);
}

static int wanted_retry; // set to 1 to try the states one by one on empty quads
static int black(void) { // is the middle of the target still empty?
    GLint v[4] = { 0 };
    uint8_t p[4] = { 0 };
    glGetIntegerv(GL_VIEWPORT, v);
    glReadPixels(v[2] / 3, v[3] / 3, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, p);
    return !(p[0] | p[1] | p[2]);
}
// A quad that leaves nothing is drawn again with one state changed at a time.
static void retry(GLenum m, GLsizei n, GLenum t, const void *i) {
    static int done;
    if (!wanted_retry) return;
    if (done >= 6 || array_buffer || n != 6 || !black()) return;
    done++;
    GLint func = GL_LEQUAL, mask = 0;
    glGetIntegerv(GL_DEPTH_FUNC, &func);
    glGetIntegerv(GL_DEPTH_WRITEMASK, &mask);
#define TRY(what, before, after) before; glDrawElements(m, n, t, i); l_info("trace: again with %s: %s", what, black() ? "still nothing" : "VISIBLE"); after
    TRY("nothing changed", , );
    TRY("depth func LEQUAL", glDepthFunc(GL_LEQUAL), glDepthFunc(func));
    TRY("depth test off", glDisable(GL_DEPTH_TEST), glEnable(GL_DEPTH_TEST));
    TRY("depth mask on", glDepthMask(1), glDepthMask(mask));
    TRY("stencil off", glDisable(GL_STENCIL_TEST), );
    TRY("cull off", glDisable(GL_CULL_FACE), );
    TRY("scissor off", glDisable(GL_SCISSOR_TEST), );
    TRY("blend off", glDisable(GL_BLEND), );
    TRY("polygon offset off", glDisable(GL_POLYGON_OFFSET_FILL), );
    TRY("depth range 0 1", glDepthRangef(0, 1), );
    TRY("colour mask on", glColorMask(1, 1, 1, 1), );
    static GLuint vb, ib;
    if (!vb) { glGenBuffers(1, &vb); glGenBuffers(1, &ib); }
    glBindBuffer(GL_ARRAY_BUFFER, vb);
    glBufferData(GL_ARRAY_BUFFER, 4 * at0_stride, at0, GL_STATIC_DRAW);
    glVertexAttribPointer(0, 2, GL_FLOAT, 0, at0_stride, 0);
    TRY("position in a buffer", , );
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glVertexAttribPointer(0, 2, GL_FLOAT, 0, at0_stride, at0);
    TRY("position given again as 2 numbers", , );
}
static void t_DrawElements(GLenum m, GLsizei n, GLenum t, const void *i) { draws++; T("draw 0x%x, %d indices", m, n); client_draw(n, t, i); glDrawElements(m, n, t, i); if (effects) effect(); err("draw"); if (on) { changed(); retry(m, n, t, i); } }
#define W(n) { "gl" #n, t_##n }
static const struct { const char *name; void *f; } wrap[] = {
    W(BindFramebuffer), W(FramebufferTexture2D), W(FramebufferRenderbuffer), W(RenderbufferStorage), W(CheckFramebufferStatus), W(TexImage2D),
    W(Viewport), W(Scissor), W(Enable), W(Disable), W(ColorMask), W(DepthMask), W(DepthFunc), W(BlendFunc), W(BlendFuncSeparate),
    W(ClearColor), W(Clear), W(UseProgram), W(LinkProgram), W(BindTexture), W(ActiveTexture), W(Uniform1i), W(Uniform4fv), W(DrawElements), W(DrawArrays), W(UniformMatrix4fv), W(UniformMatrix3fv), W(Uniform3fv), W(Uniform1fv),
    W(VertexAttribPointer), W(EnableVertexAttribArray), W(DisableVertexAttribArray), W(BindBuffer), W(GetUniformLocation),
    W(AttachShader), W(BindAttribLocation), W(ShaderSource),
};
void *trace_find(const char *name) {
    static int wanted = -1;
    if (wanted < 0) {
        SceUID f = test_file(DATA_PATH "trace.txt");
        wanted = f >= 0;
        if (f >= 0) { sceIoClose(f); sceIoMkdir(DATA_PATH "trace", 0777); textures_watch(); }
    }
    for (unsigned i = 0; wanted && i < sizeof(wrap) / sizeof(*wrap); i++) if (!strcmp(wrap[i].name, name)) return wrap[i].f;
    return NULL;
}