// Uploads the textures converted on the PC by outils/niveau.cs.
// The engine still asks for ASTC. textures.tbl says, by content hash, whether
// the bytes it hands over are already converted in place, or where the
// converted picture is in textures.bin.
#include "textures.h"

#include <psp2/kernel/threadmgr.h>
#include <psp2/io/fcntl.h>
#include <psp2/kernel/processmgr.h>
#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "astc.h"
#include "gear.h"
#include "stall.h"
#include "ib2.h"
#include "utils/logger.h"

typedef struct { uint64_t hash; uint32_t offset, size_fmt; } entry;
static entry *table;
static int count;
static SceUID bin = -1;
static struct { unsigned inplace, side, fallback, side_kb, ms, cut, reads; } stat;
static uint16_t *by_offset; // the pictures of textures.bin, in its order

static int compare(const void *a, const void *b) {
    uint32_t x = table[*(const uint16_t *)a].offset, y = table[*(const uint16_t *)b].offset;
    return x < y ? -1 : x > y;
}
static int size_of(int i) { return table[i].size_fmt & 0xfffffff; }

// The levels of a picture follow each other in textures.bin and the engine sends them one after
// the other: read together, instead of asking the card up to nine times per picture.
static uint8_t *chunk;
static uint32_t chunk_at;
static int chunk_len, chunk_used; // used: since the last frame
static const void *side_read(int i) {
    uint32_t at = table[i].offset;
    int n = size_of(i);
    chunk_used = 1;
    if (chunk && at >= chunk_at && at - chunk_at + (unsigned)n <= (unsigned)chunk_len) return chunk + (at - chunk_at);
    int len = n, a = 0, b = count - 1;
    if (by_offset) {
        while (a < b) { int m = (a + b) / 2; if (table[by_offset[m]].offset < at) a = m + 1; else b = m; }
        for (int s = n; ++a < count; s /= 4) { // the next one: a quarter of it, in the same format, right behind
            const entry *e = &table[by_offset[a]];
            if (s < 64 || e->offset != at + len || size_of(by_offset[a]) != s / 4 || e->size_fmt >> 28 != table[i].size_fmt >> 28) break;
            len += s / 4;
        }
    }
    free(chunk);
    chunk_len = 0;
    chunk = memalign(64, len);
    if (!chunk && len > n) chunk = memalign(64, len = n);
    if (!chunk) return NULL;
    uint64_t t = sceKernelGetProcessTimeWide();
    int r = sceIoPread(bin, chunk, len, at);
    stall.picture_read += (unsigned)(sceKernelGetProcessTimeWide() - t);
    stat.reads++;
    if (r < n) return NULL;
    chunk_at = at;
    chunk_len = r;
    return chunk;
}

void textures_open(void) {
    uint32_t head[2];
    SceUID f = sceIoOpen(DATA_PATH "files/textures.tbl", SCE_O_RDONLY, 0);
    if (f < 0) { l_warn("no textures.tbl: every texture will be decoded here"); return; }
    if (sceIoRead(f, head, 8) == 8 && head[0] == 0x58455442 && (table = malloc(head[1] * sizeof(entry)))) {
        int size = head[1] * sizeof(entry);
        if (sceIoRead(f, table, size) == size) count = head[1];
    }
    sceIoClose(f);
    bin = sceIoOpen(DATA_PATH "files/textures.bin", SCE_O_RDONLY, 0);
    if (count && count < 65536 && (by_offset = malloc(count * sizeof(*by_offset)))) {
        for (int i = 0; i < count; i++) by_offset[i] = i;
        qsort(by_offset, count, sizeof(*by_offset), compare);
    }
    gear_init();
    l_info("textures: %d converted pictures listed, textures.bin %s", count, bin >= 0 ? "open" : "MISSING");
}

// Same function as Conv.Hash() in convert.cs.
static uint64_t tex_hash(const uint8_t *b, unsigned n) {
    // ib2.dat (outils/donnees.cs) keeps only the number of the pictures that textures.bin already has.
    uint32_t mark[2];
    uint64_t h = 14695981039346656037ULL ^ n;
    if (n >= 16 && (memcpy(mark, b, 8), mark[0] == 0x4D324249 && mark[1] == n)) { memcpy(&h, b + 8, 8); return h; }
    for (unsigned i = 0; i + 8 <= n; i += 8) {
        uint64_t v;
        memcpy(&v, b + i, 8);
        h = (h ^ v) * 1099511628211ULL;
        h ^= h >> 29;
    }
    return h;
}

