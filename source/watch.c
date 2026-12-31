// What the engine does while no picture comes out. Its big jobs go through the table of imported
// functions: their address there is replaced by one of ours, which times the call. Time spent in
// one watched job inside another counts for the inner one only. The game's own thread only.
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "ib2.h"
#include "utils/logger.h"

typedef uint64_t (*fn)(int, int, int, int, int, int, int, int, int, int);
#define JOBS(J) \
    J(tick,     "_ZN6UWorld4TickE10ELevelTickf", 0) \
    J(loadmap,  "_ZN11UGameEngine7LoadMapERK4FURLP13UPendingLevelR7FString", 0) \
    J(garbage,  "_ZN7UObject14CollectGarbageEyj", 0) \
    J(purge,    "_ZN7UObject23IncrementalPurgeGarbageEjf", 0) \
    J(flush,    "_ZN7UObject17FlushAsyncLoadingE5FName", 0) \
    J(async,    "_ZN7UObject19ProcessAsyncLoadingEjf5FName", 0) \
    J(object,   "_ZN7UObject16StaticLoadObjectEP6UClassPS_PKwS4_mP11UPackageMapj", 3) \
    J(package,  "_ZN7UObject11LoadPackageEP8UPackagePKwm", 2) \
    J(endload,  "_ZN7UObject7EndLoadEPKw", 0) \
    J(streaming,"_ZN6UWorld20UpdateLevelStreamingEP16FSceneViewFamily", 0) \
    J(flushlev, "_ZN6UWorld19FlushLevelStreamingEP16FSceneViewFamilyj5FName", 0) \
    J(addlevel, "_ZN6UWorld10AddToWorldEP15ULevelStreaming", 0) \
    J(remlevel, "_ZN6UWorld15RemoveFromWorldEP15ULevelStreaming", 0) \
    J(preparemap,"_ZN11UGameEngine16PrepareMapChangeERK6TArrayI5FName17FDefaultAllocatorE", 0) \
    J(commitmap,"_ZN11UGameEngine15CommitMapChangeEv", 0) \
    J(beginplay,"_ZN6ULevel14RouteBeginPlayEj", 0) \
    J(render,   "_Z22FlushRenderingCommandsv", 0) \
    J(sleep,    "_Z8appSleepf", 0) \
    J(linker,   "_ZN11ULinkerLoad4TickEfj", 0) \
    J(texalloc, "_ZN11ULinkerLoad22StartTextureAllocationEv", 0) \
    J(remap,    "_ZN11ULinkerLoad12RemapClassesEv", 0) \
    J(allobj,   "_ZN11ULinkerLoad14LoadAllObjectsEj", 0) \
    J(export,   "_ZN11ULinkerLoad12CreateExportEi", 0) \
    J(import,   "_ZN11ULinkerLoad12CreateImportEi", 0) \
    J(verify,   "_ZN11ULinkerLoad12VerifyImportEi", 0) \
    J(preload,  "_ZN11ULinkerLoad7PreloadEP7UObject", 0) \
    J(postload, "_ZN7UObject19ConditionalPostLoadEv", 0) \
    J(apcreate, "_ZN13FAsyncPackage13CreateExportsEv", 0) \
    J(appost,   "_ZN13FAsyncPackage15PostLoadObjectsEv", 0) \
    J(appfin,   "_ZN13FAsyncPackage13FinishObjectsEv", 0) \
    J(start, "_ZN20ASwordBossSpawnPoint12StartLoadingEj", 0) \
    J(unload, "_ZN20ASwordBossSpawnPoint14StartUnloadingEj", 0) \
    J(finished, "_ZN20ASwordBossSpawnPoint22FinishedLoadingPackageEP8UPackage", 0) \
    J(levelin, "_ZN20ASwordBossSpawnPoint15PostLevelLoadedEv", 0) \
    J(waitbg, "_ZN12ASwordBasePC18BlockForAsyncLoadsEv", 0) \
    J(unzip,    "_Z19appUncompressMemory17ECompressionFlagsPviPKvij", 0)
