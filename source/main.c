// Infinity Blade II (Android 1.1.1, ARMv7) loader: first bring-up build.
// Plays the part of UE3JavaApp: same native calls, in the same order.
#include <falso_jni/FalsoJNI.h>
#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <psp2/apputil.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/power.h>
#include <psp2/system_param.h>
#include <psp2/touch.h>

#include "controls.h"
#include "ib2.h"
#include "dirs.h"
#include "utils/glutil.h"
#include "utils/logger.h"
#include "utils/utils.h"

int _newlib_heap_size_user = 192 * 1024 * 1024;
int sceLibcHeapSize = 4 * 1024 * 1024;
so_module so_mod;

void log_open(void);
void so_patch(void);
void alloc_init(void);
void alloc_report(void);

static void stop(const char *why) {
    l_fatal("STOP: %s", why);
    sceKernelExitProcess(1);
}
void memory_report(const char *when) {
    SceKernelFreeMemorySizeInfo i = { .size = sizeof(i) };
    sceKernelGetFreeMemorySize(&i);
    struct mallinfo m = mallinfo();
    l_info("memory %s: heap used %u KB of %u KB (taken %u KB); system free: user %d KB, cdram %d KB, phycont %d KB", when,
           m.uordblks / 1024, _newlib_heap_size_user / 1024, m.arena / 1024, i.size_user / 1024, i.size_cdram / 1024,
           i.size_phycont / 1024);
}
char ib2_lang[6]; // for our own menu
static const char *locale(void) { // Java's Locale.toString()
    static const char *const codes[] = { "ja_JP", "en_US", "fr_FR", "es_ES", "de_DE", "it_IT", "nl_NL", "pt_PT", "ru_RU", "ko_KR",
        "zh_TW", "zh_CN", "fi_FI", "sv_SE", "da_DK", "no_NO", "pl_PL", "pt_BR", "en_GB", "tr_TR" };
    int lang = -1;
    SceAppUtilInitParam init;
    SceAppUtilBootParam boot;
    memset(&init, 0, sizeof(init));
    memset(&boot, 0, sizeof(boot));
    sceAppUtilInit(&init, &boot);
    sceAppUtilSystemParamGetInt(SCE_SYSTEM_PARAM_ID_LANG, &lang);
    return lang >= 0 && lang < (int)(sizeof(codes) / sizeof(*codes)) ? codes[lang] : "en_US";
}

#define THIZ ((jobject)0x42424242)
#define NATIVE(ret, name, ...) ((ret (*)(JNIEnv *, jobject, ##__VA_ARGS__))need("NativeCallback_" #name))
static void *need(const char *name) {
    void *f = java_native(name);
    if (!f) stop(name);
    return f;
}

// UE3JavaApp.onTouchEvent: 0 down, 1 up, 2 move; unchanged moves are not sent.
static jboolean (*input)(JNIEnv *, jobject, jint, jint, jint, jint, jlong);
static void touch(void) {
    static struct { int on, id, x, y, seen; } finger[6];
    SceTouchData d;
    if (sceTouchPeek(SCE_TOUCH_PORT_FRONT, &d, 1) < 0) return;
    controls_fingers(&d);
    jlong ms = sceKernelGetProcessTimeWide() / 1000;
    int down = 0;
    for (int i = 0; i < 6; i++) { finger[i].seen = 0; down += finger[i].on; }
    for (unsigned k = 0; k < d.reportNum && k < 6; k++) {
        int x = d.report[k].x / 2, y = d.report[k].y / 2, i = 0;
        while (i < 6 && !(finger[i].on && finger[i].id == d.report[k].id)) i++;
        if (i == 6) { // Android gives a new finger the lowest free number
            for (i = 0; i < 6 && finger[i].on; i++) ;
            if (i == 6) continue;
            finger[i].on = 1;
            finger[i].id = d.report[k].id;
            if (!movie_tap(down++ ? 2 : 0)) input(&jni, THIZ, 0, x, y, i, ms);
        } else if ((x != finger[i].x || y != finger[i].y) && !movie_tap(2)) input(&jni, THIZ, 2, x, y, i, ms);
        finger[i].x = x;
        finger[i].y = y;
        finger[i].seen = 1;
    }
    for (int i = 0; i < 6; i++)
        if (finger[i].on && !finger[i].seen) {
            finger[i].on = 0;
            if (!movie_tap(--down ? 2 : 1)) input(&jni, THIZ, 1, finger[i].x, finger[i].y, i, ms);
        }
}

