// Movies, as UE3JavaApp plays them: over the game's picture, which stays hidden, with
// the opening movie started at launch. The four files are converted on the PC to the
// screen's size (outils/films.ps1) and named after their original length, the only
// thing the engine gives that tells them apart: files/films/<length>.mp4.
#include <arm_neon.h>
#include <malloc.h>
#include <psp2/audioout.h>
#include <psp2/avplayer.h>
#include <psp2/display.h>
#include <psp2/gxm.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/sysmodule.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vitaGL.h>

#include "ib2.h"
#include "utils/logger.h"

#define OPENING 2241889 // SwordGame/Movies/Startup.mp4
#define STARTUP_LIMIT 5000000 // microseconds to get a first picture

extern void *gxm_color_surfaces_addr[]; // vitaGL's own screen buffers: idle while a movie covers the game
extern unsigned int gxm_front_buffer_index;

__attribute__((weak)) void bench_sound(int music, const int16_t *pcm, int frames, int rate); // only there in the bench build

enum { IDLE, STARTING, PLAYING, DONE }; // DONE: ended, memory still to be given back by the drawing thread
static volatile int state, want_stop, audio_on;
static SceAvPlayerHandle av;
static SceUID th_video, th_audio;
static struct { long long len; int asked, tap_skips; } now;   // asked: the engine knows about this movie
static int opening;       // ib2EarlyMovieState: 0 not started, 1 playing, 2 ended before it was asked for, 3 over
static int startup_phase = 1; // until HideSplash: a tap skips whatever plays

// ---- memory for the decoder's pictures. The video chip wants whole blocks of its own, in one
// physical piece: a part of vitaGL's memory is refused (sceAvPlayer's message: "Vdec Codec Engine
// cannot be Opened, 0x80020001"). Taken before vitaGL takes everything, and kept. The
// graphics chip is told about them, as in vitaGL's own example of a video player.
static struct { unsigned size; char *base; int used, mapped; } room[] = { { 2 * 1024 * 1024 }, { 14 * 1024 * 1024 }, { 1024 * 1024 }, { 1024 * 1024 } }; // two pictures, the decoder's work, its streams
#define ROOMS (int)(sizeof(room) / sizeof(*room))
void movie_reserve(void) {
    for (int i = 0; i < ROOMS; i++) {
        SceUID id = sceKernelAllocMemBlock("ib2_movie", SCE_KERNEL_MEMBLOCK_TYPE_USER_MAIN_PHYCONT_NC_RW, room[i].size, NULL);
        if (id < 0 || sceKernelGetMemBlockBase(id, (void **)&room[i].base) < 0) { room[i].base = NULL; l_warn("movie: no block of %u KB (0x%x)", room[i].size / 1024, id); }
    }
}
static void *pic_alloc(void *a, uint32_t align, uint32_t size) {
    for (int i = 0; i < ROOMS; i++)
        if (room[i].base && !room[i].used && size <= room[i].size) {
            room[i].used = 1;
            l_info("movie: decoder asks %u KB (aligned on %u KB): block %d", (unsigned)size / 1024, (unsigned)align / 1024, i);
            return room[i].base;
        }
    l_error("movie: no block for the %u KB the decoder asks", (unsigned)size / 1024);
    return NULL;
}
static void pic_free(void *a, void *p) { for (int i = 0; i < ROOMS; i++) if (p == room[i].base) room[i].used = 0; }
static void *cpu_alloc(void *a, uint32_t align, uint32_t size) { return memalign(align < 8 ? 8 : align, size); }
static void cpu_free(void *a, void *p) { free(p); }

