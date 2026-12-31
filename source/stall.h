// What the game was doing while no picture came out: added up here by textures.c, files.c and
// gfx.c, written to the log by gfx_swap for every stop of a quarter of a second or more.
#pragma once
extern struct stall {
    unsigned pictures, picture, picture_read, gear; // sent to the graphics chip: how many, us in all, of which reading, of which the hero's equipment
    unsigned programs, program;                     // effects made ready: how many, us
    unsigned reads, read, read_kb;                  // the engine's own reading, all threads together: how many, us, KB
} stall;
