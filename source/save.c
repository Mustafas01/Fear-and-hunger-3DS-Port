// Versioned binary saves. No game content is stored here: only the live
// runtime (switches, party, inventory, position) produced while playing.
#include "save.h"
#include "survival.h"
#include "script.h"
#include "audio.h"

#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <sys/stat.h>

#define SAVE_MAGIC "FHSV"
#define SAVE_VERSION 4

static void slotPath(char *out, size_t n, const char *root, int slot) {
    snprintf(out, n, "%ssaves/slot%d.sav", root, slot);
}

static bool ensureDir(const char *root) {
    char path[256];
    snprintf(path, sizeof(path), "%ssaves", root);
    mkdir(path, 0777);
    return true;
}

static bool wr(FILE *f, const void *p, size_t n) { return fwrite(p, 1, n, f) == n; }
static bool rd(FILE *f, void *p, size_t n) { return fread(p, 1, n, f) == n; }

static bool writeActor(FILE *f, const ActorState *a) {
    uint8_t flags = (uint8_t)((a->ready ? 1 : 0) | (a->charSet ? 2 : 0) | (a->equipsSet ? 4 : 0));
    if (!wr(f, &flags, 1)) return false;
    if (!wr(f, &a->level, sizeof(a->level))) return false;
    if (!wr(f, &a->exp, sizeof(a->exp))) return false;
    if (!wr(f, &a->hp, sizeof(a->hp))) return false;
    if (!wr(f, &a->mp, sizeof(a->mp))) return false;
    if (!wr(f, &a->tp, sizeof(a->tp))) return false;
    if (!wr(f, a->plus, sizeof(a->plus))) return false;
    if (!wr(f, a->states, sizeof(a->states))) return false;
    if (!wr(f, a->learned, sizeof(a->learned))) return false;
    if (!wr(f, a->forgotten, sizeof(a->forgotten))) return false;
    if (!wr(f, a->stateTurns, sizeof(a->stateTurns))) return false;
    if (!wr(f, a->name, sizeof(a->name))) return false;
    if (!wr(f, a->charName, sizeof(a->charName))) return false;
    if (!wr(f, &a->charIndex, sizeof(a->charIndex))) return false;
    if (!wr(f, a->equips, sizeof(a->equips))) return false;
    if (!wr(f, a->battlerName, sizeof(a->battlerName))) return false;
    if (!wr(f, a->faceName, sizeof(a->faceName))) return false;
    if (!wr(f, &a->faceIndex, sizeof(a->faceIndex))) return false;
    uint8_t vis = (uint8_t)((a->battlerSet ? 1 : 0) | (a->faceSet ? 2 : 0));
    if (!wr(f, &vis, 1)) return false;
    return true;
}

static bool readActor(FILE *f, ActorState *a, uint16_t ver) {
    uint8_t flags = 0;
    memset(a, 0, sizeof(*a));
    if (!rd(f, &flags, 1)) return false;
    a->ready = flags & 1;
    a->charSet = flags & 2;
    a->equipsSet = flags & 4;
    if (!rd(f, &a->level, sizeof(a->level))) return false;
    if (!rd(f, &a->exp, sizeof(a->exp))) return false;
    if (!rd(f, &a->hp, sizeof(a->hp))) return false;
    if (!rd(f, &a->mp, sizeof(a->mp))) return false;
    if (!rd(f, &a->tp, sizeof(a->tp))) return false;
    if (!rd(f, a->plus, sizeof(a->plus))) return false;
    if (!rd(f, a->states, sizeof(a->states))) return false;
    if (!rd(f, a->learned, sizeof(a->learned))) return false;
    if (!rd(f, a->forgotten, sizeof(a->forgotten))) return false;
    if (!rd(f, a->stateTurns, sizeof(a->stateTurns))) return false;
    if (!rd(f, a->name, sizeof(a->name))) return false;
    if (!rd(f, a->charName, sizeof(a->charName))) return false;
    if (!rd(f, &a->charIndex, sizeof(a->charIndex))) return false;
    if (!rd(f, a->equips, sizeof(a->equips))) return false;
    a->name[sizeof(a->name) - 1] = '\0';
    a->charName[sizeof(a->charName) - 1] = '\0';
    if (ver >= 2) {
        uint8_t vis = 0;
        if (!rd(f, a->battlerName, sizeof(a->battlerName))) return false;
        if (!rd(f, a->faceName, sizeof(a->faceName))) return false;
        if (!rd(f, &a->faceIndex, sizeof(a->faceIndex))) return false;
        if (!rd(f, &vis, 1)) return false;
        a->battlerSet = vis & 1;
        a->faceSet = vis & 2;
        a->battlerName[sizeof(a->battlerName) - 1] = '\0';
        a->faceName[sizeof(a->faceName) - 1] = '\0';
    }
    return true;
}

