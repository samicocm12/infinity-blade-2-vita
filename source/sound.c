// Sound. The engine mixes, pitches and loops its effects itself and hands finished
// 48 kHz stereo buffers to OpenSL ES, one queue per voice; music goes through the
// Java activity (MediaPlayer). This provides both: the part of OpenSL ES the engine
// uses, over one Vita audio port, and an mp3 player reading straight from the APK.
#include <SLES/OpenSLES.h>
#include <SLES/OpenSLES_Android.h>
#include <math.h>
#include <mpg123.h>
#include <psp2/audioout.h>
#include <psp2/kernel/threadmgr.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ib2.h"
#include "limiter.h"
#include "utils/logger.h"

#define RATE 48000
#define GRAIN 512
#define PLAYERS 32
#define SLOTS 4

// Bench build only (bench_sound.c): keeps what is sent to the speakers.
__attribute__((weak)) void bench_sound(int music, const int16_t *pcm, int frames, int rate);
// Same: after each voice, the sum so far, before any limit; voice -1 ends the block.
__attribute__((weak)) void bench_voice(int voice, const int *sum, int frames, const void *feed, float gain);

typedef struct { int16_t *pcm; unsigned room, frames; } slot;
typedef struct {
    const struct SLObjectItf_ *object; // each interface is the address of a table pointer
    const struct SLPlayItf_ *play;
    const struct SLVolumeItf_ *volume;
    const struct SLBufferQueueItf_ *queue;
    int used, state, slots, head, busy;
    unsigned count, index, pos;
    slot q[SLOTS];
    float gain, now;
    slBufferQueueCallback cb;
    void *cb_arg;
} player;
static player pl[PLAYERS];
static SceKernelLwMutexWork lock;
static int port = -1;
static struct { unsigned made, buffers, empty; } stat;
static limiter limit;

#define LOCK() sceKernelLockLwMutex(&lock, 1, NULL)
#define UNLOCK() sceKernelUnlockLwMutex(&lock, 1)
#define OWNER(self, field) ((player *)((char *)(self) - offsetof(player, field)))

// Called with the lock held. The engine's callback takes the mutex under which it
// calls Enqueue and Clear, so our own lock is let go meanwhile.
static void mix(player *p, int *out) {
    float step = (p->gain - p->now) / GRAIN;
    for (int i = 0; i < GRAIN && p->used && p->state == SL_PLAYSTATE_PLAYING;) {
        if (!p->count) { stat.empty++; break; }
        slot *s = &p->q[p->head];
        const int16_t *in = s->pcm + 2 * p->pos;
        int n = s->frames - p->pos;
        if (n > GRAIN - i) n = GRAIN - i;
        for (int k = 0; k < n; k++, i++) {
            p->now += step;
            out[2 * i] += (int)(in[2 * k] * p->now);
            out[2 * i + 1] += (int)(in[2 * k + 1] * p->now);
        }
        p->pos += n;
        if (p->pos < s->frames) continue;
        p->pos = 0;
        p->head = (p->head + 1) % p->slots;
        p->count--;
        p->index++;
        if (!p->cb) continue;
        p->busy = 1;
        UNLOCK();
        p->cb(&p->queue, p->cb_arg);
        LOCK();
        p->busy = 0;
    }
    p->now = p->gain;
}
static void *mixer(void *arg) {
    static int16_t out[2][GRAIN * 2];
    static int acc[GRAIN * 2];
    sceKernelChangeThreadPriority(sceKernelGetThreadId(), 70);
    limiter_init(&limit);
    for (int k = 0;; k ^= 1) {
        memset(acc, 0, sizeof(acc));
        LOCK();
        for (int i = 0; i < PLAYERS; i++) {
            if (!pl[i].used) continue;
            mix(&pl[i], acc);
            if (bench_voice) bench_voice(i, acc, GRAIN, pl[i].cb_arg, pl[i].gain);
        }
        UNLOCK();
        if (bench_voice) bench_voice(-1, acc, GRAIN, NULL, 1);
        // Up to 12 voices at full volume: their sum reached four times what 16 bits hold.
        limiter_run(&limit, acc, out[k], GRAIN);
        if (bench_sound) bench_sound(0, out[k], GRAIN, RATE);
        sceAudioOutOutput(port, out[k]);
    }
    return NULL;
}

