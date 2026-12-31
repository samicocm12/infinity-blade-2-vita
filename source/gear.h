#pragma once
#include <stdint.h>
#include <vitaGL.h>

void dxt_block(const uint8_t *px, int w, int alpha, uint8_t *out); // textures.c
void gear_init(void);
int gear_picture(GLenum target, int bw, int bh, int w, int h, int size, const uint8_t *data, int *wrong);