// First start only: the settings the engine would otherwise choose for a modern
// phone. One "name=value" per line, as IB2Settings_Load reads them; the game's own
// menu can change them afterwards.
static void first_settings(void) {
    // fxaa: the game's own smoothing of jagged edges, too slow here; the chip does it (game.c)
    static const char text[] = "originallook=1\nfxaa=0\n";
    SceUID f = sceIoOpen(CONTENT_PATH "ib2settings", SCE_O_WRONLY | SCE_O_CREAT | SCE_O_EXCL, 0666);
    if (f < 0) return;
    sceIoWrite(f, text, sizeof(text) - 1);
    sceIoClose(f);
    l_info("first start: Original Look on");
}

// Sleep and wake, or the PS button and back. The console tells it here; the main loop
// then does what UE3JavaApp.SetInterruption does when Android pauses and resumes the game.
static volatile unsigned power_events;
static int on_power(int id, int count, int info, void *arg) { power_events |= info; return 0; }
static void clocks(void) {
    scePowerSetArmClockFrequency(444);
    scePowerSetBusClockFrequency(222);
    scePowerSetGpuClockFrequency(222);
    scePowerSetGpuXbarClockFrequency(166);
}
static void interruption(int asleep) {
    static jboolean (*changed)(JNIEnv *, jobject, jboolean);
    static int paused;
    if (paused == asleep) return;
    if (!changed) changed = NATIVE(jboolean, InterruptionChanged, jboolean);
    uint64_t t = sceKernelGetProcessTimeWide();
    if (asleep) {
        controls_release();
        movie_abort();
        song_pause(1);
    } else song_pause(0);
    // Refused while the engine starts: Java then waits until it is up, here the next event does.
    int r = changed(&jni, THIZ, asleep);
    if (r) paused = asleep;
    else if (asleep) song_pause(0);
    l_info("sleep: engine %s: %d, %u ms", asleep ? "paused" : "resumed", r, (unsigned)((sceKernelGetProcessTimeWide() - t) / 1000));
}
int bench_sleep(void) __attribute__((weak)); // bench only: 1 asleep, 0 awake, as written in veille.txt
static void sleep_and_wake(void) {
    sceKernelCheckCallback();
    if (bench_sleep) interruption(bench_sleep());
    unsigned e = __atomic_exchange_n(&power_events, 0, __ATOMIC_SEQ_CST);
    if (!e) return;
    unsigned back = SCE_POWER_CB_SYSTEM_RESUMING | SCE_POWER_CB_SYSTEM_RESUME | SCE_POWER_CB_APP_RESUME;
    if (e & (back | SCE_POWER_CB_SYSTEM_SUSPEND)) l_info("sleep: console event 0x%x", e);
    if ((e & SCE_POWER_CB_SYSTEM_SUSPEND) && !(e & back)) interruption(1);
    if (e & back) {
        clocks();
        interruption(0);
    }
}