// ---- every entry the engine does not use says so if it is ever called
#define MISSING(n) static SLresult missing_##n(void) { l_error("OpenSL ES: entry " #n " called from engine+0x%x: not provided", CALLER); return SL_RESULT_FEATURE_UNSUPPORTED; }
MISSING(object) MISSING(engine) MISSING(play) MISSING(volume)

// ---- SLPlayItf
static SLresult set_state(SLPlayItf self, SLuint32 state) {
    if (state < SL_PLAYSTATE_STOPPED || state > SL_PLAYSTATE_PLAYING) return SL_RESULT_PARAMETER_INVALID;
    player *p = OWNER(self, play);
    LOCK();
    if (state == SL_PLAYSTATE_STOPPED) p->pos = 0;
    if (state == SL_PLAYSTATE_PLAYING && p->state == SL_PLAYSTATE_STOPPED) p->now = p->gain;
    p->state = state;
    UNLOCK();
    return SL_RESULT_SUCCESS;
}
static SLresult get_state(SLPlayItf self, SLuint32 *state) { *state = OWNER(self, play)->state; return SL_RESULT_SUCCESS; }
static struct SLPlayItf_ play_table;

// ---- SLVolumeItf
static SLresult set_level(SLVolumeItf self, SLmillibel mb) {
    if (mb > 0) return SL_RESULT_PARAMETER_INVALID;
    float g = mb == SL_MILLIBEL_MIN ? 0 : powf(10, mb / 2000.0f);
    OWNER(self, volume)->gain = g;
    return SL_RESULT_SUCCESS;
}
static SLresult max_level(SLVolumeItf self, SLmillibel *mb) { *mb = 0; return SL_RESULT_SUCCESS; }
static struct SLVolumeItf_ volume_table;

// ---- SLBufferQueueItf
static SLresult enqueue(SLBufferQueueItf self, const void *data, SLuint32 bytes) {
    player *p = OWNER(self, queue);
    if (!data || bytes < 4) return SL_RESULT_PARAMETER_INVALID;
    SLresult r = SL_RESULT_SUCCESS;
    LOCK();
    slot *s = &p->q[(p->head + p->count) % p->slots];
    if (p->count == (unsigned)p->slots) r = SL_RESULT_BUFFER_INSUFFICIENT;
    else if (s->room < bytes) {
        int16_t *b = realloc(s->pcm, bytes);
        if (b) { s->pcm = b; s->room = bytes; }
        else r = SL_RESULT_MEMORY_FAILURE;
    }
    if (r == SL_RESULT_SUCCESS) { // copied: the engine refills the same buffer
        memcpy(s->pcm, data, bytes);
        s->frames = bytes / 4;
        p->count++;
        stat.buffers++;
    }
    UNLOCK();
    return r;
}
static SLresult clear(SLBufferQueueItf self) {
    player *p = OWNER(self, queue);
    LOCK();
    p->count = 0;
    p->pos = 0;
    UNLOCK();
    return SL_RESULT_SUCCESS;
}
static SLresult queue_state(SLBufferQueueItf self, SLBufferQueueState *s) {
    player *p = OWNER(self, queue);
    LOCK();
    s->count = p->count;
    s->playIndex = p->index;
    UNLOCK();
    return SL_RESULT_SUCCESS;
}
static SLresult set_callback(SLBufferQueueItf self, slBufferQueueCallback cb, void *arg) {
    player *p = OWNER(self, queue);
    if (p->state != SL_PLAYSTATE_STOPPED) return SL_RESULT_PRECONDITIONS_VIOLATED;
    LOCK();
    p->cb = cb;
    p->cb_arg = arg;
    UNLOCK();
    return SL_RESULT_SUCCESS;
}
static const struct SLBufferQueueItf_ queue_table = { enqueue, clear, queue_state, set_callback };