static const entry *find(uint64_t h) {
    int a = 0, b = count - 1;
    while (a <= b) {
        int m = (a + b) / 2;
        if (table[m].hash == h) return &table[m];
        if (table[m].hash < h) a = m + 1; else b = m - 1;
    }
    return NULL;
}

// ---- fallback, for the pictures the game assembles itself (the hero's
// equipment) and the few not converted: decoded here, then packed to DXT1 or
// DXT5 with their smaller levels.
static uint16_t to565(const int *c) { return (c[0] >> 3) << 11 | (c[1] >> 2) << 5 | c[2] >> 3; }

// One 4x4 block: end colours along the main axis of the block, then the
// nearest of the four colours for each pixel.
void dxt_block(const uint8_t *px, int w, int alpha, uint8_t *out) {
    uint8_t p[16][4];
    int mean[3] = {0}, lo[3] = {255, 255, 255}, hi[3] = {0}, amin = 255, amax = 0;
    for (int i = 0; i < 16; i++) {
        memcpy(p[i], px + 4 * ((i >> 2) * w + (i & 3)), 4);
        for (int n = 0; n < 3; n++) {
            mean[n] += p[i][n];
            if (p[i][n] < lo[n]) lo[n] = p[i][n];
            if (p[i][n] > hi[n]) hi[n] = p[i][n];
        }
        if (p[i][3] < amin) amin = p[i][3];
        if (p[i][3] > amax) amax = p[i][3];
    }
    if (alpha) {
        // amax > amin selects the 8-value mode; equal ends: every index 0
        uint64_t bits = 0;
        static const uint8_t code[8] = { 1, 7, 6, 5, 4, 3, 2, 0 };
        out[0] = amax; out[1] = amin;
        for (int i = 0; amax > amin && i < 16; i++)
            bits |= (uint64_t)code[((p[i][3] - amin) * 7 + (amax - amin) / 2) / (amax - amin)] << (3 * i);
        for (int i = 0; i < 6; i++) out[2 + i] = bits >> (8 * i);
        out += 8;
    }
    // Direction: green (or the widest channel) against the others.
    int ref = 1;
    for (int n = 0; n < 3; n++) if (hi[n] - lo[n] > hi[ref] - lo[ref]) ref = n;
    for (int n = 0; n < 3; n++) {
        int cov = 0;
        if (n == ref) continue;
        for (int i = 0; i < 16; i++) cov += (16 * p[i][n] - mean[n]) / 16 * ((16 * p[i][ref] - mean[ref]) / 16);
        if (cov < 0) { int x = lo[n]; lo[n] = hi[n]; hi[n] = x; }
    }
    for (int n = 0; n < 3; n++) { int in = (hi[n] - lo[n]) / 16; hi[n] -= in; lo[n] += in; }
    uint16_t a = to565(hi), b = to565(lo);
    uint32_t idx = 0;
    if (a < b) { uint16_t x = a; a = b; b = x; }
    if (a != b) {
        int c0[3] = { (a >> 11) * 255 / 31, (a >> 5 & 63) * 255 / 63, (a & 31) * 255 / 31 };
        int c1[3] = { (b >> 11) * 255 / 31, (b >> 5 & 63) * 255 / 63, (b & 31) * 255 / 31 };
        int d[3] = { c0[0] - c1[0], c0[1] - c1[1], c0[2] - c1[2] };
        int len = d[0] * d[0] + d[1] * d[1] + d[2] * d[2];
        static const uint8_t code[4] = { 1, 3, 2, 0 };
        for (int i = 0; i < 16; i++) {
            int q = (p[i][0] - c1[0]) * d[0] + (p[i][1] - c1[1]) * d[1] + (p[i][2] - c1[2]) * d[2];
            int k = q <= 0 ? 0 : (3 * q + len / 2) / len;
            idx |= (uint32_t)code[k > 3 ? 3 : k] << (2 * i);
        }
    }
    memcpy(out, &a, 2); memcpy(out + 2, &b, 2); memcpy(out + 4, &idx, 4);
}