bool saveWrite(const char *root, int slot, const GameState *state, const SaveMeta *meta) {
    if (!root || !state || !meta || slot < 0 || slot >= FH_SAVE_SLOTS) return false;
    ensureDir(root);
    char path[256];
    slotPath(path, sizeof(path), root, slot);
    FILE *f = fopen(path, "wb");
    if (!f) return false;

    uint16_t ver = SAVE_VERSION;
    int32_t mapId = meta->mapId, x = meta->x, y = meta->y, dir = meta->dir;
    int32_t hunger = meta->hunger, mind = meta->mind;
    bool ok = wr(f, SAVE_MAGIC, 4) && wr(f, &ver, 2);
    ok = ok && wr(f, &mapId, 4) && wr(f, &x, 4) && wr(f, &y, 4) && wr(f, &dir, 4);
    ok = ok && wr(f, &hunger, 4) && wr(f, &mind, 4);
    ok = ok && wr(f, &state->gold, sizeof(state->gold));
    ok = ok && wr(f, &state->partyCount, 1) && wr(f, state->partyOrder, sizeof(state->partyOrder));
    ok = ok && wr(f, state->inParty, sizeof(state->inParty));
    ok = ok && wr(f, state->switches, sizeof(state->switches));
    ok = ok && wr(f, state->variables, sizeof(state->variables));
    ok = ok && wr(f, state->owned, sizeof(state->owned));

    uint32_t nSelf = 0;
    for (int i = 0; i < FH_SELF_SLOTS; i++) if (state->selfKeys[i]) nSelf++;
    ok = ok && wr(f, &nSelf, 4);
    for (int i = 0; ok && i < FH_SELF_SLOTS; i++)
        if (state->selfKeys[i]) ok = wr(f, &state->selfKeys[i], 4);

    for (int id = 1; ok && id <= FH_MAX_ACTORS; id++)
        ok = writeActor(f, &state->actors[id]);
    if (ok) scriptSaveWrite(f);
    if (ok) audioSaveWrite(f);
    int32_t tileset = meta->tilesetId;
    if (ok) ok = wr(f, &tileset, 4);

    fclose(f);
    return ok;
}