// ---- SLObjectItf: the engine, the output mix and the players
static const struct SLObjectItf_ *engine_object, *mix_object;
static const struct SLEngineItf_ *engine_itf;
static struct SLObjectItf_ object_table, player_table;
static struct SLEngineItf_ engine_table;

static SLresult realize(SLObjectItf self, SLboolean async) { return SL_RESULT_SUCCESS; }
static SLresult get_interface(SLObjectItf self, const SLInterfaceID id, void *out) {
    if (self == &engine_object && id == SL_IID_ENGINE) { *(SLEngineItf *)out = &engine_itf; return SL_RESULT_SUCCESS; }
    l_error("OpenSL ES: interface asked on the %s: not provided", self == &mix_object ? "output mix" : "engine");
    return SL_RESULT_FEATURE_UNSUPPORTED;
}
static SLresult player_interface(SLObjectItf self, const SLInterfaceID id, void *out) {
    player *p = OWNER(self, object);
    if (id == SL_IID_PLAY) *(SLPlayItf *)out = &p->play;
    else if (id == SL_IID_VOLUME) *(SLVolumeItf *)out = &p->volume;
    else if (id == SL_IID_BUFFERQUEUE || id == SL_IID_ANDROIDSIMPLEBUFFERQUEUE) *(SLBufferQueueItf *)out = &p->queue;
    else { l_error("OpenSL ES: unknown interface asked on a player"); return SL_RESULT_FEATURE_UNSUPPORTED; }
    return SL_RESULT_SUCCESS;
}
static void destroy(SLObjectItf self) { l_info("OpenSL ES: %s destroyed", self == &mix_object ? "output mix" : "engine"); }
static void player_destroy(SLObjectItf self) {
    player *p = OWNER(self, object);
    LOCK();
    p->state = SL_PLAYSTATE_STOPPED;
    for (int ms = 0; p->busy; ms++) { // as OpenSL ES does: not while its callback runs
        UNLOCK();
        if (ms == 1000) l_error("OpenSL ES: a player's callback does not return, its destruction waits");
        sceKernelDelayThread(1000);
        LOCK();
    }
    for (int i = 0; i < SLOTS; i++) free(p->q[i].pcm);
    memset(p, 0, sizeof(*p));
    UNLOCK();
}
static SLresult new_player(SLEngineItf self, SLObjectItf *out, SLDataSource *src, SLDataSink *sink, SLuint32 n, const SLInterfaceID *ids, const SLboolean *req) {
    const SLDataLocator_BufferQueue *l = src->pLocator;
    const SLDataFormat_PCM *f = src->pFormat;
    if ((l->locatorType != SL_DATALOCATOR_BUFFERQUEUE && l->locatorType != SL_DATALOCATOR_ANDROIDSIMPLEBUFFERQUEUE) || f->formatType != SL_DATAFORMAT_PCM
        || f->numChannels != 2 || f->samplesPerSec != RATE * 1000u || f->bitsPerSample != 16 || l->numBuffers < 1 || l->numBuffers > SLOTS) {
        l_error("OpenSL ES: player refused: locator 0x%x, %u buffers, format %u, %u channels, %u mHz, %u bits", (unsigned)l->locatorType,
                (unsigned)l->numBuffers, (unsigned)f->formatType, (unsigned)f->numChannels, (unsigned)f->samplesPerSec, (unsigned)f->bitsPerSample);
        return SL_RESULT_CONTENT_UNSUPPORTED;
    }
    LOCK();
    int i = 0;
    while (i < PLAYERS && pl[i].used) i++;
    if (i < PLAYERS) {
        pl[i] = (player){ .object = &player_table, .play = &play_table, .volume = &volume_table, .queue = &queue_table,
            .used = 1, .state = SL_PLAYSTATE_STOPPED, .slots = l->numBuffers, .gain = 1, .now = 1 };
        stat.made++;
    }
    UNLOCK();
    if (i == PLAYERS) { l_error("OpenSL ES: more than %d players", PLAYERS); return SL_RESULT_RESOURCE_ERROR; }
    *out = &pl[i].object;
    return SL_RESULT_SUCCESS;
}
static SLresult new_mix(SLEngineItf self, SLObjectItf *out, SLuint32 n, const SLInterfaceID *ids, const SLboolean *req) {
    *out = &mix_object;
    return SL_RESULT_SUCCESS;
}

