// Folder listings for the engine. For every file it looks for and does not find under the exact
// name, UE3 (FFileManagerAndroid::FindAlternateFileCase) lists the current folder again to find it
// in another case, then tries the path itself as a folder. On the console: 6053 listings and 2590
// refusals while starting, 24 of the 35 seconds before the first picture (log of 28 December 2026).
//
// The current folder's list and the paths that do not exist are kept until something is created,
// renamed or removed (dirs_changed). Every other folder is read from the card as before.
#include "dirs.h"

#include <errno.h>
#include <psp2/kernel/threadmgr.h>
#include <stdlib.h>
#include <string.h>

#include "reimpl/io.h"
#include "utils/logger.h"

typedef struct { int users, count; dirent64_bionic e[]; } listing;
typedef struct { DIR *real; listing *kept; int at; dirent64_bionic out; } folder;

#define MISSING 4096 // paths, by hash; about 650 while starting
static uint64_t missing[MISSING];
static int n_missing;
static listing *here;
static volatile unsigned changes = 1;
static unsigned seen; // value of changes when what is kept was read
static unsigned from_card, from_memory, refused;
static SceKernelLwMutexWork m;

void dirs_init(void) { sceKernelCreateLwMutex(&m, "ib2_dirs", 0, 0, NULL); }
void dirs_changed(void) { __atomic_fetch_add(&changes, 1, __ATOMIC_SEQ_CST); }

static void release(listing *l) { if (l && !--l->users) free(l); }

// With the lock held.
static void forget_if_changed(void) {
    unsigned now = __atomic_load_n(&changes, __ATOMIC_SEQ_CST);
    if (seen == now) return;
    seen = now;
    release(here);
    here = NULL;
    memset(missing, 0, sizeof(missing));
    n_missing = 0;
}
static uint64_t number(const char *path) {
    uint64_t h = 14695981039346656037ULL;
    for (; *path; path++) h = (h ^ (uint8_t)*path) * 1099511628211ULL;
    return h | !h; // never 0, which means a free place
}
static uint64_t *place_of(uint64_t h) { // where it is, or the free place for it
    unsigned i = (unsigned)(h ^ h >> 32) % MISSING;
    while (missing[i] && missing[i] != h) i = (i + 1) % MISSING;
    return &missing[i];
}
static listing *list(DIR *d) {
    int room = 16;
    listing *l = malloc(sizeof(*l) + room * sizeof(l->e[0]));
    if (!l) return NULL;
    l->users = 1;
    l->count = 0;
    for (dirent64_bionic *e; (e = readdir_soloader(d)); l->e[l->count++] = *e)
        if (l->count == room) {
            listing *more = realloc(l, sizeof(*l) + (room *= 2) * sizeof(l->e[0]));
            if (!more) { free(l); return NULL; }
            l = more;
        }
    return l;
}

void *ib2_opendir(char *path) {
    folder *f = calloc(1, sizeof(*f));
    if (!f) { errno = ENOMEM; return NULL; }
    int current = !strcmp(path, ".");
    sceKernelLockLwMutex(&m, 1, NULL);
    forget_if_changed();
    if (current && here) {
        f->kept = here;
        here->users++;
        from_memory++;
        sceKernelUnlockLwMutex(&m, 1);
        return f;
    }
    uint64_t h = number(path), *known = place_of(h);
    if (!current && *known) {
        refused++;
        sceKernelUnlockLwMutex(&m, 1);
        free(f);
        errno = ENOENT;
        return NULL;
    }
    // Read with the lock held: a change made meanwhile is noticed at the next call.
    from_card++;
    f->real = opendir_soloader(path);
    int why = errno;
    if (!f->real) {
        if (!current && (why == ENOENT || why == ENOTDIR) && n_missing < MISSING / 2) { *known = h; n_missing++; }
        sceKernelUnlockLwMutex(&m, 1);
        free(f);
        errno = why;
        return NULL;
    }
    if (current && (here = list(f->real))) {
        closedir_soloader(f->real);
        f->real = NULL;
        f->kept = here;
        here->users++;
    } else if (current) { // no memory for the list: read again from the start, as before
        closedir_soloader(f->real);
        f->real = opendir_soloader(path);
    }
    sceKernelUnlockLwMutex(&m, 1);
    if (!f->real && !f->kept) { free(f); return NULL; }
    return f;
}
void *ib2_readdir(void *dir) {
    folder *f = dir;
    if (f->kept) return f->at < f->kept->count ? (f->out = f->kept->e[f->at++], &f->out) : NULL;
    sceKernelLockLwMutex(&m, 1, NULL); // the base gives every folder the same buffer
    dirent64_bionic *e = readdir_soloader(f->real);
    if (e) f->out = *e;
    sceKernelUnlockLwMutex(&m, 1);
    return e ? &f->out : NULL;
}
int ib2_closedir(void *dir) {
    folder *f = dir;
    int r = 0;
    if (f->real) r = closedir_soloader(f->real);
    sceKernelLockLwMutex(&m, 1, NULL);
    release(f->kept);
    sceKernelUnlockLwMutex(&m, 1);
    free(f);
    return r;
}
void dirs_report(void) { l_info("folders: %u read on the card, %u listed from memory, %u known not to exist", from_card, from_memory, refused); }