// ---- NV12 (BT.709, 16 to 235) to the screen's RGBA, in 1/128ths
static void convert(const uint8_t *src, int w, int h, int pitch, uint32_t *dst, int stride) {
    const uint8x8_t k16 = vdup_n_u8(16), k128 = vdup_n_u8(128), kY = vdup_n_u8(149);
    const uint8_t *uv0 = src + pitch * h;
    if (w > SCREEN_W) w = SCREEN_W;
    if (h > SCREEN_H) h = SCREEN_H;
    for (int y = 0; y < h; y++) {
        const uint8_t *py = src + y * pitch, *puv = uv0 + (y / 2) * pitch;
        static uint32_t line[SCREEN_W] __attribute__((aligned(64))); // the screen's memory is uncached: whole lines only
        uint8_t *out = (uint8_t *)line;
        for (int x = 0; x + 16 <= w; x += 16, py += 16, puv += 16, out += 64) {
            uint8x16_t yy = vld1q_u8(py);
            uint8x8x2_t uv = vld2_u8(puv);
            int16x8_t u = vreinterpretq_s16_u16(vsubl_u8(uv.val[0], k128)), v = vreinterpretq_s16_u16(vsubl_u8(uv.val[1], k128));
            int16x8_t r = vmulq_n_s16(v, 230), g = vaddq_s16(vmulq_n_s16(u, 27), vmulq_n_s16(v, 68)), b = vmulq_n_s16(u, 135);
            int16x8x2_t r2 = vzipq_s16(r, r), g2 = vzipq_s16(g, g), b2 = vzipq_s16(b, b);
            uint8x8x4_t p;
            p.val[3] = vdup_n_u8(255);
            for (int half = 0; half < 2; half++) {
                uint16x8_t l = vmull_u8(vqsub_u8(half ? vget_high_u8(yy) : vget_low_u8(yy), k16), kY);
                int16x8_t Y = vreinterpretq_s16_u16(vminq_u16(l, vdupq_n_u16(32767)));
                p.val[0] = vqrshrun_n_s16(vqaddq_s16(Y, r2.val[half]), 7);
                p.val[1] = vqrshrun_n_s16(vqsubq_s16(Y, g2.val[half]), 7);
                p.val[2] = vqrshrun_n_s16(vqaddq_s16(vqaddq_s16(Y, b2.val[half]), b2.val[half]), 7);
                vst4_u8(out + 32 * half, p);
            }
        }
        memcpy(dst + y * stride, line, w * 4);
    }
}

static int audio_thread(SceSize n, void *p) {
    static int16_t silence[1024 * 2];
    int port = -1, rate = 0;
    while (audio_on) {
        SceAvPlayerFrameInfo f;
        if (!sceAvPlayerGetAudioData(av, &f)) { sceKernelDelayThread(1000); continue; }
        int mode = f.details.audio.channelCount == 1 ? SCE_AUDIO_OUT_MODE_MONO : SCE_AUDIO_OUT_MODE_STEREO;
        if (port < 0) {
            rate = f.details.audio.sampleRate;
            port = sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_MAIN, 1024, rate, mode);
            l_info("movie: sound %d Hz, %d channels, %u bytes at a time, port 0x%x", rate, f.details.audio.channelCount, (unsigned)f.details.audio.size, port);
            if (port < 0) break;
        }
        sceAudioOutOutput(port, f.pData);
    }
    if (port >= 0) { sceAudioOutOutput(port, silence); sceAudioOutOutput(port, NULL); sceAudioOutReleasePort(port); }
    return sceKernelExitDeleteThread(0);
}

// After the opening movie, most often skipped by a tap, the engine goes on loading for seconds with
// nothing to show: the movie's last picture stayed there, as if the game had stopped. Eight dots
// turn in a corner until the engine has loaded its first level (movie_covers). They are drawn in the screen buffer that
// vitaGL showed last, the only one the engine does not draw into.
static volatile int closing, turning;
static volatile uint64_t free_since; // the movie is over
static void waiting(const uint8_t *picture, int w, int h, int pitch) {
    static const int8_t at[8][2] = { {0,-20}, {14,-14}, {20,0}, {14,14}, {0,20}, {-14,14}, {-20,0}, {-14,-14} };
    uint32_t *fb = gxm_color_surfaces_addr[gxm_front_buffer_index];
    convert(picture, w, h, pitch, (void *)fb, SCREEN_W);
    for (unsigned turn = 0; !closing; turn++) {
        for (int i = 0; i < 8; i++) {
            unsigned v = 255 - ((turn - i) & 7) * 26; // the brightest one moves on
            for (int y = -4; y <= 4; y++)
                for (int x = -4; x <= 4; x++)
                    if (x * x + y * y <= 18) fb[(SCREEN_H - 48 + at[i][1] + y) * SCREEN_W + SCREEN_W - 48 + at[i][0] + x] = 0xff000000 | v << 16 | v << 8 | v;
        }
        SceDisplayFrameBuf d = { .size = sizeof(d), .base = fb, .pitch = SCREEN_W, .pixelformat = SCE_DISPLAY_PIXELFORMAT_A8B8G8R8, .width = SCREEN_W, .height = SCREEN_H };
        sceDisplaySetFrameBuf(&d, SCE_DISPLAY_SETBUF_NEXTFRAME);
        sceDisplayWaitSetFrameBuf();
        if (turn == 3) audio_on = 0;
        for (int i = 0; i < 10 && !closing; i++) sceKernelDelayThread(10000);
    }
}