static SLresult create_engine(SLObjectItf *out, SLuint32 n_opt, const SLEngineOption *opt, SLuint32 n, const SLInterfaceID *ids, const SLboolean *req) {
    if (port < 0) {
        void **t;
#define FILL(table, f) for (t = (void **)&table; t < (void **)(&table + 1); t++) *t = f
        FILL(object_table, missing_object); FILL(engine_table, missing_engine); FILL(play_table, missing_play); FILL(volume_table, missing_volume);
        object_table.Realize = realize;
        object_table.GetInterface = get_interface;
        object_table.Destroy = destroy;
        player_table = object_table;
        player_table.GetInterface = player_interface;
        player_table.Destroy = player_destroy;
        engine_table.CreateAudioPlayer = new_player;
        engine_table.CreateOutputMix = new_mix;
        play_table.SetPlayState = set_state;
        play_table.GetPlayState = get_state;
        volume_table.SetVolumeLevel = set_level;
        volume_table.GetMaxVolumeLevel = max_level;
        engine_object = mix_object = &object_table;
        engine_itf = &engine_table;

        sceKernelCreateLwMutex(&lock, "ib2_sound", 2, 0, NULL);
        port = sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_MAIN, GRAIN, RATE, SCE_AUDIO_OUT_MODE_STEREO);
        if (port < 0) { l_error("sound: port 0x%08x", port); return SL_RESULT_RESOURCE_ERROR; }
        pthread_t th; // a pthread, because the engine's own code runs on it
        pthread_attr_t a;
        pthread_attr_init(&a);
        pthread_attr_setstacksize(&a, 128 * 1024);
        int r = pthread_create(&th, &a, mixer, NULL);
        l_info("sound: port 0x%x, mixer thread: %d", port, r);
        if (r) return SL_RESULT_RESOURCE_ERROR;
    }
    *out = &engine_object;
    return SL_RESULT_SUCCESS;
}
// The interface ids are variables: the engine reads the value at the address given.
void *sound_find(const char *name) {
    static const struct { const char *name; const void *p; } t[] = {
        { "slCreateEngine", create_engine }, { "SL_IID_ENGINE", &SL_IID_ENGINE }, { "SL_IID_PLAY", &SL_IID_PLAY },
        { "SL_IID_VOLUME", &SL_IID_VOLUME }, { "SL_IID_BUFFERQUEUE", &SL_IID_BUFFERQUEUE },
    };
    for (unsigned i = 0; i < sizeof(t) / sizeof(*t); i++) if (!strcmp(t[i].name, name)) return (void *)t[i].p;
    l_warn("OpenSL ES lookup: %s does not exist here", name);
    return NULL;
}

// ---- music, as UE3JavaApp does it with two MediaPlayers ($51, $52, $53): a song
// loops; another one starts when the current one has faded out, over one second.
typedef struct { int fd; int64_t off; int len; char name[96]; } song;
static struct { song cur, next; float fade, vol; unsigned change; int started; } music = { .cur.fd = -1, .next.fd = -1, .fade = 1, .vol = 1 };
static SceKernelLwMutexWork mlock;
#define MLOCK() sceKernelLockLwMutex(&mlock, 1, NULL)
#define MUNLOCK() sceKernelUnlockLwMutex(&mlock, 1)

