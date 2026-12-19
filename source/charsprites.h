#ifndef CHARSPRITES_H
#define CHARSPRITES_H
#include <stdbool.h>
#include <stddef.h>

// Event sprite sheets (characters/<name>.t3x + index.txt, converted by
// build_world.py from YOUR copy). Loaded on demand, least-recently-used
// sheets are freed after the GPU finishes the frame.

bool charspritesInit(const char *dir);   // e.g. "sdmc:/3ds/fearmap/characters/"
void charspritesExit(void);

// Draws frame (index, dir 0-3, pattern 0-2) with its feet on the tile whose
// top-left screen corner is (sx, sy); ts = tile size on screen.
void charspritesDraw(const char *name, int index, int dir, int pattern,
                     float sx, float sy, int ts);

// Call right after C3D_FrameEnd(0): retires deferred frees that are at least
// one full C3D_FRAME_SYNCDRAW cycle old and trims the cache if linear RAM is low.
void charspritesEndFrame(void);

// Call outside C3D_FrameBegin/C3D_FrameEnd to reclaim linear RAM from cached
// character sheets (e.g. before loading battle graphics).
void charspritesTrimLinear(size_t minFree);

#endif