static int video_thread(SceSize n, void *p) {
    int last_w = 0, last_h = 0, last_pitch = 0, first = startup_phase;
    uint64_t begin = sceKernelGetProcessTimeWide(), work = 0, taking = 0, stamp = 0, fresh = 0;
    unsigned shown = 0, back = 0;
    uint64_t length = 0; // milliseconds
    uint8_t *copy = NULL;
    while (!want_stop) {
        SceAvPlayerFrameInfo f;
        if (sceAvPlayerGetVideoData(av, &f)) {
            uint64_t tick = sceKernelGetProcessTimeWide();
            if (shown && f.timeStamp == stamp) { // the last picture given again and again: Vita3K's way to end
                if (tick - fresh > (tick - begin > length * 1000 ? 300000 : 5000000)) break; // sooner: only late
                sceKernelDelayThread(4000);
                continue;
            }
            stamp = f.timeStamp;
            fresh = tick;
            int w = f.details.video.width, h = f.details.video.height, pitch = (w + 31) & ~31;
            if (!shown) {
                SceAvPlayerStreamInfo i = { 0 };
                int r = sceAvPlayerGetStreamInfo(av, 0, &i);
                length = r < 0 ? 0 : i.duration;
                l_info("movie: picture %dx%d after %u ms; stream info 0x%x, %u ms long", w, h, (unsigned)((sceKernelGetProcessTimeWide() - begin) / 1000), r, (unsigned)length);
            }
            uint64_t t = sceKernelGetProcessTimeWide();
            void *fb = gxm_color_surfaces_addr[(gxm_front_buffer_index + 1 + back) % 3]; // the one on screen before the movie is left alone
            back ^= 1;
            // The decoder's picture is in uncached memory, very slow to read piece by piece (112 ms for
            // a picture on the console): taken as a whole first.
            const uint8_t *from = f.pData;
            unsigned bytes = pitch * h * 3 / 2;
            if (!copy) copy = memalign(64, bytes);
            if (copy) { memcpy(copy, from, bytes); from = copy; }
            taking += sceKernelGetProcessTimeWide() - t;
            convert(from, w, h, pitch, fb, SCREEN_W);
            last_w = w; last_h = h; last_pitch = pitch;
            work += sceKernelGetProcessTimeWide() - t;
            SceDisplayFrameBuf d = { .size = sizeof(d), .base = fb, .pitch = SCREEN_W, .pixelformat = SCE_DISPLAY_PIXELFORMAT_A8B8G8R8, .width = SCREEN_W, .height = SCREEN_H };
            sceDisplaySetFrameBuf(&d, SCE_DISPLAY_SETBUF_NEXTFRAME);
            sceDisplayWaitSetFrameBuf(); // the previous buffer is free from here on
            if (!shown++) state = PLAYING;
        } else {
            if (shown && !sceAvPlayerIsActive(av)) break;
            if (!shown && sceKernelGetProcessTimeWide() - begin > STARTUP_LIMIT) { l_error("movie: no picture after 5 s, given up (active %d, at %u ms)", sceAvPlayerIsActive(av), (unsigned)sceAvPlayerCurrentTime(av)); break; }
            sceKernelDelayThread(2000);
        }
    }
    unsigned ms = (unsigned)((sceKernelGetProcessTimeWide() - begin) / 1000);
    l_info("movie: %s after %u ms, %u pictures, %u us each to copy and convert (%u to copy), last one at %u ms", want_stop ? "stopped" : "ended", ms, shown,
           shown ? (unsigned)(work / shown) : 0, shown ? (unsigned)(taking / shown) : 0, (unsigned)stamp);
    int by_itself = !want_stop;
    if (by_itself) { // onCompletion, or MovieError
        if (now.len == OPENING && opening == 1) opening = now.asked ? 3 : 2;
        if (now.asked) {
            void (*finished)(void *, void *) = java_native("NativeCallback_MovieFinished");
            if (finished) finished(NULL, NULL); // clears the engine's "playing" word, nothing else
        }
    }
    if (want_stop) audio_on = 0; // skipped: its sound as well
    free_since = sceKernelGetProcessTimeWide();
    turning = first && copy && last_w == SCREEN_W && last_h == SCREEN_H;
    state = DONE;
    if (turning) waiting(copy, last_w, last_h, last_pitch);
    free(copy);
    return 0;
}

