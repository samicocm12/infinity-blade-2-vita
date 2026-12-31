// Functions the engine imports that the base lacks or gets wrong. They are placed
// ahead of the base's own table, and the first match wins. Derived from the first
// game's loader (tools/ib1/source/imports.c).
#include "ib2.h"
#include "dirs.h"

// Reuse the base table without editing it.
#define resolve_imports base_resolve_imports
#define dlsym_soloader base_dlsym_soloader
#include "dynlib.c" // the base's
#undef resolve_imports
#undef dlsym_soloader

#include <errno.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/rng.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>

// ---- process end, assertions, logs
static void ib2_abort(void) { l_fatal("abort() from engine+0x%x", CALLER); sceKernelExitProcess(1); }
static void ib2_stack_chk_fail(void) { l_fatal("stack check failed in engine+0x%x", CALLER); sceKernelExitProcess(1); }
static void ib2_assert2(const char *f, int l, const char *fn, const char *msg) {
    l_fatal("assert %s:%d %s: %s", f, l, fn, msg);
    sceKernelExitProcess(1);
}
static void ib2_abort_message(const char *m) { l_fatal("abort message: %s", m ? m : "(null)"); }
static int ib2_log_print(int prio, const char *tag, const char *fmt, ...) {
    char text[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(text, sizeof(text), fmt, ap);
    va_end(ap);
    _log_print(prio >= 6 ? LT_ERROR : prio == 5 ? LT_WARN : LT_INFO, "[%s] %s", tag, text);
    return 1;
}
static void ib2_syslog(int prio, const char *fmt, ...) {
    char text[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(text, sizeof(text), fmt, ap);
    va_end(ap);
    l_info("[syslog] %s", text);
}

// ---- fortified libc: same work, and the same end as bionic when the destination is too small
static void overflow(const char *what, size_t n, size_t room, unsigned from) {
    l_fatal("%s: %u bytes into %u, from engine+0x%x", what, (unsigned)n, (unsigned)room, from);
    sceKernelExitProcess(1);
}
#define FITS(n, room) do { if ((n) > (room)) overflow(__func__, n, room, CALLER); } while (0)
static size_t ib2_strlen_chk(const char *s, size_t n) { return strlen(s); }
static char *ib2_strchr_chk(const char *s, int c, size_t n) { return strchr(s, c); }
static char *ib2_strrchr_chk(const char *s, int c, size_t n) { return strrchr(s, c); }
static void *ib2_memcpy_chk(void *d, const void *s, size_t n, size_t dn) { FITS(n, dn); return memcpy(d, s, n); }
static void *ib2_memset_chk(void *d, int c, size_t n, size_t dn) { FITS(n, dn); return memset(d, c, n); }
static char *ib2_strcpy_chk(char *d, const char *s, size_t dn) { FITS(strlen(s) + 1, dn); return strcpy(d, s); }
static char *ib2_strcat_chk(char *d, const char *s, size_t dn) { FITS(strlen(d) + strlen(s) + 1, dn); return strcat(d, s); }
static char *ib2_strncpy_chk2(char *d, const char *s, size_t n, size_t dn, size_t sn) { FITS(n, dn); return strncpy(d, s, n); }
static int ib2_vsnprintf_chk(char *d, size_t n, int flags, size_t dn, const char *fmt, va_list ap) { FITS(n, dn); return vsnprintf(d, n, fmt, ap); }
static int ib2_vsprintf_chk(char *d, int flags, size_t dn, const char *fmt, va_list ap) {
    int n = vsnprintf(d, dn > 0x7fffffff ? 0x7fffffff : dn, fmt, ap);
    if (n >= 0) FITS((size_t)n + 1, dn);
    return n;
}
static int ib2_read_chk(int fd, void *b, size_t n, size_t room) { FITS(n, room); return ib2_read(fd, b, n); }
static int ib2_write_chk(int fd, const void *b, size_t n, size_t room) { FITS(n, room); return ib2_write(fd, b, n); }
static int ib2_pread64_chk(int fd, void *b, size_t n, int64_t off, size_t room) { FITS(n, room); return ib2_pread64(fd, b, n, off); }
static size_t ib2_fread_chk(void *b, size_t s, size_t n, FILE *f, size_t room) { FITS(s * n, room); return sceLibcBridge_fread(b, s, n, f); }
static int ib2_open_2(const char *path, int flags) { return ib2_open(path, flags); }

static int ib2_posix_memalign(void **out, size_t align, size_t size) {
    void *p = memalign(align, size);
    if (!p) return ENOMEM;
    *out = p;
    return 0;
}

// ---- the machine
static long ib2_sysconf(int name) { // bionic numbering
    switch (name) {
        case 0x27: case 0x28: return 4096;          // page size
        case 0x60: case 0x61: return 3;             // processors usable by an app
        case 0x62: return 512 * 1024 * 1024 / 4096; // physical pages
    }
    l_warn("sysconf(0x%x): unknown", name);
    return -1;
}
static unsigned long ib2_getauxval(unsigned long type) {
    // AT_HWCAP of a Cortex-A9 with NEON: half, thumb, fastmult, vfp, edsp, neon, vfpv3, tls
    if (type == 16) return 0xb0d6;
    if (type != 26) l_warn("getauxval(%lu): unknown", type);
    errno = ENOENT;
    return 0;
}
struct bionic_sysinfo { // <linux/sysinfo.h>, 32 bits
    long uptime;
    unsigned long loads[3], totalram, freeram, sharedram, bufferram, totalswap, freeswap;
    unsigned short procs, pad;
    unsigned long totalhigh, freehigh;
    unsigned int mem_unit;
    char f[8];
};
_Static_assert(sizeof(struct bionic_sysinfo) == 64, "bionic sysinfo size");
static int ib2_sysinfo(struct bionic_sysinfo *s) {
    SceKernelFreeMemorySizeInfo i = { .size = sizeof(i) };
    sceKernelGetFreeMemorySize(&i);
    memset(s, 0, sizeof(*s));
    s->uptime = (long)(sceKernelGetSystemTimeWide() / 1000000);
    s->totalram = 512u * 1024 * 1024; // the console's real main memory; an app gets less
    s->freeram = i.size_user;
    s->procs = 1;
    s->mem_unit = 1;
    return 0;
}
static int ib2_property(const char *name, char *value) { // no Android here: every property is unset
    l_debug("__system_property_get(%s): unset", name);
    value[0] = 0;
    return 0;
}
static int ib2_gettid(void) { return sceKernelGetThreadId(); }
static int ib2_getcpu(void) { return sceKernelGetCpuId(); }
static int ib2_getpriority(int which, unsigned who) { return 0; } // the "nice" value, never changed here
static int ib2_pause(void) { while (1) sceKernelDelayThread(1000000); }
static int ib2_readlink(const char *path, char *b, size_t n) { errno = EINVAL; return -1; } // no symbolic links
static int ib2_nanosleep(int clock, int flags, const struct timespec *t, struct timespec *left) {
    int64_t us = (int64_t)t->tv_sec * 1000000 + t->tv_nsec / 1000;
    if (flags & 1) { // TIMER_ABSTIME: until that moment
        struct timespec now;
        clock_gettime_soloader(clock, &now);
        us -= (int64_t)now.tv_sec * 1000000 + now.tv_nsec / 1000;
    }
    while (us > 0) {
        SceUInt w = us > 1000000 ? 1000000 : (SceUInt)us;
        sceKernelDelayThread(w);
        us -= w;
    }
    return 0;
}
static long ib2_syscall(long n, long a, long b, long c, long d) {
    if (n == 322) return ib2_open((const char *)b, (int)c, (int)d); // openat, always with a full path here
    l_warn("syscall(%ld) from engine+0x%x: not provided", n, CALLER);
    errno = ENOSYS;
    return -1;
}
typedef struct { const char *file; void *base; const char *name; void *addr; } dl_info;
static int ib2_dladdr(const void *p, dl_info *i) {
    uintptr_t a = (uintptr_t)p;
    if (a < so_mod.text_base || a >= so_mod.data_base[so_mod.n_data - 1] + so_mod.data_size[so_mod.n_data - 1]) return 0;
    i->file = SO_PATH;
    i->base = (void *)so_mod.load_addr;
    i->name = NULL; // nearest symbol not looked for; bionic too leaves it empty when it finds none
    i->addr = NULL;
    return 1;
}
static uintptr_t ib2_find_exidx(uintptr_t pc, int *count) { // for the C++ unwinder inside the engine
    if (pc >= so_mod.text_base && pc < so_mod.text_base + so_mod.text_size) {
        *count = so_mod.exidx_size / 8;
        return so_mod.exidx_base;
    }
    *count = 0;
    return 0;
}

// ---- streams come from SceLibc; stdin/stdout/stderr go to the log
static FILE *stdin_fake = &__sF_fake[0], *stdout_fake = &__sF_fake[1];
#define IS_STD(f) ((char *)(f) >= (char *)__sF_fake && (char *)(f) < (char *)(__sF_fake + 3))
static int ib2_vfprintf(FILE *f, const char *fmt, va_list ap) {
    char text[1024];
    if (!IS_STD(f)) return sceLibcBridge_vfprintf(f, fmt, ap);
    int n = vsnprintf(text, sizeof(text), fmt, ap);
    l_info("[stdio] %s", text);
    return n;
}
static int ib2_fprintf(FILE *f, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int n = ib2_vfprintf(f, fmt, ap);
    va_end(ap);
    return n;
}
static int ib2_printf(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int n = ib2_vfprintf(stdout_fake, fmt, ap);
    va_end(ap);
    return n;
}
static int ib2_fputc(int c, FILE *f) { return IS_STD(f) ? c : sceLibcBridge_fputc(c, f); }
static int ib2_fflush(FILE *f) { return (!f || IS_STD(f)) ? 0 : sceLibcBridge_fflush(f); }
static size_t ib2_fwrite(const void *p, size_t s, size_t n, FILE *f) {
    if (!IS_STD(f)) return sceLibcBridge_fwrite(p, s, n, f);
    l_info("[stdio] %.*s", (int)(s * n), (const char *)p);
    return n;
}
static FILE *ib2_fopen(const char *name, const char *mode) {
    if (!strchr(name, ':') && strncmp(name, "/proc/", 6)) { // Linux paths: none exist here
        l_debug("fopen(%s): no such place on this console", name);
        errno = ENOENT;
        return NULL;
    }
    FILE *f = fopen_soloader(name, mode);
    if (*mode != 'r') dirs_changed();
    return f;
}
static int ib2_rmdir(const char *path) {
    int r = rmdir(path);
    dirs_changed();
    return r;
}
static int ib2_chdir(const char *path) {
    l_debug("chdir(%s)", path);
    if (strchr(path, ':')) {
        int r = chdir(path);
        dirs_changed();
        return r;
    }
    errno = ENOENT;
    return -1;
}

void *ib2_malloc(size_t), *ib2_calloc(size_t, size_t), *ib2_realloc(void *, size_t);
void ib2_free(void *);

// ---- libraries opened by name
enum { LIB_GL = 0x1b20001, LIB_EGL, LIB_SL };
static const char *dl_error;
static void *ib2_dlopen(const char *name, int flags) {
    const char *base = name ? strrchr(name, '/') : NULL;
    base = base ? base + 1 : name ? name : "(null)";
    void *h = !strcmp(base, "libGLESv2.so") ? (void *)LIB_GL : !strcmp(base, "libEGL.so") ? (void *)LIB_EGL : !strcmp(base, "libOpenSLES.so") ? (void *)LIB_SL : NULL;
    if (h) l_info("dlopen(%s): %p", name, h);
    else l_warn("dlopen(%s): refused", name ? name : base);
    dl_error = h ? NULL : "library not available on this console";
    return h;
}
static uintptr_t find_import(const char *name);
static void *ib2_dlsym(void *h, const char *symbol) {
    void *p = NULL;
    if (h == (void *)LIB_GL || h == (void *)-1) p = gl_find(symbol); // -1: RTLD_DEFAULT, only used for EGL extensions
    else if (h == (void *)LIB_SL) p = sound_find(symbol);
    else if (h == (void *)LIB_EGL) {
        // Only the names are needed: the context itself is made by the Java side.
        p = (void *)find_import(symbol);
        if (!p) p = vglGetProcAddress(symbol);
        if (!p) l_warn("EGL lookup: %s does not exist here", symbol);
    } else l_warn("dlsym(%p, %s): unknown library", h, symbol);
    dl_error = p ? NULL : "symbol not found";
    return p;
}
static const char *ib2_dlerror(void) {
    const char *e = dl_error;
    dl_error = NULL;
    return e;
}
static int ib2_dlclose(void *h) { return 0; }
static void *ib2_eglGetProcAddress(const char *name) { return gl_find(name); }

// The Java side owns the surface: reaching these means the native EGL path (ANGLE) was taken.
static void *ib2_window(void *env, void *surface) {
    l_error("ANativeWindow_fromSurface: not expected with the Java EGL path");
    return NULL;
}
static void ib2_window_release(void *w) { }
static void *ib2_asset_open(void *m, const char *name, int mode) {
    l_warn("AAssetManager_open(%s): no asset manager", name);
    return NULL;
}
static int ib2_no_fd(void) { return -1; }

static so_default_dynlib ib2_dynlib[] = {
    { "abort", (uintptr_t)&ib2_abort },
    { "__stack_chk_fail", (uintptr_t)&ib2_stack_chk_fail },
    { "__assert2", (uintptr_t)&ib2_assert2 },
    { "android_set_abort_message", (uintptr_t)&ib2_abort_message },
    { "__android_log_print", (uintptr_t)&ib2_log_print },
    { "openlog", (uintptr_t)&ret0 },
    { "syslog", (uintptr_t)&ib2_syslog },
    { "closelog", (uintptr_t)&ret0 },
    { "__register_atfork", (uintptr_t)&ret0 },
    { "__strlen_chk", (uintptr_t)&ib2_strlen_chk },
    { "__strchr_chk", (uintptr_t)&ib2_strchr_chk },
    { "__strrchr_chk", (uintptr_t)&ib2_strrchr_chk },
    { "__memcpy_chk", (uintptr_t)&ib2_memcpy_chk },
    { "__memset_chk", (uintptr_t)&ib2_memset_chk },
    { "__strcpy_chk", (uintptr_t)&ib2_strcpy_chk },
    { "__strcat_chk", (uintptr_t)&ib2_strcat_chk },
    { "__strncpy_chk2", (uintptr_t)&ib2_strncpy_chk2 },
    { "__vsnprintf_chk", (uintptr_t)&ib2_vsnprintf_chk },
    { "__vsprintf_chk", (uintptr_t)&ib2_vsprintf_chk },
    { "__read_chk", (uintptr_t)&ib2_read_chk },
    { "__write_chk", (uintptr_t)&ib2_write_chk },
    { "__pread64_chk", (uintptr_t)&ib2_pread64_chk },
    { "__fread_chk", (uintptr_t)&ib2_fread_chk },
    { "__open_2", (uintptr_t)&ib2_open_2 },
    { "open", (uintptr_t)&ib2_open },
    { "close", (uintptr_t)&ib2_close },
    { "read", (uintptr_t)&ib2_read },
    { "pread", (uintptr_t)&ib2_pread },
    { "lseek", (uintptr_t)&ib2_lseek },
    { "lseek64", (uintptr_t)&ib2_lseek64 },
    { "fstat", (uintptr_t)&ib2_fstat },
    { "fstat64", (uintptr_t)&ib2_fstat },
    { "stat", (uintptr_t)&ib2_stat },
    { "access", (uintptr_t)&ib2_access },
    { "fsync", (uintptr_t)&ib2_fsync },
    { "fileno", (uintptr_t)&ib2_fileno },
    { "utimes", (uintptr_t)&ib2_utimes },
    { "mkdir", (uintptr_t)&ib2_mkdir }, { "unlink", (uintptr_t)&ib2_unlink }, { "rename", (uintptr_t)&ib2_rename },
    { "readlink", (uintptr_t)&ib2_readlink },
    { "chdir", (uintptr_t)&ib2_chdir }, { "rmdir", (uintptr_t)&ib2_rmdir },
    { "opendir", (uintptr_t)&ib2_opendir }, { "readdir", (uintptr_t)&ib2_readdir }, { "closedir", (uintptr_t)&ib2_closedir },
    { "posix_memalign", (uintptr_t)&ib2_posix_memalign },
    { "malloc", (uintptr_t)&ib2_malloc }, { "free", (uintptr_t)&ib2_free },
    { "calloc", (uintptr_t)&ib2_calloc }, { "realloc", (uintptr_t)&ib2_realloc },
    { "sysconf", (uintptr_t)&ib2_sysconf },
    { "getauxval", (uintptr_t)&ib2_getauxval },
    { "sysinfo", (uintptr_t)&ib2_sysinfo },
    { "__system_property_get", (uintptr_t)&ib2_property },
    { "gettid", (uintptr_t)&ib2_gettid },
    { "sched_getcpu", (uintptr_t)&ib2_getcpu },
    { "getpriority", (uintptr_t)&ib2_getpriority },
    { "pause", (uintptr_t)&ib2_pause },
    { "clock_nanosleep", (uintptr_t)&ib2_nanosleep },
    { "syscall", (uintptr_t)&ib2_syscall },
    { "dladdr", (uintptr_t)&ib2_dladdr },
    { "dl_unwind_find_exidx", (uintptr_t)&ib2_find_exidx },
    { "dlopen", (uintptr_t)&ib2_dlopen },
    { "dlsym", (uintptr_t)&ib2_dlsym },
    { "dlerror", (uintptr_t)&ib2_dlerror },
    { "dlclose", (uintptr_t)&ib2_dlclose },
    { "stdin", (uintptr_t)&stdin_fake },
    { "stdout", (uintptr_t)&stdout_fake },
    { "printf", (uintptr_t)&ib2_printf },
    { "fprintf", (uintptr_t)&ib2_fprintf },
    { "vfprintf", (uintptr_t)&ib2_vfprintf },
    { "fputc", (uintptr_t)&ib2_fputc },
    { "fflush", (uintptr_t)&ib2_fflush },
    { "fwrite", (uintptr_t)&ib2_fwrite },
    { "fopen", (uintptr_t)&ib2_fopen },
    { "eglGetProcAddress", (uintptr_t)&ib2_eglGetProcAddress },
    { "ANativeWindow_fromSurface", (uintptr_t)&ib2_window },
    { "ANativeWindow_release", (uintptr_t)&ib2_window_release },
    { "AAssetManager_fromJava", (uintptr_t)&ret0 },
    { "AAssetManager_open", (uintptr_t)&ib2_asset_open },
    { "AAsset_openFileDescriptor64", (uintptr_t)&ib2_no_fd },
};

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))
static uintptr_t find_import(const char *name) {
    for (size_t i = 0; i < COUNT(ib2_dynlib); i++)
        if (!strcmp(name, ib2_dynlib[i].symbol)) return ib2_dynlib[i].func;
    for (size_t i = 0; i < COUNT(default_dynlib); i++)
        if (!strcmp(name, default_dynlib[i].symbol)) return default_dynlib[i].func;
    return 0;
}

// Returns the number of engine imports nobody provides.
int ib2_resolve(so_module *mod) {
    int missing = 0, n = 0;
    for (uint32_t i = 1; i < mod->num_dynsym; i++) {
        const Elf32_Sym *s = &mod->dynsym[i];
        const char *name = mod->dynstr + s->st_name;
        if (s->st_shndx != SHN_UNDEF || !*name) continue;
        n++;
        if (!find_import(name)) { l_error("missing import: %s", name); missing++; }
    }
    static so_default_dynlib all[COUNT(ib2_dynlib) + COUNT(default_dynlib)];
    memcpy(all, ib2_dynlib, sizeof(ib2_dynlib));
    memcpy(all + COUNT(ib2_dynlib), default_dynlib, sizeof(default_dynlib));
    so_resolve(mod, all, sizeof(all), 1);
    l_info("%d imports, %d missing", n, missing);
    return missing;
}
