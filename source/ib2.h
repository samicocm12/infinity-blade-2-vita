// Shared by the loader's files.
#pragma once
#include <so_util/so_util.h>
#include <stdint.h>
#include <stddef.h>

#define APK_PATH DATA_PATH "ib2.apk"                 // what the engine asks for: the user's own, unmodified APK
#define DAT_PATH DATA_PATH "ib2.dat"                 // or, instead of it, what outils/donnees.ps1 makes from it (files.c)
int data_open(void);                                 // 0: neither file is there
#define FILES_PATH DATA_PATH "files/"                // what Android calls the app's external files dir
#define CONTENT_PATH FILES_PATH "UnrealEngine3/"     // STORAGE_ROOT, as UE3JavaApp.UpdateAppValues builds it
#define EXPANSION_NAME "main.110.com.chair.infinityblade2.obb.png"
#define APP_VERSION 110                              // versionCode in the manifest of 1.1.1
#define SCREEN_W 960
#define SCREEN_H 544

extern so_module so_mod;
#define CALLER (unsigned)((uintptr_t)__builtin_return_address(0) - so_mod.load_addr)

// files.c: bionic file descriptors over sceIo, with 64-bit offsets
int ib2_open(const char *path, int flags, ...);
int ib2_close(int fd);
int ib2_read(int fd, void *b, size_t n);
int ib2_write(int fd, const void *b, size_t n);
int64_t ib2_lseek64(int fd, int64_t off, int whence);
long ib2_lseek(int fd, long off, int whence);
int ib2_pread(int fd, void *b, size_t n, long off);
int ib2_pread64(int fd, void *b, size_t n, int64_t off);
int ib2_fstat(int fd, void *st);
int ib2_stat(const char *path, void *st);
int ib2_fsync(int fd);
int ib2_fileno(void *f);
int ib2_access(const char *path, int mode);
int ib2_utimes(const char *path, const void *times);
int ib2_mkdir(const char *path, unsigned mode);
int ib2_unlink(const char *path);
int ib2_rename(const char *from, const char *to);
void files_report(void);

// java.c
void java_init(void);
void *java_native(const char *name);
void java_two_engines(void);
void java_network(void);
extern volatile int java_surface_ready;
extern volatile int java_quit;

// gfx.c
void *gl_find(const char *name);
int gfx_start(void);
int gfx_swap(void);
void gfx_report(void);

// sound.c
void *sound_find(const char *name);
void song_play(int fd, int64_t off, int64_t len, const char *name); // closes fd itself
void song_stop(void);
void song_update(float dt);
void song_volume(float v);
void song_pause(int paused);
void sound_report(void);

// movie.c
void movie_opening(void);
int movie_start(long long len, int tap_skips);
void movie_stop(void);
int movie_playing(void);
int movie_covers(void);
void movie_splash_hidden(void);
int movie_tap(int action);
void movie_abort(void);

// imports.c
int ib2_resolve(so_module *mod);

void memory_report(const char *when);

// logger.c
extern int log_on;
int test_file(const char *path); // opens it, or -1

// java.c
const char *java_language(void); // chosen in the game's options, "" for the console's