__attribute__((weak)) void bench_picture(int w, int h, int bw, const void *data, int size); // bench_mask.c
__attribute__((weak)) int bench_raw(void);
static void decode(GLenum target, int bw, int bh, int w, int h, int size, const uint8_t *data) {
    if (bench_picture) bench_picture(w, h, bw, data, size);
    uint64_t t0 = sceKernelGetProcessTimeWide();
    int nx = (w + bw - 1) / bw, ny = (h + bh - 1) / bh, alpha = 0, bad = 0;
    uint8_t px[12 * 12 * 4], *full = NULL, *out = NULL;
    for (int i = 0; i + 16 <= size; i += 16) { // a picture the game assembles must never use one of ib2.dat's numbers
        static const uint8_t number[4] = { 'I', 'B', '2', 'M' };
        if (!memcmp(data + i, number, 4)) { l_error("ASTC %dx%d: made from a picture that ib2.dat does not have (block %d)", w, h, i / 16); break; }
    }
    if (!(bench_raw && bench_raw()) && gear_picture(target, bw, bh, w, h, size, data, &bad)) {
        t0 = sceKernelGetProcessTimeWide() - t0;
        stall.gear += (unsigned)t0;
        l_info("texture %dx%d (ASTC %dx%d) assembled by the game, packed on three cores in %u ms, %d bad blocks", w, h, bw, bh, (unsigned)t0 / 1000, bad);
        return;
    }
    full = malloc(w * h * 4); out = malloc(w * h + 64);
    if (size < nx * ny * 16 || !full || !out) { l_error("ASTC %dx%d: short data or no memory", w, h); free(full); free(out); return; }
    for (int by = 0; by < ny; by++)
        for (int bx = 0; bx < nx; bx++) {
            if (!astc_block(data + 16 * (by * nx + bx), bw, bh, px)) { bad++; memset(px, 0xff, sizeof(px)); }
            for (int y = 0; y < bh && by * bh + y < h; y++)
                for (int x = 0; x < bw && bx * bw + x < w; x++) {
                    const uint8_t *s = px + 4 * (y * bw + x);
                    memcpy(full + 4 * ((by * bh + y) * w + bx * bw + x), s, 4);
                    alpha |= s[3] < 250;
                }
        }
    int W = w, H = h, levels = 0;
    if ((bench_raw && bench_raw()) || w < 16 || h < 16 || (w & (w - 1)) || (h & (h - 1))) glTexImage2D(target, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, full);
    else while (W >= 4 && H >= 4) {
        int step = alpha ? 16 : 8, n = 0;
        for (int y = 0; y < H; y += 4)
            for (int x = 0; x < W; x += 4, n += step) dxt_block(full + 4 * (y * W + x), W, alpha, out + n);
        if (bench_picture) bench_picture(W, H, alpha ? 5 : 1, out, n);
        glCompressedTexImage2D(target, levels++, alpha ? 0x83F3 : 0x83F0, W, H, 0, n, out);
        // Next level, averaged in place.
        for (int y = 0; y < H / 2; y++)
            for (int x = 0; x < W / 2; x++)
                for (int c = 0; c < 4; c++) {
                    const uint8_t *s = full + 4 * (2 * y * W + 2 * x) + c;
                    int v = (s[0] + s[4] + s[4 * W] + s[4 * W + 4] + 2) / 4;
                    full[4 * (y * (W / 2) + x) + c] = v;
                }
        W /= 2; H /= 2;
    }
    free(full);
    free(out);
    if (w >= 16) l_info("texture %dx%d (ASTC %dx%d) assembled by the game, packed here in %u ms, %d levels, %d bad blocks", w, h, bw, bh,
                        (unsigned)(sceKernelGetProcessTimeWide() - t0) / 1000, levels, bad);
}