// Gives everything back. On the thread that draws, where vitaGL's memory may be touched.
static void close_movie(void) {
    if (state == IDLE) return;
    want_stop = closing = 1;
    turning = 0;
    sceKernelWaitThreadEnd(th_video, NULL, NULL);
    sceKernelDeleteThread(th_video);
    audio_on = 0;
    if (th_audio >= 0) sceKernelWaitThreadEnd(th_audio, NULL, NULL);
    sceAvPlayerStop(av);
    sceAvPlayerClose(av);
    state = IDLE;
}

// The console's player gives the address of its own memory as its handle, 0x81... or more:
// negative as an int, and yet valid. Sony's error codes are the ones in 0x80......
static void player_says(void *p, int32_t id, int32_t source, void *data) { // 1 stopped, 2 ready, 3 plays, 5 waits for data, 0x20 warning
    l_info("movie: player event 0x%x, source %d, 0x%x", (unsigned)id, (int)source, id == 0x20 && data ? *(unsigned *)data : 0);
}
static int bad_player(SceAvPlayerHandle h) { return !h || ((unsigned)h >> 24) == 0x80; }

static int start(long long len) {
    char path[128];
    SceIoStat st;
    snprintf(path, sizeof(path), FILES_PATH "films/%lld.mp4", len);
    if (sceIoGetstat(path, &st) < 0) { l_error("movie: %s is missing, the movie is skipped", path); return 0; }
    for (int i = 0; i < ROOMS; i++) {
        if (!room[i].base) { l_error("movie: no room for the decoder, the movie is skipped"); return 0; }
        room[i].used = 0;
        if (!room[i].mapped) {
            int m = sceGxmMapMemory(room[i].base, room[i].size, SCE_GXM_MEMORY_ATTRIB_RW);
            if (m < 0) { l_error("movie: the graphics chip refuses block %d (0x%x), the movie is skipped", i, m); return 0; }
            room[i].mapped = 1;
        }
    }

    int r = sceSysmoduleIsLoaded(SCE_SYSMODULE_AVPLAYER) == SCE_SYSMODULE_LOADED ? 0 : sceSysmoduleLoadModule(SCE_SYSMODULE_AVPLAYER);
    if (r < 0 && bench_sound) { l_warn("movie: bench: no Sony module (0x%x), the emulator's own player is tried", r); r = 0; }
    SceAvPlayerInitData d;
    memset(&d, 0, sizeof(d));
    d.memoryReplacement.allocate = cpu_alloc;
    d.memoryReplacement.deallocate = cpu_free;
    d.memoryReplacement.allocateTexture = pic_alloc;
    d.memoryReplacement.deallocateTexture = pic_free;
    d.eventReplacement.eventCallback = player_says;
    d.basePriority = 0xa0;
    d.numOutputVideoFrameBuffers = 2;
    d.autoStart = 1;
    av = r < 0 ? r : sceAvPlayerInit(&d);
    int a = r < 0 || bad_player(av) ? -1 : sceAvPlayerAddSource(av, path);
    l_info("movie: %s: module 0x%x, player 0x%x, source 0x%x", path, r, av, a);
    if (a < 0) {
        l_error("movie: cannot be opened, skipped");
        if (r >= 0 && !bad_player(av)) sceAvPlayerClose(av);
        return 0;
    }
    now.len = len;
    now.asked = now.tap_skips = 0;
    want_stop = 0;
    audio_on = 1;
    state = STARTING;
    th_audio = sceKernelCreateThread("ib2_movie_sound", audio_thread, 72, 32 * 1024, 0, 0, NULL);
    th_video = sceKernelCreateThread("ib2_movie", video_thread, 96, 64 * 1024, 0, 0, NULL);
    sceKernelStartThread(th_audio, 0, NULL);
    sceKernelStartThread(th_video, 0, NULL);
    while (state == STARTING) sceKernelDelayThread(2000); // the decoder takes its memory now
    return 1;
}

