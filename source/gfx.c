// Graphics side: the engine looks every GL function up by name (IB2GL_Load), and
// its "system driver" path leaves the context to Java (UE3JavaApp.initEGL).
#include "ib2.h"

#include <psp2/io/fcntl.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>
#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vitaGL.h>

#include "controls.h"
#include "stall.h"
#include "textures.h"
#include "utils/logger.h"

static unsigned frames;
static uint64_t started;

// ---- answers that differ from vitaGL's
static int depth_textures;
static const GLubyte *ib2_glGetString(GLenum name) {
    static char ext[4096];
    if (name != GL_EXTENSIONS) return glGetString(name);
    if (!*ext) {
        // ASTC is really handled, above. PVRTC, ETC and DXT stay listed as they are.
        // Our own copy of vitaGL (portage/vitagl) has depth textures. With them the engine draws the
        // shadows of the characters, but switches to a recipe that loses the glow of the sky.
        // The glow is kept. For tests, avec-ombres.txt gives the shadows instead.
        SceUID f = test_file(DATA_PATH "avec-ombres.txt");
        if (f >= 0) { sceIoClose(f); depth_textures = 1; }
        l_info("gfx: %s", depth_textures ? "shadows of the characters, no glow" : "glow of the sky, no shadows of the characters");
        snprintf(ext, sizeof(ext), "%s GL_KHR_texture_compression_astc_ldr%s", (const char *)glGetString(name), depth_textures ? " GL_OES_depth_texture" : "");
    }
    return (const GLubyte *)ext;
}
// The engine's shadow map comes with a colour picture of the same size (16 MB for 2048x2048) that
// is of no use when the shadows go through a framebuffer that only has depth. That is off by
// default: no shadow came out of it in an emulator, and it was never tried on a console. To try it:
// ombres-sans-couleur.txt; the colour picture is then kept tiny.
static int depth_only;
extern int shadow_size;
void ib2_glTexImage2D(GLenum t, GLint l, GLint i, GLsizei w, GLsizei h, GLint b, GLenum f, GLenum ty, const void *d) {
    if (depth_only && !d && !l && w == shadow_size && w == h && f == GL_RGBA) {
        l_info("gfx: colour side of the %dx%d shadow map left out (%d KB)", w, h, w * h / 256);
        w = h = 32;
    }
    glTexImage2D(t, l, i, w, h, b, f, ty, d);
}
static GLboolean ib2_glIsShader(GLuint s) { return s != 0; }

#define WARN_ONCE(...) do { static int said; if (!said) { said = 1; l_warn(__VA_ARGS__); } } while (0)
static void ib2_glBlendColor(float r, float g, float b, float a) { WARN_ONCE("glBlendColor(%g %g %g %g): not provided by vitaGL", r, g, b, a); }
static void ib2_glDetachShader(GLuint p, GLuint s) { WARN_ONCE("glDetachShader: not provided, shaders stay attached"); }
static void ib2_glValidateProgram(GLuint p) { WARN_ONCE("glValidateProgram: not provided"); }
static void ib2_glCompressedTexSubImage2D(GLenum t, GLint l, GLint x, GLint y, GLsizei w, GLsizei h, GLenum f, GLsizei n, const void *d) {
    l_error("glCompressedTexSubImage2D(%dx%d, format 0x%x): NOT DONE, the picture will be wrong", w, h, f);
}

// Shaders: kept as the engine sends them, with the compiler's own words on failure.
void glShaderSource_soloader(GLuint, GLsizei, const GLchar **, const GLint *);
static void ib2_glCompileShader(GLuint s) {
    GLint ok = 0;
    glCompileShader(s);
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        static char log[2048];
        GLsizei n = 0;
        log[0] = 0;
        glGetShaderInfoLog(s, sizeof(log) - 1, &n, log);
        l_error("shader %u does not compile: %s", s, log);
    }
}

struct stall stall;
static void ib2_glLinkProgram(GLuint p) { // vitaGL translates and compiles here, or takes the result from its cache
    uint64_t t = sceKernelGetProcessTimeWide();
    glLinkProgram(p);
    stall.program += (unsigned)(sceKernelGetProcessTimeWide() - t);
    stall.programs++;
}
void watch_tell(char *out, int size); // watch.c
// Only counters: the few added at the same moment by another thread may count for the next stop.
static void stall_check(void) {
    if (!log_on) return;
    static uint64_t last;
    uint64_t t = sceKernelGetProcessTimeWide();
    unsigned ms = (unsigned)((t - last) / 1000); // the first one: since the program started
    struct stall s = stall;
    memset(&stall, 0, sizeof(stall));
    last = t;
    static char jobs[400];
    watch_tell(jobs, sizeof(jobs));
    if (ms < 250) return;
    l_info("stop: %u ms without a picture; %u textures %u ms (reading %u, equipment %u); %u effects %u ms; engine reads %u, %u KB, %u ms; %s",
           ms, s.pictures, s.picture / 1000, s.picture_read / 1000, s.gear / 1000, s.programs, s.program / 1000, s.reads, s.read_kb, s.read / 1000, jobs);
}