// vitaGL gives a deleted picture's memory back four presented frames later. While a level
// loads hardly any frame is presented: the old level's pictures stayed in video memory and
// the new ones went to the slower main memory, down to 9 MB free. Here they are given back
// at once, the same way vglSwapBuffers does it, once the GPU has finished.
extern SceUID gc_mutex[2]; // vitaGL: asked for, finished
#define GC_TURNS 4         // its FRAME_PURGE_FREQ
static unsigned deleted, low_vram = ~0u, low_ram = ~0u, turns;
static uint64_t shown_at;
void textures_frame(void) {
    shown_at = sceKernelGetProcessTimeWide();
    deleted = 0;
    if (chunk && !chunk_used) { free(chunk); chunk = NULL; chunk_len = 0; } // up to 5 MB
    chunk_used = 0;
}
static void give_back(void) {
    static uint64_t last;
    unsigned vram = vglMemFree(VGL_MEM_VRAM) / 1024, ram = vglMemFree(VGL_MEM_RAM) / 1024;
    if (vram + ram < low_vram + low_ram || low_ram == ~0u) { low_vram = vram; low_ram = ram; }
    uint64_t t = sceKernelGetProcessTimeWide();
    if (!deleted || vram > 8192 || t - shown_at < 200000 || t - last < 100000) return;
    glFinish();
    for (int i = 0; i < GC_TURNS; i++) {
        sceKernelWaitSema(gc_mutex[1], 1, NULL);
        sceKernelSignalSema(gc_mutex[0], 1);
    }
    sceKernelWaitSema(gc_mutex[1], GC_TURNS, NULL); // all done
    sceKernelSignalSema(gc_mutex[1], GC_TURNS);
    last = sceKernelGetProcessTimeWide();
    turns++;
    l_info("textures: %u deleted ones given back in %u ms, free vram %u -> %u KB", deleted, (unsigned)(last - t) / 1000, vram, (unsigned)vglMemFree(VGL_MEM_VRAM) / 1024);
    deleted = 0;
}

#define KNOWN 8192
// Format of each texture's level 0 (index in gl[] below, 0: packed here), plus CLOSED. The tiny
// last levels of a picture are often the same bytes as another picture's, converted to another
// format: sent as they are, they made vitaGL cut the whole texture's memory to that format.
#define CLOSED 0x80
static uint8_t chain[KNOWN];
static struct { uint64_t hash; uint16_t w, h; uint8_t block, fmt; } *sent; // diagnostic only
void textures_watch(void) { if (!sent) sent = calloc(KNOWN, sizeof(*sent)); }
const char *textures_name(unsigned t) {
    static char b[64];
    if (t >= KNOWN || !sent || !sent[t].w) snprintf(b, sizeof(b), t ? "%u" : "-", t);
    else snprintf(b, sizeof(b), "%u %dx%d a%d f%d %016llx", t, sent[t].w, sent[t].h, sent[t].block, sent[t].fmt, (unsigned long long)sent[t].hash);
    return b;
}

void ib2_glCompressedTexImage2D(GLenum target, GLint level, GLenum fmt, GLsizei w, GLsizei h, GLint border,
                                GLsizei size, const void *data) {
    static const uint8_t dims[14][2] = { {4,4},{5,4},{5,5},{6,5},{6,6},{8,5},{8,6},{8,8},{10,5},{10,6},{10,8},{10,10},{12,10},{12,12} };
    // PVRTC 2 bpp, PVRTC 4 bpp with alpha, DXT1, DXT5
    static const GLenum gl[5] = { 0, 0x8C01, 0x8C02, 0x83F0, 0x83F3 };
    int k = fmt >= 0x93D0 ? fmt - 0x93D0 : fmt - 0x93B0;
    if (k < 0 || k > 13) {
        glCompressedTexImage2D(target, level, fmt, w, h, border, size, data);
        return;
    }
    if (!data) return;
    if (level == 0) give_back();
    uint64_t t0 = sceKernelGetProcessTimeWide();
    uint64_t src = tex_hash(data, size);
    const entry *e = find(src);
    int f = e ? e->size_fmt >> 28 : 0, n = e ? e->size_fmt & 0xfffffff : 0;
    GLint t = 0;
    glGetIntegerv(target == GL_TEXTURE_2D ? GL_TEXTURE_BINDING_2D : GL_TEXTURE_BINDING_CUBE_MAP, &t);
    if (t > 0 && t < KNOWN) {
        if (level == 0) {
            chain[t] = f >= 1 && f <= 4 ? f : CLOSED;
            if (sent) { sent[t].w = w; sent[t].h = h; sent[t].block = dims[k][0]; sent[t].hash = src; sent[t].fmt = f; }
        } else if (chain[t] != f) {
            if (f >= 1 && f <= 4) stat.cut++;
            chain[t] |= CLOSED; // no hole in the chain
            return;
        }
    }
    if (f < 1 || f > 4) {
        // The smallest mips have no converted form: the chain just stops earlier.
        if (level == 0) { stat.fallback++; decode(target, dims[k][0], dims[k][1], w, h, size, data); }
    } else if (e->offset == 0xffffffff) {
        glCompressedTexImage2D(target, level, gl[f], w, h, 0, n, data);
        stat.inplace++;
    } else {
        const void *buf = side_read(e - table);
        if (buf) glCompressedTexImage2D(target, level, gl[f], w, h, 0, n, buf);
        else l_error("textures.bin: cannot read %d bytes at %u", n, (unsigned)e->offset);
        stat.side++;
        stat.side_kb += n / 1024;
    }
    t0 = sceKernelGetProcessTimeWide() - t0;
    stat.ms += (unsigned)t0 / 1000;
    stall.pictures++;
    stall.picture += (unsigned)t0;
}