int main(void) {
    static const char *const dirs[] = { "ux0:data/ib2", "ux0:data/ib2/files", "ux0:data/ib2/files/UnrealEngine3" };
    for (int i = 0; i < 3; i++) sceIoMkdir(dirs[i], 0777);
    log_open();
    dirs_init();
    l_info("ib2 loader, built " __DATE__ " " __TIME__);
    clocks();
    sceTouchSetSamplingState(SCE_TOUCH_PORT_FRONT, SCE_TOUCH_SAMPLING_STATE_START);
    controls_init();
    memory_report("at start");
    first_settings();
    sceIoRemove(DATA_PATH "error.txt");
    if (!data_open()) stop(DAT_PATH " is missing: copy the whole data folder there");

    // The normal engine, as in the original game. dev.txt asks for the one with the
    // developer's messages, for tests only; the game's switch between both is then offered too.
    const char *engine = DATA_PATH "libIB2.so";
    int dev = test_file(DATA_PATH "dev.txt");
    if (dev >= 0) { sceIoClose(dev); engine = DATA_PATH "libIB2_dev.so"; java_two_engines(); }
    l_info("engine: %s", engine);
    if (!module_loaded("kubridge")) stop("kubridge is not loaded");
    int r = so_file_load(&so_mod, engine, 0x98000000);
    if (r < 0) {
        l_fatal("so_file_load: 0x%08x", r);
        stop("cannot load the engine: its .so file must be in " DATA_PATH);
    }
    l_info("stage 1 loaded: text %p + %u KB, %d data segments, %u constructors", (void *)so_mod.text_base,
           (unsigned)so_mod.text_size / 1024, so_mod.n_data, (unsigned)so_mod.num_init_array);
    so_relocate(&so_mod);
    l_info("stage 2 relocated");
    r = ib2_resolve(&so_mod);
    if (r) stop("missing imports");
    l_info("stage 3 imports resolved");
    so_patch();
    alloc_init();
    game_init();
    so_flush_caches(&so_mod);
    gl_preload();
    java_init();
    l_info("stage 4 patched, JNI ready");
    for (uint32_t i = 0; i < so_mod.num_init_array; i++) {
        void (*f)(void) = so_mod.init_array[i];
        if (!f || f == (void (*)(void))-1) continue;
        l_debug("constructor %u/%u engine+0x%x", (unsigned)i + 1, (unsigned)so_mod.num_init_array,
                (unsigned)((uintptr_t)f - so_mod.load_addr));
        f();
    }
    l_info("stage 5 constructors done");
    memory_report("after constructors");

    // Activity.onCreate. The engine has no DT_HASH table, which so_symbol may want: plain search.
    jint (*on_load)(JavaVM *, void *) = NULL;
    for (uint32_t i = 1; i < so_mod.num_dynsym && !on_load; i++)
        if (!strcmp(so_mod.dynstr + so_mod.dynsym[i].st_name, "JNI_OnLoad"))
            on_load = (void *)(so_mod.load_addr + so_mod.dynsym[i].st_value);
    if (!on_load) stop("no JNI_OnLoad");
    r = on_load(&jvm, NULL);
    l_info("stage 6 JNI_OnLoad: 0x%x", r);
    l_info("shipping build: %d", NATIVE(jboolean, IsShippingBuild)(&jni, THIZ));
    NATIVE(void, SetAppVersion, jint)(&jni, THIZ, APP_VERSION);

    // systemStartupCheck: ActivityManager.MemoryInfo.availMem, in bytes
    struct mallinfo m = mallinfo();
    jlong avail = (jlong)_newlib_heap_size_user - m.uordblks;
    r = NATIVE(jboolean, SystemStats, jlong)(&jni, THIZ, avail);
    l_info("SystemStats(%u KB): %d", (unsigned)(avail / 1024), r);
    NATIVE(void, KeyPadChange, jboolean)(&jni, THIZ, 0);

    // surfaceCreated
    if (!NATIVE(jboolean, InitEGLCallback)(&jni, THIZ)) stop("InitEGLCallback failed");
    if (NATIVE(jboolean, IsNativeEGL)(&jni, THIZ)) stop("the engine chose its native EGL path (ANGLE)");
    java_surface_ready = 1;
    l_info("stage 7 graphics ready");
    movie_opening();

    // PostStartup
    snprintf(ib2_lang, sizeof(ib2_lang), "%s", locale());
    l_info("language: %s", ib2_lang);
    NATIVE(void, LanguageSet, jstring)(&jni, THIZ, jni->NewStringUTF(&jni, locale()));
    l_info("language chosen in the game: \"%s\"", java_language());
    NATIVE(void, LanguageOverride, jstring)(&jni, THIZ, jni->NewStringUTF(&jni, java_language()));
    NATIVE(void, SetModsDir, jstring)(&jni, THIZ, jni->NewStringUTF(&jni, CONTENT_PATH "Mods/"));
    NATIVE(void, SetModsBuiltIn, jboolean)(&jni, THIZ, 0);
    input = NATIVE(jboolean, InputEvent, jint, jint, jint, jint, jlong);
    void (*network)(JNIEnv *, jobject, jboolean, jboolean) = NATIVE(void, NetworkUpdate, jboolean, jboolean);
    // Two parameters more than Java declares; Java leaves them undefined, zero here.
    r = NATIVE(jboolean, Initialize, jint, jint, jfloat, jboolean, jobject, jboolean)(&jni, THIZ, SCREEN_W, SCREEN_H, 5.0f, 0, NULL, 0);
    l_info("stage 8 Initialize: %d", r);

    SceUID cb = sceKernelCreateCallback("ib2_power", 0, on_power, NULL);
    r = cb < 0 ? cb : scePowerRegisterCallback(cb);
    if (r < 0) l_warn("sleep: the console's messages are not available: 0x%08x", r);
    for (unsigned t = 1; !java_quit; t++) {
        sceKernelDelayThread(8000);
        sleep_and_wake();
        touch();
        java_network();
        if (t % 125) continue;
        network(&jni, THIZ, 0, 0); // every second, as UpdateNetworkTask
        sceKernelPowerTick(SCE_KERNEL_POWER_TICK_DEFAULT);
        if (t % 1250) continue;
        memory_report("now");
        gfx_report();
        files_report();
        sound_report();
        alloc_report();
    }
    l_info("the engine asked to close");
    sceKernelDelayThread(200000);
    sceKernelExitProcess(0);
}