static const struct { const char *name; void *f; } own[] = {
    { "glLinkProgram", ib2_glLinkProgram },
    { "glCompressedTexImage2D", ib2_glCompressedTexImage2D },
    { "glCompressedTexSubImage2D", ib2_glCompressedTexSubImage2D },
    { "glTexImage2D", ib2_glTexImage2D },
    { "glTexParameteri", ib2_glTexParameteri },
    { "glDeleteTextures", ib2_glDeleteTextures },
    { "glGetString", ib2_glGetString },
    { "glIsShader", ib2_glIsShader },
    { "glBlendColor", ib2_glBlendColor },
    { "glDetachShader", ib2_glDetachShader },
    { "glValidateProgram", ib2_glValidateProgram },
    { "glGetTexParameteriv", ib2_glGetTexParameteriv },
    { "glShaderSource", glShaderSource_soloader },
    { "glCompileShader", ib2_glCompileShader },
    { "glMapBufferOES", glMapBuffer },
    { "glUnmapBufferOES", glUnmapBuffer },
};
// NULL for what does not exist: the engine tests its optional functions (sync
// objects, timer queries, frame timestamps, ES 3) and does without them.
void *trace_find(const char *name);
void trace_frame(void);
void *gl_find(const char *name) {
    void *t = trace_find(name);
    if (t) return t;
    for (unsigned i = 0; i < sizeof(own) / sizeof(*own); i++) if (!strcmp(own[i].name, name)) return own[i].f;
    // The engine asks again at every frame for some that do not exist: not searched twice, since
    // the library compares the name with all of its own and writes a line on the console's port.
    static const char *said[64];
    int i = 0;
    while (i < 64 && said[i] && strcmp(said[i], name)) i++;
    if (i < 64 && said[i]) return NULL;
    void *p = vglGetProcAddress(name);
    if (!p) {
        if (i < 64 && !said[i]) { said[i] = strdup(name); l_warn("GL lookup: %s does not exist here", name); }
    }
    return p;
}

void bench_fast(void) __attribute__((weak)); // bench only: time passes faster, as written in vitesse.txt
// UE3JavaApp.initEGL
void smoothing_apply(int samples); // game.c
void movie_reserve(void); // movie.c
int gfx_start(void) {
    static int done;
    if (done) return 1;
    textures_open();
    memory_report("before vitaGL");
    // 24 MB of main memory stay free for thread stacks and system modules, as for the first game.
    movie_reserve();
    GLboolean r = vglInitExtended(0, SCREEN_W, SCREEN_H, 24 * 1024 * 1024, SCE_GXM_MULTISAMPLE_NONE);
    SceUID of = test_file(DATA_PATH "ombres-sans-couleur.txt");
    if (of >= 0) { sceIoClose(of); depth_only = 1; }
    vglUseDepthOnlyFramebuffers(depth_only);
    // Samples per pixel of the game scene (0, 2 or 4), against jagged edges. The menus and the
    // shadow map keep one.
    char smooth[4] = "4";
    SceUID sf = sceIoOpen(DATA_PATH "lissage.txt", SCE_O_RDONLY, 0);
    if (sf >= 0) { sceIoRead(sf, smooth, sizeof(smooth) - 1); sceIoClose(sf); }
    smoothing_apply(atoi(smooth));
    l_info("vglInitExtended: %d; %s; %s", r, glGetString(GL_VERSION), glGetString(GL_RENDERER));
    vglSetDisplayCallback(keymenu_frame);
    if (bench_fast) bench_fast();
    gfx_report();
    done = 1;
    return 1;
}
int gfx_swap(void) {
    if (movie_covers()) { sceKernelDelayThread(16000); return 1; } // drawn, but hidden as under Android's movie view
    trace_frame();
    vglSwapBuffers(GL_FALSE);
    textures_frame();
    stall_check();
    if (!frames++) { started = sceKernelGetProcessTimeWide(); l_info("first frame presented"); }
    else if (frames == 2 || frames == 10 || frames == 100) l_info("frame %u presented", frames);
    return 1;
}
void gfx_report(void) {
    unsigned s = frames ? (unsigned)((sceKernelGetProcessTimeWide() - started) / 1000000) : 0;
    l_info("graphics: %u frames in %u s", frames, s);
    textures_report();
}