// The GPU library has no anisotropic filtering: skip the request, which only
// produced an error per texture.
// vitaGL cannot be asked for a texture's settings: what was set is kept here, 0 meaning
// OpenGL's own starting value.
static uint16_t set_to[KNOWN][4];
static int setting(GLenum name) {
    switch (name) {
    case GL_TEXTURE_MIN_FILTER: return 0;
    case GL_TEXTURE_MAG_FILTER: return 1;
    case GL_TEXTURE_WRAP_S: return 2;
    case GL_TEXTURE_WRAP_T: return 3;
    }
    return -1;
}
static unsigned bound(GLenum target) {
    GLint t = 0;
    if (target == GL_TEXTURE_2D) glGetIntegerv(GL_TEXTURE_BINDING_2D, &t);
    return t > 0 && t < KNOWN ? t : 0;
}
void ib2_glTexParameteri(GLenum target, GLenum name, GLint v) {
    if (name == 0x84FE) { // anisotropy
        static int most = 1;
        if (v > most) { most = v; l_info("textures: the engine asks for %dx anisotropic filtering, which this GPU library does not have", v); }
        return;
    }
    int k = setting(name);
    unsigned t = k < 0 ? 0 : bound(target);
    if (t) set_to[t][k] = v;
    glTexParameteri(target, name, v);
    // Grounds seen at an angle are blurred without anisotropic filtering, which the game asks
    // for (2x) and this GPU library does not have. Finer pictures than the GPU would choose help a
    // little, seen only when zoomed in: left out.
    // nettete.txt: eighths of a level, none without it.
    static int finer = -1;
    if (finer < 0) {
        char b[4] = "";
        SceUID f = test_file(DATA_PATH "nettete.txt");
        if (f >= 0) { sceIoRead(f, b, 3); sceIoClose(f); }
        finer = atoi(b);
        if (finer < 0 || finer > 24) finer = 0;
        l_info("textures: %d/8 of a level finer", finer);
    }
    if (finer && name == GL_TEXTURE_MIN_FILTER && v >= GL_NEAREST_MIPMAP_NEAREST) glTexParameteri(target, GL_TEXTURE_LOD_BIAS, -finer);
}
void ib2_glGetTexParameteriv(GLenum target, GLenum name, GLint *v) {
    static const uint16_t start[4] = { GL_NEAREST_MIPMAP_LINEAR, GL_LINEAR, GL_REPEAT, GL_REPEAT };
    int k = setting(name);
    unsigned t = k < 0 ? 0 : bound(target);
    if (!t) l_warn("glGetTexParameteriv(0x%x, 0x%x): unknown, %s", target, name, k < 0 ? "left alone" : "starting value given");
    if (k >= 0) *v = t && set_to[t][k] ? set_to[t][k] : start[k];
}
void ib2_glDeleteTextures(GLsizei n, const GLuint *t) {
    for (int i = 0; i < n; i++) if (t[i] < KNOWN) memset(set_to[t[i]], 0, sizeof(*set_to));
    glDeleteTextures(n, t);
    deleted += n;
}

void textures_report(void) {
    l_info("textures: %u levels in place, %u from textures.bin (%u KB in %u reads), %u decoded, %u foreign levels refused, %u ms; free vram %u KB, ram %u KB",
           stat.inplace, stat.side, stat.side_kb, stat.reads, stat.fallback, stat.cut, stat.ms,
           (unsigned)vglMemFree(VGL_MEM_VRAM) / 1024, (unsigned)vglMemFree(VGL_MEM_RAM) / 1024);
    if (low_ram != ~0u) l_info("textures: lowest since the last report: vram %u KB + ram %u KB", low_vram, low_ram);
    low_vram = low_ram = ~0u;
}