#define ID(id, symbol, name) id,
enum { JOBS(ID) COUNT };
typedef struct { unsigned us, calls; } spent;
static fn call[COUNT];
static spent job[COUNT];
static int thread, depth, stack[32];
static uint64_t since;

static void tell(spent *s, char *out, int size) { // longest first; empties s
    static const char *const names[] = {
#define NAME(id, symbol, name) #id,
        JOBS(NAME)
    };
    int n = 0;
    out[0] = 0;
    for (int k = 0; k < 9 && n < size; k++) {
        int best = 0;
        for (int i = 1; i < COUNT; i++) if (s[i].us > s[best].us) best = i;
        if (s[best].us < 20000) break;
        n += snprintf(out + n, size - n, "%s%s %u ms (%u)", n ? ", " : "", names[best], s[best].us / 1000, s[best].calls);
        s[best].us = 0;
    }
}

static uint64_t run(int id, int a, int b, int c, int d, int e, int f, int g, int h, int i, int j, const uint16_t *name) {
    if (sceKernelGetThreadId() != thread || depth >= 31) return call[id](a, b, c, d, e, f, g, h, i, j);
    uint64_t t = sceKernelGetProcessTimeWide(), begin = t;
    if (depth) job[stack[depth - 1]].us += (unsigned)(t - since);
    stack[depth++] = id;
    since = t;
    char n[100];
    int k = 0;
    for (; name && k < 99 && name[k]; k++) n[k] = name[k] < 128 ? name[k] : '?';
    n[k] = 0;
    spent before[name ? COUNT : 1];
    if (name) memcpy(before, job, sizeof(before));
    uint64_t r = call[id](a, b, c, d, e, f, g, h, i, j);
    t = sceKernelGetProcessTimeWide();
    job[id].us += (unsigned)(t - since);
    job[id].calls++;
    depth--;
    since = t;
    if (name && t - begin > 150000) {
        char s[400];
        for (int m = 0; m < COUNT; m++) if (job[m].calls >= before[m].calls && job[m].us >= before[m].us) { before[m].us = job[m].us - before[m].us; before[m].calls = job[m].calls - before[m].calls; } else before[m] = job[m];
        tell(before, s, sizeof(s));
        l_info("slow: %s in %u ms: %s", n, (unsigned)((t - begin) / 1000), s);
    }
    return r;
}
#define NAMED_0 NULL
#define NAMED_2 (const uint16_t *)b
#define NAMED_3 (const uint16_t *)c
#define WRAP(id, symbol, name) static uint64_t w_##id(int a, int b, int c, int d, int e, int f, int g, int h, int i, int j) { return run(id, a, b, c, d, e, f, g, h, i, j, NAMED_##name); }
JOBS(WRAP)

// The jobs that took the time since the last call; then starts again from zero.
void watch_tell(char *out, int size) {
    spent s[COUNT];
    memcpy(s, job, sizeof(s));
    memset(job, 0, sizeof(job));
    tell(s, out, size);
}
void *watch_of(void *engine) { // ours if it is timed here, to come before it in the tables
    static void *const ours[] = {
#define OURS(id, symbol, name) (void *)w_##id,
        JOBS(OURS)
    };
    for (int i = 0; i < COUNT; i++) if (engine && (void *)call[i] == engine) return ours[i];
    return engine;
}
void watch_thread(void) { if (!thread) thread = sceKernelGetThreadId(); } // called by the game's thread
void *engine_symbol(const char *name);
int in_tables(void *from, void *to); // game.c
void watch_init(void) {
    if (!log_on) return; // nothing is timed
    char said[640];
    int n = 0;
#define PUT(id, symbol, name) { \
        call[id] = (fn)engine_symbol(symbol); \
        n += snprintf(said + n, n < 630 ? sizeof(said) - n : 0, " %s %d", #id, in_tables((void *)call[id], (void *)w_##id)); }
    JOBS(PUT)
    l_info("watch:%s", said);
}
