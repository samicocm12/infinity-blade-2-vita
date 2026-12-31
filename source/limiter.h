// Keeps the sum of the voices within 16 bits by turning the volume down around a
// peak instead of cutting the wave flat, which crackles. Below the ceiling the
// sound goes through untouched, only STEP frames (1.3 ms) late: that delay lets the
// volume come down before the peak arrives.
// No Vita code here: outils/essai-limiteur.c runs the same lines on the PC.
#pragma once
#include <stdint.h>
#include <string.h>

#define LIMIT_STEP 64
#define LIMIT_TOP 32000.0f
#define LIMIT_BACK 0.0089f // part of the way back to full volume per step: 0.15 s

typedef struct {
    int held[LIMIT_STEP * 2]; // the step not played yet
    float room, now;          // the most it can take, and the volume at its start
    unsigned peak, over;      // highest sum met, and samples that would have been cut
    float lowest;
} limiter;

static inline void limiter_init(limiter *l) {
    memset(l, 0, sizeof(*l));
    l->room = l->now = l->lowest = 1;
}
// frames is a multiple of LIMIT_STEP. The volume moves in a straight line over a
// step, between two values that both suit that step, so no sample can pass the top.
static inline void limiter_run(limiter *l, const int *in, int16_t *out, int frames) {
    for (; frames > 0; frames -= LIMIT_STEP, in += LIMIT_STEP * 2, out += LIMIT_STEP * 2) {
        unsigned peak = 0;
        for (int i = 0; i < LIMIT_STEP * 2; i++) {
            unsigned a = in[i] < 0 ? -in[i] : in[i];
            if (a > peak) peak = a;
        }
        if (peak > 32767) for (int i = 0; i < LIMIT_STEP * 2; i++) l->over += in[i] > 32767 || in[i] < -32768;
        if (peak > l->peak) l->peak = peak;
        float room = peak > LIMIT_TOP ? LIMIT_TOP / peak : 1;
        float end = l->now + (1 - l->now) * LIMIT_BACK;
        if (end > 0.999f) end = 1;
        if (end > l->room) end = l->room;
        if (end > room) end = room;
        if (l->now == 1 && end == 1) for (int i = 0; i < LIMIT_STEP * 2; i++) out[i] = l->held[i];
        else {
            float g = l->now, d = (end - g) / LIMIT_STEP;
            for (int i = 0; i < LIMIT_STEP; i++) {
                out[2 * i] = (int)(l->held[2 * i] * g);
                out[2 * i + 1] = (int)(l->held[2 * i + 1] * g);
                g += d;
            }
        }
        if (end < l->lowest) l->lowest = end;
        l->now = end;
        l->room = room;
        memcpy(l->held, in, sizeof(l->held));
    }
}
