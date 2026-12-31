// File descriptors for the engine. The C library's own (newlib) only seeks in 32
// bits and has no pread; the engine reads its 1.4 GB archive inside the APK with
// lseek64 and __pread64_chk. Everything here goes straight to sceIo.
#include "ib2.h"

#include <errno.h>
#include <fcntl.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/rtc.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "dirs.h"
#include "stall.h"
#include "utils/logger.h"

#define FIRST 100   // never mistaken for a descriptor of the C library
#define N 256
#define STREAM 0x10000 // what fileno() returns: only good for fsync
static struct { SceUID id; int used, dat; int64_t pos; char path[160]; } tab[N]; // dat, pos: see below
static SceKernelLwMutexWork m;
static unsigned n_read, n_seek; static uint64_t bytes;
static void reading(uint64_t since, int got) {
    n_read++; bytes += got;
    stall.reads++; stall.read_kb += (got + 512) >> 10;
    stall.read += (unsigned)(sceKernelGetProcessTimeWide() - since);
}

static void lock(void) {
    static int ready; // the first caller is alone: the loader opens its log and tables before any thread
    if (!ready) { ready = 1; sceKernelCreateLwMutex(&m, "ib2_files", 2, 0, NULL); }
    sceKernelLockLwMutex(&m, 1, NULL);
}
static void unlock(void) { sceKernelUnlockLwMutex(&m, 1); }

static int fail(int sce) {
    unsigned e = (unsigned)sce;
    errno = (e & 0xffffff00) == 0x80010000 ? (int)(e & 0xff) : EIO; // 0x800100xx carries the errno
    return -1;
}

// ---- ib2.dat: the APK without what is never read here (outils/donnees.cs). The engine believes it
// reads the APK: same size, same places. The pieces are listed in order; between them, zeros.
typedef struct { uint32_t at, size, here; } piece;
static struct { int on, count; int64_t size; piece *p; } dat;
int data_open(void) {
    struct { uint32_t magic, count; int64_t size; } h;
    SceIoStat s;
    SceUID f = sceIoOpen(DAT_PATH, SCE_O_RDONLY, 0);
    if (f >= 0) {
        if (sceIoRead(f, &h, sizeof(h)) == sizeof(h) && h.magic == 0x44324249 && h.count < 100000 && (dat.p = malloc(h.count * sizeof(piece)))
            && sceIoRead(f, dat.p, h.count * sizeof(piece)) == (int)(h.count * sizeof(piece))) {
            dat.count = h.count;
            dat.size = h.size;
            const piece *l = &dat.p[dat.count - 1];
            if (sceIoGetstatByFd(f, &s) >= 0 && s.st_size == (int64_t)l->here + l->size) dat.on = 1;
            else l_error("files: " DAT_PATH " is not complete: %lld bytes instead of %lld", s.st_size, (int64_t)l->here + l->size);
        } else l_error("files: " DAT_PATH " cannot be used");
        sceIoClose(f);
        if (dat.on) { l_info("files: data in " DAT_PATH ", %d pieces", dat.count); return 1; }
    }
    if (sceIoGetstat(APK_PATH, &s) < 0) return 0;
    l_info("files: data in " APK_PATH);
    return 1;
}
static int dat_read(SceUID id, void *b, size_t n, int64_t pos) {
    if (pos < 0) return 0x80010016; // EINVAL
    if (pos >= dat.size) return 0;
    if ((int64_t)n > dat.size - pos) n = dat.size - pos;
    int lo = 0, hi = dat.count; // the first piece that ends after pos
    while (lo < hi) { int k = (lo + hi) / 2; if ((int64_t)dat.p[k].at + dat.p[k].size <= pos) lo = k + 1; else hi = k; }
    char *out = b;
    size_t left = n;
    while (left) {
        const piece *q = lo < dat.count ? &dat.p[lo] : NULL;
        if (!q || pos < q->at) { // nothing kept here
            size_t gap = q && q->at - pos < (int64_t)left ? (size_t)(q->at - pos) : left;
            memset(out, 0, gap);
            static int told; // normal after a picture's number; anywhere else it is something the game needed
            if ((!lo || pos >= (int64_t)dat.p[lo - 1].at + dat.p[lo - 1].size + (4 << 20)) && told++ < 20)
                l_error("files: %u bytes read at %lld, which " DAT_PATH " does not have", (unsigned)gap, pos);
            out += gap; pos += gap; left -= gap;
            continue;
        }
        size_t k = (int64_t)q->at + q->size - pos < (int64_t)left ? (size_t)((int64_t)q->at + q->size - pos) : left;
        int r = sceIoPread(id, out, k, (int64_t)q->here + (pos - q->at));
        if (r < 0) return r;
        out += r; pos += r; left -= r;
        if (r < (int)k) break;
        lo++;
    }
    return n - left;
}