static void drop(song *s) {
    if (s->fd >= 0) ib2_close(s->fd);
    s->fd = -1;
    s->name[0] = 0;
}

// The mp3 lies inside the APK: mpg123 sees only its part of the file.
typedef struct { song s; int64_t pos, at; int have; unsigned char buf[32 * 1024]; } reader;
static ssize_t song_read(void *h, void *out, size_t n) {
    reader *r = h;
    size_t got = 0;
    while (got < n && r->pos < r->s.len) {
        if (r->pos < r->at || r->pos >= r->at + r->have) {
            int64_t left = r->s.len - r->pos;
            int k = ib2_pread64(r->s.fd, r->buf, left < (int)sizeof(r->buf) ? (size_t)left : sizeof(r->buf), r->s.off + r->pos);
            if (k < 0) return -1;
            if (!k) break;
            r->at = r->pos;
            r->have = k;
        }
        size_t k = r->at + r->have - r->pos;
        if (k > n - got) k = n - got;
        memcpy((char *)out + got, r->buf + (r->pos - r->at), k);
        got += k;
        r->pos += k;
    }
    return got;
}
static off_t song_seek(void *h, off_t off, int whence) {
    reader *r = h;
    int64_t p = whence == SEEK_SET ? off : whence == SEEK_CUR ? r->pos + off : r->s.len + off;
    if (p < 0) return -1;
    return r->pos = p;
}

static volatile int song_paused;
void song_pause(int paused) { song_paused = paused; }

