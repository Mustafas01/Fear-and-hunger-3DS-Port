#ifndef PICTURES_H
#define PICTURES_H

#include <stdbool.h>
#include <stddef.h>

// Draws event pictures (Show Picture etc.) on the top screen using the
// textures made by build_pictures.py from YOUR copy of the game.

// dir ends with '/', e.g. "sdmc:/3ds/fearmap/pictures/". Reads index.txt.
bool picturesInit(const char *dir);
void picturesExit(void);

// Call inside the top-screen scene, after the map and before the tint.
// camX/camY: this port's camera (pixels at 24px tiles); px/py: player tile;
// mapW/mapH: map size in tiles. Pictures are placed where RPG Maker's own
// 816x624 screen would put them over the map, at the map's 0.5 scale.
void picturesDraw(int camX, int camY, int px, int py, int mapW, int mapH);

// Call right after C3D_FrameEnd(0): retires deferred frees that are at least
// one full C3D_FRAME_SYNCDRAW cycle old and trims the cache if linear RAM is low.
void picturesEndFrame(void);

// Call outside C3D_FrameBegin/C3D_FrameEnd to reclaim linear RAM from cached
// pictures (e.g. before loading battle graphics).
void picturesTrimLinear(size_t minFree);

// Number of picture names that had no texture (for diagnostics).
int picturesMissingCount(void);

#endif
