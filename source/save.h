#ifndef SAVE_H
#define SAVE_H

#include <stdbool.h>
#include "runtime.h"

#define FH_SAVE_SLOTS 4

typedef struct {
    int mapId, x, y, dir;     // dir: 0 down, 1 left, 2 right, 3 up
    int hunger, mind;
    int tilesetId;            // Change Tileset (282) override, 0 = map's own
} SaveMeta;

// True if slot 0..FH_SAVE_SLOTS-1 has a readable save.
bool saveSlotExists(int slot);
bool saveAnyExists(void);

// Write / read sdmc:/3ds/fearmap/saves/slotN.sav (or `root` on the host).
bool saveWrite(const char *root, int slot, const GameState *state, const SaveMeta *meta);
bool saveRead(const char *root, int slot, GameState *state, SaveMeta *meta);

// Host self-test using invented state. root is a writable directory.
bool saveSelfTest(const char *root);

// Plugin/script runtime is stored after the Milestone 1 actor block (save v2).
// Active BGM/BGS is stored in save v3. The Change Tileset override is
// stored in save v4. Older versions still load.

#endif