#define SONG_GRAIN 1024
static int song_thread(SceSize argn, void *arg) {
    static int16_t pcm[2][SONG_GRAIN * 2], in[SONG_GRAIN * 2];
    static reader rd = { .s.fd = -1 };
    mpg123_handle *m = NULL;
    int out = -1, rate = 0, k = 0, ch = 2;
    unsigned seen = 0;
    mpg123_init();
    while (1) {
        MLOCK();
        int change = music.change != seen;
        float vol = music.vol * music.fade;
        if (change) {
            seen = music.change;
            if (rd.s.fd >= 0) ib2_close(rd.s.fd);
            rd.s = music.cur;
            music.cur.fd = -1; // this thread closes it from now on
        }
        MUNLOCK();
        if (change) {
            if (m) { mpg123_close(m); mpg123_delete(m); m = NULL; }
            if (rd.s.fd >= 0) {
                long r = 0;
                int enc = 0, e = 0;
                rd.pos = rd.at = rd.have = 0;
                m = mpg123_new(NULL, &e);
                if (m) mpg123_param(m, MPG123_ADD_FLAGS, MPG123_QUIET | MPG123_GAPLESS, 0);
                if (!m || mpg123_replace_reader_handle(m, song_read, song_seek, NULL) != MPG123_OK || mpg123_open_handle(m, &rd) != MPG123_OK
                    || mpg123_getformat(m, &r, &ch, &enc) != MPG123_OK) {
                    l_error("music: cannot play %s: %s", rd.s.name, m ? mpg123_strerror(m) : "no decoder");
                    if (m) { mpg123_delete(m); m = NULL; }
                } else {
                    mpg123_format_none(m);
                    mpg123_format(m, r, ch, MPG123_ENC_SIGNED_16);
                    if (out < 0) out = sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_BGM, SONG_GRAIN, r, SCE_AUDIO_OUT_MODE_STEREO);
                    else if (r != rate) sceAudioOutSetConfig(out, SONG_GRAIN, r, SCE_AUDIO_OUT_MODE_STEREO);
                    if (out < 0) l_error("music: port 0x%08x", out);
                    rate = r;
                    l_info("music: %s, %ld Hz, %d channels, port 0x%x", rd.s.name, r, ch, out);
                }
            }
        }
        if (!m || out < 0 || song_paused) { sceKernelDelayThread(20 * 1000); continue; }
        size_t want = SONG_GRAIN * ch * 2, got = 0;
        unsigned char *to = (unsigned char *)(ch == 2 ? pcm[k] : in);
        for (int tries = 0; got < want && tries < 4; tries++) {
            size_t g = 0;
            int e = mpg123_read(m, to + got, want - got, &g);
            got += g;
            if (e == MPG123_DONE) mpg123_seek(m, 0, SEEK_SET);
            else if (e != MPG123_OK && e != MPG123_NEW_FORMAT) { l_warn("music: %s: %s", rd.s.name, mpg123_strerror(m)); break; }
        }
        if (got < want) memset(to + got, 0, want - got);
        if (ch == 1) for (int i = 0; i < SONG_GRAIN; i++) pcm[k][2 * i] = pcm[k][2 * i + 1] = in[i];
        int v[2] = { (int)(vol * SCE_AUDIO_VOLUME_0DB), (int)(vol * SCE_AUDIO_VOLUME_0DB) };
        sceAudioOutSetVolume(out, SCE_AUDIO_VOLUME_FLAG_L_CH | SCE_AUDIO_VOLUME_FLAG_R_CH, v);
        if (bench_sound) bench_sound(1, pcm[k], SONG_GRAIN, rate);
        sceAudioOutOutput(out, pcm[k]);
        k ^= 1;
    }
}
static void song_init(void) { // only called from the engine's game thread, through Java's methods
    if (music.started) return;
    music.started = 1;
    sceKernelCreateLwMutex(&mlock, "ib2_music", 2, 0, NULL);
    SceUID t = sceKernelCreateThread("ib2_music", song_thread, 80, 64 * 1024, 0, 0, NULL);
    if (t >= 0) sceKernelStartThread(t, 0, NULL);
    else l_error("music: thread 0x%08x", t);
}
void song_play(int fd, int64_t off, int64_t len, const char *name) {
    song_init();
    song s = { .fd = fd, .off = off, .len = (int)len };
    snprintf(s.name, sizeof(s.name), "%s", name);
    MLOCK();
    if (!music.cur.name[0]) {
        music.cur = s;
        music.fade = 1;
        music.change++;
    } else if ((!strcmp(name, music.cur.name) && !music.next.name[0]) || !strcmp(name, music.next.name)) drop(&s);
    else { drop(&music.next); music.next = s; }
    MUNLOCK();
}
void song_stop(void) {
    song_init();
    MLOCK();
    if (music.cur.name[0]) { drop(&music.cur); music.change++; }
    drop(&music.next);
    MUNLOCK();
}
void song_update(float dt) {
    song_init();
    MLOCK();
    if (music.next.name[0]) {
        if (music.fade > 0) { music.fade -= dt; if (music.fade < 0) music.fade = 0; }
        else {
            drop(&music.cur);
            music.cur = music.next;
            music.next = (song){ .fd = -1 };
            music.fade = 1;
            music.change++;
        }
    }
    MUNLOCK();
}
void song_volume(float v) { music.vol = v < 0 ? 0 : v > 1 ? 1 : v; }

void sound_report(void) {
    int used = 0, playing = 0;
    for (int i = 0; i < PLAYERS; i++) { used += pl[i].used; playing += pl[i].used && pl[i].state == SL_PLAYSTATE_PLAYING && pl[i].count; }
    l_info("sound: %d players, %d playing, %u made, %u buffers, %u times empty, peak %u, %u samples too loud, volume down to %.2f; music '%s' at %.2f", used, playing,
           stat.made, stat.buffers, stat.empty, limit.peak, limit.over, limit.lowest, music.cur.name, music.vol * music.fade);
    limit.peak = 0;
    limit.lowest = 1;
}