static SceUID uid(int fd) {
    if (fd < FIRST || fd >= FIRST + N || !tab[fd - FIRST].used) { errno = EBADF; return -1; }
    return tab[fd - FIRST].id;
}

// Our full paths begin with "ux0:", not "/": when the engine makes folders it takes them for relative
// ones and puts its own folder in front, once or twice. The last "ux0:" is the path it meant.
static const char *place(const char *path) {
    const char *last = path, *p = path;
    while ((p = strstr(p, "ux0:"))) last = p++;
    return last;
}

int ib2_open(const char *path, int flags, ...) {
    int mode = 0666, f;
    path = place(path);
    if (!strcmp(path, "/proc/cpuinfo")) path = "app0:cpuinfo";
    else if (!strcmp(path, "/proc/meminfo")) path = "app0:meminfo";
    // Android's own count of the cores (android_getCpuCount). Without it the engine believes in a
    // single one and never starts its rendering thread. Three are open to an app here.
    else if (!strcmp(path, "/sys/devices/system/cpu/present") || !strcmp(path, "/sys/devices/system/cpu/possible")) path = "app0:cpus";
    if (flags & 0100) { va_list ap; va_start(ap, flags); mode = va_arg(ap, int); va_end(ap); }
    switch (flags & 3) { case 0: f = SCE_O_RDONLY; break; case 1: f = SCE_O_WRONLY; break; default: f = SCE_O_RDWR; }
    if (flags & 0100) f |= SCE_O_CREAT;
    if (flags & 0200) f |= SCE_O_EXCL;
    if (flags & 01000) f |= SCE_O_TRUNC;
    if (flags & 02000) f |= SCE_O_APPEND;
    if (!strchr(path, ':')) { // Linux paths (/sys, /proc, /dev): none exist here
        l_debug("open(%s): no such place on this console", path);
        errno = ENOENT;
        return -1;
    }
    int from_dat = dat.on && !strcmp(path, APK_PATH);
    SceUID id = sceIoOpen(from_dat ? DAT_PATH : path, f, (mode & 0777) | 0606) /* an unsafe program must grant the system bits itself */;
    if (flags & 0100) dirs_changed();
    if (id < 0) { l_debug("open(%s, %#o): 0x%08x", path, flags, id); return fail(id); }
    lock();
    int i = 0;
    while (i < N && tab[i].used) i++;
    if (i < N) { tab[i].used = 1; tab[i].id = id; tab[i].dat = from_dat; tab[i].pos = 0; snprintf(tab[i].path, sizeof(tab[i].path), "%s", path); }
    unlock();
    if (i == N) { sceIoClose(id); l_error("open(%s): the table of %d files is full", path, N); errno = EMFILE; return -1; }
    l_debug("open(%s, %#o): %d", path, flags, FIRST + i);
    return FIRST + i;
}
int ib2_close(int fd) {
    SceUID id = uid(fd);
    if (id < 0) return -1;
    lock();
    tab[fd - FIRST].used = 0;
    unlock();
    int r = sceIoClose(id);
    return r < 0 ? fail(r) : 0;
}
int ib2_read(int fd, void *b, size_t n) {
    SceUID id = uid(fd);
    if (id < 0) return -1;
    uint64_t t = sceKernelGetProcessTimeWide();
    int apk = tab[fd - FIRST].dat, r = apk ? dat_read(id, b, n, tab[fd - FIRST].pos) : sceIoRead(id, b, n);
    if (apk && r > 0) tab[fd - FIRST].pos += r;
    if (r < 0) { l_error("read(%s, %u): 0x%08x", tab[fd - FIRST].path, (unsigned)n, r); return fail(r); }
    reading(t, r);
    return r;
}
int ib2_write(int fd, const void *b, size_t n) {
    if (fd == 1 || fd == 2) { l_info("[stdio] %.*s", (int)n, (const char *)b); return n; }
    SceUID id = uid(fd);
    if (id < 0) return -1;
    int r = sceIoWrite(id, b, n);
    return r < 0 ? fail(r) : r;
}
int64_t ib2_lseek64(int fd, int64_t off, int whence) {
    SceUID id = uid(fd);
    if (id < 0) return -1;
    if (tab[fd - FIRST].dat) {
        int64_t to = off + (whence == SEEK_SET ? 0 : whence == SEEK_CUR ? tab[fd - FIRST].pos : dat.size);
        if (to < 0) { errno = EINVAL; return -1; }
        n_seek++;
        return tab[fd - FIRST].pos = to;
    }
    int64_t r = sceIoLseek(id, off, whence); // SEEK_SET, CUR, END: same numbers
    if (r < 0) return fail((int)r);
    n_seek++;
    return r;
}
long ib2_lseek(int fd, long off, int whence) {
    int64_t r = ib2_lseek64(fd, off, whence);
    if (r > 0x7fffffffLL) { errno = EOVERFLOW; return -1; }
    return (long)r;
}
int ib2_pread64(int fd, void *b, size_t n, int64_t off) {
    SceUID id = uid(fd);
    if (id < 0) return -1;
    uint64_t t = sceKernelGetProcessTimeWide();
    int r = tab[fd - FIRST].dat ? dat_read(id, b, n, off) : sceIoPread(id, b, n, off);
    if (r < 0) { l_error("pread(%s, %u at %lld): 0x%08x", tab[fd - FIRST].path, (unsigned)n, off, r); return fail(r); }
    reading(t, r);
    return r;
}
int ib2_pread(int fd, void *b, size_t n, long off) { return ib2_pread64(fd, b, n, off); }