int movie_playing(void) { return state == STARTING || state == PLAYING; }

// IB2StartEarlyIntroMovie: right after the graphics are up, before the engine draws.
void movie_opening(void) { opening = start(OPENING) ? 1 : 0; }

// JavaCallback_StartVideo. 0: nothing to wait for, the engine must be told at once.
int movie_start(long long len, int tap_skips) {
    if (opening == 1 && len == OPENING && movie_playing()) {
        l_info("movie: the engine joins the opening movie");
        now.tap_skips = tap_skips;
        now.asked = 1;
        opening = 3;
        return 1;
    }
    if (opening == 2 && len == OPENING) { opening = 3; l_info("movie: the opening movie was over before the engine asked for it"); return 0; }
    opening = 3;
    close_movie();
    glFinish();
    if (!start(len)) return 0;
    now.tap_skips = tap_skips;
    now.asked = 1;
    return movie_playing();
}
void movie_stop(void) { // JavaCallback_StopVideo
    if (opening == 1 && !now.asked) return; // a stop issued before the engine asked for the opening movie
    want_stop = 1;
}
void movie_splash_hidden(void) { // JavaCallback_HideSplash
    startup_phase = 0;
    if (opening == 1 && !now.asked) want_stop = 1;
    if (opening) opening = 3;
}
// Called before each engine picture: 1 while the movie, or the dots after it, cover it.
// Around the opening movie the engine gives a few black pictures, then none for 9 seconds on the
// console, while the first level loads, then one now and then, up to 7 seconds apart. The dots stay
// over those: before it asks for the movie (at most a minute); once the movie is out of its way, for
// a second and a half from the first one, then until three pictures follow each other closely.
int movie_covers(void) {
    if (movie_playing()) return 1;
    static uint64_t first, last; // pictures given once the movie is out of the way
    static int close_ones;
    if (state == DONE && turning) {
        uint64_t t = sceKernelGetProcessTimeWide();
        if (opening == 2) { if (t - free_since < 60000000) return 1; }
        else {
            if (!first) first = t;
            close_ones = t - last < 250000 ? close_ones + 1 : 0;
            last = t;
            if (t - first < 1500000 || (close_ones < 3 && t - first < 60000000)) return 1;
        }
    }
    if (state == DONE) close_movie();
    return 0;
}
// UE3JavaApp.MovieError: the movie ends now, and the engine is told if it waits for it.
void movie_abort(void) {
    if (!movie_playing()) return;
    if (now.len == OPENING && opening == 1) opening = 2;
    if (now.asked) {
        void (*finished)(void *, void *) = java_native("NativeCallback_MovieFinished");
        if (finished) finished(NULL, NULL);
    }
    want_stop = 1;
}
// UE3JavaApp.onTouchEvent: a whole tap over a movie that may be skipped; the engine
// does not see it. action: 0 the first finger goes down, 1 the last one leaves, else 2.
int movie_tap(int action) {
    static int gesture;
    int may = movie_playing() && (startup_phase || (now.asked && now.tap_skips));
    if (action == 0) gesture = may;
    if (!gesture) return 0;
    if (action == 1) {
        gesture = 0;
        if (may) {
            l_info("movie: skipped by a tap");
            movie_abort();
        }
    }
    return 1;
}