bool saveRead(const char *root, int slot, GameState *state, SaveMeta *meta) {
    if (!root || !state || !meta || slot < 0 || slot >= FH_SAVE_SLOTS) return false;
    char path[256];
    slotPath(path, sizeof(path), root, slot);
    FILE *f = fopen(path, "rb");
    if (!f) return false;

    char magic[4];
    uint16_t ver = 0;
    int32_t mapId = 0, x = 0, y = 0, dir = 0, hunger = 100, mind = 100;
    bool ok = rd(f, magic, 4) && rd(f, &ver, 2) && memcmp(magic, SAVE_MAGIC, 4) == 0 &&
              (ver >= 1 && ver <= SAVE_VERSION);
    ok = ok && rd(f, &mapId, 4) && rd(f, &x, 4) && rd(f, &y, 4) && rd(f, &dir, 4);
    ok = ok && rd(f, &hunger, 4) && rd(f, &mind, 4);

    runtimeInit(state);
    ok = ok && rd(f, &state->gold, sizeof(state->gold));
    ok = ok && rd(f, &state->partyCount, 1) && rd(f, state->partyOrder, sizeof(state->partyOrder));
    ok = ok && rd(f, state->inParty, sizeof(state->inParty));
    ok = ok && rd(f, state->switches, sizeof(state->switches));
    ok = ok && rd(f, state->variables, sizeof(state->variables));
    ok = ok && rd(f, state->owned, sizeof(state->owned));

    uint32_t nSelf = 0;
    ok = ok && rd(f, &nSelf, 4);
    for (uint32_t i = 0; ok && i < nSelf; i++) {
        uint32_t key = 0;
        ok = rd(f, &key, 4);
        if (!ok || !key) continue;
        // Reinsert into the open-addressed set.
        uint32_t h = (key * 2654435761u) & (FH_SELF_SLOTS - 1);
        for (int n = 0; n < FH_SELF_SLOTS; n++) {
            if (state->selfKeys[h] == 0 || state->selfKeys[h] == key) {
                state->selfKeys[h] = key;
                break;
            }
            h = (h + 1) & (FH_SELF_SLOTS - 1);
        }
    }
    for (int id = 1; ok && id <= FH_MAX_ACTORS; id++)
        ok = readActor(f, &state->actors[id], ver);
    if (ok) ok = scriptSaveRead(f, ver);
    if (ok) ok = audioSaveRead(f, ver);
    int32_t tileset = 0;
    if (ok && ver >= 4) ok = rd(f, &tileset, 4);

    fclose(f);
    if (!ok) return false;
    meta->mapId = mapId;
    meta->x = x;
    meta->y = y;
    meta->dir = dir;
    meta->hunger = hunger;
    meta->mind = mind;
    meta->tilesetId = tileset;
    return true;
}

bool saveSlotExists(int slot) {
    char path[256];
    slotPath(path, sizeof(path), "sdmc:/3ds/fearmap/", slot);
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    fclose(f);
    return true;
}

bool saveAnyExists(void) {
    for (int i = 0; i < FH_SAVE_SLOTS; i++)
        if (saveSlotExists(i)) return true;
    return false;
}

bool saveSelfTest(const char *root) {
    static GameState a, b;
    runtimeInit(&a);
    runtimeSetSwitch(&a, 7, true);
    runtimeSetVariable(&a, 3, 42);
    runtimeSetSelfSwitch(&a, 2, 9, 1, true);
    runtimePartyAdd(&a, 1);
    runtimeAddOwned(&a, DB_ITEM, 4, 2);
    a.gold = 15;
    a.actors[1].ready = true;
    a.actors[1].level = 3;
    a.actors[1].hp = 11;
    a.actors[1].mp = 4;
    a.actors[1].exp = 20;
    a.actors[1].equips[0] = 2;
    a.actors[1].equipsSet = true;
    SaveMeta m = { 5, 8, 9, 2, 70, 40, 0 };
    if (!saveWrite(root, 0, &a, &m)) return false;
    SaveMeta n;
    if (!saveRead(root, 0, &b, &n)) return false;
    if (n.mapId != 5 || n.x != 8 || n.y != 9 || n.dir != 2) return false;
    if (n.hunger != 70 || n.mind != 40) return false;
    if (!runtimeGetSwitch(&b, 7) || runtimeGetVariable(&b, 3) != 42) return false;
    if (!runtimeGetSelfSwitch(&b, 2, 9, 1)) return false;
    if (b.gold != 15 || runtimeGetOwned(&b, DB_ITEM, 4) != 2) return false;
    if (b.partyCount != 1 || b.actors[1].hp != 11 || b.actors[1].equips[0] != 2) return false;
    return true;
}
