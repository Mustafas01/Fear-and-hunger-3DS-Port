#ifndef LIGHTS_H
#define LIGHTS_H

#include <stdbool.h>
#include <stdint.h>
#include "runtime.h"

// Per-map TerraxLighting sources exported to maps/MapNNN/lights.txt.

void lightsReset(void);
bool lightsLoad(const char *mapDir);   // directory ending with '/'
bool lightsMapDark(void);

// Darkness 0 (lit) .. 255 (black) at a map position in tiles.
int lightsDarknessAt(float tileX, float tileY, const GameState *s, uint16_t mapId,
                     float playerX, float playerY);

#endif