// 32-bit ARM bionic `struct stat`, which is also its stat64.
typedef struct {
    unsigned long long st_dev;
    unsigned char pad0[4];
    unsigned long __st_ino;
    unsigned int st_mode, st_nlink, st_uid, st_gid;
    unsigned long long st_rdev;
    unsigned char pad3[4];
    long long st_size;
    unsigned long st_blksize;
    unsigned long long st_blocks;
    int atime_, atime_ns, mtime_, mtime_ns, ctime_, ctime_ns;
    unsigned long long st_ino;
} bionic_stat;
_Static_assert(sizeof(bionic_stat) == 104, "bionic stat size");
_Static_assert(__builtin_offsetof(bionic_stat, st_size) == 48, "bionic st_size offset");
_Static_assert(__builtin_offsetof(bionic_stat, mtime_) == 80, "bionic st_mtime offset");

static int unix_time(const SceDateTime *d) {
    time_t t = 0;
    return sceRtcConvertDateTimeToTime_t(d, &t) < 0 ? 0 : (int)t;
}
static void convert(const SceIoStat *s, bionic_stat *o) {
    memset(o, 0, sizeof(*o));
    o->st_mode = SCE_S_ISDIR(s->st_mode) ? 0040777 : 0100666;
    o->st_nlink = 1;
    o->st_size = s->st_size;
    o->st_blksize = 4096;
    o->st_blocks = (s->st_size + 511) / 512;
    o->atime_ = unix_time(&s->st_atime);
    o->mtime_ = unix_time(&s->st_mtime);
    o->ctime_ = unix_time(&s->st_ctime);
}
int ib2_stat(const char *path, void *st) {
    SceIoStat s;
    path = place(path);
    if (!strchr(path, ':')) { errno = ENOENT; return -1; }
    int apk = dat.on && !strcmp(path, APK_PATH), r = sceIoGetstat(apk ? DAT_PATH : path, &s);
    if (apk) s.st_size = dat.size;
    l_debug("stat(%s): 0x%08x", path, r);
    if (r < 0) return fail(r);
    convert(&s, st);
    return 0;
}
int ib2_fstat(int fd, void *st) {
    SceUID id = uid(fd);
    SceIoStat s;
    if (id < 0) return -1;
    int r = sceIoGetstatByFd(id, &s);
    if (r < 0) return fail(r);
    if (tab[fd - FIRST].dat) s.st_size = dat.size;
    convert(&s, st);
    return 0;
}
int ib2_access(const char *path, int mode) {
    SceIoStat s;
    path = place(path);
    if (!strchr(path, ':')) { errno = ENOENT; return -1; }
    int r = sceIoGetstat(dat.on && !strcmp(path, APK_PATH) ? DAT_PATH : path, &s);
    return r < 0 ? fail(r) : 0; // everything under ux0:data can be read and written
}
// InternalMakeDirectory reads the result upside down: after a success it goes on only if errno still says
// EEXIST, left by the parent folder. bionic leaves errno alone on success, so this must as well.
int ib2_mkdir(const char *path, unsigned mode) {
    int before = errno;
    path = place(path);
    if (!strchr(path, ':')) { l_warn("mkdir(%s): no such place on this console", path); errno = ENOENT; return -1; }
    int r = sceIoMkdir(path, 0777);
    dirs_changed();
    if (r < 0) { // a folder already there is not always announced as such (ux0: itself)
        SceIoStat s;
        if (sceIoGetstat(path, &s) >= 0 || path[strlen(path) - 1] == ':') { errno = EEXIST; return -1; }
    }
    l_info("mkdir(%s): 0x%08x", path, r);
    if (r < 0) return fail(r);
    errno = before;
    return 0;
}
int ib2_unlink(const char *path) {
    path = place(path);
    int r = sceIoRemove(path);
    dirs_changed();
    l_info("unlink(%s): 0x%08x", path, r);
    return r < 0 ? fail(r) : 0;
}
int ib2_rename(const char *from, const char *to) { // replaces the destination, as everywhere but here
    from = place(from);
    to = place(to);
    int r = sceIoRename(from, to);
    if ((unsigned)r == 0x80010011) {
        r = sceIoRemove(to);
        if (r >= 0) r = sceIoRename(from, to);
    }
    dirs_changed();
    l_info("rename(%s, %s): 0x%08x", from, to, r);
    return r < 0 ? fail(r) : 0;
}
int ib2_fileno(void *f) { return f ? STREAM : -1; }
int ib2_fsync(int fd) {
    if (fd == STREAM) { int r = sceIoSync("ux0:", 0); return r < 0 ? fail(r) : 0; }
    SceUID id = uid(fd);
    if (id < 0) return -1;
    int r = sceIoSyncByFd(id, 0);
    return r < 0 ? fail(r) : 0;
}
int ib2_utimes(const char *path, const void *times) { // struct timeval[2], or NULL for now
    const int *t = times;
    path = place(path);
    SceIoStat s;
    memset(&s, 0, sizeof(s));
    if (t) { sceRtcConvertTime_tToDateTime(t[0], &s.st_atime); sceRtcConvertTime_tToDateTime(t[2], &s.st_mtime); }
    else { sceRtcGetCurrentClockUtc(&s.st_atime); s.st_mtime = s.st_atime; }
    int r = sceIoChstat(path, &s, 0x10 | 0x20); // access and modification times
    return r < 0 ? fail(r) : 0;
}
void files_report(void) {
    int open = 0;
    for (int i = 0; i < N; i++) open += tab[i].used;
    l_info("files: %d open, %u reads, %u KB, %u seeks", open, n_read, (unsigned)(bytes >> 10), n_seek);
    dirs_report();
}